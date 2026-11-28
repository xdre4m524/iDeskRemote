#include "touch_queue.h"

#include <algorithm>

namespace idesk {

TouchQueue::Contact* TouchQueue::find_contact(int id) noexcept {
    const auto found = std::find_if(down_.begin(), down_.end(),
        [id](const Contact& contact) { return contact.id == id; });
    return found == down_.end() ? nullptr : &*found;
}

bool TouchQueue::push(const TouchEvent& event, Clock::time_point now, int delay_ms) {
    auto* contact = find_contact(event.id);
    switch (event.action) {
    case TouchAction::Down:
        if (contact || contacts_down() >= MaxContacts) return false;
        down_.push_back({event.id, event.x, event.y, Clock::time_point::min()});
        items_.push_back({event, now});
        return true;

    case TouchAction::Move: {
        if (!contact) return false;
        contact->x = event.x;
        contact->y = event.y;
        // Replace this contact's unsent Move; keep its due time so a scheduled
        // first Move is retargeted rather than sent early.
        for (auto item = items_.rbegin(); item != items_.rend(); ++item) {
            if (item->event.id != event.id) continue;
            if (item->event.action != TouchAction::Move) break;
            item->event.x = event.x;
            item->event.y = event.y;
            return true;
        }
        items_.push_back({event, now + std::chrono::milliseconds(std::max(0, delay_ms))});
        return true;
    }

    case TouchAction::Up: {
        if (!contact) return false;
        // Unsent Moves of a lifted contact are stale; its Down (if still
        // queued) must stay so the tap is delivered. A precise lift keeps the
        // Move: where the finger was dragged to is the whole point.
        if (!event.precise) {
            std::erase_if(items_, [&](const Item& item) {
                return item.event.id == event.id && item.event.action == TouchAction::Move;
            });
        }
        lifted_.push_back(*contact);
        down_.erase(down_.begin() + (contact - down_.data()));
        items_.push_back({event, now});
        return true;
    }
    }
    return false;
}

void TouchQueue::release_all(Clock::time_point now) {
    const auto contacts = down_;
    for (const auto& contact : contacts)
        push({contact.id, TouchAction::Up, contact.x, contact.y}, now);
}

bool TouchQueue::pop(Clock::time_point now, Clock::duration min_move_interval,
                     TouchBatch& batch, Clock::time_point& wake) {
    batch.count = 0;
    wake = Clock::time_point::max();
    // A contact's events stay in order: once one of them is held back or
    // taken, the later ones wait for the next batch.
    std::array<int, 64> blocked{};
    std::size_t blocked_count = 0;
    const auto is_blocked = [&](int id) {
        return std::find(blocked.begin(), blocked.begin() + blocked_count, id) !=
            blocked.begin() + blocked_count;
    };
    const auto block = [&](int id) {
        if (!is_blocked(id) && blocked_count < blocked.size()) blocked[blocked_count++] = id;
    };

    std::array<std::size_t, MaxContacts> taken{};
    bool moves_only = true;
    for (std::size_t index = 0; index < items_.size() && batch.count < MaxContacts; ++index) {
        const auto& item = items_[index];
        const int id = item.event.id;
        if (is_blocked(id)) continue;
        auto due = item.due;
        if (item.event.action == TouchAction::Up) {
            const auto lifted = std::find_if(lifted_.begin(), lifted_.end(),
                [id](const Contact& contact) { return contact.id == id; });
            if (lifted != lifted_.end() && lifted->down_sent != Clock::time_point::min())
                due = std::max(due, lifted->down_sent + MinHold);
        }
        block(id);
        if (due > now) {
            wake = std::min(wake, due);
            continue;
        }
        if (item.event.action != TouchAction::Move) moves_only = false;
        taken[batch.count] = index;
        batch.points[batch.count++] = item.event;
    }
    if (batch.count == 0) return false;

    if (moves_only && last_move_sent_ != Clock::time_point::min() &&
        now < last_move_sent_ + min_move_interval) {
        batch.count = 0;
        wake = last_move_sent_ + min_move_interval;
        return false;
    }

    for (int index = batch.count - 1; index >= 0; --index)
        items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(taken[index]));
    for (int index = 0; index < batch.count; ++index) {
        const auto& event = batch.points[index];
        if (event.action == TouchAction::Down) {
            // The contact may already be lifted again (quick tap).
            if (auto* contact = find_contact(event.id)) contact->down_sent = now;
            for (auto& lifted : lifted_)
                if (lifted.id == event.id && lifted.down_sent == Clock::time_point::min())
                    lifted.down_sent = now;
        } else if (event.action == TouchAction::Up) {
            const auto lifted = std::find_if(lifted_.begin(), lifted_.end(),
                [&](const Contact& contact) { return contact.id == event.id; });
            if (lifted != lifted_.end()) lifted_.erase(lifted);
        } else {
            last_move_sent_ = now;
        }
    }
    return true;
}

void TouchQueue::clear() {
    items_.clear();
    down_.clear();
    lifted_.clear();
    last_move_sent_ = Clock::time_point::min();
}

} // namespace idesk
