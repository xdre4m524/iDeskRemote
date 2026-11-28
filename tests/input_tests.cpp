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
    CHECK(map.items.size() == 3 && map.items[0].key == key_from_name("Space"));
    CHECK(map.items[0].mode == TapMode::Hold);
    const int stick = map.find(BindingType::Stick), look = map.find(BindingType::Look);
    CHECK(stick == 1 && map.items[1].dir[1] == key_from_name("A") && near(map.items[1].radius, 0.07F));
    CHECK(map.items[1].extra == KeyNone); // old profiles gain no surprise sprint key
    CHECK(look == 2 && near(map.items[2].value, 1.5F) && map.items[2].radius > 0.1F);
    CHECK(map.uses(key_from_name("Tab")) && map.uses(key_from_name("S")) && !map.uses(key_from_name("Q")));

    KeyMap copy;
    CHECK(copy.parse(map.serialize(), error));
    CHECK(copy == map);

    // Every type and option survives a round trip.
    KeyMap full;
    CHECK(full.parse("origin 0.5 0.56\n"
                     "tap MouseLeft 0.86 0.66 mode=turbo rate=12\n"
                     "tap V 0.5 0.5 mode=toggle\n"
                     "tap WheelUp 0.4 0.9 mode=click\n"
                     "tap None 0.3 0.3\n"
                     "stick W A S D 0.15 0.72 0.06 sprint=LShift boost=2.0\n"
                     "look Backtick 0.62 0.45 1.20 range=0.3 free=LAlt\n"
                     "aim Q 0.73 0.87 0.07 reach=0.3\n"
                     "cancel X 0.92 0.26\n"
                     "swipe F 0.5 0.8 0.5 0.6 150\n", error));
    CHECK(full.items.size() == 9 && near(full.origin_y, 0.56F));
    CHECK(full.items[0].mode == TapMode::Turbo && near(full.items[0].value, 12.0F));
    CHECK(full.items[1].mode == TapMode::Toggle && full.items[2].key == WheelUp);
    CHECK(full.items[3].key == KeyNone);
    CHECK(full.items[4].extra == key_from_name("LShift") && near(full.items[4].value, 2.0F));
    CHECK(near(full.items[5].radius, 0.3F) && full.items[5].extra == key_from_name("LAlt"));
    CHECK(full.items[6].type == BindingType::Aim && near(full.items[6].value, 0.3F));
    CHECK(full.items[8].type == BindingType::Swipe && near(full.items[8].y2, 0.6F) && near(full.items[8].value, 150.0F));
    CHECK(full.count(BindingType::Tap) == 4 && full.uses(WheelUp) && !full.uses(KeyNone));
    KeyMap again;
    CHECK(again.parse(full.serialize(), error));
    CHECK(again == full);

    // A second stick or look replaces the first.
    CHECK(full.add(make_binding(BindingType::Stick, 0.3F, 0.3F)) == 4 && full.count(BindingType::Stick) == 1);
    CHECK(near(full.items[4].x, 0.3F));

    KeyMap untouched;
    untouched.add(make_binding(BindingType::Tap, 0.5F, 0.5F));
    CHECK(!untouched.parse("tap Space 0.9 0.8\ntap Bogus 0.1 0.1\n", error));
    CHECK(error.find("line 2") != std::string::npos);
    CHECK(untouched.items.size() == 1); // a bad file leaves the profile alone
    CHECK(!untouched.parse("tap Space 1.5 0.5\n", error));
    CHECK(!untouched.parse("swipe Q 0.1 0.1\n", error));
    CHECK(!untouched.parse("tap Q 0.1 0.1 mode=sometimes\n", error));
    CHECK(!untouched.parse("tap Q 0.1 0.1 range=0.2\n", error)); // an option of another type
    CHECK(!untouched.parse("jump Q 0.1 0.1\n", error));

    // Key slots as the editor sees them.
    Binding pad = make_binding(BindingType::Stick, 0.2F, 0.7F);
    CHECK(!has_slot(pad.type, SlotKey) && has_slot(pad.type, SlotUp) && has_slot(pad.type, SlotExtra));
    slot_key(pad, SlotUp + 3) = key_from_name("Right");
    CHECK(pad.dir[3] == key_from_name("Right") && slot_key(pad, SlotExtra) == key_from_name("LShift"));
    CHECK(has_slot(BindingType::Look, SlotKey) && has_slot(BindingType::Look, SlotExtra));
    CHECK(has_slot(BindingType::Aim, SlotKey) && !has_slot(BindingType::Aim, SlotExtra));
}

void test_mapper_taps_and_stick() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("tap Space 0.9 0.8\nstick W A S D 0.2 0.7 0.1 sprint=LShift boost=2\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(2.0F);
    const auto space = key_from_name("Space"), w = key_from_name("W"), d = key_from_name("D");
    const auto shift = key_from_name("LShift");

    CHECK(!mapper.on_key(key_from_name("Q"), true, 0)); // unbound keys are not consumed
    CHECK(mapper.on_key(space, true, 0));
    CHECK(mapper.on_key(space, true, 0)); // a second down while held adds nothing
    CHECK(mapper.on_key(space, false, 0));
    CHECK(recorder.events.size() == 2);
    CHECK(recorder.events[0].event.action == TouchAction::Down && near(recorder.events[0].event.x, 0.9F));
    CHECK(recorder.events[1].event.action == TouchAction::Up);
    CHECK(recorder.events[0].event.id == recorder.events[1].event.id);

    recorder.events.clear();
    CHECK(mapper.on_key(w, true, 0)); // finger lands on the centre, then pushes up
    CHECK(recorder.events.size() == 2);
    CHECK(recorder.events[0].event.action == TouchAction::Down && near(recorder.events[0].event.y, 0.7F));
    CHECK(recorder.events[1].event.action == TouchAction::Move && recorder.events[1].delay_ms > 0);
    CHECK(near(recorder.events[1].event.x, 0.2F) && near(recorder.events[1].event.y, 0.7F - 0.1F * 2.0F));

    mapper.on_key(d, true, 0); // diagonal keeps the same throw
    const auto diagonal = recorder.events.back().event;
    CHECK(diagonal.action == TouchAction::Move && recorder.events.back().delay_ms == 0);
    CHECK(near(diagonal.x, 0.2F + 0.1F * 0.70711F) && near(diagonal.y, 0.7F - 0.2F * 0.70711F));

    CHECK(mapper.on_key(shift, true, 0)); // sprint: the same direction, thrown further
    const auto sprinting = recorder.events.back().event;
    CHECK(sprinting.action == TouchAction::Move && near(sprinting.x, 0.2F + 0.2F * 0.70711F));
    mapper.on_key(shift, false, 0);
    CHECK(near(recorder.events.back().event.x, diagonal.x));

    mapper.on_key(w, false, 0);
    mapper.on_key(d, false, 0);
    CHECK(recorder.events.back().event.action == TouchAction::Up);
    CHECK(recorder.events.back().event.id == KeyMapper::StickContact);

    recorder.events.clear();
    mapper.on_key(space, true, 0);
    mapper.on_key(w, true, 0);
    mapper.release_all(); // focus loss lifts everything
    int ups = 0;
    for (const auto& recorded : recorder.events) ups += recorded.event.action == TouchAction::Up;
    CHECK(ups == 2);
    recorder.events.clear();
    mapper.on_key(space, false, 0); // the late key-up is harmless
    CHECK(recorder.events.empty());
}

void test_mapper_tap_modes() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("tap V 0.5 0.5 mode=toggle\n"
                    "tap MouseLeft 0.8 0.6 mode=turbo rate=10\n"
                    "tap E 0.3 0.3 mode=click\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    const auto v = key_from_name("V"), e = key_from_name("E");
    const auto count = [&](TouchAction action) {
        int total = 0;
        for (const auto& recorded : recorder.events) total += recorded.event.action == action;
        return total;
    };

    // Toggle: one press puts the finger down, the next lifts it.
    mapper.on_key(v, true, 0);
    mapper.on_key(v, false, 0);
    CHECK(recorder.events.size() == 1 && recorder.events[0].event.action == TouchAction::Down);
    mapper.on_key(v, true, 10);
    mapper.on_key(v, false, 10);
    CHECK(recorder.events.size() == 2 && recorder.events[1].event.action == TouchAction::Up);

    // Turbo: taps for as long as the key is held (10 per second = 50 ms down, 50 ms up).
    recorder.events.clear();
    mapper.on_key(MouseLeft, true, 1000);
    CHECK(count(TouchAction::Down) == 1);
    for (std::uint64_t now = 1010; now <= 1500; now += 10) mapper.tick(now);
    CHECK(count(TouchAction::Down) == 6 && count(TouchAction::Up) == 5);
    mapper.on_key(MouseLeft, false, 1500);
    CHECK(count(TouchAction::Up) == 6);
    mapper.tick(1600);
    CHECK(recorder.events.size() == 12); // nothing more once released

    // Click: one short tap however long the key is held.
    recorder.events.clear();
    mapper.on_key(e, true, 2000);
    mapper.tick(2000 + KeyMapper::ClickMs - 1);
    CHECK(recorder.events.size() == 1);
    mapper.tick(2000 + KeyMapper::ClickMs);
    CHECK(recorder.events.size() == 2 && recorder.events[1].event.action == TouchAction::Up);
    mapper.tick(2500);
    mapper.on_key(e, false, 2600);
    CHECK(recorder.events.size() == 2);

    // A wheel notch arrives as down + up at once; a click binding still taps.
    recorder.events.clear();
    mapper.on_key(e, true, 3000);
    mapper.on_key(e, false, 3000);
    CHECK(recorder.events.size() == 1);
    mapper.tick(3000 + KeyMapper::ClickMs);
    CHECK(recorder.events.size() == 2);
}

void test_mapper_look() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("look Tab 0.6 0.5 1.0 range=0.2 free=LAlt\ntap MouseLeft 0.9 0.6\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(2.0F);
    const auto tab = key_from_name("Tab"), alt = key_from_name("LAlt");

    mapper.on_mouse_delta(10, 0, 0); // ignored until look is switched on
    CHECK(recorder.events.empty());
    CHECK(mapper.on_key(tab, true, 0) && mapper.look_active());
    mapper.on_key(tab, false, 0);
    CHECK(mapper.look_active());

    mapper.on_mouse_delta(100, 0, 1000);
    CHECK(recorder.events.size() == 2);
    CHECK(recorder.events[0].event.action == TouchAction::Down && near(recorder.events[0].event.x, 0.6F));
    CHECK(recorder.events[1].event.action == TouchAction::Move && recorder.events[1].event.x > 0.6F);
    const int first_finger = recorder.events[0].event.id;

    // A short pause keeps the finger down: no fresh touch when the hand moves again.
    mapper.tick(1000 + KeyMapper::LookIdleMs - 1);
    mapper.on_mouse_delta(10, 0, 1000 + KeyMapper::LookIdleMs - 1);
    CHECK(recorder.events.size() == 3 && recorder.events[2].event.action == TouchAction::Move);
    mapper.tick(1000 + 2 * KeyMapper::LookIdleMs); // a long one lifts it
    CHECK(recorder.events.back().event.action == TouchAction::Up);

    // Running out of room: the other look finger takes over from the anchor
    // in the same breath, so the camera never stops turning.
    recorder.events.clear();
    mapper.on_mouse_delta(300, 0, 3000); // 0.18 of the width
    mapper.on_mouse_delta(100, 0, 3001); // would pass the 0.2 range
    CHECK(recorder.events.size() == 5);
    CHECK(recorder.events[2].event.action == TouchAction::Up && recorder.events[2].event.id == first_finger);
    CHECK(recorder.events[3].event.action == TouchAction::Down && recorder.events[3].event.id != first_finger);
    CHECK(near(recorder.events[3].event.x, 0.6F));
    CHECK(recorder.events[4].event.action == TouchAction::Move && recorder.events[4].event.id == recorder.events[3].event.id);
    CHECK(near(recorder.events[4].event.x, 0.6F + 100 * 0.0006F));

    // Holding the "free cursor" key hands the mouse back without switching look off.
    CHECK(mapper.on_key(alt, true, 3100) && !mapper.look_active());
    CHECK(recorder.events.back().event.action == TouchAction::Up);
    const auto before = recorder.events.size();
    mapper.on_mouse_delta(50, 0, 3200);
    CHECK(recorder.events.size() == before);
    mapper.on_key(alt, false, 3300);
    CHECK(mapper.look_active());
    mapper.on_mouse_delta(50, 0, 3400);
    CHECK(recorder.events.size() == before + 2);

    mapper.on_key(tab, true, 3500); // switching look off lifts the finger
    CHECK(!mapper.look_active() && recorder.events.back().event.action == TouchAction::Up);
}

void test_mapper_aim_and_swipe() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("origin 0.5 0.5\n"
                    "aim Q 0.7 0.8 0.1 reach=0.2\n"
                    "cancel X 0.9 0.2\n"
                    "swipe F 0.5 0.8 0.5 0.6 100\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(2.0F);
    const auto q = key_from_name("Q"), x = key_from_name("X"), f = key_from_name("F");
    const auto last = [&]() -> const TouchEvent& { return recorder.events.back().event; };

    // Cursor straight to the right of the character, at full reach: the skill
    // finger lands on its button and is pulled right by the full throw.
    mapper.on_cursor(0.7F, 0.5F);
    CHECK(mapper.on_key(q, true, 0));
    CHECK(recorder.events.size() == 2);
    CHECK(recorder.events[0].event.action == TouchAction::Down && near(recorder.events[0].event.x, 0.7F));
    CHECK(recorder.events[1].event.action == TouchAction::Move && recorder.events[1].delay_ms > 0);
    CHECK(near(last().x, 0.8F) && near(last().y, 0.8F) && last().precise);

    // Half the reach, straight down: half the throw (0.05 of the width = 0.1 of the height).
    mapper.on_cursor(0.5F, 0.5F + 0.1F * 2.0F);
    CHECK(near(last().x, 0.7F) && near(last().y, 0.8F + 0.05F * 2.0F) && recorder.events.back().delay_ms == 0);
    // On the character: no direction, the finger rests on the button.
    mapper.on_cursor(0.505F, 0.5F);
    CHECK(near(last().x, 0.7F) && near(last().y, 0.8F));
    mapper.on_cursor(0.3F, 0.5F);
    CHECK(near(last().x, 0.6F));
    // Releasing casts: the lift must not discard the aim that precedes it.
    mapper.on_key(q, false, 100);
    CHECK(last().action == TouchAction::Up && last().precise && near(last().x, 0.6F));
    const auto after_cast = recorder.events.size();
    mapper.on_cursor(0.9F, 0.5F); // nothing follows the cursor once released
    CHECK(recorder.events.size() == after_cast);

    // Cancel: the held skill is dragged onto the cancel area and lifted there.
    recorder.events.clear();
    mapper.on_key(q, true, 200);
    mapper.on_key(x, true, 250);
    CHECK(last().action == TouchAction::Up && near(last().x, 0.9F) && near(last().y, 0.2F));
    CHECK(recorder.events[recorder.events.size() - 2].event.action == TouchAction::Move);
    const auto after_cancel = recorder.events.size();
    mapper.on_cursor(0.1F, 0.1F);
    mapper.on_key(x, false, 260);
    mapper.on_key(q, false, 300); // the late key-up casts nothing
    CHECK(recorder.events.size() == after_cancel);
    // With no skill held, the cancel key is a plain button.
    mapper.on_key(x, true, 400);
    CHECK(last().action == TouchAction::Down && near(last().x, 0.9F));
    mapper.on_key(x, false, 410);
    CHECK(last().action == TouchAction::Up);

    // Swipe: one press glides the finger to the end point and lifts it there.
    recorder.events.clear();
    mapper.on_key(f, true, 1000);
    mapper.on_key(f, false, 1010); // letting go early does not cut it short
    CHECK(recorder.events.size() == 1 && last().action == TouchAction::Down && near(last().y, 0.8F));
    mapper.tick(1050);
    CHECK(last().action == TouchAction::Move && near(last().y, 0.7F));
    mapper.tick(1100);
    CHECK(last().action == TouchAction::Up && near(last().y, 0.6F) && last().precise);
    const auto after_swipe = recorder.events.size();
    mapper.tick(1200);
    CHECK(recorder.events.size() == after_swipe);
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

    // A precise lift (an aimed skill, a swipe) waits for the Move before it:
    // where the finger was dragged to is what the game acts on.
    queue.clear();
    const auto t1 = t0 + 1s; // clear of the move limiter state left by the checks above
    CHECK(queue.push({1, TouchAction::Down, 0.5F, 0.5F}, t1));
    CHECK(queue.pop(t1, interval, batch, wake) && batch.count == 1);
    CHECK(queue.push({1, TouchAction::Move, 0.6F, 0.5F, true}, t1 + 1ms, 16));
    CHECK(queue.push({1, TouchAction::Up, 0.6F, 0.5F, true}, t1 + 2ms));
    CHECK(!queue.pop(t1 + 2ms, interval, batch, wake)); // the Move is not due yet
    CHECK(queue.pop(t1 + 17ms, interval, batch, wake) && batch.count == 1);
    CHECK(batch.points[0].action == TouchAction::Move && near(batch.points[0].x, 0.6F));
    CHECK(queue.pop(t1 + 18ms, interval, batch, wake) && batch.points[0].action == TouchAction::Up);
    CHECK(queue.empty());
    // An ordinary lift still drops the stale Move.
    CHECK(queue.push({1, TouchAction::Down, 0.5F, 0.5F}, t1 + 50ms));
    CHECK(queue.pop(t1 + 50ms, interval, batch, wake));
    CHECK(queue.push({1, TouchAction::Move, 0.6F, 0.5F}, t1 + 51ms, 16));
    CHECK(queue.push({1, TouchAction::Up, 0.6F, 0.5F}, t1 + 52ms));
    CHECK(queue.pop(t1 + 70ms, interval, batch, wake) && batch.points[0].action == TouchAction::Up);
    CHECK(queue.empty());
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
    test_mapper_tap_modes();
    test_mapper_aim_and_swipe();
    test_mapper_look();
    test_queue();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all input tests passed\n");
    return 0;
}
