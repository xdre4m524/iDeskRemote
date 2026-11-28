// Pending touch events between the UI thread and the bridge sender.
//
// The queue never lets stale input pile up: a newer Move for a contact replaces
// the unsent one, and an Up discards unsent Moves. Down and Up are never
// coalesced, so a quick tap still reaches the device as two reports.
// Not thread-safe; the owner serializes access.
#pragma once

#include "touch.h"

#include <array>
#include <chrono>
#include <vector>

namespace idesk {

using Clock = std::chrono::steady_clock;

struct TouchBatch {
    std::array<TouchEvent, MaxContacts> points{};
    int count{};
};

class TouchQueue {
public:
    // A contact must stay down this long before its Up is sent, so the device
    // registers taps that were pressed and released within one report.
    static constexpr std::chrono::milliseconds MinHold{12};

    // Returns false when the event is dropped: a sixth contact, a duplicate
    // Down, or a Move/Up for a contact that is not down.
    bool push(const TouchEvent& event, Clock::time_point now, int delay_ms = 0);

    // Queues an Up for every contact that is logically down.
    void release_all(Clock::time_point now);

    // Moves the events that may be sent now into `batch` and returns true.
    // Otherwise returns false and sets `wake` to when to try again
    // (Clock::time_point::max() when the queue is empty).
    // Batches that only contain Moves are spaced by `min_move_interval`.
    bool pop(Clock::time_point now, Clock::duration min_move_interval,
             TouchBatch& batch, Clock::time_point& wake);

    void clear();
    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] int contacts_down() const noexcept { return static_cast<int>(down_.size()); }

private:
    struct Item {
        TouchEvent event;
        Clock::time_point due;
    };
    struct Contact {
        int id;
        float x;
        float y;
        Clock::time_point down_sent; // min() until its Down has been sent
    };

    Contact* find_contact(int id) noexcept;

    std::vector<Item> items_;
    std::vector<Contact> down_;   // logical state once every queued event is applied
    std::vector<Contact> lifted_; // contacts whose Up is still queued
    Clock::time_point last_move_sent_{Clock::time_point::min()};
};

} // namespace idesk
