// Renders the control panel off-screen and saves it as a PNG, so its look
// (logo header, cards, buttons, switches, themes) can be checked without
// showing a window.
//
// Usage: ui_snapshot <output.png> [theme-key] [accent-key]
#include <windows.h>
#include <objbase.h>

#include "resource.h"
#include "screenshot.h"
#include "ui.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace idesk;

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::printf("usage: ui_snapshot <output.png> [theme-key] [accent-key]\n");
        return 2;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    const std::wstring theme_key = argc > 2 ? argv[2] : L"dark";
    const std::wstring accent_key = argc > 3 ? argv[3] : L"blue";
    ui::Theme theme = ui::Themes[0];
    for (const auto& candidate : ui::Themes)
        if (theme_key == candidate.key) theme = candidate;
    COLORREF accent = ui::Accents[0].color;
    for (const auto& candidate : ui::Accents)
        if (accent_key == candidate.key) accent = candidate.color;

    // A never-shown host window; the panel is drawn into a memory bitmap.
    WNDCLASSW host_class{};
    host_class.lpfnWndProc = DefWindowProcW;
    host_class.hInstance = instance;
    host_class.lpszClassName = L"iDeskRemoteSnapshotHost";
    RegisterClassW(&host_class);
    const HWND host = CreateWindowExW(0, host_class.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10,
        nullptr, nullptr, instance, nullptr);
    ui::Sidebar sidebar;
    if (!host || !sidebar.create(instance, host, [](int, ui::Event, float) {})) return 1;
    sidebar.set_logo(instance, IDR_LOGO);
    sidebar.set_theme(theme, accent);

    using ui::Item;
    using ui::Kind;
    namespace icon = ui::icon;
    const auto button = [](int id, const wchar_t* label, wchar_t glyph, int columns) {
        return Item{Kind::Button, id, label, {}, false, true, false, 0, columns, glyph};
    };
    const auto tall = [&](int id, const wchar_t* label, wchar_t glyph, bool enabled) {
        Item item = button(id, label, glyph, 3);
        item.tall = true;
        item.enabled = enabled;
        return item;
    };
    Item connect = button(1, L"Ngắt kết nối", icon::Unlink, 1);
    Item popout = button(3, L"Gắn lại", icon::Dock, 2);
    popout.on = true;
    std::vector<Item> items{
        {Kind::Title, 0, L"iDeskRemote", {}, true},
        {Kind::IconButton, 90, {}, {}, false, true, false, 0, 1, icon::Settings},
        {Kind::IconButton, 91, {}, {}, false, true, false, 0, 1, icon::ChevronLeft},
        {Kind::Section, 0, L"Thiết bị"},
        {Kind::Info, 0, L"Máy", L"iPhone (xem thử)"},
        {Kind::Info, 0, L"Phiên bản", L"iPhone14,7 · iOS 26.2"},
        {Kind::Info, 0, L"Trạng thái", L"Đang phát", true},
        connect,
        {Kind::Section, 0, L"Màn hình"},
        {Kind::Info, 0, L"Hình ảnh", L"1170×2532 · 60 fps"},
        popout,
        button(4, L"Toàn màn hình", icon::FullScreen, 2),
        button(5, L"Chụp ảnh", icon::Camera, 2),
        button(6, L"Thư mục ảnh", icon::Folder, 2),
        {Kind::Choice, 7, L"Kích thước", L"Vừa màn hình"},
        {Kind::Toggle, 8, L"Âm thanh trên PC", {}, true},
        {Kind::Slider, 9, L"Âm lượng", {}, false, true, false, 0.7F},
        {Kind::Section, 0, L"Điều khiển"},
        {Kind::Info, 0, L"Trạng thái", L"Sẵn sàng · 0.03 ms", true},
        {Kind::Toggle, 10, L"Gửi chạm và phím", {}, true},
        tall(11, L"Home", icon::Home, true),
        tall(12, L"Đa nhiệm", icon::Switcher, true),
        tall(13, L"Khoá", icon::Lock, true),
        tall(14, L"Âm −", icon::VolumeDown, false),
        tall(15, L"Âm +", icon::VolumeUp, false),
        tall(16, L"Tắt tiếng", icon::Mute, false),
        {Kind::Section, 0, L"Map phím"},
        {Kind::Toggle, 17, L"Dùng map phím (F1)", {}, false},
        {Kind::Choice, 18, L"Hồ sơ", L"default"},
        {Kind::Info, 0, L"Nội dung", L"3 điểm chạm · cần"},
        button(19, L"Sửa map (F2)", icon::Edit, 2),
        button(20, L"Nạp lại (F5)", icon::Refresh, 2),
        {Kind::Note, 0, L"Ghi chú mẫu: chữ phụ được xuống dòng trong thẻ."},
    };
    items[7].primary = theme_key == L"light"; // show the primary style in one of the snapshots
    const int dpi = static_cast<int>(GetDpiForWindow(host));
    const int width = ui::Sidebar::width_for_dpi(static_cast<UINT>(dpi));
    const int height = MulDiv(930, dpi, 96);
    MoveWindow(sidebar.window(), 0, 0, width, height, FALSE);
    sidebar.set_items(std::move(items));

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const HDC dc = CreateCompatibleDC(nullptr);
    const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) return 1;
    SelectObject(dc, bitmap);
    SendMessageW(sidebar.window(), WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
    GdiFlush();

    // A full repaint runs on the thread that also handles input, so its cost
    // is input latency whenever the panel changes. Report it.
    LARGE_INTEGER frequency{}, started{}, finished{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&started);
    constexpr int Rounds = 40;
    for (int round = 0; round < Rounds; ++round)
        SendMessageW(sidebar.window(), WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
    GdiFlush();
    QueryPerformanceCounter(&finished);
    std::printf("full repaint: %.2f ms\n", static_cast<double>(finished.QuadPart - started.QuadPart) * 1000.0 /
        static_cast<double>(frequency.QuadPart) / Rounds);

    // GDI leaves the alpha byte at zero; PNG needs it opaque.
    const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
    std::vector<std::uint8_t> pixels(static_cast<std::uint8_t*>(bits), static_cast<std::uint8_t*>(bits) + count);
    for (std::size_t index = 3; index < count; index += 4) pixels[index] = 255;
    const bool saved = save_png(argv[1], static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), pixels);
    std::printf(saved ? "saved %dx%d\n" : "could not save %dx%d\n", width, height);
    return saved ? 0 : 1;
}
