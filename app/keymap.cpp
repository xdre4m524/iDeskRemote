#include "keymap.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace idesk {
namespace {

// Look: fraction of the picture width travelled per mouse count at sensitivity 1.
constexpr float LookUnitsPerCount = 0.0006F;
constexpr float DefaultLookRange = 0.22F;
constexpr float DefaultSprintBoost = 1.8F;
constexpr float DefaultAimReach = 0.25F;
constexpr float DefaultTurboRate = 10.0F;
constexpr float DefaultSwipeMs = 120.0F;
// Aim: a cursor this close to the origin means "no direction" (an untargeted cast).
constexpr float AimDeadZone = 0.02F;
constexpr float EdgeMargin = 0.02F;

constexpr std::string_view ModeNames[]{"hold", "toggle", "turbo", "click"};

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

bool is_none(std::string_view token) {
    return token.size() == 4 && (token[0] == 'N' || token[0] == 'n') && (token[1] == 'O' || token[1] == 'o') &&
        (token[2] == 'N' || token[2] == 'n') && (token[3] == 'E' || token[3] == 'e');
}

// "None" is a valid key (not assigned yet); any other unknown name is an error.
bool parse_key(std::string_view token, KeyCode& key) {
    if (is_none(token)) {
        key = KeyNone;
        return true;
    }
    key = key_from_name(token);
    return key != KeyNone;
}

std::string name_of(KeyCode key) { return key == KeyNone ? "None" : key_name(key); }

float clamp_unit(float value) { return std::clamp(value, EdgeMargin, 1.0F - EdgeMargin); }

} // namespace

Binding make_binding(BindingType type, float x, float y, TapMode mode) {
    Binding binding;
    binding.type = type;
    binding.x = x;
    binding.y = y;
    switch (type) {
    case BindingType::Tap:
        binding.mode = mode;
        if (mode == TapMode::Turbo) binding.value = DefaultTurboRate;
        break;
    case BindingType::Stick:
        binding.dir[0] = key_from_name("W");
        binding.dir[1] = key_from_name("A");
        binding.dir[2] = key_from_name("S");
        binding.dir[3] = key_from_name("D");
        binding.extra = key_from_name("LShift");
        binding.radius = 0.05F;
        binding.value = DefaultSprintBoost;
        break;
    case BindingType::Look:
        binding.key = key_from_name("Backtick");
        binding.extra = key_from_name("LAlt");
        binding.radius = DefaultLookRange;
        binding.value = 1.0F;
        break;
    case BindingType::Aim:
        binding.radius = 0.045F;
        binding.value = DefaultAimReach;
        break;
    case BindingType::Cancel:
        break;
    case BindingType::Swipe:
        binding.x2 = x;
        binding.y2 = std::clamp(y - 0.18F, 0.0F, 1.0F);
        binding.value = DefaultSwipeMs;
        break;
    }
    return binding;
}

bool has_slot(BindingType type, int slot) noexcept {
    switch (type) {
    case BindingType::Stick: return slot >= SlotUp && slot <= SlotExtra;
    case BindingType::Look: return slot == SlotKey || slot == SlotExtra;
    default: return slot == SlotKey;
    }
}

KeyCode& slot_key(Binding& binding, int slot) noexcept {
    if (slot >= SlotUp && slot < SlotExtra) return binding.dir[slot - SlotUp];
    return slot == SlotExtra ? binding.extra : binding.key;
}

KeyCode slot_key(const Binding& binding, int slot) noexcept {
    if (slot >= SlotUp && slot < SlotExtra) return binding.dir[slot - SlotUp];
    return slot == SlotExtra ? binding.extra : binding.key;
}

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
        auto tokens = split(line);
        if (tokens.empty()) continue;

        // Trailing name=value options.
        std::vector<std::pair<std::string_view, std::string_view>> options;
        while (tokens.size() > 1) {
            const auto equals = tokens.back().find('=');
            if (equals == std::string_view::npos) break;
            options.emplace_back(tokens.back().substr(0, equals), tokens.back().substr(equals + 1));
            tokens.pop_back();
        }
        const auto position = [&](std::size_t index, float& x, float& y) {
            return parse_float(tokens[index], 0, 1, x) && parse_float(tokens[index + 1], 0, 1, y);
        };
        static constexpr char BadPosition[] = "x and y must be numbers between 0 and 1";
        static constexpr char BadKey[] = "unknown key name";

        if (tokens[0] == "origin") {
            if (tokens.size() != 3 || !options.empty()) return fail("expected: origin <x> <y>");
            if (!position(1, result.origin_x, result.origin_y)) return fail(BadPosition);
            continue;
        }

        Binding binding;
        if (tokens[0] == "tap") {
            binding = make_binding(BindingType::Tap, 0, 0);
            if (tokens.size() != 4) return fail("expected: tap <key> <x> <y> [mode=...] [rate=...]");
            if (!parse_key(tokens[1], binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
        } else if (tokens[0] == "stick") {
            binding = make_binding(BindingType::Stick, 0, 0);
            binding.extra = KeyNone;
            if (tokens.size() != 8)
                return fail("expected: stick <up> <left> <down> <right> <x> <y> <radius> [sprint=...] [boost=...]");
            for (int index = 0; index < 4; ++index)
                if (!parse_key(tokens[static_cast<std::size_t>(index) + 1], binding.dir[index])) return fail(BadKey);
            if (!position(5, binding.x, binding.y)) return fail(BadPosition);
            if (!parse_float(tokens[7], 0.01F, 0.5F, binding.radius))
                return fail("radius must be between 0.01 and 0.5");
        } else if (tokens[0] == "look") {
            binding = make_binding(BindingType::Look, 0, 0);
            binding.extra = KeyNone;
            if (tokens.size() != 5)
                return fail("expected: look <toggle-key> <x> <y> <sensitivity> [range=...] [free=...]");
            if (!parse_key(tokens[1], binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
            if (!parse_float(tokens[4], 0.05F, 20.0F, binding.value))
                return fail("sensitivity must be between 0.05 and 20");
        } else if (tokens[0] == "aim") {
            binding = make_binding(BindingType::Aim, 0, 0);
            if (tokens.size() != 5) return fail("expected: aim <key> <x> <y> <radius> [reach=...]");
            if (!parse_key(tokens[1], binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
            if (!parse_float(tokens[4], 0.01F, 0.5F, binding.radius))
                return fail("radius must be between 0.01 and 0.5");
        } else if (tokens[0] == "cancel") {
            binding = make_binding(BindingType::Cancel, 0, 0);
            if (tokens.size() != 4) return fail("expected: cancel <key> <x> <y>");
            if (!parse_key(tokens[1], binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
        } else if (tokens[0] == "swipe") {
            binding = make_binding(BindingType::Swipe, 0, 0);
            if (tokens.size() != 7) return fail("expected: swipe <key> <x1> <y1> <x2> <y2> <milliseconds>");
            if (!parse_key(tokens[1], binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y) || !position(4, binding.x2, binding.y2)) return fail(BadPosition);
            if (!parse_float(tokens[6], 20.0F, 2000.0F, binding.value))
                return fail("duration must be between 20 and 2000 milliseconds");
        } else {
            return fail("unknown binding type (use tap, stick, look, aim, cancel, swipe or origin)");
        }

        for (const auto& [name, value] : options) {
            const auto type = binding.type;
            if (type == BindingType::Tap && name == "mode") {
                const auto found = std::find(std::begin(ModeNames), std::end(ModeNames), value);
                if (found == std::end(ModeNames)) return fail("mode must be hold, toggle, turbo or click");
                binding.mode = static_cast<TapMode>(found - std::begin(ModeNames));
                if (binding.mode == TapMode::Turbo && binding.value == 0) binding.value = DefaultTurboRate;
            } else if (type == BindingType::Tap && name == "rate") {
                if (!parse_float(value, 1.0F, 30.0F, binding.value)) return fail("rate must be between 1 and 30");
            } else if (type == BindingType::Stick && name == "sprint") {
                if (!parse_key(value, binding.extra)) return fail(BadKey);
            } else if (type == BindingType::Stick && name == "boost") {
                if (!parse_float(value, 1.0F, 4.0F, binding.value)) return fail("boost must be between 1 and 4");
            } else if (type == BindingType::Look && name == "range") {
                if (!parse_float(value, 0.05F, 0.5F, binding.radius)) return fail("range must be between 0.05 and 0.5");
            } else if (type == BindingType::Look && name == "free") {
                if (!parse_key(value, binding.extra)) return fail(BadKey);
            } else if (type == BindingType::Aim && name == "reach") {
                if (!parse_float(value, 0.05F, 1.0F, binding.value)) return fail("reach must be between 0.05 and 1");
            } else {
                return fail("unknown option for this binding type");
            }
        }
        result.add(binding);
    }
    *this = std::move(result);
    error.clear();
    return true;
}

std::string KeyMap::serialize() const {
    std::string text =
        "# iDeskRemote key map. Coordinates are fractions of the picture (0 0 = top-left);\n"
        "# sizes are fractions of its width. Edit it in the app (F2) or by hand.\n"
        "#   tap    <key> <x> <y> [mode=hold|toggle|turbo|click] [rate=<per second>]\n"
        "#   stick  <up> <left> <down> <right> <x> <y> <radius> [sprint=<key>] [boost=<factor>]\n"
        "#   look   <toggle-key> <x> <y> <sensitivity> [range=<size>] [free=<key>]\n"
        "#   aim    <key> <x> <y> <radius> [reach=<size>]\n"
        "#   cancel <key> <x> <y>\n"
        "#   swipe  <key> <x1> <y1> <x2> <y2> <milliseconds>\n"
        "#   origin <x> <y>\n";
    char buffer[240];
    const auto add = [&](int length) { text.append(buffer, static_cast<std::size_t>(std::max(0, length))); };
    if (origin_x != 0.5F || origin_y != 0.5F || count(BindingType::Aim) > 0)
        add(std::snprintf(buffer, sizeof(buffer), "origin %.4f %.4f\n", origin_x, origin_y));
    for (const auto& item : items) {
        switch (item.type) {
        case BindingType::Tap:
            add(std::snprintf(buffer, sizeof(buffer), "tap %s %.4f %.4f", name_of(item.key).c_str(), item.x, item.y));
            if (item.mode != TapMode::Hold)
                add(std::snprintf(buffer, sizeof(buffer), " mode=%s",
                    std::string(ModeNames[static_cast<int>(item.mode)]).c_str()));
            if (item.mode == TapMode::Turbo) add(std::snprintf(buffer, sizeof(buffer), " rate=%.0f", item.value));
            break;
        case BindingType::Stick:
            add(std::snprintf(buffer, sizeof(buffer), "stick %s %s %s %s %.4f %.4f %.4f",
                name_of(item.dir[0]).c_str(), name_of(item.dir[1]).c_str(), name_of(item.dir[2]).c_str(),
                name_of(item.dir[3]).c_str(), item.x, item.y, item.radius));
            if (item.extra != KeyNone)
                add(std::snprintf(buffer, sizeof(buffer), " sprint=%s boost=%.2f", name_of(item.extra).c_str(),
                    item.value));
            break;
        case BindingType::Look:
            add(std::snprintf(buffer, sizeof(buffer), "look %s %.4f %.4f %.2f range=%.3f",
                name_of(item.key).c_str(), item.x, item.y, item.value, item.radius));
            if (item.extra != KeyNone)
                add(std::snprintf(buffer, sizeof(buffer), " free=%s", name_of(item.extra).c_str()));
            break;
        case BindingType::Aim:
            add(std::snprintf(buffer, sizeof(buffer), "aim %s %.4f %.4f %.4f reach=%.3f",
                name_of(item.key).c_str(), item.x, item.y, item.radius, item.value));
            break;
        case BindingType::Cancel:
            add(std::snprintf(buffer, sizeof(buffer), "cancel %s %.4f %.4f", name_of(item.key).c_str(), item.x, item.y));
            break;
        case BindingType::Swipe:
            add(std::snprintf(buffer, sizeof(buffer), "swipe %s %.4f %.4f %.4f %.4f %.0f",
                name_of(item.key).c_str(), item.x, item.y, item.x2, item.y2, item.value));
            break;
        }
        text += '\n';
    }
    return text;
}

int KeyMap::add(const Binding& binding) {
    if (binding.type == BindingType::Stick || binding.type == BindingType::Look) {
        if (const int existing = find(binding.type); existing >= 0) {
            items[static_cast<std::size_t>(existing)] = binding;
            return existing;
        }
    }
    items.push_back(binding);
    return static_cast<int>(items.size()) - 1;
}

int KeyMap::find(BindingType type) const noexcept {
    for (std::size_t index = 0; index < items.size(); ++index)
        if (items[index].type == type) return static_cast<int>(index);
    return -1;
}

int KeyMap::count(BindingType type) const noexcept {
    return static_cast<int>(std::count_if(items.begin(), items.end(),
        [type](const Binding& item) { return item.type == type; }));
}

bool KeyMap::uses(KeyCode key) const noexcept {
    if (key == KeyNone) return false;
    for (const auto& item : items)
        for (int slot = SlotKey; slot <= SlotExtra; ++slot)
            if (has_slot(item.type, slot) && slot_key(item, slot) == key) return true;
    return false;
}

// ------------------------------------------------------------------ mapper

void KeyMapper::set_map(const KeyMap& map) {
    release_all();
    look_on_ = false;
    look_freed_ = false;
    map_ = map;
    states_.assign(map_.items.size(), State{});
    stick_index_ = map_.find(BindingType::Stick);
    look_index_ = map_.find(BindingType::Look);
}

void KeyMapper::set_aspect(float width_over_height) {
    if (std::isfinite(width_over_height) && width_over_height > 0.05F && width_over_height < 20.0F)
        aspect_ = width_over_height;
}

void KeyMapper::press(std::size_t index, float x, float y) {
    auto& state = states_[index];
    if (state.down) return;
    state.down = true;
    state.x = x;
    state.y = y;
    sink_.touch({contact(index), TouchAction::Down, x, y});
}

void KeyMapper::lift(std::size_t index, bool precise) {
    auto& state = states_[index];
    if (!state.down) return;
    state.down = false;
    sink_.touch({contact(index), TouchAction::Up, state.x, state.y, precise});
}

bool KeyMapper::on_key(KeyCode key, bool down, std::uint64_t now_ms) {
    if (key == KeyNone) return false;
    bool bound = false;
    for (std::size_t index = 0; index < map_.items.size(); ++index) {
        const auto& item = map_.items[index];
        if (item.type == BindingType::Look) {
            if (item.key == key) {
                bound = true;
                if (down && !states_[index].key) set_look_active(!look_on_);
                states_[index].key = down;
            }
            if (item.extra == key) {
                bound = true;
                if (look_freed_ != down) {
                    look_freed_ = down;
                    if (down) lift_look();
                }
            }
        } else if (item.type == BindingType::Stick) {
            bool changed = false;
            for (int direction = 0; direction < 4; ++direction) {
                if (item.dir[direction] != key) continue;
                bound = true;
                changed |= stick_keys_[direction] != down;
                stick_keys_[direction] = down;
            }
            if (item.extra == key) {
                bound = true;
                changed |= sprint_ != down;
                sprint_ = down;
            }
            if (changed) update_stick();
        } else if (item.key == key) {
            bound = true;
            if (states_[index].key != down) {
                states_[index].key = down;
                key_changed(index, down, now_ms);
            }
        }
    }
    return bound;
}

void KeyMapper::key_changed(std::size_t index, bool down, std::uint64_t now_ms) {
    const auto& item = map_.items[index];
    auto& state = states_[index];
    switch (item.type) {
    case BindingType::Tap:
        switch (item.mode) {
        case TapMode::Hold:
            if (down) press(index, item.x, item.y);
            else lift(index);
            break;
        case TapMode::Toggle:
            if (!down) break;
            if (state.down) lift(index);
            else press(index, item.x, item.y);
            break;
        case TapMode::Click:
            if (down && !state.down) {
                press(index, item.x, item.y);
                state.since = now_ms;
            }
            break; // tick() lifts it
        case TapMode::Turbo:
            if (down) {
                press(index, item.x, item.y);
                state.since = now_ms;
            } else {
                lift(index);
            }
            break;
        }
        break;

    case BindingType::Aim:
        if (down) {
            state.spent = false;
            press(index, item.x, item.y);
            aim_towards_cursor(index, true);
        } else {
            // Releasing casts the skill where the finger was dragged to.
            if (!state.spent) lift(index, true);
            state.spent = false;
        }
        break;

    case BindingType::Cancel: {
        if (!down) {
            lift(index);
            break;
        }
        bool cancelled = false;
        for (std::size_t other = 0; other < map_.items.size(); ++other) {
            if (map_.items[other].type != BindingType::Aim || !states_[other].down) continue;
            auto& aimed = states_[other];
            aimed.x = item.x;
            aimed.y = item.y;
            aimed.spent = true;
            sink_.touch({contact(other), TouchAction::Move, item.x, item.y, true});
            lift(other, true);
            cancelled = true;
        }
        // With nothing being aimed it is simply a button at that spot.
        if (!cancelled) press(index, item.x, item.y);
        break;
    }

    case BindingType::Swipe:
        if (down && !state.down) {
            press(index, item.x, item.y);
            state.since = now_ms;
        }
        break; // tick() moves and lifts it

    default:
        break;
    }
}

void KeyMapper::aim_towards_cursor(std::size_t index, bool first) {
    const auto& item = map_.items[index];
    auto& state = states_[index];
    if (!state.down || state.spent) return;
    float x = item.x, y = item.y;
    if (cursor_known_) {
        // Work in units of the picture width so directions are true on screen.
        const float dx = cursor_x_ - map_.origin_x;
        const float dy = (cursor_y_ - map_.origin_y) / aspect_;
        const float distance = std::hypot(dx, dy);
        if (distance >= AimDeadZone) {
            const float reach = item.value > 0 ? item.value : DefaultAimReach;
            const float pull = item.radius * std::min(1.0F, distance / reach);
            x = clamp_unit(item.x + pull * dx / distance);
            y = clamp_unit(item.y + pull * dy / distance * aspect_);
        }
    }
    if (!first && x == state.x && y == state.y) return;
    state.x = x;
    state.y = y;
    sink_.touch({contact(index), TouchAction::Move, x, y, true}, first ? EngageDelayMs : 0);
}

void KeyMapper::on_cursor(float x, float y) {
    cursor_known_ = true;
    cursor_x_ = x;
    cursor_y_ = y;
    for (std::size_t index = 0; index < map_.items.size(); ++index)
        if (map_.items[index].type == BindingType::Aim) aim_towards_cursor(index, false);
}

void KeyMapper::update_stick() {
    if (stick_index_ < 0) return;
    const auto& stick = map_.items[static_cast<std::size_t>(stick_index_)];
    const float dx = static_cast<float>(stick_keys_[3]) - static_cast<float>(stick_keys_[1]);
    const float dy = static_cast<float>(stick_keys_[2]) - static_cast<float>(stick_keys_[0]);
    if (dx == 0 && dy == 0) {
        if (stick_down_) sink_.touch({StickContact, TouchAction::Up, stick_x_, stick_y_});
        stick_down_ = false;
        return;
    }
    const float length = std::hypot(dx, dy);
    const float reach = stick.radius * (sprint_ ? std::max(1.0F, stick.value) : 1.0F);
    // Radius is a fraction of the width; scale Y by the aspect so the pad is round.
    stick_x_ = clamp_unit(stick.x + reach * dx / length);
    stick_y_ = clamp_unit(stick.y + reach * dy / length * aspect_);
    if (!stick_down_) {
        stick_down_ = true;
        sink_.touch({StickContact, TouchAction::Down, stick.x, stick.y});
        sink_.touch({StickContact, TouchAction::Move, stick_x_, stick_y_}, EngageDelayMs);
    } else {
        sink_.touch({StickContact, TouchAction::Move, stick_x_, stick_y_});
    }
}

void KeyMapper::on_mouse_delta(int dx, int dy, std::uint64_t now_ms) {
    if (!look_active() || look_index_ < 0 || (dx == 0 && dy == 0)) return;
    const auto& look = map_.items[static_cast<std::size_t>(look_index_)];
    const float step = LookUnitsPerCount * look.value;
    const float range = look.radius > 0 ? look.radius : DefaultLookRange;
    // One motion never spans more than the area, however hard the mouse is flicked.
    const float move_x = std::clamp(static_cast<float>(dx) * step, -range, range);
    const float move_y = std::clamp(static_cast<float>(dy) * step, -range, range) * aspect_;
    look_last_motion_ms_ = now_ms;

    const auto outside = [&](float x, float y) {
        return std::abs(x - look.x) > range || std::abs(y - look.y) > range * aspect_ ||
            x < EdgeMargin || x > 1 - EdgeMargin || y < EdgeMargin || y > 1 - EdgeMargin;
    };
    if (look_down_ && outside(look_x_ + move_x, look_y_ + move_y)) {
        // The finger has run out of room. The other look finger takes over
        // from the anchor at once, so the camera keeps turning while this
        // one lifts (both go out in the same report).
        lift_look();
        look_slot_ ^= 1;
    }
    if (!look_down_) {
        look_down_ = true;
        look_x_ = look.x;
        look_y_ = look.y;
        sink_.touch({LookContact + look_slot_, TouchAction::Down, look_x_, look_y_});
    }
    look_x_ = clamp_unit(look_x_ + move_x);
    look_y_ = clamp_unit(look_y_ + move_y);
    sink_.touch({LookContact + look_slot_, TouchAction::Move, look_x_, look_y_});
}

void KeyMapper::tick(std::uint64_t now_ms) {
    if (look_down_ && now_ms - look_last_motion_ms_ >= LookIdleMs) lift_look();
    for (std::size_t index = 0; index < map_.items.size(); ++index) {
        const auto& item = map_.items[index];
        auto& state = states_[index];
        if (item.type == BindingType::Tap && item.mode == TapMode::Click) {
            if (state.down && now_ms - state.since >= ClickMs) lift(index);
        } else if (item.type == BindingType::Tap && item.mode == TapMode::Turbo) {
            if (!state.key) continue;
            const float rate = std::clamp(item.value > 0 ? item.value : DefaultTurboRate, 1.0F, 30.0F);
            const auto half = static_cast<std::uint64_t>(500.0F / rate);
            if (now_ms - state.since < half) continue;
            state.since = now_ms;
            if (state.down) lift(index);
            else press(index, item.x, item.y);
        } else if (item.type == BindingType::Swipe && state.down) {
            const float duration = std::max(20.0F, item.value);
            const float progress = std::min(1.0F, static_cast<float>(now_ms - state.since) / duration);
            state.x = item.x + (item.x2 - item.x) * progress;
            state.y = item.y + (item.y2 - item.y) * progress;
            sink_.touch({contact(index), TouchAction::Move, state.x, state.y, true});
            if (progress >= 1.0F) lift(index, true);
        }
    }
}

void KeyMapper::lift_look() {
    if (look_down_) sink_.touch({LookContact + look_slot_, TouchAction::Up, look_x_, look_y_});
    look_down_ = false;
}

void KeyMapper::set_look_active(bool active) {
    if (active && look_index_ < 0) return;
    if (!active) lift_look();
    look_on_ = active;
}

void KeyMapper::release_all() {
    for (std::size_t index = 0; index < states_.size(); ++index) {
        lift(index);
        states_[index] = State{};
    }
    std::fill(std::begin(stick_keys_), std::end(stick_keys_), false);
    sprint_ = false;
    if (stick_down_) sink_.touch({StickContact, TouchAction::Up, stick_x_, stick_y_});
    stick_down_ = false;
    look_freed_ = false;
    lift_look();
}

} // namespace idesk
