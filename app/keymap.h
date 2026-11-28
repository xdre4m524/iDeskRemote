// Key mapping: physical keys and mouse buttons become touches on the phone.
//
// Profile file format: one binding per line, '#' starts a comment. Coordinates
// are fractions of the picture (0 0 = top-left, 1 1 = bottom-right); sizes are
// fractions of the picture width. Trailing name=value options are optional.
//
//   tap    <key> <x> <y> [mode=hold|toggle|turbo|click] [rate=<per second>] [drag=1]
//            hold: finger down while the key is held    toggle: press = down, press again = up
//            turbo: taps repeatedly while held          click: one short tap however long the key is held
//            drag=1: while held during mouse-look, the mouse drags this finger (fire and steer the aim)
//   stick  <up> <left> <down> <right> <x> <y> <radius> [sprint=<key>] [boost=<factor>] [mouse=<key>]
//            virtual joystick; while the sprint key is held the throw is multiplied by boost;
//            while the mouse key is held the stick points from `origin` towards the cursor
//   look   <toggle-key> <x> <y> <sensitivity> [range=<size>] [free=<key>]
//          [sens_y=<ratio>] [invert=1] [ads=<key>] [ads_sens=<factor>]
//            mouse-look: the mouse drags a finger around (x, y); holding `free` gives the cursor back;
//            sens_y scales vertical motion; while the ads key is held sensitivity is multiplied by ads_sens
//   aim    <key> <x> <y> <radius> [reach=<size>] [cast=release|press]
//            a skill aimed by dragging its button: the finger is pulled towards the mouse cursor as seen
//            from `origin`. cast=release (default): hold to aim, release to cast. cast=press: cast at once
//   cancel <key> <x> <y>
//            drags every skill being aimed onto (x, y) and lifts it there (the game's cancel area)
//   swipe  <key> <x1> <y1> <x2> <y2> <milliseconds>
//            one press slides a finger from the first point to the second
//   scene  <key> <x> <y> <layer> [mode=hold|toggle]
//            switches the active layer (2-4) while held, or on/off per press; (x, y) only places its
//            marker in the editor
//   macro  <key> <milliseconds> <x1> <y1> [<x2> <y2> ...] [loop=1]
//            taps the points one after another, one every <milliseconds>; loop=1 repeats while held
//   pinch  <in-key> <out-key> <x> <y> <radius>
//            a two-finger gesture around (x, y): spread for the first key (zoom in), pinch for the second
//   chat   <key> <x> <y>
//            taps (x, y) (the game's chat box) and lets the keyboard type until Enter or Esc
//   origin <x> <y>
//            where the player's character stands on screen (default 0.5 0.5)
//   aspect <width/height>
//            the picture shape the positions were set for; on a differently shaped screen of the same
//            orientation the profile is refitted, keeping every control's distance from its screen edge
//
// More stick / look options:
//   stick ... [ramp=<ms>] [pad=left|right]   ramp: time to reach the full throw (steering); pad: a
//                                            gamepad stick drives it, analog
//   look  ... [pad=left|right]               a gamepad stick turns the camera
//
// Options every binding takes:
//   layer=<1-4>   only active in that layer (default: all layers). Layer 1 is the normal one.
//   name=<text>   a label shown with the key; write spaces as underscores
// Options of tap, aim, cancel, swipe and scene:
//   press=double|long|short   react to a double press, a press held ~0.3 s, or a short press only
// Their key may be a combination, "LCtrl+1": the first key must be held when the second is pressed.
//
// A key may be "None" (not assigned yet). Mouse buttons and the wheel are keys
// too: MouseLeft, MouseRight, MouseMiddle, MouseX1, MouseX2, WheelUp, WheelDown.
#pragma once

#include "keynames.h"
#include "touch.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace idesk {

enum class BindingType : std::uint8_t { Tap, Stick, Look, Aim, Cancel, Swipe, Scene, Macro, Pinch, Chat };
enum class TapMode : std::uint8_t { Hold, Toggle, Turbo, Click };
enum class PressStyle : std::uint8_t { Normal, Double, Long, Short };

constexpr int LayerCount = 4; // layers are numbered 1..LayerCount; 0 on a binding means "every layer"

struct Binding {
    BindingType type{BindingType::Tap};
    KeyCode key{};      // tap, aim, cancel, swipe, scene, macro, chat: the key. look: the key that switches
                        // it on and off. pinch: the key that spreads the fingers (zoom in)
    KeyCode mod{};      // with `key`: a key that must already be held ("LCtrl+1"); KeyNone for none
    KeyCode dir[4]{};   // stick: up, left, down, right
    KeyCode extra{};    // stick: sprint key. look: key that frees the cursor while held. pinch: zoom out
    KeyCode alt{};      // stick: key that makes it follow the cursor. look: aim-down-sights key
    float x{}, y{};     // position: button, pad centre, look anchor, swipe start, scene marker
    float x2{}, y2{};   // swipe: where it ends
    float radius{};     // stick, aim: throw. look: half the size of the area the finger roams.
                        // pinch: how far each finger is from the centre when spread
    float value{};      // look: sensitivity. turbo: taps per second. swipe: duration in ms.
                        // stick: sprint factor. aim: cursor distance for the full throw. scene: target layer.
                        // macro: milliseconds per step
    float value2{1.0F}; // look: vertical sensitivity as a ratio of the horizontal one
    float value3{1.0F}; // look: sensitivity factor while the aim-down-sights key is held
    TapMode mode{TapMode::Hold}; // tap: how it taps. scene: Hold or Toggle
    PressStyle press{PressStyle::Normal};
    bool drag{};        // tap: the mouse drags the finger while it is held in mouse-look
    bool invert{};      // look: vertical motion reversed
    bool quick{};       // aim: cast as soon as the key is pressed
    bool loop{};        // macro: repeats for as long as the key is held
    float ramp{};       // stick: milliseconds to travel from rest to the full throw (0 = at once)
    int pad{};          // stick, look: driven by a gamepad stick (0 none, 1 left, 2 right)
    std::vector<float> path; // macro: the points after the first, as x, y pairs
    int layer{};        // 0 = every layer, else 1..LayerCount
    std::string name;   // optional label (UTF-8)

    bool operator==(const Binding&) const = default;
};

// A binding of `type` at (x, y) with sensible keys and sizes.
[[nodiscard]] Binding make_binding(BindingType type, float x, float y, TapMode mode = TapMode::Hold);

// Which of a binding's keys is meant, for showing and assigning them.
// 0 = `key`; 1..4 = stick up, left, down, right; 5 = `extra`; 6 = `alt`.
constexpr int SlotKey = 0, SlotUp = 1, SlotExtra = 5, SlotAlt = 6;
[[nodiscard]] bool has_slot(BindingType type, int slot) noexcept;
[[nodiscard]] KeyCode& slot_key(Binding& binding, int slot) noexcept;
[[nodiscard]] KeyCode slot_key(const Binding& binding, int slot) noexcept;
// Types whose `key` may be a combination and take a press style.
[[nodiscard]] bool takes_press_style(BindingType type) noexcept;
[[nodiscard]] bool live_in(const Binding& binding, int layer) noexcept;

struct KeyMap {
    std::vector<Binding> items; // at most one stick and one look per layer
    float origin_x{0.5F}, origin_y{0.5F};
    float aspect{};             // picture width / height the positions were set for; 0 = not recorded

    // On failure returns false and describes the first bad line in `error`.
    bool parse(std::string_view text, std::string& error);
    [[nodiscard]] std::string serialize() const;

    // Adds a binding and returns its index. A second stick or look of the
    // same layer replaces the existing one (in place).
    int add(const Binding& binding);
    [[nodiscard]] int find(BindingType type) const noexcept; // first of that type, or -1
    // The one of `type` in force in `layer`: that layer's own, else the every-layer one, else -1.
    [[nodiscard]] int resolve(BindingType type, int layer) const noexcept;
    [[nodiscard]] int count(BindingType type) const noexcept;
    [[nodiscard]] bool uses(KeyCode key) const noexcept;
    // Something aims from `origin`: an aimed skill, or a stick that follows the cursor.
    [[nodiscard]] bool uses_origin() const noexcept;
    // Refits the profile to a picture of another shape (same orientation):
    // every control keeps its distance, measured in picture heights, from
    // the left edge, the right edge or the middle, whichever it sits near,
    // and pads keep their size. Returns false (and changes nothing) when the
    // orientation differs or no shape was recorded.
    bool adapt(float new_aspect);

    bool operator==(const KeyMap&) const = default;
};

// Runtime state of a profile: which bound keys are held and which contacts
// they own. Feed it key transitions (not auto-repeat), raw mouse motion, the
// cursor position, and a tick every ~10 ms while the mapping is in use.
class KeyMapper {
public:
    // Contact ids. The mouse pointer itself uses id 0 (owned by the caller).
    static constexpr int StickContact = 1;
    // Two look fingers take turns, so one can land while the other lifts.
    static constexpr int LookContact = 2;
    static constexpr int FirstBindingContact = 10;
    // Lift the look finger after this long without mouse motion, so the next
    // motion starts from the anchor again. Long enough that pausing the hand
    // mid-fight does not cost a fresh touch (games swallow the first few
    // pixels of every new drag).
    static constexpr std::uint64_t LookIdleMs = 350;
    // The stick / aim finger lands on the pad centre first and moves a moment
    // later; games read the direction from that movement.
    static constexpr int EngageDelayMs = 16;
    // How long a `click` tap (and the tap of a short press) stays down.
    static constexpr std::uint64_t ClickMs = 45;
    // A skill cast on press: time between landing on the button and lifting.
    static constexpr std::uint64_t QuickCastMs = 70;
    // Two presses within this make a double press.
    static constexpr std::uint64_t DoubleMs = 300;
    // A press held this long is a long press; released sooner, a short one.
    static constexpr std::uint64_t LongMs = 300;

    explicit KeyMapper(TouchSink& sink) : sink_(sink) {}

    // Releases everything the previous profile held.
    void set_map(const KeyMap& map);
    // Picture width / height; keeps pads round and look motion isotropic.
    void set_aspect(float width_over_height);

    // Returns true when the key is bound (the caller should not forward it).
    bool on_key(KeyCode key, bool down, std::uint64_t now_ms);
    // Relative mouse motion in device counts; ignored unless look is active.
    void on_mouse_delta(int dx, int dy, std::uint64_t now_ms);
    // Where the mouse cursor is, as fractions of the picture (may lie outside
    // 0..1). Skills being aimed and a cursor-following stick use it.
    void on_cursor(float x, float y);
    // A gamepad stick (1 left, 2 right): -1..1 on each axis, y pointing down
    // the screen. Buttons arrive through on_key with the Pad* codes.
    void on_pad_stick(int which, float x, float y);
    void tick(std::uint64_t now_ms);
    // The keyboard is typing into the phone (after a chat binding): keys are
    // not consumed until Enter or Esc.
    [[nodiscard]] bool typing() const noexcept { return typing_; }

    // Look is switched on and the cursor is not being lent back.
    [[nodiscard]] bool look_active() const noexcept { return look_on_ && !look_freed_ && !typing_; }
    void set_look_active(bool active);
    // The layer whose bindings are live right now (1 = the normal one).
    [[nodiscard]] int layer() const noexcept { return layer_; }
    // Lifts every contact owned by the mapper, forgets held keys and
    // returns to layer 1.
    void release_all();

private:
    struct State {
        bool key{};      // the physical key is held (and the press was accepted)
        bool active{};   // the binding is logically pressed
        bool down{};     // the contact is on the glass
        bool spent{};    // aim: cancelled, waiting for the key to come up
        bool pending{};  // long / short press: waiting to see which it is
        bool armed{};    // double / long press: recognised, release must follow
        bool tapped{};   // double press: one press seen, `last_down` is valid
        bool auto_up{};  // releases by itself at `auto_up_at`
        bool running{};  // macro / pinch: playing
        int step{};      // macro: the point being tapped. pinch: +1 spreading, -1 pinching
        float x{}, y{};  // where the contact is
        std::uint64_t since{};      // click / turbo / swipe: start of the current phase
        std::uint64_t pressed_at{}; // long / short press: when the key went down
        std::uint64_t last_down{};  // double press: the previous press
        std::uint64_t auto_up_at{};
    };

    [[nodiscard]] int contact(std::size_t index) const noexcept {
        return FirstBindingContact + static_cast<int>(index);
    }
    [[nodiscard]] bool held(KeyCode key) const noexcept;
    void press(std::size_t index, float x, float y);
    void lift(std::size_t index, bool precise = false);
    // A physical press / release of a binding's key, before its press style.
    void physical(std::size_t index, bool down, std::uint64_t now_ms);
    // The binding is logically pressed / released.
    void key_changed(std::size_t index, bool down, std::uint64_t now_ms);
    void aim_towards_cursor(std::size_t index, bool first);
    void macro_step(std::size_t index, std::uint64_t now_ms);
    void pinch_start(std::size_t index, int direction, std::uint64_t now_ms);
    void pinch_place(std::size_t index, float spread, TouchAction action);
    void update_stick();
    void send_stick();
    void lift_stick();
    void lift_look();
    void look_by(float counts_x, float counts_y, std::uint64_t now_ms);
    void set_layer(int layer);

    TouchSink& sink_;
    KeyMap map_;
    float aspect_{9.0F / 19.5F};
    std::vector<State> states_;
    std::vector<KeyCode> held_;
    int layer_{1};
    int stick_index_{-1}, look_index_{-1};
    bool stick_keys_[4]{}; // up, left, down, right
    bool sprint_{}, follow_{};
    bool stick_down_{};
    float stick_x_{}, stick_y_{};
    float stick_target_x_{}, stick_target_y_{}; // where the stick is asked to be, -1..1
    float stick_now_x_{}, stick_now_y_{};       // where it is (lags the target when it ramps)
    float pad_x_[3]{}, pad_y_[3]{};             // gamepad sticks by number (1 left, 2 right)
    std::uint64_t last_tick_ms_{};
    bool typing_{}, typing_first_release_{};
    KeyCode typing_key_{};
    bool look_on_{}, look_freed_{}, look_ads_{};
    bool look_down_{};
    int look_slot_{};
    float look_x_{}, look_y_{};
    std::uint64_t look_last_motion_ms_{};
    bool cursor_known_{};
    float cursor_x_{}, cursor_y_{};
};

} // namespace idesk
