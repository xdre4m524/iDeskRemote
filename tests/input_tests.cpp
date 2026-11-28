// Device-free tests for the input logic: key names, profile parsing, the
// key mapper and the touch send queue.
#include "keymap.h"
#include "pointer.h"
#include "touch_queue.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace idesk;
using namespace std::chrono_literals;

namespace {

int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            ++failures;                                                         \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition);    \
        }                                                                       \
    } while (false)

bool near(float left, float right) { return std::abs(left - right) < 1e-4F; }

struct Recorded {
    TouchEvent event;
    int delay_ms;
};

struct Recorder final : TouchSink {
    std::vector<Recorded> events;
    void touch(const TouchEvent& event, int delay_ms = 0) override { events.push_back({event, delay_ms}); }
};

void test_key_names() {
    CHECK(key_from_name("W") == 0x11);
    CHECK(key_from_name("space") == 0x39);
    CHECK(key_from_name("Up") == (KeyExtended | 0x48));
    CHECK(key_from_name("MouseRight") == MouseRight);
    CHECK(key_from_name("SC56") == 0x56);
    CHECK(key_from_name("NoSuchKey") == KeyNone);
    CHECK(key_name(0x11) == "W");
    CHECK(key_name(0x56) == "SC56");
    CHECK(key_from_name(key_name(KeyExtended | 0x5D)) == (KeyExtended | 0x5D));
    CHECK(hid_usage(key_from_name("A")) == 0x04);
    CHECK(hid_usage(key_from_name("LShift")) == 0xE1);
    CHECK(hid_usage(MouseLeft) == 0);
}

void test_parse_and_serialize() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("# comment\n"
                    "tap Space 0.9 0.8   # jump\r\n"
                    "stick W A S D 0.15 0.7 0.07\n"
                    "look Tab 0.65 0.45 1.5\n", error));
    CHECK(map.taps.size() == 1 && map.taps[0].key == key_from_name("Space"));
    CHECK(map.stick && map.stick->left == key_from_name("A") && near(map.stick->radius, 0.07F));
    CHECK(map.look && near(map.look->sensitivity, 1.5F));
    CHECK(map.uses(key_from_name("Tab")) && map.uses(key_from_name("S")) && !map.uses(key_from_name("Q")));

    KeyMap copy;
    CHECK(copy.parse(map.serialize(), error));
    CHECK(copy.taps.size() == 1 && near(copy.taps[0].x, 0.9F) && copy.stick && copy.look);

    KeyMap untouched;
    untouched.set_tap(1, 0.5F, 0.5F);
    CHECK(!untouched.parse("tap Space 0.9 0.8\ntap Bogus 0.1 0.1\n", error));
    CHECK(error.find("line 2") != std::string::npos);
    CHECK(untouched.taps.size() == 1); // a bad file leaves the profile alone
    CHECK(!untouched.parse("tap Space 1.5 0.5\n", error));
    CHECK(!untouched.parse("swipe Q 0.1 0.1\n", error));

    map.set_tap(key_from_name("Space"), 0.1F, 0.2F); // rebinding replaces
    CHECK(map.taps.size() == 1 && near(map.taps[0].x, 0.1F));
    CHECK(!map.remove_tap_near(0.9F, 0.9F, 0.05F));
    CHECK(map.remove_tap_near(0.12F, 0.2F, 0.05F) && map.taps.empty());
}

void test_mapper_taps_and_stick() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("tap Space 0.9 0.8\nstick W A S D 0.2 0.7 0.1\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(2.0F);
    const auto space = key_from_name("Space"), w = key_from_name("W"), d = key_from_name("D");

    CHECK(!mapper.on_key(key_from_name("Q"), true)); // unbound keys are not consumed
    CHECK(mapper.on_key(space, true));
    CHECK(mapper.on_key(space, true)); // a second down while held adds nothing
    CHECK(mapper.on_key(space, false));
    CHECK(recorder.events.size() == 2);
    CHECK(recorder.events[0].event.action == TouchAction::Down && near(recorder.events[0].event.x, 0.9F));
    CHECK(recorder.events[1].event.action == TouchAction::Up);
    CHECK(recorder.events[0].event.id == recorder.events[1].event.id);

    recorder.events.clear();
    CHECK(mapper.on_key(w, true)); // finger lands on the centre, then pushes up
    CHECK(recorder.events.size() == 2);
    CHECK(recorder.events[0].event.action == TouchAction::Down && near(recorder.events[0].event.y, 0.7F));
    CHECK(recorder.events[1].event.action == TouchAction::Move && recorder.events[1].delay_ms > 0);
    CHECK(near(recorder.events[1].event.x, 0.2F) && near(recorder.events[1].event.y, 0.7F - 0.1F * 2.0F));

    mapper.on_key(d, true); // diagonal keeps the same throw
    const auto& diagonal = recorder.events.back().event;
    CHECK(diagonal.action == TouchAction::Move && recorder.events.back().delay_ms == 0);
    CHECK(near(diagonal.x, 0.2F + 0.1F * 0.70711F) && near(diagonal.y, 0.7F - 0.2F * 0.70711F));

    mapper.on_key(w, false);
    mapper.on_key(d, false);
    CHECK(recorder.events.back().event.action == TouchAction::Up);
    CHECK(recorder.events.back().event.id == KeyMapper::StickContact);

    recorder.events.clear();
    mapper.on_key(space, true);
    mapper.on_key(w, true);
    mapper.release_all(); // focus loss lifts everything
    int ups = 0;
    for (const auto& recorded : recorder.events) ups += recorded.event.action == TouchAction::Up;
    CHECK(ups == 2);
    recorder.events.clear();
    mapper.on_key(space, false); // the late key-up is harmless
    CHECK(recorder.events.empty());
}

void test_mapper_look() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("look Tab 0.6 0.5 1.0\ntap MouseLeft 0.9 0.6\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(2.0F);
    const auto tab = key_from_name("Tab");

    mapper.on_mouse_delta(10, 0, 0); // ignored until look is switched on
    CHECK(recorder.events.empty());
    CHECK(mapper.on_key(tab, true) && mapper.look_active());
    mapper.on_key(tab, false);
    CHECK(mapper.look_active());

    mapper.on_mouse_delta(100, 0, 1000);
    CHECK(recorder.events.size() == 2);
    CHECK(recorder.events[0].event.action == TouchAction::Down && near(recorder.events[0].event.x, 0.6F));
    CHECK(recorder.events[1].event.action == TouchAction::Move && recorder.events[1].event.x > 0.6F);

    mapper.tick(1000 + KeyMapper::LookIdleMs - 1);
    CHECK(recorder.events.size() == 2);
    mapper.tick(1000 + KeyMapper::LookIdleMs); // idle: lift so the next drag starts fresh
    CHECK(recorder.events.back().event.action == TouchAction::Up);

    recorder.events.clear();
    mapper.on_mouse_delta(200, 0, 2000);
    mapper.on_mouse_delta(200, 0, 2001); // past the range: re-plant at the anchor
    bool replanted = false;
    for (std::size_t index = 1; index < recorder.events.size(); ++index)
        replanted |= recorder.events[index - 1].event.action == TouchAction::Up &&
            recorder.events[index].event.action == TouchAction::Down;
    CHECK(replanted);

    mapper.on_key(tab, true); // switching look off lifts the finger
    CHECK(!mapper.look_active() && recorder.events.back().event.action == TouchAction::Up);
}

void test_queue() {
    const auto t0 = Clock::time_point{} + 1h;
    const auto interval = 4ms;
    TouchQueue queue;
    TouchBatch batch;
    Clock::time_point wake;

    CHECK(!queue.push({1, TouchAction::Move, 0.1F, 0.1F}, t0)); // not down yet
    CHECK(queue.push({1, TouchAction::Down, 0.1F, 0.1F}, t0));
    CHECK(!queue.push({1, TouchAction::Down, 0.1F, 0.1F}, t0)); // duplicate
    CHECK(queue.pop(t0, interval, batch, wake) && batch.count == 1);
    CHECK(batch.points[0].action == TouchAction::Down);

    // Moves coalesce to the newest position.
    for (int step = 1; step <= 5; ++step)
        CHECK(queue.push({1, TouchAction::Move, 0.1F * static_cast<float>(step), 0.5F}, t0 + 1ms));
    CHECK(queue.pop(t0 + 1ms, interval, batch, wake) && batch.count == 1);
    CHECK(near(batch.points[0].x, 0.5F));

    // Move-only batches are rate limited; the held-back move keeps updating.
    CHECK(queue.push({1, TouchAction::Move, 0.6F, 0.5F}, t0 + 2ms));
    CHECK(!queue.pop(t0 + 2ms, interval, batch, wake) && wake == t0 + 1ms + interval);
    CHECK(queue.push({1, TouchAction::Move, 0.7F, 0.5F}, t0 + 3ms));
    CHECK(queue.pop(t0 + 5ms, interval, batch, wake) && near(batch.points[0].x, 0.7F));

    // A press is never delayed by the move limiter, and may share its batch.
    CHECK(queue.push({1, TouchAction::Move, 0.8F, 0.5F}, t0 + 6ms));
    CHECK(queue.push({2, TouchAction::Down, 0.3F, 0.3F}, t0 + 6ms));
    CHECK(queue.pop(t0 + 6ms, interval, batch, wake) && batch.count == 2);

    // Up drops stale moves and is sent in its own report after the Down.
    CHECK(queue.push({1, TouchAction::Move, 0.9F, 0.5F}, t0 + 7ms));
    CHECK(queue.push({1, TouchAction::Up, 0.9F, 0.5F}, t0 + 7ms));
    CHECK(queue.pop(t0 + 50ms, interval, batch, wake) && batch.count == 1);
    CHECK(batch.points[0].action == TouchAction::Up && batch.points[0].id == 1);
    CHECK(queue.contacts_down() == 1);

    // A tap pressed and released before any send still yields Down then Up,
    // with the Up held back for the minimum hold.
    queue.clear();
    CHECK(queue.push({5, TouchAction::Down, 0.5F, 0.5F}, t0));
    CHECK(queue.push({5, TouchAction::Up, 0.5F, 0.5F}, t0));
    CHECK(queue.pop(t0, interval, batch, wake) && batch.count == 1);
    CHECK(batch.points[0].action == TouchAction::Down);
    CHECK(!queue.pop(t0 + 1ms, interval, batch, wake) && wake == t0 + TouchQueue::MinHold);
    CHECK(queue.pop(t0 + TouchQueue::MinHold, interval, batch, wake));
    CHECK(batch.points[0].action == TouchAction::Up && queue.empty());

    // A delayed move waits for its time; a newer target replaces it in place.
    queue.clear();
    CHECK(queue.push({1, TouchAction::Down, 0.2F, 0.7F}, t0));
    CHECK(queue.push({1, TouchAction::Move, 0.2F, 0.6F}, t0, 16));
    CHECK(queue.pop(t0, interval, batch, wake) && batch.points[0].action == TouchAction::Down);
    CHECK(queue.push({1, TouchAction::Move, 0.3F, 0.6F}, t0 + 2ms));
    CHECK(!queue.pop(t0 + 2ms, interval, batch, wake) && wake == t0 + 16ms);
    CHECK(queue.pop(t0 + 16ms, interval, batch, wake) && near(batch.points[0].x, 0.3F));

    // No sixth contact; release_all lifts the five that are down.
    queue.clear();
    for (int id = 0; id < MaxContacts; ++id) CHECK(queue.push({id, TouchAction::Down, 0.5F, 0.5F}, t0));
    CHECK(!queue.push({9, TouchAction::Down, 0.5F, 0.5F}, t0));
    CHECK(queue.pop(t0, interval, batch, wake) && batch.count == MaxContacts);
    queue.release_all(t0 + 100ms);
    CHECK(queue.contacts_down() == 0);
    CHECK(queue.pop(t0 + 100ms, interval, batch, wake) && batch.count == MaxContacts);
    CHECK(batch.points[0].action == TouchAction::Up && queue.empty());
}

void test_pointer_edge_assist() {
    Recorder recorder;
    PointerTouch pointer(recorder, 0);
    std::vector<SystemGesture> gestures;
    pointer.set_gesture_handler([&](SystemGesture gesture) { gestures.push_back(gesture); });
    const auto last = [&]() -> const TouchEvent& { return recorder.events.back().event; };

    // Away from the bottom band a press is forwarded at once.
    pointer.press(0.5F, 0.5F, 1000);
    CHECK(pointer.down() && !pointer.needs_tick() && recorder.events.size() == 1 &&
        last().action == TouchAction::Down);
    pointer.move(0.5F, 0.4F, 1010);
    pointer.release(0.5F, 0.3F);
    CHECK(recorder.events.size() == 3 && last().action == TouchAction::Up && near(last().y, 0.3F));
    CHECK(gestures.empty());

    // In the band, nothing is sent until the mouse shows what it is doing.
    recorder.events.clear();
    pointer.press(0.4F, 0.97F, 2000);
    CHECK(pointer.active() && !pointer.down() && pointer.needs_tick() && recorder.events.empty());
    pointer.move(0.4F, 0.965F, 2010); // inside the dead zone
    CHECK(recorder.events.empty());
    // Dragging up and releasing is Home: no touch reaches the phone at all.
    pointer.move(0.41F, 0.94F, 2020);
    pointer.move(0.41F, 0.70F, 2060);
    pointer.tick(2090);
    CHECK(pointer.active() && !pointer.down() && gestures.empty());
    pointer.release(0.41F, 0.5F);
    CHECK(recorder.events.empty() && !pointer.active());
    CHECK(gestures.size() == 1 && gestures[0] == SystemGesture::Home);

    // Dragging up and pausing opens the switcher, once; the release adds nothing.
    gestures.clear();
    pointer.press(0.5F, 0.98F, 2500);
    pointer.move(0.5F, 0.90F, 2520);
    pointer.move(0.5F, 0.60F, 2560);
    pointer.tick(2560 + PointerTouch::PauseMs - 1);
    CHECK(gestures.empty());
    pointer.move(0.5F, 0.601F, 2700); // a jitter while resting does not restart the pause
    pointer.tick(2560 + PointerTouch::PauseMs);
    CHECK(gestures.size() == 1 && gestures[0] == SystemGesture::Switcher);
    pointer.tick(2560 + PointerTouch::PauseMs * 3);
    pointer.release(0.5F, 0.6F);
    CHECK(gestures.size() == 1 && recorder.events.empty() && !pointer.active());

    // A slow steady drag is not a pause.
    gestures.clear();
    pointer.press(0.5F, 0.98F, 2800);
    for (int step = 1; step <= 100; ++step) {
        pointer.move(0.5F, 0.98F - 0.004F * static_cast<float>(step), 2800 + 20 * step);
        pointer.tick(2800 + 20 * step + 10);
    }
    CHECK(gestures.empty());
    pointer.release(0.5F, 0.58F);
    CHECK(gestures.size() == 1 && gestures[0] == SystemGesture::Home);

    // Changing one's mind (back down to the edge) or leaving the picture does nothing.
    gestures.clear();
    pointer.press(0.5F, 0.98F, 2900);
    pointer.move(0.5F, 0.80F, 2920);
    pointer.move(0.5F, 0.97F, 2960);
    pointer.release(0.5F, 0.97F);
    pointer.press(0.5F, 0.98F, 2980);
    pointer.move(0.5F, 0.70F, 2990);
    pointer.cancel();
    CHECK(gestures.empty() && recorder.events.empty() && !pointer.active());

    // A tap in the band lands where it was pressed (e.g. a tab-bar button).
    recorder.events.clear();
    pointer.press(0.2F, 0.96F, 3000);
    pointer.release(0.2F, 0.96F);
    CHECK(recorder.events.size() == 2 && near(recorder.events[0].event.y, 0.96F) &&
        recorder.events[1].event.action == TouchAction::Up);

    // Holding still becomes an ordinary touch after the wait.
    recorder.events.clear();
    pointer.press(0.2F, 0.96F, 4000);
    pointer.tick(4000 + PointerTouch::HoldMs - 1);
    CHECK(recorder.events.empty());
    pointer.tick(4000 + PointerTouch::HoldMs);
    CHECK(pointer.down() && recorder.events.size() == 1 && near(last().y, 0.96F));
    pointer.cancel();
    CHECK(last().action == TouchAction::Up && !pointer.active());

    // Sideways along the bottom (e.g. switching apps on the home bar) is an
    // ordinary drag from the press point.
    recorder.events.clear();
    pointer.press(0.3F, 0.98F, 5000);
    pointer.move(0.34F, 0.98F, 5010);
    CHECK(recorder.events.size() == 2 && near(recorder.events[0].event.y, 0.98F));
    pointer.cancel();
    CHECK(gestures.empty());

    // Cancelling an undecided press sends nothing.
    recorder.events.clear();
    pointer.press(0.3F, 0.98F, 6000);
    pointer.cancel();
    CHECK(recorder.events.empty() && !pointer.active());

    // With the assist off, the band behaves like the rest of the screen.
    pointer.set_edge_assist(false);
    pointer.press(0.3F, 0.98F, 7000);
    CHECK(pointer.down() && recorder.events.size() == 1 && near(last().y, 0.98F));
    pointer.move(0.3F, 0.5F, 7010);
    pointer.release(0.3F, 0.5F);
    CHECK(gestures.empty() && last().action == TouchAction::Up);

    // Without a handler nothing is held back either.
    Recorder plain_recorder;
    PointerTouch plain(plain_recorder, 0);
    plain.press(0.3F, 0.98F, 8000);
    CHECK(plain.down() && plain_recorder.events.size() == 1);
    plain.cancel();
}

} // namespace

int main() {
    test_key_names();
    test_pointer_edge_assist();
    test_parse_and_serialize();
    test_mapper_taps_and_stick();
    test_mapper_look();
    test_queue();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all input tests passed\n");
    return 0;
}
