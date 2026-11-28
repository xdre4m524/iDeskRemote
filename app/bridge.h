// Owns the HID bridge process (upstream usb_touch_bridge.py) and the thread
// that feeds it. Input goes: UI thread -> TouchQueue -> sender thread -> pipe.
#pragma once

#include "touch.h"
#include "touch_queue.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <thread>

namespace idesk {

struct BridgeOptions {
    std::wstring python;
    std::wstring script;
    std::wstring udid;
    std::wstring stderr_log; // the bridge's diagnostics are written here
    int rate_hz{240};
};

enum class BridgeState { Stopped, Starting, Ready, Recovering, Failed };

// Runs a console program hidden and returns what it printed (stdout), or an
// empty string if it could not start or did not finish within `timeout_ms`.
[[nodiscard]] std::string run_and_capture(const std::wstring& program, const std::wstring& arguments,
                                          const std::wstring& directory, unsigned timeout_ms);

// Starts the bridge for `udid` just far enough to learn how its start-up
// ends, then stops it. Returns the code of the first decisive event:
// "developer_mode_revealed" when Developer Mode is off (the bridge has then
// made the switch appear in the phone's Settings), "ready" when control would
// work, another bridge error code, or "" on timeout / cancellation.
[[nodiscard]] std::string probe_bridge_start(const std::wstring& python, const std::wstring& script,
                                             const std::wstring& udid, unsigned timeout_ms,
                                             const std::atomic<bool>& cancel);

class Bridge final : public TouchSink {
public:
    Bridge() = default;
    ~Bridge() override { stop(); }
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    // `changed` runs on a bridge thread whenever state() or status() changes.
    bool start(const BridgeOptions& options, std::function<void()> changed, std::wstring& error);
    // Lifts all contacts and keys, then lets the bridge exit cleanly.
    void stop();

    // Dropped unless the bridge is Ready.
    void touch(const TouchEvent& event, int delay_ms = 0) override;
    void release_touches();
    // The complete set of held USB HID keyboard usages (empty = all released).
    void keyboard(std::span<const std::uint8_t> usages);
    void button(std::uint16_t usage_page, std::uint16_t usage_code, bool down);
    // The Home button pressed twice: opens the app switcher.
    void home_double_press();
    // Changes the ceiling for touch-move reports while running.
    void set_rate(int rate_hz);

    [[nodiscard]] BridgeState state() const noexcept { return state_.load(); }
    // The phone's interface orientation as last reported by the bridge:
    // 1 portrait, 2 upside down, 3 landscape (home side right), 4 landscape
    // (home side left); 0 while unknown.
    [[nodiscard]] int orientation() const noexcept { return orientation_.load(); }
    // Last status or error code reported by the bridge, e.g. "connecting_device".
    [[nodiscard]] std::string status() const;
    // Smoothed time from a key/click reaching touch() to its report being
    // written to the bridge pipe, in microseconds (0 until measured).
    [[nodiscard]] std::uint32_t queue_delay_us() const noexcept { return queue_delay_us_.load(); }

private:
    void send_loop();
    void read_loop();
    void handle_line(const std::string& line);
    bool write_frame(const std::string& json);
    void set_state(BridgeState state, const std::string& status);
    void control_frame(std::string frame);

    void* process_{};
    void* job_{};
    void* stdin_write_{};
    void* stdout_read_{};
    std::thread sender_;
    std::thread reader_;
    std::function<void()> changed_;
    std::atomic<std::int64_t> move_interval_us_{4166};

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    TouchQueue queue_;
    std::deque<std::string> control_; // keyboard/button frames, sent in order
    Clock::time_point oldest_press_{Clock::time_point::min()};
    bool stopping_{};
    std::string status_;

    std::atomic<BridgeState> state_{BridgeState::Stopped};
    std::atomic<int> orientation_{};
    std::atomic<std::uint32_t> queue_delay_us_{};
    std::atomic<std::uint64_t> sequence_{};
};

} // namespace idesk
