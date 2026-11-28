// Key mapping: physical keys and mouse buttons become touches on the phone.
//
// Profile file format: one binding per line, '#' starts a comment. Coordinates
// are fractions of the picture (0 0 = top-left, 1 1 = bottom-right); sizes are
// fractions of the picture width. Trailing name=value options are optional.
//
//   tap    <key> <x> <y> [mode=hold|toggle|turbo|click] [rate=<per second>]
//            hold: finger down while the key is held    toggle: press = down, press again = up
//            turbo: taps repeatedly while held          click: one short tap however long the key is held
//   stick  <up> <left> <down> <right> <x> <y> <radius> [sprint=<key>] [boost=<factor>]
//            virtual joystick; while the sprint key is held the throw is multiplied by boost
//   look   <toggle-key> <x> <y> <sensitivity> [range=<size>] [free=<key>]
//            mouse-look: the mouse drags a finger around (x, y); holding `free` gives the cursor back
//   aim    <key> <x> <y> <radius> [reach=<size>]
//            a skill aimed by dragging its button: held key = finger on the button, pulled towards the
//            mouse cursor as seen from `origin`; release = cast. `reach` is the cursor distance that
//            gives the full throw
//   cancel <key> <x> <y>
//            drags every skill being aimed onto (x, y) and lifts it there (the game's cancel area)
//   swipe  <key> <x1> <y1> <x2> <y2> <milliseconds>
//            one press slides a finger from the first point to the second
//   origin <x> <y>
//            where the player's character stands on screen (default 0.5 0.5); aim directions start here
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

enum class BindingType : std::uint8_t { Tap, Stick, Look, Aim, Cancel, Swipe };
enum class TapMode : std::uint8_t { Hold, Toggle, Turbo, Click };

struct Binding {
    BindingType type{BindingType::Tap};
    KeyCode key{};      // tap, aim, cancel, swipe: the key. look: the key that switches it on and off
    KeyCode dir[4]{};   // stick: up, left, down, right
    KeyCode extra{};    // stick: sprint key. look: key that frees the cursor while held
    float x{}, y{};     // position: button, pad centre, look anchor, swipe start
    float x2{}, y2{};   // swipe: where it ends
    float radius{};     // stick, aim: throw. look: half the size of the area the finger roams
    float value{};      // look: sensitivity. turbo: taps per second. swipe: duration in ms.
                        // stick: sprint factor. aim: cursor distance for the full throw
    TapMode mode{TapMode::Hold};

    bool operator==(const Binding&) const = default;
};

// A binding of `type` at (x, y) with sensible keys and sizes.
[[nodiscard]] Binding make_binding(BindingType type, float x, float y, TapMode mode = TapMode::Hold);

// Which of a binding's keys is meant, for showing and assigning them.
// 0 = `key`; 1..4 = stick up, left, down, right; 5 = `extra`.
constexpr int SlotKey = 0, SlotUp = 1, SlotExtra = 5;
[[nodiscard]] bool has_slot(BindingType type, int slot) noexcept;
[[nodiscard]] KeyCode& slot_key(Binding& binding, int slot) noexcept;
[[nodiscard]] KeyCode slot_key(const Binding& binding, int slot) noexcept;

struct KeyMap {
    std::vector<Binding> items; // at most one stick and one look
    float origin_x{0.5F}, origin_y{0.5F};

    // On failure returns false and describes the first bad line in `error`.
    bool parse(std::string_view text, std::string& error);
    [[nodiscard]] std::string serialize() const;

    // Adds a binding and returns its index. A second stick or look replaces
    // the existing one (in place).
    int add(const Binding& binding);
    [[nodiscard]] int find(BindingType type) const noexcept; // first of that type, or -1
    [[nodiscard]] int count(BindingType type) const noexcept;
    [[nodiscard]] bool uses(KeyCode key) const noexcept;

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
    // How long a `click` tap stays down.
    static constexpr std::uint64_t ClickMs = 45;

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
    // 0..1). Skills being aimed follow it.
    void on_cursor(float x, float y);
    void tick(std::uint64_t now_ms);

    // Look is switched on and the cursor is not being lent back.
    [[nodiscard]] bool look_active() const noexcept { return look_on_ && !look_freed_; }
    void set_look_active(bool active);
    // Lifts every contact owned by the mapper and forgets held keys.
    void release_all();

private:
    struct State {
        bool key{};            // the key is held
        bool down{};           // the contact is on the glass
        bool spent{};          // aim: cancelled, waiting for the key to come up
        float x{}, y{};        // where the contact is
        std::uint64_t since{}; // click / turbo / swipe: start of the current phase
    };

    [[nodiscard]] int contact(std::size_t index) const noexcept {
        return FirstBindingContact + static_cast<int>(index);
    }
    void press(std::size_t index, float x, float y);
    void lift(std::size_t index, bool precise = false);
    void key_changed(std::size_t index, bool down, std::uint64_t now_ms);
    void aim_towards_cursor(std::size_t index, bool first);
    void update_stick();
    void lift_look();

    TouchSink& sink_;
    KeyMap map_;
    float aspect_{9.0F / 19.5F};
    std::vector<State> states_;
    int stick_index_{-1}, look_index_{-1};
    bool stick_keys_[4]{}; // up, left, down, right
    bool sprint_{};
    bool stick_down_{};
    float stick_x_{}, stick_y_{};
    bool look_on_{}, look_freed_{};
    bool look_down_{};
    int look_slot_{};
    float look_x_{}, look_y_{};
    std::uint64_t look_last_motion_ms_{};
    bool cursor_known_{};
    float cursor_x_{}, cursor_y_{};
};

} // namespace idesk
