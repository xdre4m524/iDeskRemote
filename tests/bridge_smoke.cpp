// End-to-end check of the bridge plumbing without an iPhone: starts the fake
// bridge, sends touches, keys and a button, and verifies the frames it received
// (the fake validates each one with the upstream bridge's decoders).
//
// Usage: bridge_smoke <python.exe> <fake_bridge.py> <upstream tools dir>
#include "bridge.h"
#include "config.h"

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace idesk;

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    if (condition) return;
    ++failures;
    std::printf("FAIL %s\n", what);
}

int count(const std::string& text, const std::string& needle) {
    int found = 0;
    for (auto at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size()))
        ++found;
    return found;
}

bool contains(const std::string& text, const char* needle) { return count(text, needle) > 0; }

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) {
        std::printf("usage: bridge_smoke <python.exe> <fake_bridge.py> <upstream tools dir>\n");
        return 2;
    }
    const std::wstring output = exe_directory() + L"\\bridge_smoke.out";
    DeleteFileW(output.c_str());
    SetEnvironmentVariableW(L"IDESK_FAKE_OUT", output.c_str());
    SetEnvironmentVariableW(L"IDESK_UPSTREAM_TOOLS", argv[3]);

    Bridge bridge;
    BridgeOptions options;
    options.python = argv[1];
    options.script = argv[2];
    options.udid = L"00000000-0000000000000000";
    options.rate_hz = 240;
    options.stderr_log = exe_directory() + L"\\bridge_smoke.stderr.log";
    std::wstring error;
    if (!bridge.start(options, [] {}, error)) {
        std::printf("FAIL start: %ls\n", error.c_str());
        return 1;
    }
    for (int waited = 0; bridge.state() == BridgeState::Starting && waited < 30000; waited += 20) Sleep(20);
    check(bridge.state() == BridgeState::Ready, "bridge reports ready");
    check(bridge.orientation() == 3, "reported interface orientation is picked up");

    bridge.touch({0, TouchAction::Down, 0.25F, 0.75F});
    Sleep(30);
    for (int step = 1; step <= 50; ++step) // a burst: far more moves than reports
        bridge.touch({0, TouchAction::Move, 0.25F + 0.01F * static_cast<float>(step), 0.75F});
    Sleep(30);
    bridge.touch({0, TouchAction::Up, 0.75F, 0.75F});
    bridge.touch({7, TouchAction::Down, 0.5F, 0.5F}); // a tap released before it is sent
    bridge.touch({7, TouchAction::Up, 0.5F, 0.5F});
    const std::uint8_t held[]{4, 225};
    bridge.keyboard(held);
    bridge.keyboard({});
    bridge.button(0x0C, 0x40, true);
    bridge.button(0x0C, 0x40, false);
    bridge.touch({3, TouchAction::Down, 0.1F, 0.1F}); // still down at stop: must be lifted
    Sleep(100);
    const auto delay = bridge.queue_delay_us();
    bridge.stop();
    check(bridge.state() == BridgeState::Stopped, "bridge stopped");

    std::ifstream file(output);
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) lines.push_back(line);
    int touch_frames = 0, moves = 0, downs = 0, ups = 0, keyboards = 0, buttons = 0;
    bool invalid = false, last_move_seen = false, lifted_three = false;
    for (const auto& line : lines) {
        invalid |= contains(line, "INVALID") || contains(line, "TRUNCATED");
        if (contains(line, "\"touch_batch\"")) {
            ++touch_frames;
            moves += count(line, "\"move\"");
            downs += count(line, "\"down\"");
            ups += count(line, "\"up\"");
            last_move_seen |= contains(line, "\"action\": \"move\", \"normalizedX\": 0.75,");
            lifted_three |= contains(line, "\"pointerId\": 3, \"action\": \"up\"");
        }
        keyboards += contains(line, "\"keyboard_batch\"");
        buttons += contains(line, "\"button_event\"");
    }
    check(!lines.empty() && lines.back() == "EOF", "bridge saw end of input");
    check(!invalid, "every frame passed the upstream validators");
    check(downs == 3 && ups == 3, "three presses and three releases delivered");
    check(moves >= 1 && moves < 50, "move burst was coalesced");
    check(last_move_seen, "final move position delivered");
    check(lifted_three, "contact still down at stop was lifted");
    check(keyboards == 2 && buttons == 2, "keyboard and button frames delivered");
    std::printf("touch frames=%d moves=%d keyboard=%d button=%d press-to-pipe=%u us\n",
        touch_frames, moves, keyboards, buttons, delay);

    // probe_bridge_start: how a bridge start-up ends, without leaving it running.
    const std::atomic<bool> no_cancel{false};
    SetEnvironmentVariableW(L"IDESK_FAKE_MODE", L"reveal");
    check(probe_bridge_start(argv[1], argv[2], options.udid, 20000, no_cancel) == "developer_mode_revealed",
        "probe reports the reveal of the Developer Mode switch");
    SetEnvironmentVariableW(L"IDESK_FAKE_MODE", nullptr);
    check(probe_bridge_start(argv[1], argv[2], options.udid, 20000, no_cancel) == "ready",
        "probe reports a bridge that reaches ready");
    SetEnvironmentVariableW(L"IDESK_FAKE_MODE", L"hang");
    const auto started = GetTickCount64();
    check(probe_bridge_start(argv[1], argv[2], options.udid, 3000, no_cancel).empty(),
        "probe gives up on a bridge that never answers");
    check(GetTickCount64() - started < 12000, "probe timeout is bounded");
    SetEnvironmentVariableW(L"IDESK_FAKE_MODE", nullptr);
    if (failures) {
        for (const auto& line : lines) std::printf("  %s\n", line.c_str());
        return 1;
    }
    std::printf("bridge smoke test passed\n");
    return 0;
}
