// The mouse as a finger: turns left-button press / move / release in the
// picture into one touch contact.
//
// Presses are forwarded at once, with one exception: the Home gesture.
// iOS does not take injected touches as its swipe-up-from-the-bottom gesture
// (starting the touch exactly on the edge was tried on a device and ignored;
// the real digitizer marks edge touches in a way this path cannot). So the
// gesture is recognised here instead and answered with the Home button:
//
//   press in the bottom band, drag up, release      -> Home
//   press in the bottom band, drag up, then pause   -> app switcher
//
// A press in the band is therefore held back for a moment to see what it is.
// A click there (a tab-bar button), a hold, or a sideways drag is sent as an
// ordinary touch exactly where it was pressed.
#pragma once

#include "touch.h"

#include <cstdint>
#include <functional>
#include <utility>

namespace idesk {

enum class SystemGesture { Home, Switcher };

class PointerTouch {
public:
    // Height of the bottom band, as a fraction of the picture (about the
    // strip the home indicator sits in).
    static constexpr float EdgeBand = 0.045F;
    // Upward travel that makes a press in the band a system gesture.
    static constexpr float SwipeTravel = 0.012F;
    // Sideways or downward travel that makes it an ordinary drag instead.
    static constexpr float DragTravel = 0.02F;
    // A press in the band that stays put this long becomes an ordinary touch.
    static constexpr std::uint64_t HoldMs = 140;
    // Releasing after at least this much upward travel means Home.
    static constexpr float HomeTravel = 0.05F;
    // Pausing this long after at least this much travel opens the switcher.
    static constexpr float SwitcherTravel = 0.10F;
    static constexpr std::uint64_t PauseMs = 280;
    // Movement smaller than this around one spot still counts as pausing.
    static constexpr float RestTravel = 0.006F;

    using GestureHandler = std::function<void(SystemGesture)>;

    PointerTouch(TouchSink& sink, int contact) : sink_(sink), contact_(contact) {}

    // Receives recognised Home / switcher gestures. Without a handler, or
    // with the assist off, every press is forwarded at once where it lands.
    void set_gesture_handler(GestureHandler handler) { handler_ = std::move(handler); }
    void set_edge_assist(bool enabled) noexcept { edge_assist_ = enabled; }

    // Coordinates are fractions of the picture, already clamped to 0..1.
    void press(float x, float y, std::uint64_t now_ms);
    void move(float x, float y, std::uint64_t now_ms);
    void release(float x, float y);
    // Call every few tens of milliseconds while needs_tick() is true.
    void tick(std::uint64_t now_ms);
    // Lifts the finger (or forgets an unfinished gesture) without a release point.
    void cancel();

    // The finger is on the glass.
    [[nodiscard]] bool down() const noexcept { return state_ == State::Down; }
    // The mouse button is held, whatever it has turned out to be.
    [[nodiscard]] bool active() const noexcept { return state_ != State::Idle; }
    [[nodiscard]] bool needs_tick() const noexcept {
        return state_ == State::Undecided || state_ == State::Gesture;
    }

private:
    enum class State { Idle, Undecided, Down, Gesture };
    void begin(float x, float y);

    TouchSink& sink_;
    int contact_;
    GestureHandler handler_;
    bool edge_assist_{true};
    State state_{State::Idle};
    float x_{}, y_{};             // last position sent, or where the press landed
    float press_y_{};             // gesture: where it started
    float rest_y_{};              // gesture: the spot the mouse last settled near
    std::uint64_t pressed_ms_{};
    std::uint64_t moved_ms_{};    // gesture: last time the mouse moved
    bool switcher_sent_{};
};

} // namespace idesk
