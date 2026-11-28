// Key mapping: physical keys and mouse buttons become touches on the phone.
//
// Profile file format (one binding per line, '#' starts a comment; coordinates
// are fractions of the picture, 0 0 = top-left, 1 1 = bottom-right):
//
//   tap   <key> <x> <y>                                  hold key = hold finger
//   stick <up> <left> <down> <right> <x> <y> <radius>    virtual joystick
//   look  <toggle-key> <x> <y> <sensitivity>             mouse-look (camera drag)
#pragma once

#include "keynames.h"
#include "touch.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace idesk {

struct TapBinding {
    KeyCode key{};
    float x{};
    float y{};
};

struct StickBinding {
    KeyCode up{}, left{}, down{}, right{};
    float x{}, y{};
    float radius{}; // fraction of the picture width
};

struct LookBinding {
    KeyCode toggle{};
    float x{}, y{};
    float sensitivity{1.0F};
};

struct KeyMap {
    std::vector<TapBinding> taps;
    std::optional<StickBinding> stick;
    std::optional<LookBinding> look;

    // On failure returns false and describes the first bad line in `error`.
    bool parse(std::string_view text, std::string& error);
    [[nodiscard]] std::string serialize() const;

    // Binds `key` to a tap at (x, y), replacing that key's previous tap.
    void set_tap(KeyCode key, float x, float y);
    // Removes the tap closest to (x, y) within `max_distance`; false if none.
    bool remove_tap_near(float x, float y, float max_distance);
    [[nodiscard]] bool uses(KeyCode key) const noexcept;
};

// Runtime state of a profile: which bound keys are held and which contacts
// they own. Feed it key transitions (not auto-repeat) and raw mouse motion.
class KeyMapper {
public:
    // Contact ids. The mouse pointer itself uses id 0 (owned by the caller).
    static constexpr int StickContact = 1;
    static constexpr int LookContact = 2;
    static constexpr int FirstTapContact = 10;
    // Lift the look finger after this long without mouse motion, so the
    // next motion starts a fresh drag from the anchor.
    static constexpr std::uint64_t LookIdleMs = 120;
    // The stick finger lands on the pad centre first and moves a moment
    // later; games read the direction from that movement.
    static constexpr int StickEngageDelayMs = 16;

    explicit KeyMapper(TouchSink& sink) : sink_(sink) {}

    // Releases everything the previous profile held.
    void set_map(const KeyMap& map);
    // Picture width / height; keeps the stick round and look motion isotropic.
    void set_aspect(float width_over_height);

    // Returns true when the key is bound (the caller should not forward it).
    bool on_key(KeyCode key, bool down);
    // Relative mouse motion in device counts; ignored unless look is active.
    void on_mouse_delta(int dx, int dy, std::uint64_t now_ms);
    void tick(std::uint64_t now_ms);

    [[nodiscard]] bool look_active() const noexcept { return look_active_; }
    void set_look_active(bool active);
    // Lifts every contact owned by the mapper and forgets held keys.
    void release_all();

private:
    void update_stick();
    void lift_look();

    TouchSink& sink_;
    KeyMap map_;
    float aspect_{9.0F / 19.5F};
    std::vector<bool> tap_down_;
    bool stick_keys_[4]{}; // up, left, down, right
    bool stick_down_{};
    float stick_x_{}, stick_y_{};
    bool look_active_{};
    bool look_down_{};
    float look_x_{}, look_y_{};
    std::uint64_t look_last_motion_ms_{};
};

} // namespace idesk
