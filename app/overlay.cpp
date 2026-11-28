#include "overlay.h"

#include "config.h"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace idesk {
namespace {

using Gdiplus::Color;
using Gdiplus::PointF;
using Gdiplus::RectF;
using Gdiplus::REAL;

constexpr wchar_t ClassName[] = L"iDeskRemoteOverlay";
constexpr BYTE HintOpacity = 125; // strength of the key hints shown while playing

void ensure_gdiplus() {
    static ULONG_PTR token = 0;
    if (token) return;
    const Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
}

// Sizes in pixels for a picture of the given size.
struct Metrics {
    REAL width, height;
    REAL chip; // half the height of a key chip
};

Metrics metrics(int width, int height, UINT dpi) {
    return {static_cast<REAL>(width), static_cast<REAL>(height), 15.0F * static_cast<REAL>(dpi) / 96.0F};
}

PointF at(const Metrics& m, float x, float y) { return {x * m.width, y * m.height}; }

// Drawn radius of a stick or aim pad (never smaller than is comfortable to grab).
REAL pad_radius(const Metrics& m, const Binding& binding) {
    return std::max(binding.radius * m.width, m.chip * 1.7F);
}

// The stick's ring is drawn at its true size where possible; its four key
// chips sit just outside it so they never cover each other or the centre.
REAL stick_ring(const Metrics& m, const Binding& stick) {
    return std::max(stick.radius * m.width, m.chip * 1.3F);
}

PointF stick_chip(const Metrics& m, const Binding& stick, int direction) {
    const PointF centre = at(m, stick.x, stick.y);
    const REAL radius = stick_ring(m, stick) + m.chip * 1.2F;
    switch (direction) {
    case 0: return {centre.X, centre.Y - radius};
    case 1: return {centre.X - radius, centre.Y};
    case 2: return {centre.X, centre.Y + radius};
    default: return {centre.X + radius, centre.Y};
    }
}

// A pinch shows its two keys side by side at the centre.
PointF pinch_chip(const Metrics& m, const Binding& pinch, bool zoom_out) {
    const PointF centre = at(m, pinch.x, pinch.y);
    return {centre.X + m.chip * (zoom_out ? 1.9F : -1.9F), centre.Y};
}

PointF look_free_chip(const Metrics& m, const Binding& look) {
    const PointF centre = at(m, look.x, look.y);
    return {centre.X, centre.Y + m.chip * 2.6F};
}

bool within(PointF centre, REAL radius, POINT point) {
    return std::hypot(static_cast<REAL>(point.x) - centre.X, static_cast<REAL>(point.y) - centre.Y) <= radius;
}

Color with_alpha(COLORREF value, BYTE alpha) {
    return Color(alpha, GetRValue(value), GetGValue(value), GetBValue(value));
}

const Color Ink(240, 255, 255, 255);
const Color Plate(215, 18, 20, 26);
const Color Amber(255, 255, 184, 64);

enum class ChipStyle { Normal, Active, Ghost };

struct Painter {
    Gdiplus::Graphics& g;
    const Metrics& m;
    COLORREF accent;
    Gdiplus::Font key_font;
    Gdiplus::Font small_font;
    Gdiplus::StringFormat centred;

    Painter(Gdiplus::Graphics& graphics, const Metrics& sizes, COLORREF accent_colour)
        : g(graphics), m(sizes), accent(accent_colour),
          key_font(L"Segoe UI", sizes.chip * 0.86F, Gdiplus::FontStyleBold, Gdiplus::UnitPixel),
          small_font(L"Segoe UI", sizes.chip * 0.74F, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel) {
        centred.SetAlignment(Gdiplus::StringAlignmentCenter);
        centred.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        centred.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    }

    REAL text_width(const std::wstring& text, const Gdiplus::Font& font) const {
        RectF box;
        g.MeasureString(text.c_str(), static_cast<INT>(text.size()), &font, PointF(0, 0), &box);
        return box.Width;
    }

    void pill(const RectF& box, const Color& fill, const Color& border, REAL border_width) const {
        const REAL diameter = std::min(box.Height, box.Width);
        Gdiplus::GraphicsPath path;
        path.AddArc(box.X, box.Y, diameter, diameter, 90, 180);
        path.AddArc(box.X + box.Width - diameter, box.Y, diameter, diameter, 270, 180);
        path.CloseFigure();
        const Gdiplus::SolidBrush brush(fill);
        g.FillPath(&brush, &path);
        if (border_width > 0) {
            const Gdiplus::Pen pen(border, border_width);
            g.DrawPath(&pen, &path);
        }
    }

    // A key chip centred on `centre`. An unassigned key shows an amber "?";
    // an unassigned key that is optional (sprint, free cursor) a quiet "+".
    void chip(PointF centre, KeyCode key, ChipStyle style, bool optional = false, KeyCode mod = KeyNone) const {
        const bool spare = optional && key == KeyNone;
        const std::wstring text = spare ? L"+"
            : mod != KeyNone && key != KeyNone ? short_key_name(mod) + L"+" + short_key_name(key)
            : short_key_name(key);
        const REAL width = std::max(m.chip * 2.0F, text_width(text, key_font) + m.chip * 0.8F);
        const RectF box(centre.X - width / 2, centre.Y - m.chip, width, m.chip * 2.0F);
        const bool unassigned = key == KeyNone && !spare;
        const BYTE strength = style == ChipStyle::Ghost || spare ? 140 : 255;
        if (style == ChipStyle::Active) {
            const RectF halo(box.X - m.chip * 0.3F, box.Y - m.chip * 0.3F, box.Width + m.chip * 0.6F,
                box.Height + m.chip * 0.6F);
            pill(halo, with_alpha(accent, 90), Color(0, 0, 0, 0), 0);
            pill(box, with_alpha(accent, 255), Ink, m.chip * 0.12F);
        } else {
            pill(box, Color(static_cast<BYTE>(Plate.GetA() * strength / 255), Plate.GetR(), Plate.GetG(), Plate.GetB()),
                unassigned ? Amber : Color(strength, 255, 255, 255), m.chip * 0.12F);
        }
        const Gdiplus::SolidBrush ink(unassigned && style != ChipStyle::Active ? Amber : Ink);
        g.DrawString(text.c_str(), static_cast<INT>(text.size()), &key_font, box, &centred, &ink);
    }

    // Small text on a dark plate, centred on `centre`.
    void caption(PointF centre, const std::wstring& text) const {
        if (text.empty()) return;
        const REAL width = text_width(text, small_font) + m.chip * 0.5F;
        const RectF box(centre.X - width / 2, centre.Y - m.chip * 0.55F, width, m.chip * 1.1F);
        pill(box, Color(170, 18, 20, 26), Color(0, 0, 0, 0), 0);
        const Gdiplus::SolidBrush ink(Color(225, 255, 255, 255));
        g.DrawString(text.c_str(), static_cast<INT>(text.size()), &small_font, box, &centred, &ink);
    }

    void ring(PointF centre, REAL radius, const Color& color, REAL width, bool dashed = false) const {
        const Gdiplus::SolidBrush wash(Color(40, 18, 20, 26));
        g.FillEllipse(&wash, centre.X - radius, centre.Y - radius, radius * 2, radius * 2);
        Gdiplus::Pen pen(color, width);
        if (dashed) pen.SetDashStyle(Gdiplus::DashStyleDash);
        g.DrawEllipse(&pen, centre.X - radius, centre.Y - radius, radius * 2, radius * 2);
    }
};

} // namespace

std::wstring short_key_name(KeyCode key) {
    if (key == KeyNone) return L"?";
    static constexpr std::pair<std::string_view, const wchar_t*> Short[]{
        {"MouseLeft", L"LMB"}, {"MouseRight", L"RMB"}, {"MouseMiddle", L"MMB"},
        {"MouseX1", L"M4"}, {"MouseX2", L"M5"}, {"WheelUp", L"Whl+"}, {"WheelDown", L"Whl-"},
        {"LShift", L"Shift"}, {"LCtrl", L"Ctrl"}, {"LAlt", L"Alt"}, {"Backtick", L"`"},
        {"Minus", L"-"}, {"Equals", L"="}, {"LBracket", L"["}, {"RBracket", L"]"},
        {"Semicolon", L";"}, {"Quote", L"'"}, {"Backslash", L"\\"}, {"Comma", L","},
        {"Period", L"."}, {"Slash", L"/"}, {"CapsLock", L"Caps"}, {"Backspace", L"Bksp"},
        {"PageUp", L"PgUp"}, {"PageDown", L"PgDn"}, {"Insert", L"Ins"}, {"Delete", L"Del"},
    };
    const std::string name = key_name(key);
    for (const auto& [full, compact] : Short)
        if (name == full) return compact;
    return widen(name);
}

std::wstring short_combo_name(const Binding& binding) {
    return binding.mod != KeyNone && binding.key != KeyNone
        ? short_key_name(binding.mod) + L"+" + short_key_name(binding.key) : short_key_name(binding.key);
}

bool Overlay::create(HINSTANCE instance, HWND owner) {
    ensure_gdiplus();
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = DefWindowProcW;
    window_class.hInstance = instance;
    window_class.lpszClassName = ClassName;
    RegisterClassW(&window_class);
    window_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        ClassName, L"", WS_POPUP, 0, 0, 0, 0, owner, nullptr, instance, nullptr);
    return window_ != nullptr;
}

void Overlay::set_owner(HWND owner) {
    if (window_) SetWindowLongPtrW(window_, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
}

void Overlay::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

void Overlay::show(const RECT& picture, const KeyMap& map, const OverlayScene& scene) {
    if (!window_) return;
    const int width = picture.right - picture.left, height = picture.bottom - picture.top;
    if (width <= 0 || height <= 0) {
        hide();
        return;
    }

    // Drawn into a 32-bit bitmap with per-pixel alpha, so edges stay smooth
    // over whatever the picture shows.
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const HDC screen = GetDC(nullptr);
    const HDC memory = CreateCompatibleDC(screen);
    const HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) {
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        return;
    }
    const auto old_bitmap = SelectObject(memory, bitmap);
    {
        Gdiplus::Bitmap surface(width, height, width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
        Gdiplus::Graphics g(&surface);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        g.Clear(Color(0, 0, 0, 0));

        const Metrics m = metrics(width, height, GetDpiForWindow(window_));
        const Painter paint(g, m, accent_);
        const Color accent = with_alpha(accent_, 255);
        const REAL line = m.chip * 0.13F;
        const auto selected = [&](std::size_t index) { return scene.editing && scene.selected == static_cast<int>(index); };
        const auto style = [&](std::size_t index, int slot) {
            return selected(index) && scene.slot == slot ? ChipStyle::Active : ChipStyle::Normal;
        };

        const auto draw = [&](const Binding& item, std::size_t index, bool ghost) {
            const PointF centre = at(m, item.x, item.y);
            const bool chosen = !ghost && selected(index);
            const Color outline = chosen ? accent : Color(ghost ? 140 : 230, 255, 255, 255);
            const auto chip_style = [&](int slot) { return ghost ? ChipStyle::Ghost : style(index, slot); };
            const PointF below{centre.X, centre.Y + m.chip * 1.75F};
            // The player's own label for a control wins over the generic caption.
            const std::wstring label = widen(item.name);
            const auto captioned = [&](const std::wstring& generic) {
                if (!label.empty()) paint.caption(below, label);
                else if (scene.editing) paint.caption(below, generic);
            };
            switch (item.type) {
            case BindingType::Tap:
                if (chosen) paint.ring(centre, m.chip * 1.6F, accent, line);
                paint.chip(centre, item.key, chip_style(SlotKey), false, item.mod);
                captioned(item.mode == TapMode::Toggle ? labels_.toggle : item.mode == TapMode::Turbo ? labels_.turbo
                    : item.mode == TapMode::Click ? labels_.click : std::wstring());
                break;
            case BindingType::Scene:
                if (chosen) paint.ring(centre, m.chip * 1.6F, accent, line);
                paint.chip(centre, item.key, chip_style(SlotKey), false, item.mod);
                captioned(labels_.layer + L" " + std::to_wstring(static_cast<int>(item.value)));
                break;
            case BindingType::Chat:
                if (chosen) paint.ring(centre, m.chip * 1.6F, accent, line);
                paint.chip(centre, item.key, chip_style(SlotKey), false, item.mod);
                captioned(labels_.chat);
                break;
            case BindingType::Macro: {
                // The points in the order they are tapped, joined by a faint line.
                Gdiplus::Pen trail(Color(ghost ? 90 : 150, 255, 255, 255), line);
                trail.SetDashStyle(Gdiplus::DashStyleDash);
                PointF previous = centre;
                const Gdiplus::SolidBrush plate(Plate);
                const Gdiplus::SolidBrush ink(Ink);
                const Gdiplus::Pen rim(outline, line);
                for (std::size_t point = 0; point + 1 < item.path.size(); point += 2) {
                    const PointF next = at(m, item.path[point], item.path[point + 1]);
                    g.DrawLine(&trail, previous, next);
                    previous = next;
                }
                for (std::size_t point = 0; point + 1 < item.path.size(); point += 2) {
                    const PointF spot = at(m, item.path[point], item.path[point + 1]);
                    const REAL size = m.chip * 0.72F;
                    g.FillEllipse(&plate, spot.X - size, spot.Y - size, size * 2, size * 2);
                    g.DrawEllipse(&rim, spot.X - size, spot.Y - size, size * 2, size * 2);
                    const std::wstring number = std::to_wstring(point / 2 + 2);
                    const RectF box(spot.X - size, spot.Y - size, size * 2, size * 2);
                    g.DrawString(number.c_str(), static_cast<INT>(number.size()), &paint.small_font, box,
                        &paint.centred, &ink);
                }
                if (chosen) paint.ring(centre, m.chip * 1.6F, accent, line);
                paint.chip(centre, item.key, chip_style(SlotKey), false, item.mod);
                captioned(labels_.macro);
                break;
            }
            case BindingType::Pinch: {
                paint.ring(centre, pad_radius(m, item), chosen ? accent : with_alpha(accent_, ghost ? 140 : 235),
                    chosen ? line * 1.6F : line, !chosen);
                paint.chip(pinch_chip(m, item, false), item.key, chip_style(SlotKey));
                paint.chip(pinch_chip(m, item, true), item.extra, chip_style(SlotExtra));
                if (!label.empty() || scene.editing)
                    paint.caption({centre.X, centre.Y + m.chip * 1.75F}, label.empty() ? labels_.pinch : label);
                break;
            }
            case BindingType::Stick:
                paint.ring(centre, stick_ring(m, item), outline, chosen ? line * 1.6F : line);
                for (int direction = 0; direction < 4; ++direction)
                    paint.chip(stick_chip(m, item, direction), item.dir[direction], chip_style(SlotUp + direction));
                // The centre chip is the sprint key.
                if (scene.editing || item.extra != KeyNone)
                    paint.chip(centre, item.extra, chip_style(SlotExtra), true);
                if (chosen && item.extra != KeyNone) {
                    const PointF bottom = stick_chip(m, item, 2);
                    paint.caption({bottom.X, bottom.Y + m.chip * 1.75F}, labels_.sprint + L": " + short_key_name(item.extra));
                }
                break;
            case BindingType::Look: {
                if (scene.editing) {
                    // The area the look finger roams: a square on screen.
                    const REAL half = item.radius * m.width;
                    Gdiplus::Pen pen(with_alpha(accent_, chosen ? 230 : 130), line);
                    pen.SetDashStyle(Gdiplus::DashStyleDash);
                    const Gdiplus::SolidBrush wash(with_alpha(accent_, chosen ? 34 : 16));
                    g.FillRectangle(&wash, centre.X - half, centre.Y - half, half * 2, half * 2);
                    g.DrawRectangle(&pen, centre.X - half, centre.Y - half, half * 2, half * 2);
                    paint.caption({centre.X, centre.Y - m.chip * 1.75F}, labels_.look);
                }
                paint.chip(centre, item.key, chip_style(SlotKey));
                if (scene.editing) {
                    const PointF free_chip = look_free_chip(m, item);
                    paint.chip(free_chip, item.extra, chip_style(SlotExtra), true);
                    paint.caption({free_chip.X, free_chip.Y + m.chip * 1.75F}, labels_.free_cursor);
                }
                break;
            }
            case BindingType::Aim: {
                paint.ring(centre, pad_radius(m, item), chosen ? accent : with_alpha(accent_, ghost ? 140 : 235),
                    chosen ? line * 1.6F : line, !chosen);
                paint.chip(centre, item.key, chip_style(SlotKey), false, item.mod);
                if (!label.empty()) paint.caption({centre.X, centre.Y + pad_radius(m, item) + m.chip * 0.9F}, label);
                break;
            }
            case BindingType::Cancel:
                if (chosen) paint.ring(centre, m.chip * 1.6F, accent, line);
                paint.chip(centre, item.key, chip_style(SlotKey), false, item.mod);
                captioned(labels_.cancel);
                break;
            case BindingType::Swipe: {
                const PointF end = at(m, item.x2, item.y2);
                Gdiplus::Pen pen(outline, line * 1.4F);
                pen.SetEndCap(Gdiplus::LineCapArrowAnchor);
                g.DrawLine(&pen, centre, end);
                const Gdiplus::SolidBrush knob(outline);
                const REAL size = m.chip * 0.5F;
                if (scene.editing) g.FillEllipse(&knob, end.X - size, end.Y - size, size * 2, size * 2);
                if (chosen) paint.ring(centre, m.chip * 1.6F, accent, line);
                paint.chip(centre, item.key, chip_style(SlotKey), false, item.mod);
                captioned(labels_.swipe);
                break;
            }
            }
        };

        for (std::size_t index = 0; index < map.items.size(); ++index)
            if (live_in(map.items[index], scene.layer)) draw(map.items[index], index, false);

        if (scene.editing && map.uses_origin()) {
            // Where the character stands: skill directions are measured from here.
            const PointF origin = at(m, map.origin_x, map.origin_y);
            const REAL size = m.chip * 0.8F;
            const PointF diamond[]{{origin.X, origin.Y - size}, {origin.X + size, origin.Y},
                {origin.X, origin.Y + size}, {origin.X - size, origin.Y}};
            const bool chosen = scene.selected == OriginIndex;
            const Gdiplus::SolidBrush fill(chosen ? accent : Plate);
            const Gdiplus::Pen pen(chosen ? Ink : accent, line);
            g.FillPolygon(&fill, diamond, 4);
            g.DrawPolygon(&pen, diamond, 4);
            paint.caption({origin.X, origin.Y + m.chip * 1.6F}, labels_.hero);
        }
        if (scene.ghost) draw(*scene.ghost, static_cast<std::size_t>(-1), true);

        // Touch test: where the fingers the app is sending are right now.
        for (const auto& finger : scene.contacts) {
            const PointF spot = at(m, finger.x, finger.y);
            const REAL size = m.chip * 0.9F;
            const Gdiplus::SolidBrush fill(with_alpha(accent_, finger.down ? 215 : 0));
            const Gdiplus::Pen rim(Color(finger.down ? 255 : 150, 255, 255, 255), line * 1.3F);
            g.FillEllipse(&fill, spot.X - size, spot.Y - size, size * 2, size * 2);
            g.DrawEllipse(&rim, spot.X - size, spot.Y - size, size * 2, size * 2);
        }

        if (scene.editing && !scene.hint.empty()) {
            const REAL text_width = paint.text_width(scene.hint, paint.small_font) + m.chip * 1.2F;
            const RectF box((m.width - text_width) / 2, m.chip * 0.5F, text_width, m.chip * 1.6F);
            paint.pill(box, Color(215, 18, 20, 26), Color(0, 0, 0, 0), 0);
            const Gdiplus::SolidBrush ink(Ink);
            g.DrawString(scene.hint.c_str(), static_cast<INT>(scene.hint.size()), &paint.small_font, box,
                &paint.centred, &ink);
        }
        g.Flush();
    }

    POINT position{picture.left, picture.top};
    SIZE size{width, height};
    POINT source{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, scene.editing || scene.test ? BYTE{255} : HintOpacity, AC_SRC_ALPHA};
    UpdateLayeredWindow(window_, screen, &position, &size, memory, &source, 0, &blend, ULW_ALPHA);
    ShowWindow(window_, SW_SHOWNOACTIVATE);

    SelectObject(memory, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
}

OverlayHit Overlay::hit(const KeyMap& map, int layer, int width, int height, UINT dpi, POINT point) {
    const Metrics m = metrics(width, height, dpi);
    const REAL grab = m.chip * 1.35F;
    // Topmost first: later bindings are drawn over earlier ones.
    for (std::size_t reverse = map.items.size(); reverse-- > 0;) {
        const auto& item = map.items[reverse];
        if (!live_in(item, layer)) continue;
        const int index = static_cast<int>(reverse);
        const PointF centre = at(m, item.x, item.y);
        switch (item.type) {
        case BindingType::Stick:
            for (int direction = 0; direction < 4; ++direction)
                if (within(stick_chip(m, item, direction), grab, point)) return {index, SlotUp + direction};
            if (within(centre, grab, point)) return {index, SlotExtra};
            if (within(centre, stick_ring(m, item) + m.chip, point)) return {index, PartBody};
            break;
        case BindingType::Look:
            if (within(look_free_chip(m, item), grab, point)) return {index, SlotExtra};
            if (within(centre, grab, point)) return {index, SlotKey};
            break;
        case BindingType::Aim:
            if (within(centre, pad_radius(m, item), point)) return {index, SlotKey};
            break;
        case BindingType::Swipe:
            if (within(at(m, item.x2, item.y2), grab, point)) return {index, PartEnd};
            if (within(centre, grab, point)) return {index, SlotKey};
            break;
        case BindingType::Macro:
            for (std::size_t path = item.path.size() / 2; path-- > 0;)
                if (within(at(m, item.path[2 * path], item.path[2 * path + 1]), grab, point))
                    return {index, PartPath + static_cast<int>(path)};
            if (within(centre, grab, point)) return {index, SlotKey};
            break;
        case BindingType::Pinch:
            if (within(pinch_chip(m, item, false), grab, point)) return {index, SlotKey};
            if (within(pinch_chip(m, item, true), grab, point)) return {index, SlotExtra};
            if (within(centre, pad_radius(m, item), point)) return {index, PartBody};
            break;
        default:
            if (within(centre, grab, point)) return {index, SlotKey};
            break;
        }
    }
    if (map.uses_origin() && within(at(m, map.origin_x, map.origin_y), grab, point))
        return {OriginIndex, 0};
    return {};
}

} // namespace idesk
