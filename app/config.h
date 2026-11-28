// Settings read from idesk.cfg beside the exe ("key = value" lines, '#' comments).
#pragma once

#include <string>

namespace idesk {

struct Config {
    std::wstring bridge_python; // python.exe of the bridge virtualenv
    std::wstring bridge_script; // upstream tools/usb_touch_bridge.py
    std::wstring keymap;        // selected key map profile (file in the keymaps folder)
    std::wstring udid;          // empty = first USB device
    int rate_hz{240};           // ceiling for touch-move reports per second
    int audio{1};               // play the phone's audio on the PC
    int volume{100};            // PC playback volume, 0-100
    int decoder{0};             // 0 auto, 1 hardware preferred, 2 software
    int auto_connect{1};        // start mirroring as soon as an iPhone is found
    int control{1};             // run the HID bridge (touch and keys)
    int always_on_top{0};
    std::wstring language{L"vi"}; // interface language: vi or en
    std::wstring theme{L"dark"};  // key of a ui::Themes entry
    std::wstring accent{L"blue"}; // key of a ui::Accents entry
    int round_corners{1};         // docked view: round the picture like the phone's glass
    int edge_swipe{1};            // a mouse drag up from the bottom band presses Home (pause: app switcher)
    int low_latency_video{1};     // read each decoded frame back at once (no one-frame pipelining)
    int key_hints{0};             // keep the key hints faintly visible while playing
    int allow_unsupported_ios{0}; // try to connect to iOS versions the app reports as unsupported
    std::wstring known_devices;   // UDIDs (comma-separated) whose one-time setup was completed
    // Setup finished under the earlier app-wide flag ("setup_done = 1"): the
    // next iPhone seen is taken to be that phone and recorded in known_devices.
    int legacy_setup_done{0};
    int window_scale{0};        // picture size: 0 fit the screen, else percent (50, 75, 100)
    // Quarter turns between picture and touch-panel coordinates, per picture
    // orientation. -1 = automatic, from the orientation the phone reports.
    int portrait_turns{-1};
    int landscape_turns{-1};
    // Pop-out view window: last position, and the picture's long edge in
    // pixels (0 = sized automatically).
    bool popout_placed{};
    int popout_x{}, popout_y{};
    int popout_size{};
};

[[nodiscard]] std::wstring exe_directory();
// Missing file or keys leave the defaults; relative paths resolve beside the exe.
[[nodiscard]] Config load_config(const std::wstring& directory);
// Rewrites idesk.cfg with the current settings.
void save_config(const std::wstring& directory, const Config& config);

// Appends one line to idesk.log beside the exe. Safe from any thread.
void log_line(const std::string& text);

[[nodiscard]] std::wstring widen(const std::string& utf8);
[[nodiscard]] std::string narrow(const std::wstring& utf16);

} // namespace idesk
