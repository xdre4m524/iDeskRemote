// Device-free tests for the input logic: key names, profile parsing, the
// key mapper and the touch send queue.
#include "keymap.h"
#include "pointer.h"
#include "touch_queue.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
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

void test_round_trip_of_new_options() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("tap MouseLeft 0.86 0.66 drag=1 name=Fire\n"
                    "tap LCtrl+1 0.2 0.2 mode=click press=double layer=2 name=Med_kit\n"
                    "stick W A S D 0.15 0.72 0.05 sprint=LShift boost=1.8 mouse=MouseRight\n"
                    "stick Up Left Down Right 0.2 0.8 0.06 layer=2\n"
                    "look Backtick 0.62 0.45 1.20 range=0.22 free=LAlt sens_y=0.80 invert=1 ads=MouseRight ads_sens=0.50\n"
                    "aim Q 0.73 0.87 0.045 reach=0.25 cast=press press=short\n"
                    "scene Tab 0.05 0.5 2 mode=toggle\n"
                    "scene V 0.05 0.6 3\n", error));
    CHECK(error.empty() && map.items.size() == 8);
    CHECK(map.items[0].drag && map.items[0].name == "Fire");
    CHECK(map.items[1].mod == key_from_name("LCtrl") && map.items[1].key == key_from_name("1"));
    CHECK(map.items[1].press == PressStyle::Double && map.items[1].layer == 2 && map.items[1].name == "Med kit");
    CHECK(map.items[2].alt == MouseRight && map.items[3].layer == 2); // one stick per layer
    CHECK(near(map.items[4].value2, 0.8F) && map.items[4].invert && map.items[4].alt == MouseRight &&
        near(map.items[4].value3, 0.5F));
    CHECK(map.items[5].quick && map.items[5].press == PressStyle::Short);
    CHECK(map.items[6].type == BindingType::Scene && map.items[6].mode == TapMode::Toggle && near(map.items[6].value, 2.0F));
    CHECK(map.items[7].mode == TapMode::Hold && near(map.items[7].value, 3.0F));
    CHECK(map.resolve(BindingType::Stick, 1) == 2 && map.resolve(BindingType::Stick, 2) == 3 &&
        map.resolve(BindingType::Stick, 3) == 2 && map.resolve(BindingType::Look, 4) == 4);
    CHECK(map.uses(key_from_name("LCtrl")) && map.uses(MouseRight));
    KeyMap again;
    CHECK(again.parse(map.serialize(), error));
    CHECK(again == map);

    CHECK(!map.parse("scene Tab 0.1 0.1 1\n", error));        // layer 1 is where a scene returns to
    CHECK(!map.parse("scene Tab 0.1 0.1 2 mode=turbo\n", error));
    CHECK(!map.parse("tap Q 0.1 0.1 layer=5\n", error));
    CHECK(!map.parse("tap Bogus+Q 0.1 0.1\n", error));
    CHECK(!map.parse("stick W A S D 0.1 0.1 0.05 press=double\n", error)); // a stick has no press style
    CHECK(!map.parse("aim Q 0.1 0.1 0.05 cast=maybe\n", error));
}

void test_combinations_and_press_styles() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("tap 1 0.1 0.1\n"
                    "tap LCtrl+1 0.2 0.2\n"
                    "tap E 0.3 0.3 press=double\n"
                    "tap F 0.4 0.4 press=long\n"
                    "tap F 0.5 0.5 press=short\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    const auto one = key_from_name("1"), ctrl = key_from_name("LCtrl"), e = key_from_name("E"), f = key_from_name("F");
    const auto last = [&]() -> const TouchEvent& { return recorder.events.back().event; };

    // The plain key and the combination each get their own press.
    mapper.on_key(one, true, 0);
    CHECK(recorder.events.size() == 1 && near(last().x, 0.1F));
    mapper.on_key(one, false, 10);
    CHECK(mapper.on_key(ctrl, true, 20)); // a modifier used in a combination counts as bound
    mapper.on_key(one, true, 30);
    CHECK(recorder.events.size() == 3 && last().action == TouchAction::Down && near(last().x, 0.2F));
    mapper.on_key(ctrl, false, 40); // letting go of the modifier first does not strand the finger
    mapper.on_key(one, false, 50);
    CHECK(recorder.events.size() == 4 && last().action == TouchAction::Up && near(last().x, 0.2F));

    // Double press: the first press does nothing, a quick second one acts.
    recorder.events.clear();
    mapper.on_key(e, true, 1000);
    mapper.on_key(e, false, 1050);
    CHECK(recorder.events.empty());
    mapper.on_key(e, true, 1000 + KeyMapper::DoubleMs);
    CHECK(recorder.events.size() == 1 && last().action == TouchAction::Down);
    mapper.on_key(e, false, 1400);
    CHECK(recorder.events.size() == 2 && last().action == TouchAction::Up);
    mapper.on_key(e, true, 3000); // too slow: two single presses
    mapper.on_key(e, false, 3050);
    mapper.on_key(e, true, 3051 + KeyMapper::DoubleMs);
    mapper.on_key(e, false, 3500);
    CHECK(recorder.events.size() == 2);

    // One key, two meanings: a short press and a long press.
    recorder.events.clear();
    mapper.on_key(f, true, 5000);
    mapper.tick(5100);
    CHECK(recorder.events.empty()); // not known yet which it is
    mapper.on_key(f, false, 5120);  // short: tapped at the "short" spot
    CHECK(recorder.events.size() == 1 && near(last().x, 0.5F));
    mapper.tick(5120 + KeyMapper::ClickMs);
    CHECK(recorder.events.size() == 2 && last().action == TouchAction::Up && near(last().x, 0.5F));
    recorder.events.clear();
    mapper.on_key(f, true, 6000);
    mapper.tick(6000 + KeyMapper::LongMs - 1);
    CHECK(recorder.events.empty());
    mapper.tick(6000 + KeyMapper::LongMs); // long: held at the "long" spot until released
    CHECK(recorder.events.size() == 1 && near(last().x, 0.4F));
    mapper.on_key(f, false, 7000);
    CHECK(recorder.events.size() == 2 && last().action == TouchAction::Up && near(last().x, 0.4F));
    mapper.tick(7100);
    CHECK(recorder.events.size() == 2); // and no short tap afterwards
}

void test_shooter_mechanics() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("look Tab 0.6 0.5 1.0 range=0.2 sens_y=0.5 ads=MouseRight ads_sens=0.5\n"
                    "tap MouseLeft 0.85 0.65 drag=1\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(2.0F);
    const auto last = [&]() -> const TouchEvent& { return recorder.events.back().event; };
    mapper.on_key(key_from_name("Tab"), true, 0);
    mapper.on_key(key_from_name("Tab"), false, 0);

    // Vertical sensitivity is its own ratio.
    mapper.on_mouse_delta(100, 100, 100);
    CHECK(near(last().x, 0.6F + 100 * 0.0006F) && near(last().y, 0.5F + 100 * 0.0006F * 0.5F * 2.0F));
    // Aiming down sights slows the turn.
    CHECK(mapper.on_key(MouseRight, true, 200));
    const float before = last().x;
    mapper.on_mouse_delta(100, 0, 210);
    CHECK(near(last().x, before + 100 * 0.0006F * 0.5F));
    mapper.on_key(MouseRight, false, 220);

    // Holding fire: the firing finger is the one the mouse drags.
    recorder.events.clear();
    mapper.on_key(MouseLeft, true, 300);
    const int fire = last().id;
    CHECK(last().action == TouchAction::Down && near(last().x, 0.85F));
    mapper.on_mouse_delta(50, 0, 310);
    CHECK(recorder.events.size() == 2 && last().id == fire && last().action == TouchAction::Move &&
        near(last().x, 0.85F + 50 * 0.0006F));
    // Out of room around the button: the look finger carries on.
    mapper.on_mouse_delta(300, 0, 320);
    CHECK(last().id != fire && last().action == TouchAction::Move);
    mapper.on_key(MouseLeft, false, 400);
    bool fire_lifted = false;
    for (const auto& recorded : recorder.events)
        fire_lifted |= recorded.event.id == fire && recorded.event.action == TouchAction::Up;
    CHECK(fire_lifted);

    // Inverted vertical axis.
    KeyMap inverted;
    CHECK(inverted.parse("look Tab 0.6 0.5 1.0 invert=1\n", error));
    Recorder second;
    KeyMapper flipped(second);
    flipped.set_map(inverted);
    flipped.set_aspect(1.0F);
    flipped.on_key(key_from_name("Tab"), true, 0);
    flipped.on_mouse_delta(0, 100, 10);
    CHECK(second.events.back().event.y < 0.5F);
}

void test_moba_mechanics() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("origin 0.5 0.5\n"
                    "stick W A S D 0.2 0.7 0.1 mouse=MouseRight\n"
                    "aim Q 0.7 0.8 0.1 reach=0.2 cast=press\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(2.0F);
    const auto last = [&]() -> const TouchEvent& { return recorder.events.back().event; };

    // Right button held: the stick points from the character to the cursor.
    mapper.on_cursor(0.9F, 0.5F);
    CHECK(mapper.on_key(MouseRight, true, 0));
    CHECK(recorder.events.size() == 2 && recorder.events[0].event.action == TouchAction::Down);
    CHECK(near(last().x, 0.3F) && near(last().y, 0.7F));
    mapper.on_cursor(0.5F, 0.1F); // cursor above the character: walk up
    CHECK(near(last().x, 0.2F) && near(last().y, 0.7F - 0.1F * 2.0F));
    mapper.on_cursor(0.5F, 0.1F); // an unchanged direction sends nothing
    CHECK(recorder.events.size() == 3);
    mapper.on_cursor(0.505F, 0.5F); // on the character: stand still
    CHECK(last().action == TouchAction::Up && last().id == KeyMapper::StickContact);
    mapper.on_key(MouseRight, false, 100);

    // A skill cast on press: lands, is pulled towards the cursor, lifts by itself.
    recorder.events.clear();
    mapper.on_cursor(0.7F, 0.5F);
    mapper.on_key(key_from_name("Q"), true, 1000);
    CHECK(recorder.events.size() == 2 && near(last().x, 0.8F) && last().precise);
    mapper.tick(1000 + KeyMapper::QuickCastMs - 1);
    CHECK(recorder.events.size() == 2);
    mapper.tick(1000 + KeyMapper::QuickCastMs);
    CHECK(recorder.events.size() == 3 && last().action == TouchAction::Up && last().precise);
    mapper.on_key(key_from_name("Q"), false, 1500); // the key coming up later adds nothing
    CHECK(recorder.events.size() == 3);
}

void test_layers() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("tap Space 0.9 0.8\n"                 // every layer
                    "tap F 0.5 0.5 layer=1\n"             // on foot only
                    "tap F 0.3 0.3 layer=2\n"             // in the vehicle
                    "stick W A S D 0.2 0.7 0.1 layer=1\n"
                    "stick W A S D 0.3 0.8 0.1 layer=2\n"
                    "scene V 0.05 0.5 2 mode=toggle\n"
                    "scene Tab 0.05 0.6 3\n", error));
    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(1.0F);
    const auto f = key_from_name("F"), v = key_from_name("V"), w = key_from_name("W"), tab = key_from_name("Tab");
    const auto last = [&]() -> const TouchEvent& { return recorder.events.back().event; };

    CHECK(mapper.layer() == 1);
    mapper.on_key(f, true, 0);
    CHECK(recorder.events.size() == 1 && near(last().x, 0.5F));
    mapper.on_key(w, true, 10);
    CHECK(near(recorder.events[1].event.x, 0.2F)); // the on-foot stick
    // Switching layers lets go of what belongs to the old one.
    recorder.events.clear();
    mapper.on_key(v, true, 100);
    mapper.on_key(v, false, 110);
    CHECK(mapper.layer() == 2);
    int ups = 0;
    for (const auto& recorded : recorder.events) ups += recorded.event.action == TouchAction::Up;
    CHECK(ups == 2); // the F finger and the stick
    mapper.on_key(f, false, 120);
    mapper.on_key(w, false, 120);

    recorder.events.clear();
    mapper.on_key(f, true, 200);
    CHECK(recorder.events.size() == 1 && near(last().x, 0.3F)); // the vehicle's F
    mapper.on_key(f, false, 210);
    mapper.on_key(w, true, 220);
    CHECK(near(recorder.events[2].event.x, 0.3F)); // and the vehicle's stick
    mapper.on_key(w, false, 230);
    mapper.on_key(key_from_name("Space"), true, 240);
    CHECK(last().action == TouchAction::Down && near(last().x, 0.9F)); // shared bindings work everywhere
    mapper.on_key(key_from_name("Space"), false, 250);

    mapper.on_key(v, true, 300); // toggle back
    mapper.on_key(v, false, 310);
    CHECK(mapper.layer() == 1);
    // A hold scene is only in force while its key is down.
    mapper.on_key(tab, true, 400);
    CHECK(mapper.layer() == 3);
    recorder.events.clear();
    mapper.on_key(f, true, 410); // F has no binding in layer 3, but stays "bound"
    CHECK(recorder.events.empty());
    mapper.on_key(f, false, 420);
    mapper.on_key(tab, false, 430);
    CHECK(mapper.layer() == 1);

    mapper.on_key(v, true, 500);
    mapper.release_all(); // losing focus returns to the normal layer
    CHECK(mapper.layer() == 1);
}

void test_macro_pinch_and_chat() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("macro G 100 0.1 0.1 0.2 0.2 0.3 0.3\n"
                    "macro H 100 0.6 0.6 0.7 0.7 loop=1\n"
                    "pinch WheelUp WheelDown 0.5 0.5 0.1\n"
                    "chat Enter 0.5 0.9\n"
                    "tap Space 0.9 0.8\n", error));
    CHECK(map.items[0].path.size() == 4 && near(map.items[0].value, 100.0F) && map.items[1].loop);
    KeyMap again;
    CHECK(again.parse(map.serialize(), error) && again == map);
    CHECK(!map.parse("macro G 100 0.1\n", error) && !map.parse("pinch A B 0.5 0.5 0.9\n", error));

    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(again);
    mapper.set_aspect(1.0F);
    const auto g = key_from_name("G"), h = key_from_name("H"), enter = key_from_name("Enter");
    const auto count = [&](TouchAction action) {
        int total = 0;
        for (const auto& recorded : recorder.events) total += recorded.event.action == action;
        return total;
    };
    const auto last = [&]() -> const TouchEvent& { return recorder.events.back().event; };

    // A macro taps its points in turn, however briefly the key is pressed.
    mapper.on_key(g, true, 1000);
    mapper.on_key(g, false, 1010);
    CHECK(recorder.events.size() == 1 && near(last().x, 0.1F));
    for (std::uint64_t now = 1010; now <= 1400; now += 10) mapper.tick(now);
    CHECK(count(TouchAction::Down) == 3 && count(TouchAction::Up) == 3);
    CHECK(near(recorder.events[2].event.x, 0.2F) && near(recorder.events[4].event.x, 0.3F));

    // A looping macro repeats while held and finishes its round when let go.
    recorder.events.clear();
    mapper.on_key(h, true, 2000);
    for (std::uint64_t now = 2010; now <= 2450; now += 10) mapper.tick(now);
    CHECK(count(TouchAction::Down) == 5); // 0.6, 0.7, 0.6, 0.7, 0.6
    mapper.on_key(h, false, 2450);
    for (std::uint64_t now = 2460; now <= 3000; now += 10) mapper.tick(now);
    CHECK(count(TouchAction::Down) == 6 && count(TouchAction::Up) == 6);

    // Pinch: two fingers spread (zoom in) or close (zoom out), then lift.
    recorder.events.clear();
    CHECK(mapper.on_key(WheelUp, true, 4000));
    mapper.on_key(WheelUp, false, 4000);
    CHECK(recorder.events.size() == 2 && recorder.events[0].event.id != recorder.events[1].event.id);
    CHECK(near(recorder.events[0].event.x, 0.5F - 0.03F) && near(recorder.events[1].event.x, 0.5F + 0.03F));
    mapper.on_key(WheelUp, true, 4010); // a second notch during the gesture does not start another
    CHECK(recorder.events.size() == 2);
    for (std::uint64_t now = 4010; now <= 4200; now += 10) mapper.tick(now);
    CHECK(count(TouchAction::Up) == 2 && near(recorder.events[recorder.events.size() - 2].event.x, 0.4F) &&
        near(last().x, 0.6F));
    recorder.events.clear();
    mapper.on_key(WheelDown, true, 5000);
    CHECK(near(recorder.events[0].event.x, 0.4F)); // starts wide
    for (std::uint64_t now = 5010; now <= 5200; now += 10) mapper.tick(now);
    CHECK(near(last().x, 0.53F) && last().action == TouchAction::Up);

    // Chat: the box is tapped and the keyboard types until Enter (or Esc).
    recorder.events.clear();
    mapper.on_key(key_from_name("Space"), true, 6000);
    CHECK(!mapper.typing());
    CHECK(mapper.on_key(enter, true, 6100) && mapper.typing());
    CHECK(count(TouchAction::Up) == 1); // Space let go of the screen
    CHECK(last().action == TouchAction::Down && near(last().y, 0.9F));
    CHECK(mapper.on_key(enter, false, 6150) && mapper.typing()); // the opening key's own release
    mapper.tick(6200);
    CHECK(last().action == TouchAction::Up);
    const auto typed = recorder.events.size();
    CHECK(!mapper.on_key(key_from_name("Space"), true, 6300)); // typed, not mapped
    CHECK(!mapper.on_key(key_from_name("Space"), false, 6310));
    CHECK(!mapper.on_key(enter, true, 6400) && mapper.typing()); // Enter reaches the phone to send
    CHECK(!mapper.on_key(enter, false, 6450) && !mapper.typing());
    CHECK(recorder.events.size() == typed);
    CHECK(mapper.on_key(key_from_name("Space"), true, 6500)); // mapping is back
    CHECK(recorder.events.size() == typed + 1);
}

void test_ramp_and_gamepad() {
    KeyMap map;
    std::string error;
    CHECK(map.parse("stick W A S D 0.2 0.7 0.1 ramp=200 pad=left\n"
                    "look Tab 0.6 0.5 1.0 range=0.3 pad=right\n"
                    "tap PadA 0.9 0.8\n", error));
    CHECK(near(map.items[0].ramp, 200.0F) && map.items[0].pad == 1 && map.items[1].pad == 2);
    KeyMap again;
    CHECK(again.parse(map.serialize(), error) && again == map);
    CHECK(key_from_name("PadLT") == PadLT && key_name(PadRight) == "PadRight");

    Recorder recorder;
    KeyMapper mapper(recorder);
    mapper.set_map(map);
    mapper.set_aspect(1.0F);
    const auto last = [&]() -> const TouchEvent& { return recorder.events.back().event; };

    // A ramping stick lands on its centre and travels to the full throw.
    mapper.tick(1000);
    mapper.on_key(key_from_name("D"), true, 1000);
    CHECK(recorder.events.size() == 1 && last().action == TouchAction::Down && near(last().x, 0.2F));
    mapper.tick(1100); // half the ramp
    CHECK(last().action == TouchAction::Move && near(last().x, 0.25F));
    mapper.tick(1200);
    CHECK(near(last().x, 0.3F));
    const auto settled = recorder.events.size();
    mapper.tick(1300);
    CHECK(recorder.events.size() == settled); // arrived: nothing more to send
    mapper.on_key(key_from_name("D"), false, 1300);
    mapper.tick(1400); // and it eases back before lifting
    CHECK(last().action == TouchAction::Move && near(last().x, 0.25F));
    mapper.tick(1500);
    CHECK(last().action == TouchAction::Up && last().id == KeyMapper::StickContact);

    // The left gamepad stick drives it, analog: a gentle push is a short throw.
    recorder.events.clear();
    mapper.on_pad_stick(1, 0.6F, 0.0F); // half way past the dead zone
    mapper.tick(1600);
    mapper.tick(2000);
    CHECK(near(last().x, 0.2F + 0.1F * 0.5F));
    mapper.on_pad_stick(1, 0.1F, 0.05F); // inside the dead zone: rest
    mapper.tick(2400);
    CHECK(last().action == TouchAction::Up);

    // Gamepad buttons are keys.
    recorder.events.clear();
    CHECK(mapper.on_key(PadA, true, 3000));
    CHECK(last().action == TouchAction::Down && near(last().x, 0.9F));
    mapper.on_key(PadA, false, 3010);

    // The right stick turns the camera while it is pushed, without mouse look being on.
    recorder.events.clear();
    mapper.tick(4000);
    mapper.on_pad_stick(2, 1.0F, 0.0F);
    mapper.tick(4010);
    CHECK(recorder.events.size() == 2 && recorder.events[0].event.action == TouchAction::Down &&
        near(recorder.events[0].event.x, 0.6F));
    CHECK(near(last().x, 0.6F + 10 * 1.4F * 0.0006F));
    mapper.tick(4020);
    CHECK(near(last().x, 0.6F + 20 * 1.4F * 0.0006F));
    mapper.on_pad_stick(2, 0.0F, 0.0F);
    const auto stopped = recorder.events.size();
    mapper.tick(4030);
    CHECK(recorder.events.size() == stopped);
}

void test_profile_refit() {
    KeyMap map;
    std::string error;
    // Set up on a 20:9 picture (2.2222), now shown on 4:3 (1.3333).
    CHECK(map.parse("aspect 2.2222\n"
                    "origin 0.5 0.55\n"
                    "stick W A S D 0.15 0.72 0.06\n"   // left edge
                    "tap Space 0.90 0.80\n"            // right edge
                    "tap M 0.50 0.10\n"                // middle
                    "aim Q 0.75 0.85 0.045 reach=0.25\n"
                    "swipe F 0.80 0.50 0.85 0.30 120\n"
                    "macro G 100 0.10 0.90 0.95 0.90\n", error));
    CHECK(near(map.aspect, 2.2222F));
    KeyMap portrait = map;
    CHECK(!portrait.adapt(0.46F) && portrait == map); // another orientation: left alone
    KeyMap unmarked;
    CHECK(unmarked.parse("tap Space 0.9 0.8\n", error) && !unmarked.adapt(1.3333F));

    CHECK(map.adapt(1.3333F));
    const float scale = 2.2222F / 1.3333F;
    CHECK(near(map.aspect, 1.3333F));
    // The same distance from its edge, counted in picture heights.
    CHECK(near(map.items[0].x, 0.15F * scale) && near(map.items[0].y, 0.72F));
    CHECK(near(map.items[0].radius, 0.06F * scale)); // and the same size on screen
    CHECK(near(map.items[1].x, 1.0F - 0.10F * scale));
    CHECK(near(map.items[2].x, 0.5F));
    CHECK(near(map.items[3].x, 1.0F - 0.25F * scale) && near(map.items[3].radius, 0.045F * scale));
    // A swipe keeps its shape: both ends move with the start's edge.
    CHECK(near(map.items[4].x, 1.0F - 0.20F * scale) && near(map.items[4].x2, 1.0F - 0.15F * scale));
    // Macro points are separate buttons, each by its own edge.
    CHECK(near(map.items[5].x, 0.10F * scale) && near(map.items[5].path[0], 1.0F - 0.05F * scale));
    CHECK(near(map.origin_x, 0.5F) && near(map.origin_y, 0.55F));

    KeyMap back = map;
    CHECK(back.adapt(2.2222F));
    CHECK(near(back.items[0].x, 0.15F) && near(back.items[1].x, 0.90F) && near(back.items[3].radius, 0.045F));
    KeyMap again;
    CHECK(again.parse(map.serialize(), error) && near(again.aspect, 1.3333F));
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

// Every profile shipped in the library must load, and survive a round trip.
void test_profile_library(const char* directory) {
    int profiles = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (entry.path().extension() != ".txt") continue;
        ++profiles;
        std::ifstream file(entry.path(), std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        KeyMap map, again;
        std::string error;
        const bool parsed = map.parse(text.str(), error);
        if (!parsed) std::printf("%s: %s\n", entry.path().filename().string().c_str(), error.c_str());
        CHECK(parsed && !map.items.empty() && map.aspect > 1.0F);
        CHECK(again.parse(map.serialize(), error) && again == map);
    }
    CHECK(profiles >= 3);
}

int main(int argc, char** argv) {
    if (argc > 1) test_profile_library(argv[1]);
    test_key_names();
    test_pointer_edge_assist();
    test_parse_and_serialize();
    test_mapper_taps_and_stick();
    test_mapper_tap_modes();
    test_mapper_aim_and_swipe();
    test_round_trip_of_new_options();
    test_combinations_and_press_styles();
    test_shooter_mechanics();
    test_moba_mechanics();
    test_layers();
    test_macro_pinch_and_chat();
    test_ramp_and_gamepad();
    test_profile_refit();
    test_mapper_look();
    test_queue();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all input tests passed\n");
    return 0;
}
