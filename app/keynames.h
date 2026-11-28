// Physical key identities. Keys are bound by scan code, so a binding stays on
// the same physical key whatever keyboard layout Windows is using.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace idesk {

// Low byte: set-1 scan code. 0x100: extended (E0) key. 0x200+: mouse button or wheel.
using KeyCode = std::uint16_t;

constexpr KeyCode KeyNone = 0;
constexpr KeyCode KeyExtended = 0x100;
constexpr KeyCode MouseLeft = 0x201;
constexpr KeyCode MouseRight = 0x202;
constexpr KeyCode MouseMiddle = 0x203;
constexpr KeyCode MouseX1 = 0x204;
constexpr KeyCode MouseX2 = 0x205;
// One notch of the wheel: reported as a press immediately followed by a release.
constexpr KeyCode WheelUp = 0x206;
constexpr KeyCode WheelDown = 0x207;

// Case-insensitive; accepts table names ("Space", "W", "MouseRight") and the
// raw form "SC1D" / "SC11D" for keys without a name. KeyNone when unknown.
[[nodiscard]] KeyCode key_from_name(std::string_view name) noexcept;
[[nodiscard]] std::string key_name(KeyCode key);
// USB HID keyboard usage for typing on the phone; 0 when the key has none.
[[nodiscard]] std::uint8_t hid_usage(KeyCode key) noexcept;

} // namespace idesk
