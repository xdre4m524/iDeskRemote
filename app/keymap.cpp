#include "keymap.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace idesk {
namespace {

// Look: fraction of the picture width travelled per mouse count at sensitivity 1.
constexpr float LookUnitsPerCount = 0.0006F;
// Look: how far the finger may drift from its anchor before it is re-planted.
constexpr float LookRange = 0.18F;
constexpr float EdgeMargin = 0.02F;

std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> tokens;
    std::size_t position = 0;
    while (position < line.size()) {
        while (position < line.size() && (line[position] == ' ' || line[position] == '\t')) ++position;
        const auto start = position;
        while (position < line.size() && line[position] != ' ' && line[position] != '\t') ++position;
        if (position > start) tokens.push_back(line.substr(start, position - start));
    }
    return tokens;
}

bool parse_float(std::string_view token, float minimum, float maximum, float& value) {
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == token.data() + token.size() &&
        std::isfinite(value) && value >= minimum && value <= maximum;
}

float clamp_unit(float value) { return std::clamp(value, EdgeMargin, 1.0F - EdgeMargin); }

} // namespace

bool KeyMap::parse(std::string_view text, std::string& error) {
    KeyMap result;
    int line_number = 0;
    const auto fail = [&](const char* message) {
        error = "line " + std::to_string(line_number) + ": " + message;
        return false;
    };
    while (!text.empty()) {
        ++line_number;
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (const auto comment = line.find('#'); comment != std::string_view::npos)
            line = line.substr(0, comment);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const auto tokens = split(line);
        if (tokens.empty()) continue;

        const auto key_at = [&](std::size_t index) { return key_from_name(tokens[index]); };
        if (tokens[0] == "tap") {
            TapBinding tap;
            if (tokens.size() != 4) return fail("expected: tap <key> <x> <y>");
            if ((tap.key = key_at(1)) == KeyNone) return fail("unknown key name");
            if (!parse_float(tokens[2], 0, 1, tap.x) || !parse_float(tokens[3], 0, 1, tap.y))
                return fail("x and y must be numbers between 0 and 1");
            result.set_tap(tap.key, tap.x, tap.y);
        } else if (tokens[0] == "stick") {
            StickBinding pad;
            if (tokens.size() != 8)
                return fail("expected: stick <up> <left> <down> <right> <x> <y> <radius>");
            pad.up = key_at(1); pad.left = key_at(2);
            pad.down = key_at(3); pad.right = key_at(4);
            if (!pad.up || !pad.left || !pad.down || !pad.right)
                return fail("unknown key name");
            if (!parse_float(tokens[5], 0, 1, pad.x) || !parse_float(tokens[6], 0, 1, pad.y))
                return fail("x and y must be numbers between 0 and 1");
            if (!parse_float(tokens[7], 0.01F, 0.5F, pad.radius))
                return fail("radius must be between 0.01 and 0.5");
            result.stick = pad;
        } else if (tokens[0] == "look") {
            LookBinding aim;
            if (tokens.size() != 5) return fail("expected: look <toggle-key> <x> <y> <sensitivity>");
            if ((aim.toggle = key_at(1)) == KeyNone) return fail("unknown key name");
            if (!parse_float(tokens[2], 0, 1, aim.x) || !parse_float(tokens[3], 0, 1, aim.y))
                return fail("x and y must be numbers between 0 and 1");
            if (!parse_float(tokens[4], 0.05F, 20.0F, aim.sensitivity))
                return fail("sensitivity must be between 0.05 and 20");
            result.look = aim;
        } else {
            return fail("unknown binding type (use tap, stick or look)");
        }
    }
    *this = std::move(result);
    error.clear();
    return true;
}

std::string KeyMap::serialize() const {
    std::string text =
        "# iDeskRemote key map. Coordinates are fractions of the picture (0 0 = top-left).\n"
        "#   tap   <key> <x> <y>\n"
        "#   stick <up> <left> <down> <right> <x> <y> <radius>\n"
        "#   look  <toggle-key> <x> <y> <sensitivity>\n";
    char buffer[160];
    if (stick) {
        std::snprintf(buffer, sizeof(buffer), "stick %s %s %s %s %.4f %.4f %.4f\n",
            key_name(stick->up).c_str(), key_name(stick->left).c_str(),
            key_name(stick->down).c_str(), key_name(stick->right).c_str(),
            stick->x, stick->y, stick->radius);
        text += buffer;
    }
    if (look) {
        std::snprintf(buffer, sizeof(buffer), "look %s %.4f %.4f %.2f\n",
            key_name(look->toggle).c_str(), look->x, look->y, look->sensitivity);
        text += buffer;
    }
    for (const auto& tap : taps) {
        std::snprintf(buffer, sizeof(buffer), "tap %s %.4f %.4f\n",
            key_name(tap.key).c_str(), tap.x, tap.y);
        text += buffer;
    }
    return text;
}

void KeyMap::set_tap(KeyCode key, float x, float y) {
    for (auto& tap : taps) {
        if (tap.key != key) continue;
        tap.x = x;
        tap.y = y;
        return;
    }
    taps.push_back({key, x, y});
}

bool KeyMap::remove_tap_near(float x, float y, float max_distance) {
    auto best = taps.end();
    float best_distance = max_distance;
    for (auto tap = taps.begin(); tap != taps.end(); ++tap) {
        const float distance = std::hypot(tap->x - x, tap->y - y);
        if (distance <= best_distance) {
            best = tap;
            best_distance = distance;
        }
    }
    if (best == taps.end()) return false;
    taps.erase(best);
    return true;
}

bool KeyMap::uses(KeyCode key) const noexcept {
    if (look && look->toggle == key) return true;
    if (stick && (stick->up == key || stick->left == key || stick->down == key || stick->right == key))
        return true;
    return std::any_of(taps.begin(), taps.end(), [key](const TapBinding& tap) { return tap.key == key; });
}

void KeyMapper::set_map(const KeyMap& map) {
    release_all();
    look_active_ = false;
    map_ = map;
    tap_down_.assign(map_.taps.size(), false);
}

void KeyMapper::set_aspect(float width_over_height) {
    if (std::isfinite(width_over_height) && width_over_height > 0.05F && width_over_height < 20.0F)
        aspect_ = width_over_height;
}

bool KeyMapper::on_key(KeyCode key, bool down) {
    bool bound = false;
    if (map_.look && map_.look->toggle == key) {
        if (down) set_look_active(!look_active_);
        return true;
    }
    if (map_.stick) {
        const KeyCode keys[4]{map_.stick->up, map_.stick->left, map_.stick->down, map_.stick->right};
        bool changed = false;
        for (int index = 0; index < 4; ++index) {
            if (keys[index] != key) continue;
            bound = true;
            changed |= stick_keys_[index] != down;
            stick_keys_[index] = down;
        }
        if (changed) update_stick();
    }
    for (std::size_t index = 0; index < map_.taps.size(); ++index) {
        const auto& tap = map_.taps[index];
        if (tap.key != key) continue;
        bound = true;
        if (tap_down_[index] == down) continue;
        tap_down_[index] = down;
        sink_.touch({FirstTapContact + static_cast<int>(index),
            down ? TouchAction::Down : TouchAction::Up, tap.x, tap.y});
    }
    return bound;
}

void KeyMapper::update_stick() {
    const auto& stick = *map_.stick;
    const float dx = static_cast<float>(stick_keys_[3]) - static_cast<float>(stick_keys_[1]);
    const float dy = static_cast<float>(stick_keys_[2]) - static_cast<float>(stick_keys_[0]);
    if (dx == 0 && dy == 0) {
        if (stick_down_) sink_.touch({StickContact, TouchAction::Up, stick_x_, stick_y_});
        stick_down_ = false;
        return;
    }
    const float length = std::hypot(dx, dy);
    // Radius is a fraction of the width; scale Y by the aspect so the pad is round.
    stick_x_ = clamp_unit(stick.x + stick.radius * dx / length);
    stick_y_ = clamp_unit(stick.y + stick.radius * dy / length * aspect_);
    if (!stick_down_) {
        stick_down_ = true;
        sink_.touch({StickContact, TouchAction::Down, stick.x, stick.y});
        sink_.touch({StickContact, TouchAction::Move, stick_x_, stick_y_}, StickEngageDelayMs);
    } else {
        sink_.touch({StickContact, TouchAction::Move, stick_x_, stick_y_});
    }
}

void KeyMapper::on_mouse_delta(int dx, int dy, std::uint64_t now_ms) {
    if (!look_active_ || !map_.look || (dx == 0 && dy == 0)) return;
    const auto& look = *map_.look;
    const float step = LookUnitsPerCount * look.sensitivity;
    const float move_x = static_cast<float>(dx) * step;
    const float move_y = static_cast<float>(dy) * step * aspect_;
    look_last_motion_ms_ = now_ms;

    const auto outside = [&](float x, float y) {
        return std::abs(x - look.x) > LookRange || std::abs(y - look.y) > LookRange * aspect_ ||
            x < EdgeMargin || x > 1 - EdgeMargin || y < EdgeMargin || y > 1 - EdgeMargin;
    };
    if (look_down_ && outside(look_x_ + move_x, look_y_ + move_y)) lift_look();
    if (!look_down_) {
        look_down_ = true;
        look_x_ = look.x;
        look_y_ = look.y;
        sink_.touch({LookContact, TouchAction::Down, look_x_, look_y_});
    }
    look_x_ = clamp_unit(look_x_ + move_x);
    look_y_ = clamp_unit(look_y_ + move_y);
    sink_.touch({LookContact, TouchAction::Move, look_x_, look_y_});
}

void KeyMapper::tick(std::uint64_t now_ms) {
    if (look_down_ && now_ms - look_last_motion_ms_ >= LookIdleMs) lift_look();
}

void KeyMapper::lift_look() {
    if (look_down_) sink_.touch({LookContact, TouchAction::Up, look_x_, look_y_});
    look_down_ = false;
}

void KeyMapper::set_look_active(bool active) {
    if (active && !map_.look) return;
    if (!active) lift_look();
    look_active_ = active;
}

void KeyMapper::release_all() {
    for (std::size_t index = 0; index < tap_down_.size(); ++index) {
        if (!tap_down_[index]) continue;
        tap_down_[index] = false;
        sink_.touch({FirstTapContact + static_cast<int>(index), TouchAction::Up,
            map_.taps[index].x, map_.taps[index].y});
    }
    std::fill(std::begin(stick_keys_), std::end(stick_keys_), false);
    if (stick_down_) sink_.touch({StickContact, TouchAction::Up, stick_x_, stick_y_});
    stick_down_ = false;
    lift_look();
}

} // namespace idesk
