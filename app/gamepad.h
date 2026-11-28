// Reads the first connected XInput gamepad (Xbox controllers and anything
// that presents itself as one). The XInput library is loaded on demand, so
// the app runs unchanged on a system without it.
#pragma once

#include "keynames.h"

#include <cstdint>

namespace idesk {

struct PadState {
    bool connected{};
    std::uint32_t buttons{}; // one bit per PadButtons entry, in that order
    // Sticks, -1..1; y points down the screen (pushing a stick away is negative).
    float left_x{}, left_y{}, right_x{}, right_y{};
};

// The gamepad buttons in the order of PadState::buttons' bits.
inline constexpr KeyCode PadButtons[]{PadA, PadB, PadX, PadY, PadLB, PadRB, PadLT, PadRT,
    PadBack, PadStart, PadLS, PadRS, PadUp, PadDown, PadLeft, PadRight};

// Fills `state` from the first connected gamepad. While none is connected it
// only looks for one every couple of seconds (asking an empty slot is slow).
void read_gamepad(PadState& state, std::uint64_t now_ms);

} // namespace idesk
