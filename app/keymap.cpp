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
constexpr float DefaultAdsFactor = 0.6F;
// Aim: a cursor this close to the origin means "no direction" (an untargeted cast).
constexpr float AimDeadZone = 0.02F;
// Cursor-following stick: closer than this to the origin, the stick rests.
constexpr float FollowDeadZone = 0.03F;
// A dragged tap (fire button) may wander this far from its button before
// further motion goes to the look finger instead.
constexpr float DragRange = 0.12F;
constexpr float EdgeMargin = 0.02F;
constexpr float DefaultMacroMs = 120.0F;
constexpr float PinchMs = 140.0F;
// Pinch: the fingers start (or end) this fraction of the radius from the centre.
constexpr float PinchInner = 0.3F;
constexpr int PinchSecondContact = 1000; // added to the binding's contact id for its second finger
// Gamepad: a stick closer to rest than this is at rest; the remainder is rescaled to 0..1.
constexpr float PadDeadZone = 0.2F;
// Gamepad look: a stick held fully over turns like this many mouse counts per millisecond.
constexpr float PadLookCountsPerMs = 1.4F;

constexpr std::string_view ModeNames[]{"hold", "toggle", "turbo", "click"};
constexpr std::string_view PressNames[]{"normal", "double", "long", "short"};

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

// "LCtrl+1": the part before the plus must be held when the part after is pressed.
bool parse_combo(std::string_view token, KeyCode& mod, KeyCode& key) {
    mod = KeyNone;
    const auto plus = token.find('+');
    if (plus == std::string_view::npos) return parse_key(token, key);
    mod = key_from_name(token.substr(0, plus));
    return mod != KeyNone && parse_key(token.substr(plus + 1), key) && key != KeyNone;
}

std::string name_of(KeyCode key) { return key == KeyNone ? "None" : key_name(key); }

std::string combo_name(const Binding& item) {
    return item.mod == KeyNone || item.key == KeyNone ? name_of(item.key)
                                                     : key_name(item.mod) + "+" + key_name(item.key);
}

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
        binding.value3 = DefaultAdsFactor;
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
    case BindingType::Scene:
        binding.value = 2.0F;
        break;
    case BindingType::Macro:
        binding.value = DefaultMacroMs;
        binding.path = {std::clamp(x + 0.06F, 0.0F, 1.0F), y};
        break;
    case BindingType::Pinch:
        binding.key = WheelUp;
        binding.extra = WheelDown;
        binding.radius = 0.08F;
        break;
    case BindingType::Chat:
        binding.key = key_from_name("Enter");
        break;
    }
    return binding;
}

bool has_slot(BindingType type, int slot) noexcept {
    switch (type) {
    case BindingType::Stick: return slot >= SlotUp && slot <= SlotAlt;
    case BindingType::Look: return slot == SlotKey || slot == SlotExtra || slot == SlotAlt;
    case BindingType::Pinch: return slot == SlotKey || slot == SlotExtra;
    default: return slot == SlotKey;
    }
}

KeyCode& slot_key(Binding& binding, int slot) noexcept {
    if (slot >= SlotUp && slot < SlotExtra) return binding.dir[slot - SlotUp];
    return slot == SlotExtra ? binding.extra : slot == SlotAlt ? binding.alt : binding.key;
}

KeyCode slot_key(const Binding& binding, int slot) noexcept {
    if (slot >= SlotUp && slot < SlotExtra) return binding.dir[slot - SlotUp];
    return slot == SlotExtra ? binding.extra : slot == SlotAlt ? binding.alt : binding.key;
}

bool takes_press_style(BindingType type) noexcept {
    return type != BindingType::Stick && type != BindingType::Look && type != BindingType::Pinch;
}

bool live_in(const Binding& binding, int layer) noexcept {
    return binding.layer == 0 || binding.layer == layer;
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
        if (tokens[0] == "aspect") {
            if (tokens.size() != 2 || !options.empty() || !parse_float(tokens[1], 0.2F, 5.0F, result.aspect))
                return fail("expected: aspect <width/height>, between 0.2 and 5");
            continue;
        }

        Binding binding;
        if (tokens[0] == "tap") {
            binding = make_binding(BindingType::Tap, 0, 0);
            if (tokens.size() != 4) return fail("expected: tap <key> <x> <y> [mode=...] [rate=...] [drag=1]");
            if (!parse_combo(tokens[1], binding.mod, binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
        } else if (tokens[0] == "stick") {
            binding = make_binding(BindingType::Stick, 0, 0);
            binding.extra = KeyNone;
            if (tokens.size() != 8)
                return fail("expected: stick <up> <left> <down> <right> <x> <y> <radius> [sprint=...] [boost=...] [mouse=...]");
            for (int index = 0; index < 4; ++index)
                if (!parse_key(tokens[static_cast<std::size_t>(index) + 1], binding.dir[index])) return fail(BadKey);
            if (!position(5, binding.x, binding.y)) return fail(BadPosition);
            if (!parse_float(tokens[7], 0.01F, 0.5F, binding.radius))
                return fail("radius must be between 0.01 and 0.5");
        } else if (tokens[0] == "look") {
            binding = make_binding(BindingType::Look, 0, 0);
            binding.extra = KeyNone;
            if (tokens.size() != 5)
                return fail("expected: look <toggle-key> <x> <y> <sensitivity> [range=...] [free=...] [ads=...]");
            if (!parse_key(tokens[1], binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
            if (!parse_float(tokens[4], 0.05F, 20.0F, binding.value))
                return fail("sensitivity must be between 0.05 and 20");
        } else if (tokens[0] == "aim") {
            binding = make_binding(BindingType::Aim, 0, 0);
            if (tokens.size() != 5) return fail("expected: aim <key> <x> <y> <radius> [reach=...] [cast=...]");
            if (!parse_combo(tokens[1], binding.mod, binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
            if (!parse_float(tokens[4], 0.01F, 0.5F, binding.radius))
                return fail("radius must be between 0.01 and 0.5");
        } else if (tokens[0] == "cancel") {
            binding = make_binding(BindingType::Cancel, 0, 0);
            if (tokens.size() != 4) return fail("expected: cancel <key> <x> <y>");
            if (!parse_combo(tokens[1], binding.mod, binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
        } else if (tokens[0] == "swipe") {
            binding = make_binding(BindingType::Swipe, 0, 0);
            if (tokens.size() != 7) return fail("expected: swipe <key> <x1> <y1> <x2> <y2> <milliseconds>");
            if (!parse_combo(tokens[1], binding.mod, binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y) || !position(4, binding.x2, binding.y2)) return fail(BadPosition);
            if (!parse_float(tokens[6], 20.0F, 2000.0F, binding.value))
                return fail("duration must be between 20 and 2000 milliseconds");
        } else if (tokens[0] == "scene") {
            binding = make_binding(BindingType::Scene, 0, 0);
            if (tokens.size() != 5) return fail("expected: scene <key> <x> <y> <layer> [mode=hold|toggle]");
            if (!parse_combo(tokens[1], binding.mod, binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
            if (!parse_float(tokens[4], 2.0F, static_cast<float>(LayerCount), binding.value) ||
                binding.value != std::floor(binding.value))
                return fail("a scene switches to layer 2, 3 or 4");
        } else if (tokens[0] == "macro") {
            binding = make_binding(BindingType::Macro, 0, 0);
            binding.path.clear();
            if (tokens.size() < 5 || tokens.size() % 2 == 0 || tokens.size() > 3 + 2 * 12)
                return fail("expected: macro <key> <milliseconds> <x1> <y1> [<x2> <y2> ...] (up to 12 points)");
            if (!parse_combo(tokens[1], binding.mod, binding.key)) return fail(BadKey);
            if (!parse_float(tokens[2], 30.0F, 2000.0F, binding.value))
                return fail("the step time must be between 30 and 2000 milliseconds");
            if (!position(3, binding.x, binding.y)) return fail(BadPosition);
            for (std::size_t index = 5; index + 1 < tokens.size(); index += 2) {
                float x = 0, y = 0;
                if (!position(index, x, y)) return fail(BadPosition);
                binding.path.push_back(x);
                binding.path.push_back(y);
            }
        } else if (tokens[0] == "pinch") {
            binding = make_binding(BindingType::Pinch, 0, 0);
            if (tokens.size() != 6) return fail("expected: pinch <in-key> <out-key> <x> <y> <radius>");
            if (!parse_key(tokens[1], binding.key) || !parse_key(tokens[2], binding.extra)) return fail(BadKey);
            if (!position(3, binding.x, binding.y)) return fail(BadPosition);
            if (!parse_float(tokens[5], 0.03F, 0.45F, binding.radius))
                return fail("radius must be between 0.03 and 0.45");
        } else if (tokens[0] == "chat") {
            binding = make_binding(BindingType::Chat, 0, 0);
            if (tokens.size() != 4) return fail("expected: chat <key> <x> <y>");
            if (!parse_combo(tokens[1], binding.mod, binding.key)) return fail(BadKey);
            if (!position(2, binding.x, binding.y)) return fail(BadPosition);
        } else {
            return fail("unknown binding type (use tap, stick, look, aim, cancel, swipe, scene, macro, pinch, "
                        "chat, origin or aspect)");
        }

        for (const auto& [name, value] : options) {
            const auto type = binding.type;
            float number = 0;
            if (name == "layer") {
                if (!parse_float(value, 1.0F, static_cast<float>(LayerCount), number) || number != std::floor(number))
                    return fail("layer must be 1, 2, 3 or 4");
                binding.layer = static_cast<int>(number);
            } else if (name == "name") {
                binding.name.assign(value);
                std::replace(binding.name.begin(), binding.name.end(), '_', ' ');
            } else if (name == "press" && takes_press_style(type)) {
                const auto found = std::find(std::begin(PressNames), std::end(PressNames), value);
                if (found == std::end(PressNames)) return fail("press must be normal, double, long or short");
                binding.press = static_cast<PressStyle>(found - std::begin(PressNames));
            } else if (name == "mode" && (type == BindingType::Tap || type == BindingType::Scene)) {
                const auto found = std::find(std::begin(ModeNames), std::end(ModeNames), value);
                if (found == std::end(ModeNames)) return fail("mode must be hold, toggle, turbo or click");
                binding.mode = static_cast<TapMode>(found - std::begin(ModeNames));
                if (type == BindingType::Scene && binding.mode != TapMode::Hold && binding.mode != TapMode::Toggle)
                    return fail("a scene's mode is hold or toggle");
                if (binding.mode == TapMode::Turbo && binding.value == 0) binding.value = DefaultTurboRate;
            } else if (type == BindingType::Tap && name == "rate") {
                if (!parse_float(value, 1.0F, 30.0F, binding.value)) return fail("rate must be between 1 and 30");
            } else if (type == BindingType::Tap && name == "drag") {
                binding.drag = value == "1";
            } else if (type == BindingType::Stick && name == "sprint") {
                if (!parse_key(value, binding.extra)) return fail(BadKey);
            } else if (type == BindingType::Stick && name == "boost") {
                if (!parse_float(value, 1.0F, 4.0F, binding.value)) return fail("boost must be between 1 and 4");
            } else if (type == BindingType::Stick && name == "mouse") {
                if (!parse_key(value, binding.alt)) return fail(BadKey);
            } else if (type == BindingType::Stick && name == "ramp") {
                if (!parse_float(value, 0.0F, 2000.0F, binding.ramp)) return fail("ramp must be between 0 and 2000");
            } else if ((type == BindingType::Stick || type == BindingType::Look) && name == "pad") {
                if (value != "left" && value != "right") return fail("pad must be left or right");
                binding.pad = value == "left" ? 1 : 2;
            } else if (type == BindingType::Macro && name == "loop") {
                binding.loop = value == "1";
            } else if (type == BindingType::Look && name == "range") {
                if (!parse_float(value, 0.05F, 0.5F, binding.radius)) return fail("range must be between 0.05 and 0.5");
            } else if (type == BindingType::Look && name == "free") {
                if (!parse_key(value, binding.extra)) return fail(BadKey);
            } else if (type == BindingType::Look && name == "ads") {
                if (!parse_key(value, binding.alt)) return fail(BadKey);
            } else if (type == BindingType::Look && name == "ads_sens") {
                if (!parse_float(value, 0.05F, 2.0F, binding.value3)) return fail("ads_sens must be between 0.05 and 2");
            } else if (type == BindingType::Look && name == "sens_y") {
                if (!parse_float(value, 0.1F, 4.0F, binding.value2)) return fail("sens_y must be between 0.1 and 4");
            } else if (type == BindingType::Look && name == "invert") {
                binding.invert = value == "1";
            } else if (type == BindingType::Aim && name == "reach") {
                if (!parse_float(value, 0.05F, 1.0F, binding.value)) return fail("reach must be between 0.05 and 1");
            } else if (type == BindingType::Aim && name == "cast") {
                if (value != "press" && value != "release") return fail("cast must be press or release");
                binding.quick = value == "press";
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
        "#   tap    <key> <x> <y> [mode=hold|toggle|turbo|click] [rate=<per second>] [drag=1]\n"
        "#   stick  <up> <left> <down> <right> <x> <y> <radius> [sprint=<key>] [boost=<factor>] [mouse=<key>]\n"
        "#   look   <toggle-key> <x> <y> <sensitivity> [range=] [free=<key>] [sens_y=] [invert=1] [ads=<key>] [ads_sens=]\n"
        "#   aim    <key> <x> <y> <radius> [reach=<size>] [cast=release|press]\n"
        "#   cancel <key> <x> <y>\n"
        "#   swipe  <key> <x1> <y1> <x2> <y2> <milliseconds>\n"
        "#   scene  <key> <x> <y> <layer> [mode=hold|toggle]\n"
        "#   macro  <key> <milliseconds> <x1> <y1> [<x2> <y2> ...] [loop=1]\n"
        "#   pinch  <in-key> <out-key> <x> <y> <radius>\n"
        "#   chat   <key> <x> <y>\n"
        "#   origin <x> <y>      aspect <width/height>\n"
        "# stick also takes [ramp=<ms>] [pad=left|right]; look takes [pad=left|right].\n"
        "# Any binding: [layer=<1-4>] [name=<text_with_underscores>]. Keys may be combinations\n"
        "# (LCtrl+1) and take [press=double|long|short], except on stick and look.\n";
    char buffer[240];
    const auto add = [&](int length) { text.append(buffer, static_cast<std::size_t>(std::max(0, length))); };
    if (aspect > 0) add(std::snprintf(buffer, sizeof(buffer), "aspect %.4f\n", aspect));
    if (origin_x != 0.5F || origin_y != 0.5F || uses_origin())
        add(std::snprintf(buffer, sizeof(buffer), "origin %.4f %.4f\n", origin_x, origin_y));
    for (const auto& item : items) {
        switch (item.type) {
        case BindingType::Tap:
            add(std::snprintf(buffer, sizeof(buffer), "tap %s %.4f %.4f", combo_name(item).c_str(), item.x, item.y));
            if (item.mode != TapMode::Hold)
                add(std::snprintf(buffer, sizeof(buffer), " mode=%s",
                    std::string(ModeNames[static_cast<int>(item.mode)]).c_str()));
            if (item.mode == TapMode::Turbo) add(std::snprintf(buffer, sizeof(buffer), " rate=%.0f", item.value));
            if (item.drag) text += " drag=1";
            break;
        case BindingType::Stick:
            add(std::snprintf(buffer, sizeof(buffer), "stick %s %s %s %s %.4f %.4f %.4f",
                name_of(item.dir[0]).c_str(), name_of(item.dir[1]).c_str(), name_of(item.dir[2]).c_str(),
                name_of(item.dir[3]).c_str(), item.x, item.y, item.radius));
            if (item.extra != KeyNone)
                add(std::snprintf(buffer, sizeof(buffer), " sprint=%s boost=%.2f", name_of(item.extra).c_str(),
                    item.value));
            if (item.alt != KeyNone) add(std::snprintf(buffer, sizeof(buffer), " mouse=%s", name_of(item.alt).c_str()));
            if (item.ramp > 0) add(std::snprintf(buffer, sizeof(buffer), " ramp=%.0f", item.ramp));
            if (item.pad != 0) text += item.pad == 1 ? " pad=left" : " pad=right";
            break;
        case BindingType::Look:
            add(std::snprintf(buffer, sizeof(buffer), "look %s %.4f %.4f %.2f range=%.3f",
                name_of(item.key).c_str(), item.x, item.y, item.value, item.radius));
            if (item.extra != KeyNone)
                add(std::snprintf(buffer, sizeof(buffer), " free=%s", name_of(item.extra).c_str()));
            if (item.value2 != 1.0F) add(std::snprintf(buffer, sizeof(buffer), " sens_y=%.2f", item.value2));
            if (item.invert) text += " invert=1";
            if (item.alt != KeyNone)
                add(std::snprintf(buffer, sizeof(buffer), " ads=%s ads_sens=%.2f", name_of(item.alt).c_str(),
                    item.value3));
            if (item.pad != 0) text += item.pad == 1 ? " pad=left" : " pad=right";
            break;
        case BindingType::Aim:
            add(std::snprintf(buffer, sizeof(buffer), "aim %s %.4f %.4f %.4f reach=%.3f",
                combo_name(item).c_str(), item.x, item.y, item.radius, item.value));
            if (item.quick) text += " cast=press";
            break;
        case BindingType::Cancel:
            add(std::snprintf(buffer, sizeof(buffer), "cancel %s %.4f %.4f", combo_name(item).c_str(), item.x, item.y));
            break;
        case BindingType::Swipe:
            add(std::snprintf(buffer, sizeof(buffer), "swipe %s %.4f %.4f %.4f %.4f %.0f",
                combo_name(item).c_str(), item.x, item.y, item.x2, item.y2, item.value));
            break;
        case BindingType::Scene:
            add(std::snprintf(buffer, sizeof(buffer), "scene %s %.4f %.4f %.0f", combo_name(item).c_str(), item.x,
                item.y, item.value));
            if (item.mode == TapMode::Toggle) text += " mode=toggle";
            break;
        case BindingType::Macro:
            add(std::snprintf(buffer, sizeof(buffer), "macro %s %.0f %.4f %.4f", combo_name(item).c_str(), item.value,
                item.x, item.y));
            for (std::size_t point = 0; point + 1 < item.path.size(); point += 2)
                add(std::snprintf(buffer, sizeof(buffer), " %.4f %.4f", item.path[point], item.path[point + 1]));
            if (item.loop) text += " loop=1";
            break;
        case BindingType::Pinch:
            add(std::snprintf(buffer, sizeof(buffer), "pinch %s %s %.4f %.4f %.4f", name_of(item.key).c_str(),
                name_of(item.extra).c_str(), item.x, item.y, item.radius));
            break;
        case BindingType::Chat:
            add(std::snprintf(buffer, sizeof(buffer), "chat %s %.4f %.4f", combo_name(item).c_str(), item.x, item.y));
            break;
        }
        if (takes_press_style(item.type) && item.press != PressStyle::Normal)
            add(std::snprintf(buffer, sizeof(buffer), " press=%s",
                std::string(PressNames[static_cast<int>(item.press)]).c_str()));
        if (item.layer != 0) add(std::snprintf(buffer, sizeof(buffer), " layer=%d", item.layer));
        if (!item.name.empty()) {
            std::string label = item.name;
            for (char& character : label)
                if (character == ' ' || character == '\t' || character == '#' || character == '\n' || character == '\r')
                    character = '_';
            text += " name=" + label;
        }
        text += '\n';
    }
    return text;
}

int KeyMap::add(const Binding& binding) {
    if (binding.type == BindingType::Stick || binding.type == BindingType::Look) {
        for (std::size_t index = 0; index < items.size(); ++index) {
            if (items[index].type != binding.type || items[index].layer != binding.layer) continue;
            items[index] = binding;
            return static_cast<int>(index);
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

int KeyMap::resolve(BindingType type, int layer) const noexcept {
    int shared = -1;
    for (std::size_t index = 0; index < items.size(); ++index) {
        if (items[index].type != type) continue;
        if (items[index].layer == layer) return static_cast<int>(index);
        if (items[index].layer == 0 && shared < 0) shared = static_cast<int>(index);
    }
    return shared;
}

int KeyMap::count(BindingType type) const noexcept {
    return static_cast<int>(std::count_if(items.begin(), items.end(),
        [type](const Binding& item) { return item.type == type; }));
}

bool KeyMap::uses_origin() const noexcept {
    return std::any_of(items.begin(), items.end(), [](const Binding& item) {
        return item.type == BindingType::Aim || (item.type == BindingType::Stick && item.alt != KeyNone);
    });
}

bool KeyMap::adapt(float new_aspect) {
    if (aspect <= 0 || new_aspect <= 0 || (aspect > 1) != (new_aspect > 1)) return false;
    const float scale = aspect / new_aspect; // one picture height, old widths -> new widths
    aspect = new_aspect;
    if (std::abs(scale - 1.0F) < 0.005F) return true;
    // A point keeps its distance (in picture heights) from the edge it is
    // near: the left third hugs the left edge, the right third the right
    // edge, the rest the middle.
    const auto place = [scale](float anchor, float x) {
        const float moved = anchor < 1.0F / 3.0F ? x * scale
            : anchor > 2.0F / 3.0F ? 1.0F - (1.0F - x) * scale : 0.5F + (x - 0.5F) * scale;
        return std::clamp(moved, 0.0F, 1.0F);
    };
    for (auto& item : items) {
        const float anchor = item.x;
        item.x = place(anchor, item.x);
        item.x2 = place(anchor, item.x2); // a swipe moves as one piece
        for (std::size_t point = 0; point + 1 < item.path.size(); point += 2)
            item.path[point] = place(item.path[point], item.path[point]); // macro points are separate buttons
        // Sizes are fractions of the width: keep them the same on screen.
        if (item.type == BindingType::Stick || item.type == BindingType::Aim || item.type == BindingType::Look ||
            item.type == BindingType::Pinch)
            item.radius = std::clamp(item.radius * scale, 0.01F, 0.5F);
        if (item.type == BindingType::Aim) item.value = std::clamp(item.value * scale, 0.05F, 1.0F);
    }
    origin_x = place(0.5F, origin_x);
    return true;
}

bool KeyMap::uses(KeyCode key) const noexcept {
    if (key == KeyNone) return false;
    for (const auto& item : items) {
        if (item.mod == key) return true;
        for (int slot = SlotKey; slot <= SlotAlt; ++slot)
            if (has_slot(item.type, slot) && slot_key(item, slot) == key) return true;
    }
    return false;
}

// ------------------------------------------------------------------ mapper

void KeyMapper::set_map(const KeyMap& map) {
    release_all();
    look_on_ = false;
    map_ = map;
    states_.assign(map_.items.size(), State{});
    layer_ = 1;
    stick_index_ = map_.resolve(BindingType::Stick, layer_);
    look_index_ = map_.resolve(BindingType::Look, layer_);
}

void KeyMapper::set_aspect(float width_over_height) {
    if (std::isfinite(width_over_height) && width_over_height > 0.05F && width_over_height < 20.0F)
        aspect_ = width_over_height;
}

bool KeyMapper::held(KeyCode key) const noexcept {
    return key != KeyNone && std::find(held_.begin(), held_.end(), key) != held_.end();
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
    if (map_.items[index].type == BindingType::Pinch) {
        pinch_place(index, state.x, TouchAction::Up); // state.x holds the spread
        state.down = state.running = false;
        return;
    }
    state.down = false;
    sink_.touch({contact(index), TouchAction::Up, state.x, state.y, precise});
}

// Both pinch fingers, `spread` from the centre along the horizontal.
void KeyMapper::pinch_place(std::size_t index, float spread, TouchAction action) {
    const auto& item = map_.items[index];
    const float left = clamp_unit(item.x - spread), right = clamp_unit(item.x + spread);
    sink_.touch({contact(index), action, left, item.y, true});
    sink_.touch({contact(index) + PinchSecondContact, action, right, item.y, true});
}

void KeyMapper::pinch_start(std::size_t index, int direction, std::uint64_t now_ms) {
    const auto& item = map_.items[index];
    auto& state = states_[index];
    if (state.running) return; // one gesture at a time; a fast wheel does not queue them up
    state.running = state.down = true;
    state.step = direction;
    state.since = now_ms;
    state.x = item.radius * (direction > 0 ? PinchInner : 1.0F);
    pinch_place(index, state.x, TouchAction::Down);
}

// Taps the macro's current point.
void KeyMapper::macro_step(std::size_t index, std::uint64_t now_ms) {
    const auto& item = map_.items[index];
    auto& state = states_[index];
    lift(index);
    const std::size_t point = static_cast<std::size_t>(state.step);
    const bool first = point == 0 || 2 * point > item.path.size();
    press(index, first ? item.x : item.path[2 * (point - 1)], first ? item.y : item.path[2 * (point - 1) + 1]);
    state.since = now_ms;
}

bool KeyMapper::on_key(KeyCode key, bool down, std::uint64_t now_ms) {
    if (key == KeyNone) return false;
    if (typing_) {
        // The keyboard belongs to the phone until Enter or Esc is let go.
        if (!down && typing_first_release_ && key == typing_key_) {
            typing_first_release_ = false; // the release of the key that opened the chat
            return true;
        }
        static const KeyCode Enders[]{key_from_name("Enter"), key_from_name("NumEnter"), key_from_name("Esc")};
        if (!down && std::find(std::begin(Enders), std::end(Enders), key) != std::end(Enders)) typing_ = false;
        return false;
    }
    if (!down) std::erase(held_, key);
    else if (!held(key)) held_.push_back(key);

    // A combination ("LCtrl+1") takes the press away from the plain binding
    // of the same key.
    bool combination = false;
    if (down) {
        for (const auto& item : map_.items)
            combination |= takes_press_style(item.type) && item.key == key && item.mod != KeyNone &&
                held(item.mod) && live_in(item, layer_);
    }

    bool bound = false;
    for (std::size_t index = 0; index < map_.items.size(); ++index) {
        const auto& item = map_.items[index];
        if (item.type == BindingType::Look) {
            bound |= item.key == key || item.extra == key || item.alt == key;
            if (static_cast<int>(index) != look_index_) continue;
            if (item.key == key) {
                if (down && !states_[index].key) set_look_active(!look_on_);
                states_[index].key = down;
            }
            if (item.extra == key && look_freed_ != down) {
                look_freed_ = down;
                if (down) lift_look();
            }
            if (item.alt == key) look_ads_ = down;
        } else if (item.type == BindingType::Stick) {
            bool uses = item.extra == key || item.alt == key;
            for (const KeyCode direction : item.dir) uses |= direction == key;
            bound |= uses;
            if (!uses || static_cast<int>(index) != stick_index_) continue;
            for (int direction = 0; direction < 4; ++direction)
                if (item.dir[direction] == key) stick_keys_[direction] = down;
            if (item.extra == key) sprint_ = down;
            if (item.alt == key) follow_ = down;
            update_stick();
        } else if (item.type == BindingType::Pinch) {
            if (item.key != key && item.extra != key) continue;
            bound = true;
            if (down && live_in(item, layer_)) pinch_start(index, item.key == key ? 1 : -1, now_ms);
        } else {
            bound |= item.mod == key;
            if (item.key != key) continue;
            bound = true;
            auto& state = states_[index];
            if (down) {
                if (state.key || !live_in(item, layer_)) continue;
                // Its modifier must be held; without one, no combination may claim the press.
                if (item.mod == KeyNone ? combination : !held(item.mod)) continue;
                state.key = true;
                physical(index, true, now_ms);
            } else if (state.key) {
                state.key = false;
                physical(index, false, now_ms);
            }
        }
    }
    return bound;
}

void KeyMapper::physical(std::size_t index, bool down, std::uint64_t now_ms) {
    auto& state = states_[index];
    switch (map_.items[index].press) {
    case PressStyle::Normal:
        key_changed(index, down, now_ms);
        break;
    case PressStyle::Double:
        if (down) {
            if (state.tapped && now_ms - state.last_down <= DoubleMs) {
                state.tapped = false;
                state.armed = true;
                key_changed(index, true, now_ms);
            } else {
                state.tapped = true;
                state.last_down = now_ms;
            }
        } else if (state.armed) {
            state.armed = false;
            key_changed(index, false, now_ms);
        }
        break;
    case PressStyle::Long:
        if (down) {
            state.pending = true; // tick() presses it once it has been held long enough
            state.pressed_at = now_ms;
        } else {
            state.pending = false;
            if (state.armed) {
                state.armed = false;
                key_changed(index, false, now_ms);
            }
        }
        break;
    case PressStyle::Short:
        if (down) {
            state.pending = true;
            state.pressed_at = now_ms;
        } else if (state.pending) {
            state.pending = false;
            if (now_ms - state.pressed_at < LongMs) {
                // A short press only exists once it is over: act it out now.
                key_changed(index, true, now_ms);
                state.auto_up = true;
                state.auto_up_at = now_ms + ClickMs;
            }
        }
        break;
    }
}

void KeyMapper::key_changed(std::size_t index, bool down, std::uint64_t now_ms) {
    const auto& item = map_.items[index];
    auto& state = states_[index];
    state.active = down;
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
            if (item.quick) {
                // Cast at once: land, be pulled towards the cursor, lift.
                state.auto_up = true;
                state.auto_up_at = now_ms + QuickCastMs;
            }
        } else if (!item.quick) {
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
            aimed.auto_up = false;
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

    case BindingType::Macro:
        if (down && !state.running) {
            state.running = true;
            state.step = 0;
            macro_step(index, now_ms);
        }
        break; // tick() plays it; a looping one stops when the key is let go

    case BindingType::Chat:
        if (!down) break;
        // Everything lets go of the screen, the chat box is tapped, and the
        // keyboard types into the phone from here on.
        for (std::size_t other = 0; other < map_.items.size(); ++other) {
            if (other == index) continue;
            lift(other);
            states_[other] = State{};
        }
        std::fill(std::begin(stick_keys_), std::end(stick_keys_), false);
        sprint_ = follow_ = false;
        stick_target_x_ = stick_target_y_ = stick_now_x_ = stick_now_y_ = 0;
        lift_stick();
        lift_look();
        held_.clear();
        press(index, item.x, item.y);
        state.since = now_ms;
        state.key = false;
        typing_ = true;
        typing_first_release_ = true;
        typing_key_ = item.key;
        break; // tick() lifts the tap

    case BindingType::Scene: {
        const int target = std::clamp(static_cast<int>(item.value), 2, LayerCount);
        if (item.mode == TapMode::Toggle) {
            if (down) set_layer(layer_ == target ? 1 : target);
        } else {
            set_layer(down ? target : 1);
        }
        break;
    }

    default:
        break;
    }
}

void KeyMapper::set_layer(int layer) {
    if (layer == layer_) return;
    layer_ = layer;
    // Whatever belongs to another layer lets go of the screen. Scene keys
    // keep their state: a held one must still switch back when released.
    for (std::size_t index = 0; index < map_.items.size(); ++index) {
        const auto& item = map_.items[index];
        if (item.type == BindingType::Scene || live_in(item, layer_)) continue;
        lift(index);
        states_[index] = State{};
    }
    if (const int stick = map_.resolve(BindingType::Stick, layer_); stick != stick_index_) {
        lift_stick();
        std::fill(std::begin(stick_keys_), std::end(stick_keys_), false);
        sprint_ = follow_ = false;
        stick_target_x_ = stick_target_y_ = stick_now_x_ = stick_now_y_ = 0;
        stick_index_ = stick;
    }
    if (const int look = map_.resolve(BindingType::Look, layer_); look != look_index_) {
        lift_look();
        look_freed_ = look_ads_ = false;
        look_index_ = look;
        if (look_index_ < 0) look_on_ = false;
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
    if (follow_) update_stick();
}

void KeyMapper::lift_stick() {
    if (stick_down_) sink_.touch({StickContact, TouchAction::Up, stick_x_, stick_y_});
    stick_down_ = false;
}

// Works out where the stick is asked to be (-1..1 on each axis) from, in
// order: a gamepad stick, the cursor, the direction keys.
void KeyMapper::update_stick() {
    if (stick_index_ < 0) return;
    const auto& stick = map_.items[static_cast<std::size_t>(stick_index_)];
    float dx = 0, dy = 0, strength = 1.0F;
    const float pad_x = stick.pad ? pad_x_[stick.pad] : 0, pad_y = stick.pad ? pad_y_[stick.pad] : 0;
    if (const float tilt = std::hypot(pad_x, pad_y); tilt > PadDeadZone) {
        dx = pad_x;
        dy = pad_y;
        strength = std::min(1.0F, (tilt - PadDeadZone) / (1.0F - PadDeadZone)); // analog: a gentle push walks
    } else if (follow_) {
        // The stick points from the character towards the cursor.
        if (cursor_known_) {
            dx = cursor_x_ - map_.origin_x;
            dy = (cursor_y_ - map_.origin_y) / aspect_;
            if (std::hypot(dx, dy) < FollowDeadZone) dx = dy = 0;
        }
    } else {
        dx = static_cast<float>(stick_keys_[3]) - static_cast<float>(stick_keys_[1]);
        dy = static_cast<float>(stick_keys_[2]) - static_cast<float>(stick_keys_[0]);
    }
    const float length = std::hypot(dx, dy);
    stick_target_x_ = length > 0 ? dx / length * strength : 0;
    stick_target_y_ = length > 0 ? dy / length * strength : 0;
    if (stick.ramp <= 0) {
        stick_now_x_ = stick_target_x_;
        stick_now_y_ = stick_target_y_;
    }
    send_stick(); // a ramping stick starts from where it is; tick() moves it on
}

// Puts the stick finger where `stick_now_` says.
void KeyMapper::send_stick() {
    if (stick_index_ < 0) return;
    const auto& stick = map_.items[static_cast<std::size_t>(stick_index_)];
    const bool resting = stick_now_x_ == 0 && stick_now_y_ == 0;
    if (resting && stick_target_x_ == 0 && stick_target_y_ == 0) {
        lift_stick();
        return;
    }
    const float reach = stick.radius * (sprint_ ? std::max(1.0F, stick.value) : 1.0F);
    // Radius is a fraction of the width; scale Y by the aspect so the pad is round.
    const float x = clamp_unit(stick.x + reach * stick_now_x_);
    const float y = clamp_unit(stick.y + reach * stick_now_y_ * aspect_);
    if (!stick_down_ && resting) {
        // A ramping stick: the finger lands on the centre and moves from there.
        stick_down_ = true;
        stick_x_ = x;
        stick_y_ = y;
        sink_.touch({StickContact, TouchAction::Down, stick.x, stick.y});
        return;
    }
    if (!stick_down_) {
        stick_down_ = true;
        stick_x_ = x;
        stick_y_ = y;
        sink_.touch({StickContact, TouchAction::Down, stick.x, stick.y});
        sink_.touch({StickContact, TouchAction::Move, x, y}, EngageDelayMs);
    } else if (x != stick_x_ || y != stick_y_) {
        stick_x_ = x;
        stick_y_ = y;
        sink_.touch({StickContact, TouchAction::Move, x, y});
    }
}

void KeyMapper::on_pad_stick(int which, float x, float y) {
    if (which < 1 || which > 2) return;
    pad_x_[which] = std::clamp(x, -1.0F, 1.0F);
    pad_y_[which] = std::clamp(y, -1.0F, 1.0F);
    if (stick_index_ >= 0 && map_.items[static_cast<std::size_t>(stick_index_)].pad == which) update_stick();
    // A look stick is read in tick(): it turns for as long as it is held over.
}

void KeyMapper::on_mouse_delta(int dx, int dy, std::uint64_t now_ms) {
    if (!look_active() || (dx == 0 && dy == 0)) return;
    look_by(static_cast<float>(dx), static_cast<float>(dy), now_ms);
}

// Turns the camera by a motion given in mouse counts.
void KeyMapper::look_by(float counts_x, float counts_y, std::uint64_t now_ms) {
    if (look_index_ < 0 || typing_) return;
    const auto& look = map_.items[static_cast<std::size_t>(look_index_)];
    const float step = LookUnitsPerCount * look.value * (look_ads_ ? look.value3 : 1.0F);
    const float range = look.radius > 0 ? look.radius : DefaultLookRange;
    // One motion never spans more than the area, however hard the mouse is flicked.
    const float move_x = std::clamp(counts_x * step, -range, range);
    const float move_y = std::clamp(counts_y * step * look.value2 * (look.invert ? -1.0F : 1.0F),
        -range, range) * aspect_;

    // A held "drag" button (the fire button) is the finger that steers:
    // games turn the camera with the finger that is firing. When it runs out
    // of room the look finger takes over as usual.
    for (std::size_t index = 0; index < map_.items.size(); ++index) {
        const auto& item = map_.items[index];
        auto& state = states_[index];
        if (item.type != BindingType::Tap || !item.drag || !state.down) continue;
        const float x = state.x + move_x, y = state.y + move_y;
        if (std::abs(x - item.x) > DragRange || std::abs(y - item.y) > DragRange * aspect_ ||
            x < EdgeMargin || x > 1 - EdgeMargin || y < EdgeMargin || y > 1 - EdgeMargin) break;
        state.x = x;
        state.y = y;
        sink_.touch({contact(index), TouchAction::Move, x, y});
        return;
    }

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
    const float elapsed = last_tick_ms_ && now_ms > last_tick_ms_
        ? static_cast<float>(std::min<std::uint64_t>(now_ms - last_tick_ms_, 100)) : 0.0F;
    last_tick_ms_ = now_ms;

    if (stick_index_ >= 0 && (stick_now_x_ != stick_target_x_ || stick_now_y_ != stick_target_y_)) {
        // A ramping stick closes in on where it was asked to be.
        const auto& stick = map_.items[static_cast<std::size_t>(stick_index_)];
        const float gap_x = stick_target_x_ - stick_now_x_, gap_y = stick_target_y_ - stick_now_y_;
        const float gap = std::hypot(gap_x, gap_y);
        const float step = stick.ramp > 0 ? elapsed / stick.ramp : gap;
        if (step >= gap - 1e-4F) { // arrive exactly, so a stick back at rest lifts
            stick_now_x_ = stick_target_x_;
            stick_now_y_ = stick_target_y_;
        } else {
            stick_now_x_ += gap_x / gap * step;
            stick_now_y_ += gap_y / gap * step;
        }
        send_stick();
    }
    if (look_index_ >= 0 && elapsed > 0) {
        // A gamepad stick turns the camera for as long as it is pushed.
        const auto& look = map_.items[static_cast<std::size_t>(look_index_)];
        if (const float tilt = look.pad ? std::hypot(pad_x_[look.pad], pad_y_[look.pad]) : 0; tilt > PadDeadZone) {
            const float speed = (tilt - PadDeadZone) / (1.0F - PadDeadZone) * PadLookCountsPerMs * elapsed / tilt;
            if (!look_freed_) look_by(pad_x_[look.pad] * speed, pad_y_[look.pad] * speed, now_ms);
        }
    }

    if (look_down_ && now_ms - look_last_motion_ms_ >= LookIdleMs) lift_look();
    for (std::size_t index = 0; index < map_.items.size(); ++index) {
        const auto& item = map_.items[index];
        auto& state = states_[index];
        if (item.type == BindingType::Macro && state.running) {
            const auto interval = static_cast<std::uint64_t>(std::max(30.0F, item.value));
            const std::uint64_t played = now_ms - state.since;
            if (state.down && played >= std::min<std::uint64_t>(ClickMs, interval * 6 / 10)) lift(index);
            if (played >= interval) {
                const int points = 1 + static_cast<int>(item.path.size() / 2);
                if (++state.step >= points) {
                    state.step = 0;
                    if (!item.loop || !state.active) {
                        state.running = false;
                        continue;
                    }
                }
                macro_step(index, now_ms);
            }
            continue;
        }
        if (item.type == BindingType::Pinch && state.running) {
            const float progress = std::min(1.0F, static_cast<float>(now_ms - state.since) / PinchMs);
            const float from = item.radius * (state.step > 0 ? PinchInner : 1.0F);
            const float to = item.radius * (state.step > 0 ? 1.0F : PinchInner);
            state.x = from + (to - from) * progress;
            pinch_place(index, state.x, TouchAction::Move);
            if (progress >= 1.0F) lift(index);
            continue;
        }
        if (item.type == BindingType::Chat) {
            if (state.down && now_ms - state.since >= ClickMs) lift(index);
            continue;
        }
        if (state.pending && item.press == PressStyle::Long && now_ms - state.pressed_at >= LongMs) {
            state.pending = false;
            state.armed = true;
            key_changed(index, true, now_ms);
        }
        if (state.auto_up && now_ms >= state.auto_up_at) {
            state.auto_up = false;
            if (item.type == BindingType::Aim && item.quick) {
                if (!state.spent) lift(index, true);
                state.active = false;
            } else {
                key_changed(index, false, now_ms);
            }
        }
        if (item.type == BindingType::Tap && item.mode == TapMode::Click) {
            if (state.down && now_ms - state.since >= ClickMs) lift(index);
        } else if (item.type == BindingType::Tap && item.mode == TapMode::Turbo) {
            if (!state.active) continue;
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
    held_.clear();
    std::fill(std::begin(stick_keys_), std::end(stick_keys_), false);
    sprint_ = follow_ = false;
    stick_target_x_ = stick_target_y_ = stick_now_x_ = stick_now_y_ = 0;
    std::fill(std::begin(pad_x_), std::end(pad_x_), 0.0F);
    std::fill(std::begin(pad_y_), std::end(pad_y_), 0.0F);
    typing_ = false;
    lift_stick();
    look_freed_ = look_ads_ = false;
    lift_look();
    if (layer_ != 1) {
        layer_ = 1;
        stick_index_ = map_.resolve(BindingType::Stick, layer_);
        look_index_ = map_.resolve(BindingType::Look, layer_);
        if (look_index_ < 0) look_on_ = false;
    }
}

} // namespace idesk
