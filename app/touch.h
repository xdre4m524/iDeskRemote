// Shared input vocabulary between the key-mapping engine, the send queue and the bridge.
#pragma once

#include <cstdint>

namespace idesk {

enum class TouchAction : std::uint8_t { Down, Move, Up };

// Coordinates are normalized to the visible picture: (0,0) top-left, (1,1) bottom-right.
struct TouchEvent {
    int id{};
    TouchAction action{TouchAction::Down};
    float x{};
    float y{};
};

// The device accepts at most five simultaneous contacts.
constexpr int MaxContacts = 5;

// Receives touches produced by the mouse and by key mappings.
// delay_ms > 0 schedules the event; only Move may be delayed.
class TouchSink {
public:
    virtual ~TouchSink() = default;
    virtual void touch(const TouchEvent& event, int delay_ms = 0) = 0;
};

} // namespace idesk
