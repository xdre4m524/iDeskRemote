#include "bridge.h"

#include "config.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>

namespace idesk {
namespace {

constexpr char Schema[] = "iphoneMirror.touch.v2";

// Value of a top-level string field in one JSON line; empty when absent.
std::string json_string(const std::string& line, std::string_view key) {
    const std::string needle = "\"" + std::string(key) + "\"";
    auto position = line.find(needle);
    if (position == std::string::npos) return {};
    position += needle.size();
    while (position < line.size() && (line[position] == ' ' || line[position] == ':')) ++position;
    if (position >= line.size() || line[position] != '"') return {};
    std::string value;
    for (++position; position < line.size() && line[position] != '"'; ++position) {
        if (line[position] == '\\' && position + 1 < line.size()) ++position;
        value.push_back(line[position]);
    }
    return value;
}

bool json_true(const std::string& line, std::string_view key) {
    const std::string needle = "\"" + std::string(key) + "\"";
    auto position = line.find(needle);
    if (position == std::string::npos) return false;
    position += needle.size();
    while (position < line.size() && (line[position] == ' ' || line[position] == ':')) ++position;
    return line.compare(position, 4, "true") == 0;
}

std::int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        Clock::now().time_since_epoch()).count();
}

std::wstring quoted(const std::wstring& text) { return L"\"" + text + L"\""; }

void close_handle(void*& handle) {
    if (handle) CloseHandle(static_cast<HANDLE>(handle));
    handle = nullptr;
}

} // namespace

std::string run_and_capture(const std::wstring& program, const std::wstring& arguments,
                            const std::wstring& directory, unsigned timeout_ms) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE read_end{}, write_end{};
    if (!CreatePipe(&read_end, &write_end, &inherit, 0)) return {};
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    const HANDLE silence = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = silence;
    startup.hStdOutput = write_end;
    startup.hStdError = silence;
    std::wstring command = quoted(program) + L" " + arguments;
    PROCESS_INFORMATION process{};
    const bool created = CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, directory.empty() ? nullptr : directory.c_str(), &startup, &process) != FALSE;
    CloseHandle(write_end);
    if (silence != INVALID_HANDLE_VALUE) CloseHandle(silence);
    if (!created) {
        CloseHandle(read_end);
        return {};
    }
    CloseHandle(process.hThread);
    // The child (and anything it starts) cannot outlive the deadline.
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) AssignProcessToJobObject(job, process.hProcess);
    std::thread deadline([&] {
        if (WaitForSingleObject(process.hProcess, timeout_ms) == WAIT_TIMEOUT && job) TerminateJobObject(job, 1);
    });
    std::string output;
    char buffer[2048];
    DWORD read = 0;
    while (ReadFile(read_end, buffer, sizeof(buffer), &read, nullptr) && read) output.append(buffer, read);
    deadline.join();
    CloseHandle(read_end);
    CloseHandle(process.hProcess);
    if (job) CloseHandle(job);
    return output;
}

std::string probe_bridge_start(const std::wstring& python, const std::wstring& script,
                               const std::wstring& udid, unsigned timeout_ms, const std::atomic<bool>& cancel) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE in_read{}, in_write{}, out_read{}, out_write{};
    if (!CreatePipe(&in_read, &in_write, &inherit, 0) || !CreatePipe(&out_read, &out_write, &inherit, 0))
        return {};
    // The bridge treats end-of-input as "host went away", so its stdin stays
    // open (and silent) for as long as we are listening.
    SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
    const HANDLE silence = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
        OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = in_read;
    startup.hStdOutput = out_write;
    startup.hStdError = silence;
    std::wstring command = quoted(python) + L" " + quoted(script) + L" --usb --udid " + udid;
    const auto slash = script.find_last_of(L"\\/");
    const std::wstring directory = slash == std::wstring::npos ? L"." : script.substr(0, slash);
    PROCESS_INFORMATION process{};
    const bool created = CreateProcessW(python.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, directory.c_str(), &startup, &process) != FALSE;
    CloseHandle(in_read);
    CloseHandle(out_write);
    if (silence != INVALID_HANDLE_VALUE) CloseHandle(silence);
    if (!created) {
        CloseHandle(in_write);
        CloseHandle(out_read);
        return {};
    }
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job) {
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        AssignProcessToJobObject(job, process.hProcess);
    }
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);

    std::atomic<bool> finished{false};
    // Ends the read below at the deadline or on cancellation: once the bridge
    // is gone its output pipe closes.
    std::thread watchdog([&] {
        const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
        while (!finished && !cancel && Clock::now() < deadline &&
               WaitForSingleObject(process.hProcess, 100) == WAIT_TIMEOUT) {}
        if (!finished && job) TerminateJobObject(job, 1);
    });

    std::string result, pending;
    char buffer[2048];
    DWORD read = 0;
    while (result.empty() && ReadFile(out_read, buffer, sizeof(buffer), &read, nullptr) && read) {
        pending.append(buffer, read);
        for (auto newline = pending.find('\n'); newline != std::string::npos && result.empty();
             newline = pending.find('\n')) {
            const std::string line = pending.substr(0, newline);
            pending.erase(0, newline + 1);
            const auto event = json_string(line, "event");
            if (event == "ready") result = "ready";
            else if (event == "user_action_required" || event == "error") {
                result = json_string(line, "code");
                if (result.empty()) result = event;
            }
        }
    }
    finished = true;
    // Closing stdin asks the bridge to release the phone and leave; give it a
    // moment before the job is torn down.
    CloseHandle(in_write);
    WaitForSingleObject(process.hProcess, 4000);
    watchdog.join();
    CloseHandle(out_read);
    CloseHandle(process.hProcess);
    if (job) CloseHandle(job); // kills anything left
    return result;
}

bool Bridge::start(const BridgeOptions& options, std::function<void()> changed, std::wstring& error) {
    stop();
    changed_ = std::move(changed);
    set_rate(options.rate_hz);

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE in_read{}, in_write{}, out_read{}, out_write{};
    if (!CreatePipe(&in_read, &in_write, &inherit, 0) ||
        !CreatePipe(&out_read, &out_write, &inherit, 0)) {
        error = L"Could not create the bridge pipes.";
        return false;
    }
    SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
    HANDLE log = CreateFileW(options.stderr_log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = in_read;
    startup.hStdOutput = out_write;
    startup.hStdError = log != INVALID_HANDLE_VALUE ? log : out_write;

    std::wstring command = quoted(options.python) + L" " + quoted(options.script) +
        L" --usb --udid " + options.udid + L" --rate-hz " + std::to_wstring(options.rate_hz);
    const auto slash = options.script.find_last_of(L"\\/");
    const std::wstring directory = slash == std::wstring::npos ? L"." : options.script.substr(0, slash);
    SetEnvironmentVariableW(L"PYTHONUNBUFFERED", L"1");

    PROCESS_INFORMATION process{};
    const bool created = CreateProcessW(options.python.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, directory.c_str(), &startup, &process) != FALSE;
    const DWORD create_error = GetLastError();
    CloseHandle(in_read);
    CloseHandle(out_write);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!created) {
        CloseHandle(in_write);
        CloseHandle(out_read);
        error = L"Could not start the bridge (" + options.python + L"), error " +
            std::to_wstring(create_error) + L".";
        return false;
    }

    // The bridge (and the interpreter the venv launcher spawns) dies with us.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    // Input must not wait behind other work on a busy machine: the bridge (and
    // the real interpreter the venv launcher starts) runs above normal priority.
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_PRIORITY_CLASS;
    limits.BasicLimitInformation.PriorityClass = ABOVE_NORMAL_PRIORITY_CLASS;
    if (job) {
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        AssignProcessToJobObject(job, process.hProcess);
    }
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);

    process_ = process.hProcess;
    job_ = job;
    stdin_write_ = in_write;
    stdout_read_ = out_read;
    {
        std::scoped_lock lock(mutex_);
        stopping_ = false;
        queue_.clear();
        control_.clear();
        status_ = "starting";
    }
    orientation_ = 0;
    state_ = BridgeState::Starting;
    reader_ = std::thread([this] { read_loop(); });
    sender_ = std::thread([this] { send_loop(); });
    return true;
}

void Bridge::stop() {
    if (!process_) return;
    {
        // Give queued releases (and the minimum tap hold) a moment to go out.
        std::unique_lock lock(mutex_);
        queue_.release_all(Clock::now());
        wake_.notify_all();
        const auto deadline = Clock::now() + std::chrono::milliseconds(300);
        while (state_ == BridgeState::Ready && (!queue_.empty() || !control_.empty()) &&
               Clock::now() < deadline) {
            lock.unlock();
            Sleep(5);
            lock.lock();
        }
        stopping_ = true;
    }
    wake_.notify_all();
    if (sender_.joinable()) sender_.join();
    // EOF on stdin makes the bridge release its HID state and exit.
    close_handle(stdin_write_);
    if (WaitForSingleObject(static_cast<HANDLE>(process_), 4000) != WAIT_OBJECT_0 && job_)
        TerminateJobObject(static_cast<HANDLE>(job_), 1);
    if (reader_.joinable()) reader_.join();
    close_handle(stdout_read_);
    close_handle(process_);
    close_handle(job_);
    state_ = BridgeState::Stopped;
}

void Bridge::touch(const TouchEvent& event, int delay_ms) {
    if (state_ != BridgeState::Ready) return;
    {
        std::scoped_lock lock(mutex_);
        const auto now = Clock::now();
        if (!queue_.push(event, now, delay_ms)) return;
        if (event.action != TouchAction::Move && oldest_press_ == Clock::time_point::min())
            oldest_press_ = now;
    }
    wake_.notify_one();
}

void Bridge::release_touches() {
    {
        std::scoped_lock lock(mutex_);
        queue_.release_all(Clock::now());
    }
    wake_.notify_one();
}

void Bridge::keyboard(std::span<const std::uint8_t> usages) {
    if (state_ != BridgeState::Ready) return;
    std::string frame = std::string("{\"schema\":\"") + Schema + "\",\"kind\":\"keyboard_batch\",\"seq\":" +
        std::to_string(++sequence_) + ",\"timestampNs\":" + std::to_string(now_ns()) + ",\"usages\":[";
    for (std::size_t index = 0; index < usages.size() && index < 30; ++index) {
        if (index) frame += ',';
        frame += std::to_string(usages[index]);
    }
    frame += "]}";
    control_frame(std::move(frame));
}

void Bridge::button(std::uint16_t usage_page, std::uint16_t usage_code, bool down) {
    if (state_ != BridgeState::Ready) return;
    control_frame(std::string("{\"schema\":\"") + Schema + "\",\"kind\":\"button_event\",\"seq\":" +
        std::to_string(++sequence_) + ",\"usagePage\":" + std::to_string(usage_page) +
        ",\"usageCode\":" + std::to_string(usage_code) + ",\"state\":\"" + (down ? "down" : "up") + "\"}");
}

void Bridge::home_double_press() {
    if (state_ != BridgeState::Ready) return;
    control_frame(std::string("{\"schema\":\"") + Schema + "\",\"kind\":\"button_event\",\"seq\":" +
        std::to_string(++sequence_) + ",\"usagePage\":12,\"usageCode\":64,\"state\":\"double_press\"}");
}

void Bridge::set_rate(int rate_hz) {
    move_interval_us_ = 1'000'000 / std::clamp(rate_hz, 30, 500);
}

void Bridge::control_frame(std::string frame) {
    {
        std::scoped_lock lock(mutex_);
        control_.push_back(std::move(frame));
    }
    wake_.notify_one();
}

std::string Bridge::status() const {
    std::scoped_lock lock(mutex_);
    return status_;
}

void Bridge::set_state(BridgeState state, const std::string& status) {
    {
        std::scoped_lock lock(mutex_);
        if (!status.empty()) status_ = status;
        if (state != BridgeState::Ready) {
            // The bridge forgets its contacts across a recovery; so do we.
            queue_.clear();
            control_.clear();
        }
    }
    state_ = state;
    if (changed_) changed_();
}

bool Bridge::write_frame(const std::string& json) {
    const auto length = static_cast<std::uint32_t>(json.size());
    std::string frame(reinterpret_cast<const char*>(&length), sizeof(length)); // little-endian host
    frame += json;
    DWORD written = 0;
    return WriteFile(static_cast<HANDLE>(stdin_write_), frame.data(),
        static_cast<DWORD>(frame.size()), &written, nullptr) && written == frame.size();
}

void Bridge::send_loop() {
    static constexpr const char* Actions[]{"down", "move", "up"};
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    std::unique_lock lock(mutex_);
    while (!stopping_) {
        std::string json;
        Clock::time_point pressed = Clock::time_point::min();
        if (!control_.empty()) {
            json = std::move(control_.front());
            control_.pop_front();
        } else {
            TouchBatch batch;
            Clock::time_point wake;
            if (!queue_.pop(Clock::now(), std::chrono::microseconds(move_interval_us_.load()), batch, wake)) {
                if (wake == Clock::time_point::max()) wake_.wait(lock);
                else wake_.wait_until(lock, wake);
                continue;
            }
            pressed = oldest_press_;
            oldest_press_ = Clock::time_point::min();
            json = std::string("{\"schema\":\"") + Schema + "\",\"kind\":\"touch_batch\",\"seq\":" +
                std::to_string(++sequence_) + ",\"timestampNs\":" + std::to_string(now_ns()) +
                ",\"points\":[";
            char point[128];
            for (int index = 0; index < batch.count; ++index) {
                const auto& event = batch.points[index];
                std::snprintf(point, sizeof(point),
                    "%s{\"pointerId\":%d,\"action\":\"%s\",\"normalizedX\":%.5f,\"normalizedY\":%.5f}",
                    index ? "," : "", event.id, Actions[static_cast<int>(event.action)],
                    std::clamp(event.x, 0.0F, 1.0F), std::clamp(event.y, 0.0F, 1.0F));
                json += point;
            }
            json += "]}";
        }
        lock.unlock();
        const bool written = write_frame(json);
        if (written && pressed != Clock::time_point::min()) {
            const auto delay = static_cast<std::uint32_t>(std::chrono::duration_cast<
                std::chrono::microseconds>(Clock::now() - pressed).count());
            const auto previous = queue_delay_us_.load();
            queue_delay_us_ = previous ? (previous * 7 + delay) / 8 : delay;
        }
        lock.lock();
        if (!written) break; // the reader reports the exit
    }
}

void Bridge::read_loop() {
    std::string pending;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(static_cast<HANDLE>(stdout_read_), buffer, sizeof(buffer), &read, nullptr) && read) {
        pending.append(buffer, read);
        for (auto newline = pending.find('\n'); newline != std::string::npos; newline = pending.find('\n')) {
            auto line = pending.substr(0, newline);
            pending.erase(0, newline + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) handle_line(line);
        }
    }
    bool stopping;
    {
        std::scoped_lock lock(mutex_);
        stopping = stopping_;
    }
    if (!stopping && state_ != BridgeState::Failed) set_state(BridgeState::Failed, "bridge_exited");
}

void Bridge::handle_line(const std::string& line) {
    const auto event = json_string(line, "event");
    // Never copy the phone's clipboard into our log.
    if (event.rfind("clipboard", 0) == 0) return;
    log_line("bridge: " + line);
    const auto code = json_string(line, "code");
    if (event == "orientation") {
        // {"event": "orientation", "value": N}
        const auto key = line.find("\"value\"");
        const auto digit = key == std::string::npos ? key : line.find_first_of("0123456789", key);
        const int value = digit == std::string::npos ? 0 : line[digit] - '0';
        if (value >= 1 && value <= 4 && orientation_.exchange(value) != value && changed_) changed_();
    } else if (event == "ready") {
        if (json_true(line, "gateOpen")) set_state(BridgeState::Ready, "ready");
    } else if (event == "error" || event == "user_action_required") {
        set_state(BridgeState::Failed, code.empty() ? event : code);
    } else if (event == "status") {
        if (code == "recovery_triggered") set_state(BridgeState::Recovering, code);
        else if (state_ != BridgeState::Ready) set_state(state_.load(), code);
    }
}

} // namespace idesk
