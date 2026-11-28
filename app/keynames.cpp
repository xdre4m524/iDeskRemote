#include "keynames.h"

#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>

namespace idesk {
namespace {

struct KeyInfo {
    std::string_view name;
    KeyCode code;
    std::uint8_t usage;
};

constexpr KeyCode E = KeyExtended;

constexpr std::array Keys{
    KeyInfo{"Esc", 0x01, 0x29},
    KeyInfo{"1", 0x02, 0x1E}, KeyInfo{"2", 0x03, 0x1F}, KeyInfo{"3", 0x04, 0x20},
    KeyInfo{"4", 0x05, 0x21}, KeyInfo{"5", 0x06, 0x22}, KeyInfo{"6", 0x07, 0x23},
    KeyInfo{"7", 0x08, 0x24}, KeyInfo{"8", 0x09, 0x25}, KeyInfo{"9", 0x0A, 0x26},
    KeyInfo{"0", 0x0B, 0x27},
    KeyInfo{"Minus", 0x0C, 0x2D}, KeyInfo{"Equals", 0x0D, 0x2E},
    KeyInfo{"Backspace", 0x0E, 0x2A}, KeyInfo{"Tab", 0x0F, 0x2B},
    KeyInfo{"Q", 0x10, 0x14}, KeyInfo{"W", 0x11, 0x1A}, KeyInfo{"E", 0x12, 0x08},
    KeyInfo{"R", 0x13, 0x15}, KeyInfo{"T", 0x14, 0x17}, KeyInfo{"Y", 0x15, 0x1C},
    KeyInfo{"U", 0x16, 0x18}, KeyInfo{"I", 0x17, 0x0C}, KeyInfo{"O", 0x18, 0x12},
    KeyInfo{"P", 0x19, 0x13},
    KeyInfo{"LBracket", 0x1A, 0x2F}, KeyInfo{"RBracket", 0x1B, 0x30},
    KeyInfo{"Enter", 0x1C, 0x28}, KeyInfo{"LCtrl", 0x1D, 0xE0},
    KeyInfo{"A", 0x1E, 0x04}, KeyInfo{"S", 0x1F, 0x16}, KeyInfo{"D", 0x20, 0x07},
    KeyInfo{"F", 0x21, 0x09}, KeyInfo{"G", 0x22, 0x0A}, KeyInfo{"H", 0x23, 0x0B},
    KeyInfo{"J", 0x24, 0x0D}, KeyInfo{"K", 0x25, 0x0E}, KeyInfo{"L", 0x26, 0x0F},
    KeyInfo{"Semicolon", 0x27, 0x33}, KeyInfo{"Quote", 0x28, 0x34},
    KeyInfo{"Backtick", 0x29, 0x35}, KeyInfo{"LShift", 0x2A, 0xE1},
    KeyInfo{"Backslash", 0x2B, 0x31},
    KeyInfo{"Z", 0x2C, 0x1D}, KeyInfo{"X", 0x2D, 0x1B}, KeyInfo{"C", 0x2E, 0x06},
    KeyInfo{"V", 0x2F, 0x19}, KeyInfo{"B", 0x30, 0x05}, KeyInfo{"N", 0x31, 0x11},
    KeyInfo{"M", 0x32, 0x10},
    KeyInfo{"Comma", 0x33, 0x36}, KeyInfo{"Period", 0x34, 0x37},
    KeyInfo{"Slash", 0x35, 0x38}, KeyInfo{"RShift", 0x36, 0xE5},
    KeyInfo{"NumMul", 0x37, 0x55}, KeyInfo{"LAlt", 0x38, 0xE2},
    KeyInfo{"Space", 0x39, 0x2C}, KeyInfo{"CapsLock", 0x3A, 0x39},
    KeyInfo{"F1", 0x3B, 0x3A}, KeyInfo{"F2", 0x3C, 0x3B}, KeyInfo{"F3", 0x3D, 0x3C},
    KeyInfo{"F4", 0x3E, 0x3D}, KeyInfo{"F5", 0x3F, 0x3E}, KeyInfo{"F6", 0x40, 0x3F},
    KeyInfo{"F7", 0x41, 0x40}, KeyInfo{"F8", 0x42, 0x41}, KeyInfo{"F9", 0x43, 0x42},
    KeyInfo{"F10", 0x44, 0x43},
    KeyInfo{"NumLock", 0x45, 0x53}, KeyInfo{"ScrollLock", 0x46, 0x47},
    KeyInfo{"Num7", 0x47, 0x5F}, KeyInfo{"Num8", 0x48, 0x60}, KeyInfo{"Num9", 0x49, 0x61},
    KeyInfo{"NumMinus", 0x4A, 0x56},
    KeyInfo{"Num4", 0x4B, 0x5C}, KeyInfo{"Num5", 0x4C, 0x5D}, KeyInfo{"Num6", 0x4D, 0x5E},
    KeyInfo{"NumPlus", 0x4E, 0x57},
    KeyInfo{"Num1", 0x4F, 0x59}, KeyInfo{"Num2", 0x50, 0x5A}, KeyInfo{"Num3", 0x51, 0x5B},
    KeyInfo{"Num0", 0x52, 0x62}, KeyInfo{"NumDot", 0x53, 0x63},
    KeyInfo{"F11", 0x57, 0x44}, KeyInfo{"F12", 0x58, 0x45},
    KeyInfo{"NumEnter", E | 0x1C, 0x58}, KeyInfo{"RCtrl", E | 0x1D, 0xE4},
    KeyInfo{"NumDiv", E | 0x35, 0x54}, KeyInfo{"RAlt", E | 0x38, 0xE6},
    KeyInfo{"Home", E | 0x47, 0x4A}, KeyInfo{"Up", E | 0x48, 0x52},
    KeyInfo{"PageUp", E | 0x49, 0x4B}, KeyInfo{"Left", E | 0x4B, 0x50},
    KeyInfo{"Right", E | 0x4D, 0x4F}, KeyInfo{"End", E | 0x4F, 0x4D},
    KeyInfo{"Down", E | 0x50, 0x51}, KeyInfo{"PageDown", E | 0x51, 0x4E},
    KeyInfo{"Insert", E | 0x52, 0x49}, KeyInfo{"Delete", E | 0x53, 0x4C},
    KeyInfo{"LWin", E | 0x5B, 0xE3}, KeyInfo{"RWin", E | 0x5C, 0xE7},
    KeyInfo{"MouseLeft", MouseLeft, 0}, KeyInfo{"MouseRight", MouseRight, 0},
    KeyInfo{"MouseMiddle", MouseMiddle, 0}, KeyInfo{"MouseX1", MouseX1, 0},
    KeyInfo{"MouseX2", MouseX2, 0},
    KeyInfo{"WheelUp", WheelUp, 0}, KeyInfo{"WheelDown", WheelDown, 0},
    KeyInfo{"PadA", PadA, 0}, KeyInfo{"PadB", PadB, 0}, KeyInfo{"PadX", PadX, 0}, KeyInfo{"PadY", PadY, 0},
    KeyInfo{"PadLB", PadLB, 0}, KeyInfo{"PadRB", PadRB, 0}, KeyInfo{"PadLT", PadLT, 0}, KeyInfo{"PadRT", PadRT, 0},
    KeyInfo{"PadBack", PadBack, 0}, KeyInfo{"PadStart", PadStart, 0}, KeyInfo{"PadLS", PadLS, 0},
    KeyInfo{"PadRS", PadRS, 0}, KeyInfo{"PadUp", PadUp, 0}, KeyInfo{"PadDown", PadDown, 0},
    KeyInfo{"PadLeft", PadLeft, 0}, KeyInfo{"PadRight", PadRight, 0},
};

bool equals_ignore_case(std::string_view left, std::string_view right) noexcept {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index)
        if (std::tolower(static_cast<unsigned char>(left[index])) !=
            std::tolower(static_cast<unsigned char>(right[index]))) return false;
    return true;
}

} // namespace

KeyCode key_from_name(std::string_view name) noexcept {
    for (const auto& key : Keys)
        if (equals_ignore_case(key.name, name)) return key.code;
    if (name.size() >= 3 && name.size() <= 5 && equals_ignore_case(name.substr(0, 2), "SC")) {
        unsigned value = 0;
        const auto digits = name.substr(2);
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
        if (parsed.ec == std::errc{} && parsed.ptr == digits.data() + digits.size() &&
            value > 0 && value < 0x200 && (value & 0xFF) != 0)
            return static_cast<KeyCode>(value);
    }
    return KeyNone;
}

std::string key_name(KeyCode key) {
    for (const auto& info : Keys)
        if (info.code == key) return std::string(info.name);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "SC%X", static_cast<unsigned>(key));
    return buffer;
}

std::uint8_t hid_usage(KeyCode key) noexcept {
    for (const auto& info : Keys)
        if (info.code == key) return info.usage;
    return 0;
}

} // namespace idesk
