#include "pointer.h"

#include <cmath>

namespace idesk {

void PointerTouch::begin(float x, float y) {
    state_ = State::Down;
    x_ = x;
    y_ = y;
    sink_.touch({contact_, TouchAction::Down, x, y});
}

void PointerTouch::press(float x, float y, std::uint64_t now_ms) {
    if (active()) return;
    if (!edge_assist_ || !handler_ || y < 1.0F - EdgeBand) {
        begin(x, y);
        return;
    }
    state_ = State::Undecided;
    x_ = x;
    y_ = y;
    pressed_ms_ = now_ms;
}

void PointerTouch::move(float x, float y, std::uint64_t now_ms) {
    if (state_ == State::Undecided) {
        const float up = y_ - y;
        if (up >= SwipeTravel) {
            // Upward out of the band: the Home gesture. No touch is sent.
            state_ = State::Gesture;
            press_y_ = y_;
            y_ = y;
            rest_y_ = y;
            moved_ms_ = now_ms;
            switcher_sent_ = false;
            return;
        }
        if (std::abs(x - x_) < DragTravel && up > -DragTravel) return; // still within the dead zone
        begin(x_, y_); // sideways or downward: an ordinary drag from the press point
    }
    if (state_ == State::Gesture) {
        // "Paused" means staying near one spot, so a slow steady drag
        // (many tiny steps) still counts as moving.
        if (std::abs(y - rest_y_) > RestTravel) {
            rest_y_ = y;
            moved_ms_ = now_ms;
        }
        y_ = y;
        return;
    }
    if (state_ != State::Down) return;
    x_ = x;
    y_ = y;
    sink_.touch({contact_, TouchAction::Move, x, y});
}

void PointerTouch::release(float x, float y) {
    switch (state_) {
    case State::Gesture:
        state_ = State::Idle;
        if (!switcher_sent_ && press_y_ - y >= HomeTravel && handler_) handler_(SystemGesture::Home);
        return;
    case State::Undecided:
        begin(x_, y_); // a click in the band: sent where it was pressed
        break;
    case State::Down:
        x_ = x;
        y_ = y;
        break;
    case State::Idle:
        return;
    }
    state_ = State::Idle;
    sink_.touch({contact_, TouchAction::Up, x_, y_});
}

void PointerTouch::tick(std::uint64_t now_ms) {
    if (state_ == State::Undecided && now_ms - pressed_ms_ >= HoldMs) {
        begin(x_, y_); // a hold, not a swipe
    } else if (state_ == State::Gesture && !switcher_sent_ && press_y_ - y_ >= SwitcherTravel &&
               now_ms - moved_ms_ >= PauseMs) {
        switcher_sent_ = true; // dragged up and paused: the app switcher
        if (handler_) handler_(SystemGesture::Switcher);
    }
}

void PointerTouch::cancel() {
    const bool was_down = state_ == State::Down;
    state_ = State::Idle;
    if (was_down) sink_.touch({contact_, TouchAction::Up, x_, y_});
}

} // namespace idesk
