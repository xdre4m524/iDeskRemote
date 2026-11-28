#include "overlay.h"

#include "config.h"

#include <algorithm>

namespace idesk {
namespace {

constexpr wchar_t ClassName[] = L"iDeskRemoteOverlay";
constexpr COLORREF Transparent = RGB(255, 0, 255);
constexpr COLORREF Ink = RGB(255, 255, 255);
constexpr COLORREF Plate = RGB(20, 20, 20);
constexpr COLORREF Accent = RGB(80, 200, 255);
constexpr COLORREF Pending = RGB(255, 90, 60);

void label(HDC dc, int x, int y, const std::wstring& text) {
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    RECT box{x - size.cx / 2 - 5, y - size.cy / 2 - 2, x + size.cx / 2 + 5, y + size.cy / 2 + 2};
    const HBRUSH plate = CreateSolidBrush(Plate);
    FillRect(dc, &box, plate);
    DeleteObject(plate);
    SetTextColor(dc, Ink);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void ring(HDC dc, int x, int y, int radius, COLORREF color) {
    const HPEN pen = CreatePen(PS_SOLID, 2, color);
    const auto old_pen = SelectObject(dc, pen);
    const auto old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, x - radius, y - radius, x + radius, y + radius);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(pen);
}

} // namespace

bool Overlay::create(HINSTANCE instance, HWND owner) {
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.lpszClassName = ClassName;
    RegisterClassW(&window_class);
    window_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        ClassName, L"", WS_POPUP, 0, 0, 0, 0, owner, nullptr, instance, this);
    if (!window_) return false;
    SetLayeredWindowAttributes(window_, Transparent, 0, LWA_COLORKEY);
    return true;
}

void Overlay::show(const RECT& picture, const KeyMap& map, std::optional<POINTFLOAT> pending,
                   const std::wstring& hint) {
    if (!window_) return;
    map_ = map;
    pending_ = pending;
    hint_ = hint;
    SetWindowPos(window_, nullptr, picture.left, picture.top, picture.right - picture.left,
        picture.bottom - picture.top, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
    InvalidateRect(window_, nullptr, TRUE);
}

void Overlay::set_owner(HWND owner) {
    if (window_) SetWindowLongPtrW(window_, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
}

void Overlay::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

void Overlay::paint(HDC dc, const RECT& client) const {
    const HBRUSH clear = CreateSolidBrush(Transparent);
    FillRect(dc, &client, clear);
    DeleteObject(clear);
    const int width = client.right, height = client.bottom;
    if (width <= 0 || height <= 0) return;
    const auto px = [&](float x) { return static_cast<int>(x * static_cast<float>(width)); };
    const auto py = [&](float y) { return static_cast<int>(y * static_cast<float>(height)); };

    const int dpi = static_cast<int>(GetDpiForWindow(window_));
    const HFONT font = CreateFontW(-MulDiv(10, dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
        DEFAULT_PITCH, L"Segoe UI");
    const auto old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    const int dot = MulDiv(14, dpi, 96);

    if (map_.stick) {
        const auto& stick = *map_.stick;
        const int radius = px(stick.radius); // radius is a fraction of the width
        const int x = px(stick.x), y = py(stick.y);
        ring(dc, x, y, radius, Accent);
        label(dc, x, y - radius, widen(key_name(stick.up)));
        label(dc, x - radius, y, widen(key_name(stick.left)));
        label(dc, x, y + radius, widen(key_name(stick.down)));
        label(dc, x + radius, y, widen(key_name(stick.right)));
    }
    if (map_.look) {
        const int x = px(map_.look->x), y = py(map_.look->y);
        ring(dc, x, y, dot, Accent);
        label(dc, x, y, L"look: " + widen(key_name(map_.look->toggle)));
    }
    for (const auto& tap : map_.taps) {
        ring(dc, px(tap.x), py(tap.y), dot, Ink);
        label(dc, px(tap.x), py(tap.y), widen(key_name(tap.key)));
    }
    if (pending_) ring(dc, px(pending_->x), py(pending_->y), dot + 4, Pending);
    if (!hint_.empty()) {
        SIZE size{};
        GetTextExtentPoint32W(dc, hint_.c_str(), static_cast<int>(hint_.size()), &size);
        label(dc, width / 2, std::max<int>(size.cy, MulDiv(16, dpi, 96)), hint_);
    }
    SelectObject(dc, old_font);
    DeleteObject(font);
}

LRESULT CALLBACK Overlay::window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* self = reinterpret_cast<Overlay*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint_struct;
        const HDC dc = BeginPaint(window, &paint_struct);
        RECT client;
        GetClientRect(window, &client);
        if (self) self->paint(dc, client);
        EndPaint(window, &paint_struct);
        return 0;
    }
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

} // namespace idesk
