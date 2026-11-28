#include "ui.h"

#include "image.h"

#include <windowsx.h>
#include <objidl.h>

#include <algorithm>
#include <cmath>

// GDI+ expects the min/max macros that NOMINMAX removes.
namespace Gdiplus {
using std::max;
using std::min;
} // namespace Gdiplus
#include <gdiplus.h>

namespace idesk::ui {
namespace {

constexpr wchar_t ClassName[] = L"iDeskRemoteSidebar";

// Unscaled layout metrics (96 DPI).
constexpr int PanelWidth = 312;
constexpr int OuterPad = 12;
constexpr int CardPad = 12;
constexpr int CardGap = 8;
constexpr int CardRadius = 14;
constexpr int ControlRadius = 9;
constexpr int RowHeight = 34;
constexpr int InfoHeight = 23;
constexpr int ButtonHeight = 34;
constexpr int TallButtonHeight = 50;
constexpr int ArtButtonHeight = 76; // illustration above the label
constexpr int ButtonGap = 8;
constexpr int IconButtonSize = 32;
constexpr int CheckHeight = 46;
constexpr int NoteBoxPad = 11;
constexpr COLORREF White = RGB(255, 255, 255);
constexpr COLORREF Good = RGB(0x2f, 0xb3, 0x5a);
constexpr COLORREF Bad = RGB(0xe5, 0x53, 0x4b);
constexpr COLORREF Waiting = RGB(0xe0, 0x9b, 0x2d);

bool interactive(const Item& item) {
    return item.enabled && (item.kind == Kind::Button || item.kind == Kind::IconButton ||
        item.kind == Kind::Toggle || item.kind == Kind::Slider || item.kind == Kind::Choice);
}

COLORREF mix(COLORREF from, COLORREF to, float amount) {
    const auto channel = [amount](int a, int b) {
        return static_cast<BYTE>(std::lround(static_cast<float>(a) + static_cast<float>(b - a) * amount));
    };
    return RGB(channel(GetRValue(from), GetRValue(to)), channel(GetGValue(from), GetGValue(to)),
        channel(GetBValue(from), GetBValue(to)));
}

void ensure_gdiplus() {
    static ULONG_PTR token = 0;
    if (token) return;
    const Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
}

Gdiplus::Color color_of(COLORREF value) {
    return Gdiplus::Color(255, GetRValue(value), GetGValue(value), GetBValue(value));
}

// Anti-aliased rounded rectangle; a radius of half the height gives a pill.
void fill_round(Gdiplus::Graphics& graphics, const RECT& rect, int radius, COLORREF color) {
    const auto width = static_cast<Gdiplus::REAL>(rect.right - rect.left);
    const auto height = static_cast<Gdiplus::REAL>(rect.bottom - rect.top);
    if (width <= 0 || height <= 0) return;
    const auto x = static_cast<Gdiplus::REAL>(rect.left), y = static_cast<Gdiplus::REAL>(rect.top);
    const Gdiplus::REAL diameter = std::min({static_cast<Gdiplus::REAL>(radius) * 2, width, height});
    const Gdiplus::SolidBrush brush(color_of(color));
    if (diameter < 1) {
        graphics.FillRectangle(&brush, x, y, width, height);
        return;
    }
    Gdiplus::GraphicsPath path;
    path.AddArc(x, y, diameter, diameter, 180, 90);
    path.AddArc(x + width - diameter, y, diameter, diameter, 270, 90);
    path.AddArc(x + width - diameter, y + height - diameter, diameter, diameter, 0, 90);
    path.AddArc(x, y + height - diameter, diameter, diameter, 90, 90);
    path.CloseFigure();
    graphics.FillPath(&brush, &path);
}

void fill_circle(Gdiplus::Graphics& graphics, int centre_x, int centre_y, int radius, COLORREF color) {
    const Gdiplus::SolidBrush brush(color_of(color));
    graphics.FillEllipse(&brush, static_cast<Gdiplus::REAL>(centre_x - radius),
        static_cast<Gdiplus::REAL>(centre_y - radius), static_cast<Gdiplus::REAL>(radius * 2),
        static_cast<Gdiplus::REAL>(radius * 2));
}

// Draws one of the Art illustrations centred in `box`. `unit` is one
// device-independent pixel; `ink` outlines, `accent` marks the finger.
void draw_art(Gdiplus::Graphics& g, int art, const RECT& box, COLORREF ink, COLORREF accent, Gdiplus::REAL unit) {
    using Gdiplus::REAL;
    const REAL cx = static_cast<REAL>(box.left + box.right) / 2, cy = static_cast<REAL>(box.top + box.bottom) / 2;
    const auto tint = [](COLORREF color, int alpha) {
        return Gdiplus::Color(static_cast<BYTE>(alpha), GetRValue(color), GetGValue(color), GetBValue(color));
    };
    Gdiplus::Pen line(tint(ink, 235), 1.7F * unit);
    line.SetStartCap(Gdiplus::LineCapRound);
    line.SetEndCap(Gdiplus::LineCapRound);
    const Gdiplus::SolidBrush finger(tint(accent, 255));
    const auto ring = [&](REAL x, REAL y, REAL radius, const Gdiplus::Pen& pen) {
        g.DrawEllipse(&pen, x - radius, y - radius, radius * 2, radius * 2);
    };
    const auto dot = [&](REAL x, REAL y, REAL radius, const Gdiplus::Brush& brush) {
        g.FillEllipse(&brush, x - radius, y - radius, radius * 2, radius * 2);
    };
    // A line ending in an arrowhead at (x2, y2).
    const auto arrow = [&](REAL x1, REAL y1, REAL x2, REAL y2, const Gdiplus::Color& color) {
        Gdiplus::Pen pen(color, 1.9F * unit);
        pen.SetStartCap(Gdiplus::LineCapRound);
        Gdiplus::AdjustableArrowCap cap(3.2F, 3.2F, TRUE);
        pen.SetCustomEndCap(&cap);
        g.DrawLine(&pen, x1, y1, x2, y2);
    };
    const REAL u = unit;
    switch (art) {
    case ArtTap:
        ring(cx, cy, 13 * u, line);
        dot(cx, cy, 6 * u, finger);
        break;
    case ArtToggle: {
        // A switch in its "on" position.
        const REAL width = 34 * u, height = 18 * u;
        Gdiplus::GraphicsPath track;
        track.AddArc(cx - width / 2, cy - height / 2, height, height, 90, 180);
        track.AddArc(cx + width / 2 - height, cy - height / 2, height, height, 270, 180);
        track.CloseFigure();
        g.DrawPath(&line, &track);
        dot(cx + width / 2 - height / 2, cy, 5.5F * u, finger);
        break;
    }
    case ArtTurbo: {
        // The same tap three times over, fading in from the left.
        const Gdiplus::Pen faint(tint(ink, 90), 1.7F * u), mid(tint(ink, 160), 1.7F * u);
        ring(cx - 11 * u, cy, 9 * u, faint);
        ring(cx, cy, 9 * u, mid);
        ring(cx + 11 * u, cy, 9 * u, line);
        dot(cx + 11 * u, cy, 4.5F * u, finger);
        break;
    }
    case ArtClick: {
        // A dot with the short strokes of a quick tap around it.
        dot(cx, cy + 2 * u, 5.5F * u, finger);
        for (int stroke = 0; stroke < 5; ++stroke) {
            const REAL angle = (-150.0F + 30.0F * static_cast<REAL>(stroke)) * 3.14159265F / 180.0F;
            const REAL dx = std::cos(angle), dy = std::sin(angle);
            g.DrawLine(&line, cx + dx * 10 * u, cy + 2 * u + dy * 10 * u, cx + dx * 15 * u, cy + 2 * u + dy * 15 * u);
        }
        break;
    }
    case ArtStick: {
        ring(cx, cy, 14 * u, line);
        // Direction ticks, and the knob pushed up and to the right.
        const Gdiplus::Pen tick(tint(ink, 130), 1.5F * u);
        g.DrawLine(&tick, cx, cy - 14 * u, cx, cy - 10 * u);
        g.DrawLine(&tick, cx, cy + 10 * u, cx, cy + 14 * u);
        g.DrawLine(&tick, cx - 14 * u, cy, cx - 10 * u, cy);
        g.DrawLine(&tick, cx + 10 * u, cy, cx + 14 * u, cy);
        dot(cx + 4 * u, cy - 4 * u, 6 * u, finger);
        break;
    }
    case ArtLook:
        ring(cx, cy, 10 * u, line);
        g.DrawLine(&line, cx, cy - 16 * u, cx, cy - 6 * u);
        g.DrawLine(&line, cx, cy + 6 * u, cx, cy + 16 * u);
        g.DrawLine(&line, cx - 16 * u, cy, cx - 6 * u, cy);
        g.DrawLine(&line, cx + 6 * u, cy, cx + 16 * u, cy);
        dot(cx, cy, 2.6F * u, finger);
        break;
    case ArtAim: {
        // A skill button with the range ring around it, pulled towards its target.
        Gdiplus::Pen range(tint(ink, 150), 1.5F * u);
        range.SetDashStyle(Gdiplus::DashStyleDash);
        ring(cx - 3 * u, cy + 2 * u, 13 * u, range);
        dot(cx - 3 * u, cy + 2 * u, 5 * u, finger);
        arrow(cx + 2 * u, cy - 3 * u, cx + 15 * u, cy - 13 * u, tint(ink, 235));
        break;
    }
    case ArtCancel:
        ring(cx, cy, 13 * u, line);
        g.DrawLine(&line, cx - 6 * u, cy - 6 * u, cx + 6 * u, cy + 6 * u);
        g.DrawLine(&line, cx + 6 * u, cy - 6 * u, cx - 6 * u, cy + 6 * u);
        break;
    case ArtSwipe:
        dot(cx - 13 * u, cy + 7 * u, 5.5F * u, finger);
        arrow(cx - 7 * u, cy + 4 * u, cx + 16 * u, cy - 9 * u, tint(ink, 235));
        break;
    case ArtScene: {
        // Three sheets, the front one in the accent colour.
        const auto sheet = [&](REAL dx, REAL dy, const Gdiplus::Pen& pen, const Gdiplus::Brush* fill) {
            const Gdiplus::PointF corners[]{{cx + dx, cy + dy - 6 * u}, {cx + dx + 14 * u, cy + dy},
                {cx + dx, cy + dy + 6 * u}, {cx + dx - 14 * u, cy + dy}};
            if (fill) g.FillPolygon(fill, corners, 4);
            g.DrawPolygon(&pen, corners, 4);
        };
        const Gdiplus::Pen faint(tint(ink, 110), 1.6F * u), mid(tint(ink, 180), 1.6F * u), front(tint(accent, 255), 1.6F * u);
        const Gdiplus::SolidBrush wash(tint(accent, 70));
        sheet(0, 8 * u, faint, nullptr);
        sheet(0, 2 * u, mid, nullptr);
        sheet(0, -4 * u, front, &wash);
        break;
    }
    case ArtMacro: {
        // Three taps in a row, joined: first the accent one, then the next two.
        const Gdiplus::Pen link(tint(ink, 130), 1.5F * u);
        g.DrawLine(&link, cx - 14 * u, cy + 5 * u, cx, cy - 6 * u);
        g.DrawLine(&link, cx, cy - 6 * u, cx + 14 * u, cy + 5 * u);
        dot(cx - 14 * u, cy + 5 * u, 5.5F * u, finger);
        ring(cx, cy - 6 * u, 5 * u, line);
        ring(cx + 14 * u, cy + 5 * u, 5 * u, line);
        break;
    }
    case ArtPinch:
        dot(cx - 5 * u, cy + 3 * u, 4.5F * u, finger);
        dot(cx + 5 * u, cy - 3 * u, 4.5F * u, finger);
        arrow(cx - 9 * u, cy + 6 * u, cx - 17 * u, cy + 11 * u, tint(ink, 235));
        arrow(cx + 9 * u, cy - 6 * u, cx + 17 * u, cy - 11 * u, tint(ink, 235));
        break;
    case ArtChat: {
        // A speech bubble with a line of text.
        Gdiplus::GraphicsPath bubble;
        const REAL left = cx - 15 * u, top = cy - 11 * u, width = 30 * u, height = 18 * u, corner = 8 * u;
        bubble.AddArc(left, top, corner, corner, 180, 90);
        bubble.AddArc(left + width - corner, top, corner, corner, 270, 90);
        bubble.AddArc(left + width - corner, top + height - corner, corner, corner, 0, 90);
        bubble.AddLine(cx - 2 * u, top + height, cx - 8 * u, top + height + 6 * u);
        bubble.AddLine(cx - 8 * u, top + height + 6 * u, cx - 8 * u, top + height);
        bubble.AddArc(left, top + height - corner, corner, corner, 90, 90);
        bubble.CloseFigure();
        g.DrawPath(&line, &bubble);
        for (int letter = -1; letter <= 1; ++letter) dot(cx + 7 * u * static_cast<REAL>(letter), cy - 2 * u, 1.8F * u, finger);
        break;
    }
    case ArtCross: {
        const auto key = [&](REAL dx, REAL dy, bool lit) {
            const Gdiplus::SolidBrush wash(tint(accent, 255));
            const Gdiplus::RectF box(cx + dx - 5 * u, cy + dy - 5 * u, 10 * u, 10 * u);
            if (lit) g.FillRectangle(&wash, box);
            else g.DrawRectangle(&line, box);
        };
        key(0, -11 * u, true);
        key(-11 * u, 0, false);
        key(11 * u, 0, false);
        key(0, 11 * u, false);
        break;
    }
    default:
        break;
    }
}

void text(HDC dc, const std::wstring& value, RECT rect, COLORREF color, UINT format) {
    SetTextColor(dc, color);
    DrawTextW(dc, value.c_str(), static_cast<int>(value.size()), &rect,
        format | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
}

int text_width(HDC dc, const std::wstring& value) {
    SIZE size{};
    GetTextExtentPoint32W(dc, value.c_str(), static_cast<int>(value.size()), &size);
    return size.cx;
}

HFONT make_font(const wchar_t* face, int points, int weight, UINT dpi) {
    return CreateFontW(-MulDiv(points, static_cast<int>(dpi), 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

} // namespace

int Sidebar::width_for_dpi(UINT dpi) noexcept { return MulDiv(PanelWidth, static_cast<int>(dpi), 96); }

int Sidebar::scaled(int value) const noexcept {
    return MulDiv(value, static_cast<int>(GetDpiForWindow(window_)), 96);
}

bool Sidebar::create(HINSTANCE instance, HWND parent, Handler handler) {
    ensure_gdiplus();
    handler_ = std::move(handler);
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.lpszClassName = ClassName;
    RegisterClassW(&window_class);
    window_ = CreateWindowExW(0, ClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 0, 0, parent, nullptr, instance, this);
    return window_ != nullptr;
}

void Sidebar::set_logo(HINSTANCE instance, int resource_id) {
    logo_instance_ = instance;
    logo_id_ = resource_id;
    logo_box_ = {};
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void Sidebar::set_theme(const Theme& theme, COLORREF accent) {
    theme_ = theme;
    accent_ = accent;
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void Sidebar::ensure_fonts() {
    const UINT dpi = GetDpiForWindow(window_);
    if (dpi == font_dpi_) return;
    for (HFONT font : {font_, font_bold_, font_title_, font_icon_, font_icon_large_})
        if (font) DeleteObject(font);
    font_dpi_ = dpi;
    font_ = make_font(L"Segoe UI", 9, FW_NORMAL, dpi);
    font_bold_ = make_font(L"Segoe UI", 9, FW_SEMIBOLD, dpi);
    font_title_ = make_font(L"Segoe UI", 13, FW_SEMIBOLD, dpi);
    font_icon_ = make_font(L"Segoe MDL2 Assets", 10, FW_NORMAL, dpi);
    font_icon_large_ = make_font(L"Segoe MDL2 Assets", 13, FW_NORMAL, dpi);
}

void Sidebar::set_items(std::vector<Item> items) {
    if (items == items_) return;
    items_ = std::move(items);
    if (pressed_ >= static_cast<int>(items_.size()) ||
        (pressed_ >= 0 && items_[static_cast<std::size_t>(pressed_)].id != pressed_id_))
        pressed_ = -1;
    if (hover_ >= static_cast<int>(items_.size())) hover_ = -1;
    layout();
    InvalidateRect(window_, nullptr, FALSE);
}

void Sidebar::layout() {
    ensure_fonts();
    RECT client{};
    GetClientRect(window_, &client);
    const int outer = scaled(OuterPad);
    const int card_left = outer, card_right = std::max<int>(client.right - outer, outer + 1);
    const int left = card_left + scaled(CardPad), right = std::max(card_right - scaled(CardPad), left + 1);
    const HDC dc = GetDC(window_);
    const auto old_font = SelectObject(dc, font_);
    rects_.assign(items_.size(), RECT{});
    cards_.clear();
    int y = scaled(6);
    int card_top = -1;
    const auto close_card = [&] {
        if (card_top < 0) return;
        y += scaled(CardPad) - scaled(4);
        cards_.push_back({card_left, card_top, card_right, y});
        y += scaled(CardGap);
        card_top = -1;
    };
    for (std::size_t index = 0; index < items_.size(); ++index) {
        const auto& item = items_[index];
        switch (item.kind) {
        case Kind::Title: {
            close_card();
            // Icon buttons that follow sit at the right end of this row.
            std::size_t buttons = 0;
            while (index + 1 + buttons < items_.size() && items_[index + 1 + buttons].kind == Kind::IconButton)
                ++buttons;
            const int size = scaled(IconButtonSize), gap = scaled(6), height = scaled(40);
            int x = card_right - static_cast<int>(buttons) * size - static_cast<int>(buttons ? buttons - 1 : 0) * gap;
            rects_[index] = {card_left + scaled(4), y, std::max<int>(x - scaled(10), card_left + scaled(5)), y + height};
            for (std::size_t button = 0; button < buttons; ++button) {
                rects_[index + 1 + button] = {x, y + (height - size) / 2, x + size, y + (height + size) / 2};
                x += size + gap;
            }
            index += buttons;
            y += height + scaled(8);
            break;
        }
        case Kind::IconButton: // without a Title before it: its own row, right-aligned
            rects_[index] = {card_right - scaled(IconButtonSize), y, card_right, y + scaled(IconButtonSize)};
            y += scaled(IconButtonSize) + scaled(6);
            break;
        case Kind::Section:
            close_card();
            card_top = y;
            y += scaled(CardPad) - scaled(2);
            if (!item.label.empty()) {
                rects_[index] = {left, y, right, y + scaled(24)};
                y += scaled(28);
            }
            break;
        case Kind::Info:
            rects_[index] = {left, y, right, y + scaled(InfoHeight)};
            y += scaled(InfoHeight);
            break;
        case Kind::Check:
            rects_[index] = {left, y, right, y + scaled(CheckHeight)};
            y += scaled(CheckHeight);
            break;
        case Kind::Button: {
            // Lay out the run of buttons that share this row.
            const int columns = std::max(1, item.columns);
            std::size_t count = 1;
            while (count < static_cast<std::size_t>(columns) && index + count < items_.size() &&
                   items_[index + count].kind == Kind::Button && items_[index + count].columns == columns)
                ++count;
            const int gap = scaled(ButtonGap);
            const int width = (right - left - gap * (columns - 1)) / columns;
            const int height = scaled(item.art ? ArtButtonHeight : item.tall ? TallButtonHeight : ButtonHeight);
            y += scaled(2);
            for (std::size_t column = 0; column < count; ++column) {
                const int x = left + static_cast<int>(column) * (width + gap);
                rects_[index + column] = {x, y, x + width, y + height};
            }
            index += count - 1;
            y += height + scaled(6);
            break;
        }
        case Kind::Toggle:
        case Kind::Slider:
        case Kind::Choice:
            rects_[index] = {left, y, right, y + scaled(RowHeight)};
            y += scaled(RowHeight);
            break;
        case Kind::Note: {
            // An emphasised note (`on`) is a padded box: instructions to follow.
            const int pad = item.on ? scaled(NoteBoxPad) : 0;
            RECT measure{left + pad, 0, right - pad, 0};
            DrawTextW(dc, item.label.c_str(), -1, &measure, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
            y += scaled(2);
            rects_[index] = {left, y, right, y + measure.bottom + pad * 2};
            y += measure.bottom + pad * 2 + scaled(6);
            break;
        }
        case Kind::Gap:
            y += scaled(6);
            break;
        }
    }
    close_card();
    SelectObject(dc, old_font);
    ReleaseDC(window_, dc);
    content_height_ = y + scaled(4);
    clamp_scroll();
}

void Sidebar::clamp_scroll() {
    RECT client{};
    GetClientRect(window_, &client);
    scroll_ = std::clamp(scroll_, 0, std::max<int>(0, content_height_ - client.bottom));
}

void Sidebar::scroll_by(int wheel_delta) {
    const int before = scroll_;
    scroll_ -= MulDiv(wheel_delta, scaled(56), WHEEL_DELTA);
    clamp_scroll();
    if (scroll_ != before) InvalidateRect(window_, nullptr, FALSE);
}

void Sidebar::animate() {
    for (const auto& item : items_) {
        if (item.kind != Kind::Check || item.state != CheckPending) continue;
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
}

void Sidebar::scroll_to_top() {
    if (scroll_ == 0) return;
    scroll_ = 0;
    InvalidateRect(window_, nullptr, FALSE);
}

RECT Sidebar::item_screen_rect(int id) const {
    RECT rect{};
    for (std::size_t index = 0; index < items_.size(); ++index) {
        if (items_[index].id != id || !interactive(items_[index])) continue;
        rect = rects_[index];
        OffsetRect(&rect, 0, -scroll_);
        MapWindowPoints(window_, nullptr, reinterpret_cast<POINT*>(&rect), 2);
        break;
    }
    return rect;
}

int Sidebar::hit(POINT point) const {
    point.y += scroll_;
    for (std::size_t index = 0; index < items_.size(); ++index)
        if (interactive(items_[index]) && PtInRect(&rects_[index], point)) return static_cast<int>(index);
    return -1;
}

RECT Sidebar::slider_track(const RECT& rect) const {
    const int knob = scaled(9);
    return {rect.left + (rect.right - rect.left) * 42 / 100 + knob, rect.top, rect.right - knob, rect.bottom};
}

void Sidebar::slide_to(int index, int x) {
    const auto track = slider_track(rects_[static_cast<std::size_t>(index)]);
    const float position = std::clamp(static_cast<float>(x - track.left) /
        static_cast<float>(std::max<LONG>(1, track.right - track.left)), 0.0F, 1.0F);
    const int id = items_[static_cast<std::size_t>(index)].id;
    items_[static_cast<std::size_t>(index)].position = position;
    InvalidateRect(window_, nullptr, FALSE);
    if (handler_) handler_(id, Event::Slide, position);
}

void Sidebar::paint(HDC target) {
    ensure_fonts();
    RECT client{};
    GetClientRect(window_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    const HDC dc = CreateCompatibleDC(target);
    const HBITMAP bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
    const auto old_bitmap = SelectObject(dc, bitmap);
    const auto old_font = SelectObject(dc, font_);
    SetBkMode(dc, TRANSPARENT);
    const Theme& theme = theme_;
    // Soft tints of the accent for "active" states.
    const COLORREF accent_soft = mix(theme.card, accent_, theme.dark ? 0.28F : 0.16F);
    const COLORREF accent_text = theme.dark ? mix(accent_, White, 0.35F) : mix(accent_, RGB(0, 0, 0), 0.25F);

    // Shapes are drawn with GDI+ (anti-aliased), text with GDI (ClearType).
    // Each pass finishes before the other starts on the same bitmap.
    {
        Gdiplus::Graphics graphics(dc);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        graphics.Clear(color_of(theme.background));
        for (RECT card : cards_) {
            OffsetRect(&card, 0, -scroll_);
            if (card.bottom >= 0 && card.top <= client.bottom) fill_round(graphics, card, scaled(CardRadius), theme.card);
        }
        for (std::size_t index = 0; index < items_.size(); ++index) {
            const auto& item = items_[index];
            RECT rect = rects_[index];
            OffsetRect(&rect, 0, -scroll_);
            if (rect.bottom < 0 || rect.top > client.bottom) continue;
            const bool pressed = static_cast<int>(index) == pressed_;
            const bool hover = static_cast<int>(index) == hover_ && pressed_ < 0;
            const int middle = (rect.top + rect.bottom) / 2;
            switch (item.kind) {
            case Kind::Button: {
                COLORREF fill = theme.surface;
                if (!item.enabled) fill = mix(theme.card, theme.surface, 0.45F);
                else if (item.primary) fill = pressed ? mix(accent_, RGB(0, 0, 0), 0.18F)
                    : hover ? mix(accent_, White, 0.12F) : accent_;
                else if (pressed) fill = mix(theme.surface_hover, accent_, 0.35F);
                else if (item.on) fill = hover ? mix(accent_soft, accent_, 0.15F) : accent_soft;
                else if (hover) fill = theme.surface_hover;
                fill_round(graphics, rect, scaled(ControlRadius), fill);
                if (item.art) {
                    RECT picture = rect;
                    picture.top += scaled(8);
                    picture.bottom -= scaled(26); // the label's strip
                    draw_art(graphics, item.art, picture, item.enabled ? theme.text : theme.text_off,
                        item.enabled ? accent_ : theme.text_off, static_cast<Gdiplus::REAL>(scaled(100)) / 100.0F);
                }
                break;
            }
            case Kind::IconButton: {
                COLORREF fill = pressed ? mix(theme.surface_hover, accent_, 0.35F)
                    : item.on ? accent_soft : hover ? theme.surface_hover : theme.card;
                fill_round(graphics, rect, scaled(IconButtonSize), fill);
                break;
            }
            case Kind::Toggle: {
                const int width = scaled(40), height = scaled(22);
                const RECT track{rect.right - width, middle - height / 2, rect.right, middle - height / 2 + height};
                const COLORREF fill = !item.enabled ? mix(theme.card, theme.track, 0.5F)
                    : item.on ? (hover ? mix(accent_, White, 0.12F) : accent_)
                    : hover ? mix(theme.track, theme.text_muted, 0.25F) : theme.track;
                fill_round(graphics, track, height, fill);
                const int knob = height / 2 - scaled(3);
                const int x = item.on ? track.right - height / 2 : track.left + height / 2;
                fill_circle(graphics, x, middle, knob, item.enabled ? White : mix(White, theme.track, 0.5F));
                break;
            }
            case Kind::Slider: {
                const RECT track = slider_track(rect);
                const int half = scaled(2);
                const int x = track.left + static_cast<int>(item.position * static_cast<float>(track.right - track.left));
                fill_round(graphics, {track.left, middle - half, track.right, middle + half}, scaled(4), theme.track);
                if (item.enabled)
                    fill_round(graphics, {track.left, middle - half, std::max<int>(x, track.left + half * 2), middle + half},
                        scaled(4), accent_);
                const int knob = scaled(hover || pressed ? 9 : 8);
                fill_circle(graphics, x, middle, knob, item.enabled ? accent_ : theme.track);
                fill_circle(graphics, x, middle, knob - scaled(4), theme.card);
                break;
            }
            case Kind::Choice: {
                RECT box = rect;
                box.left = rect.left + (rect.right - rect.left) * 42 / 100;
                InflateRect(&box, 0, -scaled(3));
                fill_round(graphics, box, scaled(ControlRadius),
                    !item.enabled ? mix(theme.card, theme.surface, 0.45F) : hover || pressed ? theme.surface_hover : theme.surface);
                break;
            }
            case Kind::Check: {
                const int radius = scaled(11), centre = rect.left + radius;
                if (item.state == CheckPending) {
                    // A turning arc on a faint ring.
                    const auto diameter = static_cast<Gdiplus::REAL>(radius * 2 - scaled(3));
                    const auto x = static_cast<Gdiplus::REAL>(centre) - diameter / 2;
                    const auto y = static_cast<Gdiplus::REAL>(middle) - diameter / 2;
                    const Gdiplus::Pen ring(color_of(theme.track), static_cast<Gdiplus::REAL>(scaled(2)));
                    Gdiplus::Pen arc(color_of(accent_), static_cast<Gdiplus::REAL>(scaled(2)));
                    arc.SetStartCap(Gdiplus::LineCapRound);
                    arc.SetEndCap(Gdiplus::LineCapRound);
                    graphics.DrawEllipse(&ring, x, y, diameter, diameter);
                    graphics.DrawArc(&arc, x, y, diameter, diameter,
                        static_cast<Gdiplus::REAL>((GetTickCount64() * 36 / 100) % 360), 100);
                } else if (item.state == CheckTodo) {
                    const auto diameter = static_cast<Gdiplus::REAL>(radius * 2 - scaled(3));
                    const Gdiplus::Pen ring(color_of(theme.track), static_cast<Gdiplus::REAL>(scaled(2)));
                    graphics.DrawEllipse(&ring, static_cast<Gdiplus::REAL>(centre) - diameter / 2,
                        static_cast<Gdiplus::REAL>(middle) - diameter / 2, diameter, diameter);
                } else {
                    fill_circle(graphics, centre, middle, radius,
                        item.state == CheckOk ? Good : item.state == CheckFailed ? Bad : Waiting);
                }
                break;
            }
            case Kind::Note:
                if (item.on) fill_round(graphics, rect, scaled(ControlRadius), theme.surface);
                break;
            default:
                break;
            }
        }
        if (content_height_ > client.bottom) { // scroll position indicator
            const int height = std::max<int>(scaled(28), client.bottom * client.bottom / content_height_);
            const int top = (client.bottom - height) * scroll_ / std::max<int>(1, content_height_ - client.bottom);
            fill_round(graphics, {client.right - scaled(6), top + scaled(2), client.right - scaled(3), top + height - scaled(2)},
                scaled(3), theme.track);
        }
        graphics.Flush(Gdiplus::FlushIntentionSync);
    }

    for (std::size_t index = 0; index < items_.size(); ++index) {
        const auto& item = items_[index];
        RECT rect = rects_[index];
        OffsetRect(&rect, 0, -scroll_);
        if (rect.bottom < 0 || rect.top > client.bottom) continue;
        const COLORREF label_color = item.enabled ? theme.text : theme.text_off;
        switch (item.kind) {
        case Kind::Title: {
            if (item.on && logo_id_) {
                const SIZE box{rect.right - rect.left, rect.bottom - rect.top - scaled(12)};
                const COLORREF ink = theme.dark ? theme.text : CLR_INVALID;
                if (box.cx != logo_box_.cx || box.cy != logo_box_.cy || ink != logo_ink_) {
                    if (logo_) DeleteObject(logo_);
                    logo_ = load_png_resource(logo_instance_, logo_id_, box.cx, box.cy, logo_size_, ink);
                    logo_box_ = box;
                    logo_ink_ = ink;
                }
                if (logo_) {
                    const HDC source = CreateCompatibleDC(dc);
                    const auto old_logo = SelectObject(source, logo_);
                    const BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                    AlphaBlend(dc, rect.left, (rect.top + rect.bottom - logo_size_.cy) / 2, logo_size_.cx,
                        logo_size_.cy, source, 0, 0, logo_size_.cx, logo_size_.cy, blend);
                    SelectObject(source, old_logo);
                    DeleteDC(source);
                    break;
                }
            }
            SelectObject(dc, font_title_);
            text(dc, item.label, rect, theme.text, DT_LEFT);
            SelectObject(dc, font_);
            break;
        }
        case Kind::IconButton:
            SelectObject(dc, font_icon_large_);
            text(dc, std::wstring(1, item.icon), rect, item.on ? accent_text : item.enabled ? theme.text_muted : theme.text_off,
                DT_CENTER);
            SelectObject(dc, font_);
            break;
        case Kind::Section:
            SelectObject(dc, font_bold_);
            text(dc, item.label, rect, theme.text, DT_LEFT);
            SelectObject(dc, font_);
            break;
        case Kind::Info: {
            RECT label = rect, value = rect;
            label.right = rect.left + (rect.right - rect.left) * 36 / 100;
            value.left = label.right;
            text(dc, item.label, label, theme.text_muted, DT_LEFT);
            text(dc, item.value, value, item.on ? accent_text : theme.text, DT_RIGHT);
            break;
        }
        case Kind::Button: {
            const COLORREF ink = !item.enabled ? theme.text_off : item.primary ? White
                : item.on ? accent_text : theme.text;
            if (item.art) {
                // The illustration was drawn with the shapes; the label sits under it.
                RECT caption = rect;
                caption.top = rect.bottom - scaled(27);
                caption.bottom -= scaled(6);
                InflateRect(&caption, -scaled(3), 0);
                text(dc, item.label, caption, ink, DT_CENTER);
                break;
            }
            if (item.tall) {
                RECT glyph = rect, caption = rect;
                glyph.bottom = rect.top + (rect.bottom - rect.top) * 58 / 100;
                glyph.top += scaled(6);
                caption.top = glyph.bottom - scaled(2);
                caption.bottom -= scaled(5);
                SelectObject(dc, font_icon_large_);
                text(dc, std::wstring(1, item.icon), glyph, item.enabled && !item.on ? theme.text_muted : ink, DT_CENTER);
                SelectObject(dc, font_);
                text(dc, item.label, caption, ink, DT_CENTER);
                break;
            }
            RECT label = rect;
            InflateRect(&label, -scaled(8), 0);
            if (item.icon) {
                // Icon and label are centred together.
                const int gap = scaled(7);
                SelectObject(dc, font_icon_);
                const int icon_width = text_width(dc, std::wstring(1, item.icon));
                SelectObject(dc, font_);
                const int total = std::min<int>(label.right - label.left, icon_width + gap + text_width(dc, item.label));
                RECT glyph = label;
                glyph.left = (label.left + label.right - total) / 2;
                glyph.right = glyph.left + icon_width;
                label.left = glyph.right + gap;
                label.right = glyph.left + total;
                SelectObject(dc, font_icon_);
                text(dc, std::wstring(1, item.icon), glyph, ink, DT_LEFT);
                SelectObject(dc, font_);
                text(dc, item.label, label, ink, DT_LEFT);
            } else {
                text(dc, item.label, label, ink, DT_CENTER);
            }
            break;
        }
        case Kind::Toggle: {
            RECT label = rect;
            label.right = rect.right - scaled(48);
            text(dc, item.label, label, label_color, DT_LEFT);
            break;
        }
        case Kind::Slider: {
            RECT label = rect;
            label.right = rect.left + (rect.right - rect.left) * 42 / 100;
            text(dc, item.label, label, label_color, DT_LEFT);
            break;
        }
        case Kind::Choice: {
            RECT label = rect, value = rect, arrow = rect;
            label.right = rect.left + (rect.right - rect.left) * 42 / 100 - scaled(4);
            value.left = label.right + scaled(4) + scaled(11);
            value.right = rect.right - scaled(26);
            arrow.left = rect.right - scaled(26);
            arrow.right = rect.right - scaled(4);
            text(dc, item.label, label, label_color, DT_LEFT);
            text(dc, item.value, value, label_color, DT_LEFT);
            SelectObject(dc, font_icon_);
            text(dc, std::wstring(1, icon::ChevronDown), arrow, theme.text_muted, DT_CENTER);
            SelectObject(dc, font_);
            break;
        }
        case Kind::Check: {
            const int radius = scaled(11);
            if (item.state != CheckPending && item.state != CheckTodo) { // the mark inside the coloured circle
                RECT mark{rect.left, rect.top, rect.left + radius * 2, rect.bottom};
                if (item.state == CheckAction) {
                    SelectObject(dc, font_bold_);
                    text(dc, L"!", mark, White, DT_CENTER);
                } else {
                    SelectObject(dc, font_icon_);
                    text(dc, std::wstring(1, item.state == CheckOk ? icon::Check : icon::Close), mark, White, DT_CENTER);
                }
            }
            RECT title = rect, detail = rect;
            title.left = detail.left = rect.left + radius * 2 + scaled(12);
            if (item.value.empty()) {
                SelectObject(dc, font_bold_);
                text(dc, item.label, title, theme.text, DT_LEFT);
            } else {
                const int middle = (rect.top + rect.bottom) / 2;
                title.top = rect.top + scaled(4);
                title.bottom = middle + scaled(1);
                detail.top = middle;
                detail.bottom = rect.bottom - scaled(4);
                SelectObject(dc, font_bold_);
                text(dc, item.label, title, theme.text, DT_LEFT);
                SelectObject(dc, font_);
                text(dc, item.value, detail, item.state == CheckFailed ? mix(Bad, theme.text, 0.25F)
                    : item.state == CheckAction ? mix(Waiting, theme.text, 0.3F) : theme.text_muted, DT_LEFT);
            }
            SelectObject(dc, font_);
            break;
        }
        case Kind::Note:
            if (item.on) InflateRect(&rect, -scaled(NoteBoxPad), -scaled(NoteBoxPad));
            SetTextColor(dc, item.on ? theme.text : theme.text_muted);
            DrawTextW(dc, item.label.c_str(), -1, &rect, DT_WORDBREAK | DT_NOPREFIX);
            break;
        case Kind::Gap:
            break;
        }
    }
    SelectObject(dc, old_font);
    BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

LRESULT Sidebar::handle(UINT message, WPARAM wparam, LPARAM lparam) {
    const POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint_struct;
        paint(BeginPaint(window_, &paint_struct));
        EndPaint(window_, &paint_struct);
        return 0;
    }
    case WM_PRINTCLIENT: // lets the panel be drawn into any DC (snapshots, PrintWindow)
        paint(reinterpret_cast<HDC>(wparam));
        return 0;
    case WM_SIZE:
        layout();
        InvalidateRect(window_, nullptr, FALSE);
        return 0;
    case WM_MOUSEMOVE: {
        if (!tracking_leave_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            tracking_leave_ = TrackMouseEvent(&track) != FALSE;
        }
        if (pressed_ >= 0 && items_[static_cast<std::size_t>(pressed_)].kind == Kind::Slider) {
            slide_to(pressed_, point.x);
            return 0;
        }
        const int over = hit(point);
        if (over != hover_) {
            hover_ = over;
            InvalidateRect(window_, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_leave_ = false;
        if (hover_ != -1) {
            hover_ = -1;
            InvalidateRect(window_, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        const int over = hit(point);
        if (over < 0) return 0;
        const auto& item = items_[static_cast<std::size_t>(over)];
        pressed_ = over;
        pressed_id_ = item.id;
        pressed_hold_ = item.kind == Kind::Button && item.hold;
        SetCapture(window_);
        InvalidateRect(window_, nullptr, FALSE);
        if (item.kind == Kind::Slider) slide_to(over, point.x);
        else if (pressed_hold_ && handler_) handler_(pressed_id_, Event::Press, 0);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (GetCapture() != window_) return 0;
        const bool was_slider = pressed_ >= 0 &&
            items_[static_cast<std::size_t>(pressed_)].kind == Kind::Slider;
        const bool inside = pressed_ >= 0 && hit(point) == pressed_;
        const int id = pressed_id_;
        const bool hold = pressed_hold_;
        pressed_ = -1;
        pressed_hold_ = false;
        ReleaseCapture();
        InvalidateRect(window_, nullptr, FALSE);
        if (!handler_ || was_slider) return 0;
        if (hold) handler_(id, Event::Release, 0);
        else if (inside) handler_(id, Event::Click, 0);
        return 0;
    }
    case WM_CAPTURECHANGED:
        // Losing the mouse mid-press must still release a held button.
        if (pressed_hold_) {
            pressed_hold_ = false;
            if (handler_) handler_(pressed_id_, Event::Release, 0);
        }
        if (pressed_ != -1) {
            pressed_ = -1;
            InvalidateRect(window_, nullptr, FALSE);
        }
        return 0;
    default:
        return DefWindowProcW(window_, message, wparam, lparam);
    }
}

LRESULT CALLBACK Sidebar::window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        auto* self = static_cast<Sidebar*>(create->lpCreateParams);
        self->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Sidebar*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return self ? self->handle(message, wparam, lparam) : DefWindowProcW(window, message, wparam, lparam);
}

void draw_edge_handle(HDC dc, const RECT& rect, const Theme& theme, COLORREF accent, bool hover, UINT dpi) {
    ensure_gdiplus();
    const int radius = MulDiv(8, static_cast<int>(dpi), 96);
    {
        Gdiplus::Graphics graphics(dc);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        graphics.Clear(color_of(theme.view));
        // Rounded on the right only: the tab grows out of the window edge.
        RECT body = rect;
        body.left -= radius;
        fill_round(graphics, body, radius, hover ? accent : theme.surface);
        graphics.Flush(Gdiplus::FlushIntentionSync);
    }
    const HFONT font = make_font(L"Segoe MDL2 Assets", 8, FW_NORMAL, dpi);
    const auto old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    text(dc, std::wstring(1, icon::ChevronRight), rect, hover ? White : theme.text_muted, DT_CENTER);
    SelectObject(dc, old_font);
    DeleteObject(font);
}

} // namespace idesk::ui
