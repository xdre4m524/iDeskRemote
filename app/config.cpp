#include "config.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <fstream>
#include <mutex>
#include <sstream>

namespace idesk {
namespace {

std::wstring trim(std::wstring text) {
    const auto is_space = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'; };
    while (!text.empty() && is_space(text.back())) text.pop_back();
    std::size_t start = 0;
    while (start < text.size() && is_space(text[start])) ++start;
    return text.substr(start);
}

std::wstring resolve(const std::wstring& directory, const std::wstring& path) {
    if (path.empty()) return path;
    const bool absolute = path.size() > 1 && (path[1] == L':' || (path[0] == L'\\' && path[1] == L'\\'));
    return absolute ? path : directory + L"\\" + path;
}

// "auto" -> -1; degrees (0, 90, 180, 270) -> quarter turns.
int to_turns(const std::wstring& value) {
    wchar_t* end = nullptr;
    const long degrees = std::wcstol(value.c_str(), &end, 10);
    if (end == value.c_str() || *end != L'\0' || degrees < 0 || degrees % 90 != 0) return -1;
    return static_cast<int>(degrees / 90 % 4);
}

std::wstring turns_text(int turns) { return turns < 0 ? L"auto" : std::to_wstring(turns * 90); }

int to_int(const std::wstring& value, int minimum, int maximum, int fallback) {
    wchar_t* end = nullptr;
    const long parsed = std::wcstol(value.c_str(), &end, 10);
    if (end == value.c_str() || *end != L'\0') return fallback;
    return static_cast<int>(std::clamp<long>(parsed, minimum, maximum));
}

} // namespace

std::wstring widen(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(std::max(length, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), result.data(), length);
    return result;
}

std::string narrow(const std::wstring& utf16) {
    if (utf16.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, utf16.data(), static_cast<int>(utf16.size()),
        nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(std::max(length, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, utf16.data(), static_cast<int>(utf16.size()),
        result.data(), length, nullptr, nullptr);
    return result;
}

std::wstring exe_directory() {
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    path.resize(length);
    const auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

Config load_config(const std::wstring& directory) {
    Config config;
    config.keymap = L"keymap.txt";
    std::ifstream file(directory + L"\\idesk.cfg", std::ios::binary);
    std::stringstream buffer;
    if (file) buffer << file.rdbuf();
    std::wstring text = widen(buffer.str());
    if (!text.empty() && text[0] == 0xFEFF) text.erase(0, 1);

    std::wistringstream lines(text);
    for (std::wstring line; std::getline(lines, line);) {
        if (const auto comment = line.find(L'#'); comment != std::wstring::npos) line.erase(comment);
        const auto equals = line.find(L'=');
        if (equals == std::wstring::npos) continue;
        const auto key = trim(line.substr(0, equals));
        const auto value = trim(line.substr(equals + 1));
        if (key == L"bridge_python") config.bridge_python = value;
        else if (key == L"bridge_script") config.bridge_script = value;
        else if (key == L"keymap") config.keymap = value;
        else if (key == L"udid") config.udid = value;
        else if (key == L"rate_hz") config.rate_hz = to_int(value, 30, 500, config.rate_hz);
        else if (key == L"audio") config.audio = to_int(value, 0, 1, config.audio);
        else if (key == L"volume") config.volume = to_int(value, 0, 100, config.volume);
        else if (key == L"decoder") config.decoder = to_int(value, 0, 2, config.decoder);
        else if (key == L"auto_connect") config.auto_connect = to_int(value, 0, 1, config.auto_connect);
        else if (key == L"control") config.control = to_int(value, 0, 1, config.control);
        else if (key == L"always_on_top") config.always_on_top = to_int(value, 0, 1, 0);
        else if (key == L"language") config.language = value == L"en" ? L"en" : L"vi";
        else if (key == L"theme") config.theme = value;
        else if (key == L"accent") config.accent = value;
        else if (key == L"round_corners") config.round_corners = to_int(value, 0, 1, 1);
        else if (key == L"edge_swipe") config.edge_swipe = to_int(value, 0, 1, 1);
        else if (key == L"low_latency_video") config.low_latency_video = to_int(value, 0, 1, 1);
        else if (key == L"key_hints") config.key_hints = to_int(value, 0, 1, 0);
        else if (key == L"allow_unsupported_ios") config.allow_unsupported_ios = to_int(value, 0, 1, 0);
        else if (key == L"known_devices") config.known_devices = value;
        else if (key == L"setup_done") config.legacy_setup_done = to_int(value, 0, 1, 0);
        else if (key == L"window_scale") config.window_scale = to_int(value, 0, 100, 0);
        else if (key == L"portrait_touch") config.portrait_turns = to_turns(value);
        else if (key == L"landscape_touch") config.landscape_turns = to_turns(value);
        else if (key == L"popout_x") { config.popout_x = to_int(value, -100000, 100000, 0); config.popout_placed = true; }
        else if (key == L"popout_y") config.popout_y = to_int(value, -100000, 100000, 0);
        else if (key == L"popout_size") config.popout_size = to_int(value, 0, 10000, 0);
    }
    config.bridge_python = resolve(directory, config.bridge_python);
    config.bridge_script = resolve(directory, config.bridge_script);
    config.keymap = resolve(directory, config.keymap);
    return config;
}

void save_config(const std::wstring& directory, const Config& config) {
    // Paths under the app folder are stored relative, so the folder can be moved.
    const auto relative = [&](const std::wstring& path) {
        const std::wstring prefix = directory + L"\\";
        return path.size() > prefix.size() && _wcsnicmp(path.c_str(), prefix.c_str(), prefix.size()) == 0
            ? path.substr(prefix.size()) : path;
    };
    std::wostringstream text;
    text << L"# iDeskRemote settings. Lines are \"key = value\"; '#' starts a comment.\n"
            L"# The app rewrites this file when a setting is changed in the window.\n\n"
            L"# The HID bridge that sends touches and keys to the iPhone.\n"
         << L"bridge_python = " << relative(config.bridge_python) << L"\n"
         << L"bridge_script = " << relative(config.bridge_script) << L"\n\n"
         << L"# Selected key map profile.\n"
         << L"keymap = " << relative(config.keymap) << L"\n\n"
         << L"# Ceiling for touch-move reports per second (30-500). Presses are never delayed.\n"
         << L"rate_hz = " << config.rate_hz << L"\n\n"
         << L"# Sound: play the phone's audio on the PC (1/0) and its volume (0-100).\n"
         << L"audio = " << config.audio << L"\n"
         << L"volume = " << config.volume << L"\n\n"
         << L"# Video decoder: 0 = automatic, 1 = prefer GPU, 2 = software.\n"
         << L"decoder = " << config.decoder << L"\n\n"
         << L"# Start mirroring when an iPhone is found (1/0); send touches and keys (1/0).\n"
         << L"auto_connect = " << config.auto_connect << L"\n"
         << L"control = " << config.control << L"\n\n"
         << L"# Window: keep above other windows (1/0); picture size in percent, 0 = fit the screen.\n"
         << L"always_on_top = " << config.always_on_top << L"\n"
         << L"window_scale = " << config.window_scale << L"\n\n"
         << L"# Appearance: language (vi, en); theme (dark, light, midnight, dusk, forest, sand);\n"
            L"# accent colour (blue, teal, green, purple, pink, orange); rounded picture corners (1/0).\n"
         << L"language = " << config.language << L"\n"
         << L"theme = " << config.theme << L"\n"
         << L"accent = " << config.accent << L"\n"
         << L"round_corners = " << config.round_corners << L"\n\n"
         << L"# Rotation between the picture and the phone's touch panel, per picture orientation:\n"
            L"# auto (from the orientation the phone reports) or 0, 90, 180, 270 degrees.\n"
         << L"portrait_touch = " << turns_text(config.portrait_turns) << L"\n"
         << L"landscape_touch = " << turns_text(config.landscape_turns) << L"\n"
         << L"# 1: dragging the mouse up from the bottom strip of the picture presses Home (pausing on\n"
            L"# the way opens the app switcher).\n"
         << L"edge_swipe = " << config.edge_swipe << L"\n\n"
         << L"# 1: show each decoded frame at once instead of one frame later (about 17 ms less delay).\n"
            L"# Set to 0 if the picture stutters while the GPU is busy (recording, streaming).\n"
         << L"low_latency_video = " << config.low_latency_video << L"\n\n"
         << L"# 1: keep the key hints faintly visible over the picture while playing.\n"
         << L"key_hints = " << config.key_hints << L"\n\n"
         << L"# iOS 27 and later are reported as unsupported and not connected to. 1 = try anyway.\n"
         << L"allow_unsupported_ios = " << config.allow_unsupported_ios << L"\n\n"
         << L"# Pop-out view window: the picture's long edge in pixels (0 = automatic) and last position.\n"
         << L"popout_size = " << config.popout_size << L"\n";
    if (config.popout_placed)
        text << L"popout_x = " << config.popout_x << L"\n" << L"popout_y = " << config.popout_y << L"\n";
    text << L"\n# iPhones (UDIDs, comma-separated) that completed the one-time setup. Remove one to be\n"
            L"# walked through its setup again.\n"
         << L"known_devices = " << config.known_devices << L"\n";
    // Kept only until the phone set up under the old flag has been seen and recorded.
    if (config.legacy_setup_done && config.known_devices.empty()) text << L"setup_done = 1\n";
    if (!config.udid.empty()) text << L"\n# Only use this iPhone.\nudid = " << config.udid << L"\n";
    std::ofstream file(directory + L"\\idesk.cfg", std::ios::binary | std::ios::trunc);
    file << narrow(text.str());
}

void log_line(const std::string& text) {
    static std::mutex mutex;
    static FILE* file = nullptr;
    std::scoped_lock lock(mutex);
    if (!file) {
        // Shared for reading so the log can be followed while the app runs.
        file = _wfsopen((exe_directory() + L"\\idesk.log").c_str(), L"wb", _SH_DENYWR);
        if (!file) return;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    std::fprintf(file, "%02u:%02u:%02u.%03u %s\n", now.wHour, now.wMinute, now.wSecond,
        now.wMilliseconds, text.c_str());
    std::fflush(file);
}

} // namespace idesk
