// iDeskRemote: view an iPhone over USB and drive it with keyboard and mouse.
//
// A thin Win32 shell around two engines taken from iPhoneMirror (GPL-3.0):
// iPhoneMirror.Core.dll captures, decodes and presents the screen, and the
// Python HID bridge injects touches and keys. This file owns the windows
// (control panel, view, pop-out view), turns keyboard/mouse input into
// touches, and keeps the two engines in step.
#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objbase.h>

#include <iPhoneMirror/CoreApi.h>

#include "bridge.h"
#include "config.h"
#include "keymap.h"
#include "overlay.h"
#include "pointer.h"
#include "gamepad.h"
#include "resource.h"
#include "screenshot.h"
#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <thread>
#include <vector>

namespace {

using namespace idesk;
namespace im = iPhoneMirror;

constexpr wchar_t AppVersion[] = L"0.2";
constexpr wchar_t MainClass[] = L"iDeskRemoteMain";
constexpr wchar_t PanelClass[] = L"iDeskRemoteViewPanel";
constexpr wchar_t VideoClass[] = L"iDeskRemoteVideo";
constexpr wchar_t StatusClass[] = L"iDeskRemoteStatus";
constexpr wchar_t PopoutClass[] = L"iDeskRemoteView";
constexpr wchar_t HandleClass[] = L"iDeskRemoteHandle";
// Fixed title so a capture tool (OBS Window Capture) can always find the window.
constexpr wchar_t PopoutTitle[] = L"iDeskRemote View";
constexpr UINT MsgWorkDone = WM_APP + 1;
constexpr UINT MsgBridgeChanged = WM_APP + 2;
constexpr UINT MsgSetupSnapshot = WM_APP + 3; // lParam: SetupSnapshot*
constexpr UINT MsgSetupReveal = WM_APP + 4;   // lParam: std::string* (bridge event code)
constexpr UINT_PTR TimerStatus = 1;
constexpr UINT_PTR TimerMapper = 2; // drives timed bindings (rapid fire, swipes, look idle)
constexpr UINT_PTR TimerWheel = 3;
constexpr UINT_PTR TimerSetup = 4;
constexpr UINT_PTR TimerPointer = 5;
constexpr UINT_PTR TimerPad = 6;  // reads the gamepad
constexpr UINT_PTR TimerTest = 7; // redraws the touch test view
constexpr int MouseContact = 0;
constexpr int WheelContact = 3;
// One wheel notch drags the finger this fraction of the picture height.
constexpr float WheelStep = 0.05F;
// The wheel finger lifts after this pause, so scrolling stops without a fling.
constexpr UINT WheelIdleMs = 140;
// The core rounds the picture's corners like the phone's glass by default
// (these are its built-in values). The pop-out view is shown square instead.
constexpr float ScreenCornerRadius = 0.1784F;
constexpr float ScreenCornerExponent = 2.36F;
constexpr std::uint16_t ConsumerPage = 0x0C;
constexpr std::uint16_t HomeUsage = 0x40, LockUsage = 0x30, VolumeUpUsage = 0xE9,
    VolumeDownUsage = 0xEA, MuteUsage = 0xE2;
// Held while this process owns the iPhone's USB link, including the seconds
// after the window closes while the phone's USB configuration is restored.
constexpr wchar_t DeviceMutexName[] = L"Local\\iDeskRemote.Device";

enum class Phase {
    WaitingForPrevious, // an earlier instance is still handing the phone back
    Idle,               // not connected and not trying
    WaitingForDevice,   // will connect as soon as an iPhone shows up
    Starting,
    Running,
    Stopping,
    Failed,
};

// Control panel item ids.
enum Id : int {
    IdConnect = 1, IdAutoConnect,
    IdPopOut, IdFullscreen, IdScreenshot, IdOpenShots, IdScale, IdOnTop, IdAudio, IdVolume,
    IdControl, IdHome, IdSwitcher, IdLock, IdVolumeUp, IdVolumeDown, IdMute,
    IdMapping, IdProfile, IdEdit, IdReload,
    IdRate, IdDecoder, IdTurns, IdHidePanel,
    // Settings page
    IdSettings, IdCloseSettings, IdLanguage, IdTheme, IdAccent, IdCorners,
    IdOpenLog, IdOpenConfig, IdOpenFolder, IdRerunSetup,
    // Start-up check screen
    IdSetupStart, IdSetupSkip, IdRecheck, IdFixApple, IdFixDriver, IdFixBridge, IdReveal,
    IdSetupGuide, // in the app: open the phone setup from the control card
    IdEdgeSwipe, IdLowLatency, IdKeyHints,
    // Key map editor page
    IdEditDone, IdNewProfile, IdDeleteBinding, IdSpecialKey, IdTapMode,
    IdSize, IdSensitivity, IdTurboRate, IdDuration, IdBoost, IdReach,
    IdUndo, IdRedo, IdRename, IdDrag, IdPress, IdCast, IdSensY, IdInvert, IdAdsSens, IdLayerOf,
    IdSceneTarget, IdSceneMode, IdMacroMs, IdLoop, IdAddPoint, IdRemovePoint, IdRamp, IdPad, IdTouchTest,
    IdEditLayerFirst, IdEditLayerLast = IdEditLayerFirst + LayerCount - 1,
    IdSlotFirst, IdSlotLast = IdSlotFirst + SlotAlt,
    IdAddFirst, IdAddLast = IdAddFirst + 15,
};
// Editor: nothing is being dragged.
constexpr int NoDrag = -100;

// A piece of interface text in both supported languages.
struct Text {
    std::wstring vi, en;
};

struct SessionResult {
    std::int32_t code{};
    im::SessionHandle handle{};
    std::wstring error;
};

// What the start-up check found, gathered off the UI thread.
struct SetupSnapshot {
    bool apple_installed{}, apple_running{}; // Apple Mobile Device Service
    bool driver_files{};                     // libusb0 present in the system folders
    bool bridge_script{}, bridge_ready{};    // bridge script exists / and its Python too
    bool phone{}, trusted{}, filter{};       // an iPhone on USB / paired / capture filter attached
    std::wstring udid, name, model;
    int developer{-1};                       // Developer Mode: -1 checking, 0 off, 1 on, 2 unknown
};

struct Setup {
    bool active{};        // the check screen is showing instead of the app
    bool wizard{};        // first run: also walk through the phone steps
    bool have_snapshot{};
    SetupSnapshot snapshot;
    ULONGLONG shown_at{};
    HANDLE fixer{};       // repair script that is running, if any
    int fixing{};         // the item id it repairs
    bool replug_needed{}; // the driver was just attached; the phone must be re-plugged
    std::thread prober;
    std::atomic<bool> stop{}, recheck{};
    // True while the prober thread is still talking to the phone. A capture
    // must not start until it has finished its last round.
    std::atomic<bool> probing{};
    // "Show the Developer Mode switch": the bridge is asked to reveal it.
    std::thread revealer;
    bool revealing{};
    std::string reveal_code;   // how the last reveal ended (bridge event code)
    std::wstring skipped_udid; // setup was skipped for this phone; do not reopen it this run
    bool open_after_stop{};    // open the phone setup once the current disconnect finishes
};

// Rotates picture coordinates into the device's touch space.
class DeviceSink final : public TouchSink {
public:
    explicit DeviceSink(Bridge& bridge) : bridge_(bridge) {}
    void set_turns(int turns) noexcept { turns_ = turns & 3; }
    // A finger the app is sending, in picture coordinates (for the touch test view).
    struct Finger {
        int id;
        float x, y;
        bool down;
        ULONGLONG changed;
    };
    [[nodiscard]] const std::vector<Finger>& fingers() const noexcept { return fingers_; }
    // Lifted fingers stay visible for a moment, then are forgotten.
    void forget_lifted(ULONGLONG now) {
        std::erase_if(fingers_, [now](const Finger& finger) { return !finger.down && now - finger.changed > 180; });
    }
    void touch(const TouchEvent& event, int delay_ms = 0) override {
        const auto known = std::find_if(fingers_.begin(), fingers_.end(),
            [&](const Finger& finger) { return finger.id == event.id; });
        const Finger finger{event.id, event.x, event.y, event.action != TouchAction::Up, GetTickCount64()};
        if (known != fingers_.end()) *known = finger;
        else if (event.action == TouchAction::Down && fingers_.size() < 16) fingers_.push_back(finger);
        TouchEvent mapped = event;
        switch (turns_) {
        case 1: mapped.x = 1 - event.y; mapped.y = event.x; break;
        case 2: mapped.x = 1 - event.x; mapped.y = 1 - event.y; break;
        case 3: mapped.x = event.y; mapped.y = 1 - event.x; break;
        default: break;
        }
        bridge_.touch(mapped, delay_ms);
    }

private:
    Bridge& bridge_;
    int turns_{};
    std::vector<Finger> fingers_;
};

struct App {
    HINSTANCE instance{};
    HWND main{};   // control panel + docked view
    HWND panel{};  // the view: hosts `video` and `status`; child of main or popout
    HWND video{};  // the renderer draws here; receives mouse input
    HWND status{}; // text shown over the view while there is no picture
    HWND popout{}; // separate top-level window holding the view, when popped out
    HWND handle{}; // small tab at the view's left edge that brings a hidden panel back
    bool handle_hover{};
    bool settings_page{}; // the panel shows Settings instead of the main controls
    ui::Sidebar sidebar;
    ui::Sidebar setup_panel; // the start-up check screen, centred in the main window
    Setup setup;
    HANDLE device_mutex{};
    std::wstring directory;
    Config config;
    bool config_dirty{};
    bool demo{}; // --demo: show the interface without touching any device

    Phase phase{Phase::Idle};
    std::wstring udid, device_name, device_model;
    Text message; // shown in place of the picture; empty while there is video
    std::wstring notice; // short message shown in the panel for a few seconds
    ULONGLONG notice_until{};
    im::SessionHandle session{};
    bool streaming{};
    std::uint32_t video_width{}, video_height{};
    double fps{};
    int device_poll{};

    // One background job at a time (connect, disconnect, stop control).
    std::thread worker;
    bool busy{};
    std::function<void()> work_done;
    std::shared_ptr<SessionResult> creating;

    Bridge bridge;
    DeviceSink sink{bridge};
    KeyMapper mapper{sink};
    KeyMap keymap;
    Overlay overlay;
    bool bridge_started{};
    BridgeState last_bridge_state{BridgeState::Stopped};

    bool mapping_on{true};
    bool edit_mode{};
    bool look_captured{};
    PointerTouch pointer{sink, MouseContact}; // the mouse acting as a finger
    bool wheel_down{};
    float wheel_x{}, wheel_y{};
    bool home_down{};
    // Key map editor (while edit_mode).
    int edit_selected{-1};          // a binding's index, OriginIndex, or -1
    int edit_slot{};                // the key slot the next key press is assigned to
    int edit_layer{1};              // the key layer the editor shows and adds to
    KeyCode edit_mod{};             // a modifier held in the editor, waiting to see what follows
    bool edit_mod_used{};           // ... and it has been used in a combination (or a shortcut)
    std::vector<KeyMap> undo, redo; // editor history
    int undo_tag{};                 // which adjustment the last history entry was for
    ULONGLONG undo_time{};
    int shown_layer{1};             // the key layer last reported while playing
    bool typing_shown{};            // ... and whether the keyboard was reported as typing
    bool placing_cross{};           // the control being dragged in is the four-button cross
    bool touch_test{};              // draw the fingers being sent over the picture
    PadState pad;                   // the gamepad as last read
    int drag_part{NoDrag};          // what the mouse is dragging: PartBody or PartEnd
    float drag_dx{}, drag_dy{};     // from the cursor to the dragged point
    std::optional<Binding> placing; // a new control being dragged in from the palette
    bool placing_inside{};          // ... and the cursor is over the picture
    bool keymap_dirty{};            // the profile has unsaved changes
    bool unsupported_shown{};       // the view is telling the user this phone's iOS is not supported
    std::vector<std::uint8_t> typed; // held HID usages forwarded as typing

    bool panel_hidden{};
    bool fullscreen{};
    WINDOWPLACEMENT windowed_placement{sizeof(WINDOWPLACEMENT)};
    LONG_PTR windowed_style{};
    int applied_turns{}; // rotation currently set on `sink`
};

App* app = nullptr;

void update_ui();
void update_handle();
void start_setup(bool wizard);
void apply_touch_turns();
void apply_corner_profile();

// The top-level window that currently shows the view.
HWND host_window() { return app->popout ? app->popout : app->main; }

bool english() { return app->config.language == L"en"; }
// Picks the text for the interface language.
std::wstring tr(const wchar_t* vi, const wchar_t* en) { return english() ? en : vi; }
const std::wstring& tr(const Text& text) { return english() ? text.en : text.vi; }

template <typename Entry, std::size_t Count>
const Entry& by_key(const std::array<Entry, Count>& entries, const std::wstring& key) {
    for (const auto& entry : entries)
        if (key == entry.key) return entry;
    return entries[0];
}
const ui::Theme& theme() { return by_key(ui::Themes, app->config.theme); }
COLORREF accent() { return by_key(ui::Accents, app->config.accent).color; }

// Title bar matching the theme (Windows 10 2004+; ignored on older builds),
// and the app icon at the exact size the title bar draws it.
void dress_window(HWND window) {
    const BOOL dark = theme().dark;
    DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    const auto icon = [](int size) {
        return reinterpret_cast<LPARAM>(LoadImageW(app->instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
            size, size, LR_DEFAULTCOLOR | LR_SHARED));
    };
    SendMessageW(window, WM_SETICON, ICON_SMALL, icon(GetSystemMetrics(SM_CXSMICON)));
    SendMessageW(window, WM_SETICON, ICON_BIG, icon(GetSystemMetrics(SM_CXICON)));
}

int scaled(int value) { return MulDiv(value, static_cast<int>(GetDpiForWindow(app->main)), 96); }

void notify(const std::wstring& text) {
    app->notice = text;
    app->notice_until = GetTickCount64() + 5000;
    log_line("notice: " + narrow(text));
    update_ui();
}

void mark_config_dirty() { app->config_dirty = true; }

// Whether this iPhone has completed the one-time setup (trust, Developer Mode).
bool device_known(const std::wstring& udid) {
    if (udid.empty()) return false;
    // Carried over from the earlier app-wide flag: the first phone seen is
    // the one that was set up then.
    if (app->config.legacy_setup_done && app->config.known_devices.empty()) {
        app->config.known_devices = udid;
        app->config.legacy_setup_done = 0;
        app->config_dirty = true;
        return true;
    }
    const std::wstring list = L"," + app->config.known_devices + L",";
    return list.find(L"," + udid + L",") != std::wstring::npos;
}

void remember_device(const std::wstring& udid) {
    if (udid.empty() || device_known(udid)) return;
    if (!app->config.known_devices.empty()) app->config.known_devices += L",";
    app->config.known_devices += udid;
    mark_config_dirty();
}

// ---------------------------------------------------------------- geometry

// The picture inside the video window (letterboxed to the video aspect).
RECT picture_rect() {
    RECT client{};
    GetClientRect(app->video, &client);
    if (!app->video_width || !app->video_height || client.right <= 0 || client.bottom <= 0)
        return client;
    const double aspect = static_cast<double>(app->video_width) / app->video_height;
    const double width = std::min<double>(client.right, client.bottom * aspect);
    const double height = std::min<double>(client.bottom, client.right / aspect);
    RECT picture;
    picture.left = static_cast<LONG>((client.right - width) / 2);
    picture.top = static_cast<LONG>((client.bottom - height) / 2);
    picture.right = picture.left + static_cast<LONG>(width);
    picture.bottom = picture.top + static_cast<LONG>(height);
    return picture;
}

// Converts a video-window point to picture fractions. Without `clamp`,
// returns false for points outside the picture.
bool to_picture(POINT point, bool clamp, float& x, float& y) {
    const RECT picture = picture_rect();
    const auto width = static_cast<float>(picture.right - picture.left);
    const auto height = static_cast<float>(picture.bottom - picture.top);
    if (width <= 0 || height <= 0) return false;
    x = (static_cast<float>(point.x - picture.left) + 0.5F) / width;
    y = (static_cast<float>(point.y - picture.top) + 0.5F) / height;
    if (!clamp && (x < 0 || x > 1 || y < 0 || y > 1)) return false;
    x = std::clamp(x, 0.0F, 1.0F);
    y = std::clamp(y, 0.0F, 1.0F);
    return true;
}

// Width of the control panel inside the main window right now.
int sidebar_width() {
    if (app->panel_hidden || (app->fullscreen && !app->popout)) return 0;
    return ui::Sidebar::width_for_dpi(GetDpiForWindow(app->main));
}

void layout_main() {
    RECT client{};
    GetClientRect(app->main, &client);
    ShowWindow(app->setup_panel.window(), app->setup.active ? SW_SHOWNA : SW_HIDE);
    if (app->setup.active) {
        // The check screen replaces everything, as a centred column.
        ShowWindow(app->sidebar.window(), SW_HIDE);
        ShowWindow(app->panel, SW_HIDE);
        const int width = std::min<int>(client.right, scaled(440));
        MoveWindow(app->setup_panel.window(), (client.right - width) / 2, 0, width, client.bottom, TRUE);
        return;
    }
    ShowWindow(app->panel, SW_SHOWNA);
    // With the view popped out, the main window is the control panel alone.
    const int width = app->popout ? client.right : sidebar_width();
    ShowWindow(app->sidebar.window(), width > 0 ? SW_SHOWNA : SW_HIDE);
    MoveWindow(app->sidebar.window(), 0, 0, width, client.bottom, TRUE);
    if (!app->popout)
        MoveWindow(app->panel, width, 0, std::max<int>(0, client.right - width), client.bottom, TRUE);
    update_handle();
}

// Resizes a window to the given client size, keeping it on its monitor.
void set_client_size(HWND window, int width, int height) {
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT frame{0, 0, width, height};
    AdjustWindowRectExForDpi(&frame, static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE)), FALSE,
        static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE)), GetDpiForWindow(window));
    RECT current{};
    GetWindowRect(window, &current);
    const int outer_width = frame.right - frame.left, outer_height = frame.bottom - frame.top;
    const int x = std::clamp<int>(current.left, monitor.rcWork.left,
        std::max<int>(monitor.rcWork.left, monitor.rcWork.right - outer_width));
    const int y = std::clamp<int>(current.top, monitor.rcWork.top,
        std::max<int>(monitor.rcWork.top, monitor.rcWork.bottom - outer_height));
    SetWindowPos(window, nullptr, x, y, outer_width, outer_height, SWP_NOZORDER | SWP_NOACTIVATE);
}

// Sizes the windows so the picture has no bars, at the chosen scale.
void fit_windows() {
    if (app->setup.active || app->fullscreen || IsZoomed(host_window()) || IsIconic(app->main)) return;
    // Before the first frame, assume a portrait phone.
    const double video_width = app->video_width ? app->video_width : 1170;
    const double video_height = app->video_height ? app->video_height : 2532;
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(host_window(), MONITOR_DEFAULTTONEAREST), &monitor);
    const int panel_width = app->popout ? 0 : sidebar_width();
    // The borderless pop-out may use the whole work area; a framed window keeps a margin.
    const double room_width = (monitor.rcWork.right - monitor.rcWork.left) * (app->popout ? 1.0 : 0.94) -
        panel_width;
    const double room_height = (monitor.rcWork.bottom - monitor.rcWork.top) * (app->popout ? 1.0 : 0.88);
    double scale = app->config.window_scale ? app->config.window_scale / 100.0 : 1.0;
    if (app->popout && app->config.popout_size > 0)
        scale = app->config.popout_size / std::max(video_width, video_height);
    else if (app->popout && !app->config.window_scale) scale = std::min(scale, room_height * 0.88 / video_height);
    scale = std::min({scale, room_width / video_width, room_height / video_height});
    const int width = std::max(scaled(160), static_cast<int>(video_width * scale));
    const int height = std::max(scaled(160), static_cast<int>(video_height * scale));
    if (app->popout) {
        set_client_size(app->popout, width, height);
        RECT client{};
        GetClientRect(app->main, &client);
        set_client_size(app->main, ui::Sidebar::width_for_dpi(GetDpiForWindow(app->main)),
            std::max<int>(client.bottom, scaled(560)));
    } else {
        set_client_size(app->main, width + panel_width, panel_width ? std::max(height, scaled(520)) : height);
    }
}

void apply_always_on_top() {
    const HWND order = app->config.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST;
    for (const HWND window : {app->main, app->popout})
        if (window) SetWindowPos(window, order, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void release_inputs();
void refresh_overlay();

void toggle_fullscreen() {
    const HWND window = host_window();
    release_inputs();
    if (!app->fullscreen) {
        MONITORINFO monitor{sizeof(monitor)};
        GetWindowPlacement(window, &app->windowed_placement);
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
        app->fullscreen = true;
        app->windowed_style = GetWindowLongPtrW(window, GWL_STYLE);
        SetWindowLongPtrW(window, GWL_STYLE, app->windowed_style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(window, HWND_TOP, monitor.rcMonitor.left, monitor.rcMonitor.top,
            monitor.rcMonitor.right - monitor.rcMonitor.left,
            monitor.rcMonitor.bottom - monitor.rcMonitor.top, SWP_FRAMECHANGED);
    } else {
        app->fullscreen = false;
        SetWindowLongPtrW(window, GWL_STYLE, app->windowed_style | WS_VISIBLE);
        SetWindowPlacement(window, &app->windowed_placement);
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        apply_always_on_top();
    }
    layout_main();
    refresh_overlay();
    update_ui();
}

// ------------------------------------------------------------------ status

// Text shown in place of the picture while there is no video (empty = none).
void set_status(Text text) {
    app->message = std::move(text);
    log_line("status: " + narrow(app->message.en));
    ShowWindow(app->status, app->message.vi.empty() ? SW_HIDE : SW_SHOW);
    InvalidateRect(app->status, nullptr, TRUE);
}

void refresh_overlay() {
    // Outside the editor the map is only drawn (faintly) when asked for.
    const bool hints = !app->edit_mode && app->config.key_hints && app->mapping_on && !app->setup.active &&
        (app->streaming || app->demo) && !app->keymap.items.empty() && !IsIconic(app->main);
    const bool test = !app->edit_mode && app->touch_test && !app->setup.active && !IsIconic(app->main);
    if (!app->edit_mode && !hints && !test) {
        app->overlay.hide();
        return;
    }
    RECT picture = picture_rect();
    MapWindowPoints(app->video, nullptr, reinterpret_cast<POINT*>(&picture), 2);
    OverlayScene scene;
    scene.editing = app->edit_mode;
    scene.layer = app->mapper.layer();
    scene.test = test;
    if (test)
        for (const auto& finger : app->sink.fingers()) scene.contacts.push_back({finger.x, finger.y, finger.down});
    if (app->edit_mode) {
        scene.selected = app->edit_selected;
        scene.slot = app->edit_slot;
        scene.layer = app->edit_layer;
        if (app->placing && app->placing_inside) scene.ghost = app->placing;
        scene.hint = app->placing
            ? tr(L"Thả vào vị trí của nút trên màn hình", L"Drop it on the button's place on the screen")
            : app->edit_selected >= 0
                ? tr(L"Nhấn phím để gán · kéo để dời · cuộn chuột đổi cỡ · Del xoá · F2 xong",
                     L"Press a key to assign · drag to move · wheel to resize · Del removes · F2 done")
                : tr(L"Kéo nút từ bảng bên trái vào đây · bấm vào một nút để chọn · F2 xong",
                     L"Drag a control in from the panel · click one to select it · F2 done");
    }
    app->overlay.set_labels({tr(L"bật/tắt", L"toggle"), tr(L"liên tục", L"rapid"), tr(L"bấm nhanh", L"quick tap"),
        tr(L"chạy nhanh", L"sprint"), tr(L"vùng ngắm", L"look area"), tr(L"thả chuột", L"free cursor"),
        tr(L"huỷ chiêu", L"cancel"), tr(L"vuốt", L"swipe"), tr(L"nhân vật", L"character"), tr(L"lớp", L"layer"),
        tr(L"chuỗi chạm", L"sequence"), tr(L"chụm / xoè", L"pinch"), tr(L"gõ chữ", L"chat")});
    app->overlay.set_accent(accent());
    app->overlay.show(picture, app->keymap, scene);
}

// ----------------------------------------------------------------- key map

std::wstring profile_directory() { return app->directory + L"\\keymaps"; }

std::wstring profile_name(const std::wstring& path) {
    const auto slash = path.find_last_of(L"\\/");
    auto name = slash == std::wstring::npos ? path : path.substr(slash + 1);
    if (const auto dot = name.rfind(L'.'); dot != std::wstring::npos) name.erase(dot);
    return name;
}

std::vector<std::wstring> list_profiles() {
    std::vector<std::wstring> paths;
    WIN32_FIND_DATAW found{};
    const HANDLE search = FindFirstFileW((profile_directory() + L"\\*.txt").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return paths;
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            paths.push_back(profile_directory() + L"\\" + found.cFileName);
    } while (FindNextFileW(search, &found));
    FindClose(search);
    std::sort(paths.begin(), paths.end());
    return paths;
}

// Profiles live in <app>\keymaps. Carries over the single keymap.txt of
// earlier versions as the first profile.
void prepare_profiles() {
    CreateDirectoryW(profile_directory().c_str(), nullptr);
    const std::wstring first = profile_directory() + L"\\default.txt";
    const std::wstring legacy = app->directory + L"\\keymap.txt";
    if (list_profiles().empty()) {
        if (!CopyFileW(legacy.c_str(), first.c_str(), TRUE)) {
            std::ofstream file(first, std::ios::binary);
            file << KeyMap{}.serialize();
        }
    }
    const auto profiles = list_profiles();
    if (std::find(profiles.begin(), profiles.end(), app->config.keymap) == profiles.end()) {
        app->config.keymap = profiles.empty() ? first : profiles.front();
        mark_config_dirty();
    }
}

// Timed bindings (rapid fire, quick taps, swipes) and the look finger's idle
// lift need a steady tick while the map is in use.
void update_mapper_timer() {
    if (app->mapping_on && !app->edit_mode && !app->keymap.items.empty())
        SetTimer(app->main, TimerMapper, 10, nullptr);
    else
        KillTimer(app->main, TimerMapper);
}

// A profile set up on a picture of another shape (another phone, an iPad) is
// refitted to this one: controls keep their distance from the screen edges.
void fit_keymap_to_picture() {
    if (!app->video_width || !app->video_height || app->keymap.aspect <= 0) return;
    const float aspect = static_cast<float>(app->video_width) / static_cast<float>(app->video_height);
    if (std::abs(aspect / app->keymap.aspect - 1.0F) < 0.01F) return;
    const float before = app->keymap.aspect;
    if (!app->keymap.adapt(aspect)) return; // the other orientation: not the screen it was made for
    app->mapper.set_map(app->keymap);
    app->keymap_dirty = true;
    log_line("keymap refitted from aspect " + std::to_string(before) + " to " + std::to_string(aspect));
    notify(tr(L"Đã khớp hồ sơ với tỉ lệ màn hình này", L"Profile refitted to this screen shape"));
}

void load_keymap() {
    std::ifstream file(app->config.keymap, std::ios::binary);
    KeyMap map;
    if (file) {
        std::stringstream text;
        text << file.rdbuf();
        std::string error;
        if (!map.parse(text.str(), error)) {
            MessageBoxW(host_window(), (tr(L"Không nạp được hồ sơ map phím:\n",
                L"The key map profile could not be loaded:\n") + app->config.keymap +
                L"\n" + widen(error)).c_str(), L"iDeskRemote", MB_ICONWARNING);
            return;
        }
    }
    app->keymap = map;
    app->keymap_dirty = false;
    app->mapper.set_map(app->keymap);
    fit_keymap_to_picture();
    update_mapper_timer();
    log_line("keymap: " + std::to_string(map.items.size()) + " bindings, stick=" +
        std::to_string(map.count(BindingType::Stick)) + " look=" + std::to_string(map.count(BindingType::Look)) +
        " aim=" + std::to_string(map.count(BindingType::Aim)));
}

void save_keymap() {
    app->keymap_dirty = false;
    std::ofstream file(app->config.keymap, std::ios::binary | std::ios::trunc);
    file << app->keymap.serialize();
    if (!file) MessageBoxW(host_window(), (tr(L"Không lưu được ", L"Could not save ") +
        app->config.keymap).c_str(), L"iDeskRemote", MB_ICONWARNING);
}

std::wstring keymap_summary() {
    const auto& map = app->keymap;
    const int pads = map.count(BindingType::Stick) + map.count(BindingType::Look) + map.count(BindingType::Aim);
    std::wstring text = std::to_wstring(static_cast<int>(map.items.size()) - pads) + tr(L" nút", L" buttons");
    if (map.count(BindingType::Stick)) text += tr(L" · cần", L" · stick");
    if (map.count(BindingType::Look)) text += tr(L" · ngắm", L" · look");
    if (const int skills = map.count(BindingType::Aim))
        text += L" · " + std::to_wstring(skills) + tr(L" kỹ năng", L" skills");
    return text;
}

// Mouse-look owns the cursor: hide it, pin it and read raw motion instead.
void apply_look_capture() {
    const bool wanted = app->mapper.look_active() && app->mapping_on && !app->edit_mode;
    if (wanted == app->look_captured) return;
    app->look_captured = wanted;
    RAWINPUTDEVICE mouse{0x01, 0x02, wanted ? 0U : RIDEV_REMOVE, wanted ? app->main : nullptr};
    RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
    if (wanted) {
        RECT picture = picture_rect();
        MapWindowPoints(app->video, nullptr, reinterpret_cast<POINT*>(&picture), 2);
        const POINT centre{(picture.left + picture.right) / 2, (picture.top + picture.bottom) / 2};
        const RECT pin{centre.x, centre.y, centre.x + 1, centre.y + 1};
        ClipCursor(&pin);
        ShowCursor(FALSE);
    } else {
        ClipCursor(nullptr);
        ShowCursor(TRUE);
    }
    update_ui();
}

void lift_wheel() {
    KillTimer(app->main, TimerWheel);
    if (!app->wheel_down) return;
    app->wheel_down = false;
    app->sink.touch({WheelContact, TouchAction::Up, app->wheel_x, app->wheel_y});
}

// The wheel scrolls by dragging a finger from the cursor position.
// `dx`/`dy` are in notches; positive dy = wheel away from the user.
void on_wheel(float dx, float dy, POINT screen) {
    if (app->edit_mode || app->look_captured || app->pointer.active()) return;
    ScreenToClient(app->video, &screen);
    float x = 0, y = 0;
    if (!to_picture(screen, false, x, y)) return;
    const float aspect = app->video_height
        ? static_cast<float>(app->video_width) / static_cast<float>(app->video_height) : 1.0F;
    const float step_x = dx * WheelStep / aspect, step_y = dy * WheelStep;
    const auto inside = [](float value) { return value > 0.03F && value < 0.97F; };
    // Re-plant the finger when it would run off the picture.
    if (app->wheel_down && !(inside(app->wheel_x + step_x) && inside(app->wheel_y + step_y)))
        lift_wheel();
    if (!app->wheel_down) {
        app->wheel_down = true;
        app->wheel_x = x;
        app->wheel_y = y;
        app->sink.touch({WheelContact, TouchAction::Down, x, y});
    }
    app->wheel_x = std::clamp(app->wheel_x + step_x, 0.0F, 1.0F);
    app->wheel_y = std::clamp(app->wheel_y + step_y, 0.0F, 1.0F);
    app->sink.touch({WheelContact, TouchAction::Move, app->wheel_x, app->wheel_y});
    SetTimer(app->main, TimerWheel, WheelIdleMs, nullptr);
}

// Lifts every finger and key we are holding on the phone.
void release_inputs() {
    lift_wheel();
    app->mapper.release_all();
    if (app->shown_layer != 1) {
        app->shown_layer = 1;
        refresh_overlay();
    }
    app->mapper.set_look_active(false);
    apply_look_capture();
    if (app->pointer.active()) {
        app->pointer.cancel();
        KillTimer(app->main, TimerPointer);
        if (GetCapture() == app->video) ReleaseCapture();
    }
    if (!app->typed.empty()) {
        app->typed.clear();
        app->bridge.keyboard(app->typed);
    }
    if (app->home_down) {
        app->bridge.button(ConsumerPage, HomeUsage, false);
        app->home_down = false;
    }
}

void set_panel_hidden(bool hidden);

void set_edit_mode(bool enabled) {
    if (enabled == app->edit_mode) return;
    release_inputs();
    app->edit_mode = enabled;
    app->edit_selected = -1;
    app->edit_slot = SlotKey;
    app->drag_part = NoDrag;
    app->placing.reset();
    app->placing_inside = false;
    app->edit_layer = 1;
    app->edit_mod = KeyNone;
    app->undo.clear();
    app->redo.clear();
    if (enabled) {
        // The editor's palette lives in the panel.
        app->settings_page = false;
        if (app->panel_hidden) set_panel_hidden(false);
        app->sidebar.scroll_to_top();
    } else {
        if (app->keymap_dirty) save_keymap();
        app->mapper.set_map(app->keymap);
    }
    update_mapper_timer();
    refresh_overlay();
    update_ui();
}

void set_mapping(bool enabled) {
    release_inputs();
    app->mapping_on = enabled;
    update_mapper_timer();
    refresh_overlay();
    update_ui();
}

// ------------------------------------------------------------ map editor
//
// While editing, the panel offers the kinds of control; one is dragged onto
// the picture (or clicked, which drops it in the middle), then moved by
// dragging, sized with the wheel, and given keys by pressing them.

// The kinds of control the palette offers.
struct PaletteEntry {
    BindingType type;
    TapMode mode;
    int art;    // the illustration on its palette button
    Text label; // short: three buttons share a row
};
const PaletteEntry Palette[]{
    {BindingType::Tap, TapMode::Hold, ui::ArtTap, {L"Chạm / giữ", L"Tap / hold"}},
    {BindingType::Tap, TapMode::Toggle, ui::ArtToggle, {L"Bật / tắt", L"Toggle"}},
    {BindingType::Tap, TapMode::Turbo, ui::ArtTurbo, {L"Bắn liên tục", L"Rapid fire"}},
    {BindingType::Tap, TapMode::Click, ui::ArtClick, {L"Bấm nhanh", L"Quick tap"}},
    {BindingType::Stick, TapMode::Hold, ui::ArtStick, {L"Cần di chuyển", L"Move stick"}},
    {BindingType::Look, TapMode::Hold, ui::ArtLook, {L"Ngắm chuột", L"Mouse look"}},
    {BindingType::Aim, TapMode::Hold, ui::ArtAim, {L"Kỹ năng", L"Aimed skill"}},
    {BindingType::Cancel, TapMode::Hold, ui::ArtCancel, {L"Huỷ chiêu", L"Cancel skill"}},
    {BindingType::Swipe, TapMode::Hold, ui::ArtSwipe, {L"Vuốt", L"Swipe"}},
    {BindingType::Scene, TapMode::Hold, ui::ArtScene, {L"Đổi lớp", L"Switch layer"}},
    {BindingType::Macro, TapMode::Hold, ui::ArtMacro, {L"Chuỗi chạm", L"Sequence"}},
    {BindingType::Pinch, TapMode::Hold, ui::ArtPinch, {L"Chụm / xoè", L"Pinch"}},
    {BindingType::Chat, TapMode::Hold, ui::ArtChat, {L"Gõ chữ", L"Chat"}},
    {BindingType::Tap, TapMode::Hold, ui::ArtCross, {L"Chữ thập", L"Cross"}}, // four buttons at once
};

// Slider ranges of the editor's settings.
struct Range {
    float low, high;
    [[nodiscard]] float to_slider(float value) const { return std::clamp((value - low) / (high - low), 0.0F, 1.0F); }
    [[nodiscard]] float from_slider(float position) const { return low + std::clamp(position, 0.0F, 1.0F) * (high - low); }
};
constexpr Range PadSize{0.02F, 0.20F}, LookSize{0.08F, 0.45F}, LookSensitivity{0.2F, 4.0F}, TurboRate{2.0F, 20.0F},
    SwipeDuration{40.0F, 600.0F}, SprintBoost{1.0F, 3.0F}, AimReach{0.08F, 0.6F}, LookVertical{0.3F, 2.0F},
    AdsFactor{0.2F, 1.0F}, MacroStep{40.0F, 600.0F}, StickRamp{0.0F, 600.0F}, PinchSize{0.04F, 0.35F};

Binding* selected_binding() {
    return app->edit_selected >= 0 && app->edit_selected < static_cast<int>(app->keymap.items.size())
        ? &app->keymap.items[static_cast<std::size_t>(app->edit_selected)] : nullptr;
}

int first_slot(BindingType type) { return type == BindingType::Stick ? SlotUp : SlotKey; }

// Remembers the profile as it is now, so the change about to be made can be
// undone. A run of the same adjustment (`tag`: a slider being dragged, wheel
// notches) is one step.
void editor_checkpoint(int tag = 0) {
    const ULONGLONG now = GetTickCount64();
    const bool same_run = tag != 0 && tag == app->undo_tag && now - app->undo_time < 900;
    app->undo_tag = tag;
    app->undo_time = now;
    if (same_run || (!app->undo.empty() && app->undo.back() == app->keymap)) return;
    app->undo.push_back(app->keymap);
    if (app->undo.size() > 80) app->undo.erase(app->undo.begin());
    app->redo.clear();
}

// The profile changed: redraw, and save it shortly (see poll_status).
void editor_changed() {
    // It now fits the picture it was arranged on; remember that shape.
    if (app->video_width && app->video_height)
        app->keymap.aspect = static_cast<float>(app->video_width) / static_cast<float>(app->video_height);
    app->keymap_dirty = true;
    refresh_overlay();
    update_ui();
}

// Ctrl+Z / Ctrl+Y.
void editor_undo(bool redo) {
    auto& from = redo ? app->redo : app->undo;
    auto& to = redo ? app->undo : app->redo;
    while (!from.empty() && from.back() == app->keymap) from.pop_back(); // a checkpoint nothing followed
    if (from.empty()) {
        update_ui();
        return;
    }
    to.push_back(app->keymap);
    app->keymap = std::move(from.back());
    from.pop_back();
    app->undo_tag = 0;
    if (!selected_binding() && app->edit_selected != OriginIndex) app->edit_selected = -1;
    editor_changed();
}

void editor_select(int index, int part) {
    if (index != app->edit_selected) {
        app->edit_selected = index;
        const auto* binding = selected_binding();
        app->edit_slot = binding ? first_slot(binding->type) : SlotKey;
    }
    if (const auto* binding = selected_binding();
        binding && part >= SlotKey && part <= SlotAlt && has_slot(binding->type, part))
        app->edit_slot = part;
}

// Gives the highlighted slot of the selected control a key. `mod` (a
// modifier held at the time) makes it a combination such as Ctrl+1; only a
// button's main key can be one.
void editor_assign(KeyCode key, KeyCode mod = KeyNone) {
    auto* binding = selected_binding();
    if (!binding) return;
    editor_checkpoint();
    if (!has_slot(binding->type, app->edit_slot)) app->edit_slot = first_slot(binding->type);
    slot_key(*binding, app->edit_slot) = key;
    if (app->edit_slot == SlotKey && takes_press_style(binding->type))
        binding->mod = key == KeyNone || mod == key ? KeyNone : mod;
    // A stick is filled in one go: up, left, down, right.
    if (key != KeyNone && binding->type == BindingType::Stick && app->edit_slot >= SlotUp &&
        app->edit_slot < SlotUp + 3)
        ++app->edit_slot;
    editor_changed();
}

void editor_delete() {
    if (app->edit_selected != OriginIndex && !selected_binding()) return;
    editor_checkpoint();
    if (app->edit_selected == OriginIndex) {
        app->keymap.origin_x = app->keymap.origin_y = 0.5F;
    } else {
        app->keymap.items.erase(app->keymap.items.begin() + app->edit_selected);
        app->edit_selected = -1;
    }
    editor_changed();
}

void editor_add(Binding binding) {
    editor_checkpoint();
    // Added while looking at layer 2-4, a control belongs to that layer;
    // from the normal view it works everywhere. A layer switch must always
    // be reachable, or there would be no way back.
    binding.layer = binding.type == BindingType::Scene || app->edit_layer == 1 ? 0 : app->edit_layer;
    const int index = app->keymap.add(binding);
    app->edit_selected = -1; // so the selection below also resets the key slot
    editor_select(index, PartBody);
    editor_changed();
}

// The wheel sizes the selected pad (or the look area).
void editor_resize(float notches) {
    auto* binding = selected_binding();
    if (!binding) return;
    if (binding->type != BindingType::Stick && binding->type != BindingType::Aim &&
        binding->type != BindingType::Look && binding->type != BindingType::Pinch) return;
    editor_checkpoint(1);
    const auto scale = [&](const Range& range) {
        binding->radius = std::clamp(binding->radius * (1.0F + 0.08F * notches), range.low, range.high);
    };
    if (binding->type == BindingType::Stick || binding->type == BindingType::Aim) scale(PadSize);
    else if (binding->type == BindingType::Look) scale(LookSize);
    else if (binding->type == BindingType::Pinch) scale(PinchSize);
    else return;
    editor_changed();
}

void editor_mouse_down(POINT point) {
    const RECT picture = picture_rect();
    const auto hit = Overlay::hit(app->keymap, app->edit_layer, picture.right - picture.left,
        picture.bottom - picture.top, GetDpiForWindow(app->video), {point.x - picture.left, point.y - picture.top});
    float x = 0, y = 0;
    if (hit.index == -1 || !to_picture(point, true, x, y)) {
        app->edit_selected = -1;
        refresh_overlay();
        update_ui();
        return;
    }
    editor_select(hit.index, hit.part);
    editor_checkpoint(); // dragging it is a change that can be undone
    app->drag_part = hit.part == PartEnd || hit.part >= PartPath ? hit.part : PartBody;
    const auto* binding = selected_binding();
    const std::size_t path = app->drag_part >= PartPath ? 2 * static_cast<std::size_t>(app->drag_part - PartPath) : 0;
    const bool on_path = binding && app->drag_part >= PartPath && path + 1 < binding->path.size();
    const float grabbed_x = !binding ? app->keymap.origin_x : on_path ? binding->path[path]
        : app->drag_part == PartEnd ? binding->x2 : binding->x;
    const float grabbed_y = !binding ? app->keymap.origin_y : on_path ? binding->path[path + 1]
        : app->drag_part == PartEnd ? binding->y2 : binding->y;
    app->drag_dx = grabbed_x - x;
    app->drag_dy = grabbed_y - y;
    SetCapture(app->video);
    refresh_overlay();
    update_ui();
}

void editor_mouse_move(POINT point) {
    float x = 0, y = 0;
    if (app->placing) {
        app->placing_inside = to_picture(point, false, x, y);
        if (app->placing_inside) app->placing = make_binding(app->placing->type, x, y, app->placing->mode);
        refresh_overlay();
        return;
    }
    if (app->drag_part == NoDrag || !to_picture(point, true, x, y)) return;
    x = std::clamp(x + app->drag_dx, 0.02F, 0.98F);
    y = std::clamp(y + app->drag_dy, 0.02F, 0.98F);
    if (auto* binding = selected_binding()) {
        if (app->drag_part >= PartPath) {
            // One of a macro's later points; each is a button of its own.
            const std::size_t path = 2 * static_cast<std::size_t>(app->drag_part - PartPath);
            if (path + 1 < binding->path.size()) {
                binding->path[path] = x;
                binding->path[path + 1] = y;
            }
        } else if (app->drag_part == PartEnd) {
            binding->x2 = x;
            binding->y2 = y;
        } else {
            // A swipe moves as a whole: its far end keeps its offset.
            binding->x2 = std::clamp(binding->x2 + x - binding->x, 0.0F, 1.0F);
            binding->y2 = std::clamp(binding->y2 + y - binding->y, 0.0F, 1.0F);
            binding->x = x;
            binding->y = y;
        }
    } else if (app->edit_selected == OriginIndex) {
        app->keymap.origin_x = x;
        app->keymap.origin_y = y;
    }
    app->keymap_dirty = true;
    refresh_overlay();
}

void editor_mouse_up() {
    if (app->placing) {
        Binding binding = *app->placing;
        const bool inside = app->placing_inside;
        app->placing.reset();
        app->placing_inside = false;
        if (GetCapture() == app->video) ReleaseCapture();
        if (!inside) {
            // Clicked rather than dragged: drop it near the middle, each new
            // one a little further along so they do not pile up.
            const auto count = static_cast<int>(app->keymap.items.size());
            binding = make_binding(binding.type, 0.5F + 0.07F * static_cast<float>(count % 5 - 2),
                0.5F + 0.06F * static_cast<float>(count / 5 % 3 - 1), binding.mode);
        }
        if (app->placing_cross) {
            // Four separate buttons around the drop point, on the arrow keys.
            app->placing_cross = false;
            const float aspect = app->video_height
                ? static_cast<float>(app->video_width) / static_cast<float>(app->video_height) : 1.0F;
            const float reach = 0.045F;
            static constexpr struct { const char* key; float dx, dy; } Arms[]{
                {"Up", 0, -1}, {"Left", -1, 0}, {"Down", 0, 1}, {"Right", 1, 0}};
            const float x = binding.x, y = binding.y;
            for (const auto& arm : Arms) {
                Binding button = make_binding(BindingType::Tap, std::clamp(x + arm.dx * reach, 0.02F, 0.98F),
                    std::clamp(y + arm.dy * reach * aspect, 0.02F, 0.98F));
                button.key = key_from_name(arm.key);
                editor_add(button);
            }
            return;
        }
        editor_add(binding);
        return;
    }
    if (app->drag_part == NoDrag) return;
    app->drag_part = NoDrag;
    if (GetCapture() == app->video) ReleaseCapture();
    update_ui();
}

// The mouse was taken away mid-drag.
void editor_cancel_drag() {
    if (!app->placing && app->drag_part == NoDrag) return;
    app->placing.reset();
    app->placing_inside = false;
    app->drag_part = NoDrag;
    refresh_overlay();
    update_ui();
}

void select_profile(const std::wstring& path) {
    const bool editing = app->edit_mode;
    set_edit_mode(false);
    app->config.keymap = path;
    mark_config_dirty();
    load_keymap();
    if (editing) set_edit_mode(true);
    refresh_overlay();
    update_ui();
}

// Starting layouts. The positions follow the games' default landscape
// button layouts only roughly: every phone and every player's layout
// differs, so they are meant to be dragged into place in the editor.
constexpr char ShooterTemplate[] =
    "aspect 2.1641\n"
    "stick W A S D 0.1500 0.7200 0.0500 sprint=LShift boost=1.80\n"
    "look Backtick 0.6200 0.4500 1.00 range=0.220 free=LAlt ads=MouseRight ads_sens=0.60\n"
    "tap MouseLeft 0.8600 0.6600 drag=1 name=Fire\n"   // fire; the mouse drags it to hold the aim
    "tap MouseRight 0.9300 0.4900\n"  // aim down sights
    "tap Space 0.9400 0.7000\n"       // jump
    "tap C 0.8700 0.8800\n"           // crouch
    "tap Z 0.9400 0.8800\n"           // prone
    "tap R 0.7800 0.9000\n"           // reload
    "tap F 0.7000 0.5500\n"           // pick up / interact
    "tap 1 0.4400 0.9200\n"           // weapons
    "tap 2 0.5600 0.9200\n"
    "tap G 0.6500 0.9200\n"           // throwable
    "tap Tab 0.0500 0.9200\n"         // backpack
    "tap M 0.9500 0.0900\n";          // map
constexpr char MobaTemplate[] =
    "aspect 2.1641\n"
    "origin 0.5000 0.5000\n"
    "stick W A S D 0.1600 0.7400 0.0550 mouse=MouseRight\n"   // WASD, or hold the right button to walk to the cursor
    "tap Space 0.8900 0.8200\n"                     // basic attack
    "aim Q 0.7300 0.8700 0.0450 reach=0.250\n"      // skill 1
    "aim E 0.7900 0.6700 0.0450 reach=0.250\n"      // skill 2
    "aim R 0.9100 0.5700 0.0450 reach=0.250\n"      // skill 3 (ultimate)
    "cancel X 0.9200 0.2600\n"                      // the cancel area shown while aiming
    "tap 1 0.7000 0.7600 mode=click\n"              // level up skill 1..3
    "tap 2 0.7500 0.5700 mode=click\n"
    "tap 3 0.8700 0.4700 mode=click\n"
    "tap F 0.6200 0.9100\n"                         // summoner spell
    "tap G 0.5400 0.9100\n"                         // heal
    "tap B 0.4600 0.9100\n";                        // recall

// A file dialog for key map profiles; returns an empty string when cancelled.
std::wstring pick_profile_file(bool save, const std::wstring& suggested) {
    wchar_t path[MAX_PATH]{};
    wcsncpy_s(path, suggested.c_str(), _TRUNCATE);
    const std::wstring library = app->directory + L"\\profiles";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = host_window();
    dialog.lpstrFilter = L"iDeskRemote key map (*.txt)\0*.txt\0\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = static_cast<DWORD>(std::size(path));
    dialog.lpstrDefExt = L"txt";
    // Importing starts in the profiles shipped with the app, when they are there.
    if (!save && GetFileAttributesW(library.c_str()) != INVALID_FILE_ATTRIBUTES) dialog.lpstrInitialDir = library.c_str();
    dialog.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    const BOOL chosen = save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
    return chosen ? std::wstring(path) : std::wstring();
}

void import_profile() {
    const std::wstring source = pick_profile_file(false, L"");
    if (source.empty()) return;
    std::ifstream file(source, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    KeyMap map;
    std::string error;
    if (!file || !map.parse(text.str(), error)) {
        MessageBoxW(host_window(), (tr(L"Không đọc được hồ sơ này:\n", L"This profile could not be read:\n") + source +
            L"\n" + widen(error)).c_str(), L"iDeskRemote", MB_ICONWARNING);
        return;
    }
    // Copied into the profiles folder under its own name, numbered if taken.
    const std::wstring stem = profile_name(source);
    for (int number = 1; number < 1000; ++number) {
        const std::wstring target = profile_directory() + L"\\" + stem +
            (number == 1 ? L"" : L"-" + std::to_wstring(number)) + L".txt";
        if (GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
        std::ofstream copy(target, std::ios::binary);
        copy << text.str();
        copy.close();
        select_profile(target);
        notify(tr(L"Đã nhập hồ sơ ", L"Imported profile ") + profile_name(target));
        return;
    }
}

void export_profile() {
    if (app->keymap_dirty) save_keymap();
    const std::wstring target = pick_profile_file(true, profile_name(app->config.keymap) + L".txt");
    if (target.empty()) return;
    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    file << app->keymap.serialize();
    if (file) notify(tr(L"Đã xuất hồ sơ", L"Profile exported"));
    else MessageBoxW(host_window(), (tr(L"Không lưu được ", L"Could not save ") + target).c_str(), L"iDeskRemote",
        MB_ICONWARNING);
}

// kind: 0 empty, 1 shooter, 2 MOBA.
void new_profile(int kind) {
    static constexpr const wchar_t* Stems[]{L"profile", L"fps", L"moba"};
    static constexpr const char* Templates[]{"", ShooterTemplate, MobaTemplate};
    KeyMap map;
    std::string error;
    map.parse(Templates[kind], error);
    for (int number = 1; number < 1000; ++number) {
        const std::wstring path = profile_directory() + L"\\" + Stems[kind] +
            (number == 1 && kind != 0 ? L"" : L"-" + std::to_wstring(number)) + L".txt";
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
        std::ofstream file(path, std::ios::binary);
        file << map.serialize();
        file.close();
        select_profile(path);
        notify(tr(L"Đã tạo hồ sơ ", L"Created profile ") + profile_name(path));
        return;
    }
}

// ----------------------------------------------------------------- session

// Runs `work` off the UI thread, then `done` back on it. One job at a time.
void run_async(std::function<void()> work, std::function<void()> done) {
    if (app->worker.joinable()) app->worker.join();
    app->busy = true;
    app->work_done = std::move(done);
    app->worker = std::thread([window = app->main, work = std::move(work)] {
        work();
        PostMessageW(window, MsgWorkDone, 0, 0);
    });
}

bool find_device() {
    im::DeviceInfo devices[8]{};
    std::uint32_t count = static_cast<std::uint32_t>(std::size(devices));
    if (im_refresh_devices_ex(devices, &count, app->device_name.empty() ? 1 : 0) != 0) return false;
    for (std::uint32_t index = 0; index < std::min<std::uint32_t>(count, 8); ++index) {
        const auto& device = devices[index];
        if (!device.usb_connected || !device.udid[0]) continue;
        if (!app->config.udid.empty() && app->config.udid != device.udid) continue;
        app->udid = device.udid;
        app->device_name = device.name[0] ? device.name : device.product_type;
        app->device_model = device.product_type;
        if (device.os_version[0]) app->device_model += std::wstring(L" · iOS ") + device.os_version;
        return true;
    }
    app->udid.clear();
    app->device_name.clear();
    app->device_model.clear();
    return false;
}

// The newest iOS this app is known to work with. On a phone with iOS 27 the
// capture never starts (the phone accepts the capture configuration and then
// stays silent), so later versions are reported as unsupported instead of
// being left to fail with a puzzling error.
constexpr int NewestSupportedIos = 26;

// Major iOS version out of a device description such as "iPhone15,3 · iOS 27.1"; 0 when unknown.
int ios_major(const std::wstring& model) {
    const auto marker = model.find(L"iOS ");
    return marker == std::wstring::npos ? 0 : _wtoi(model.c_str() + marker + 4);
}

bool ios_unsupported(const std::wstring& model) {
    return ios_major(model) > NewestSupportedIos && !app->config.allow_unsupported_ios;
}

Text unsupported_ios_text() {
    const auto marker = app->device_model.find(L"iOS ");
    const std::wstring version = marker == std::wstring::npos ? L"iOS" : app->device_model.substr(marker);
    const std::wstring newest = std::to_wstring(NewestSupportedIos);
    return {L"iDeskRemote chưa hỗ trợ iOS " + std::to_wstring(NewestSupportedIos + 1) + L".\n\nMáy này đang chạy " +
            version + L". Hiện app dùng được với iOS 17.4 đến iOS " + newest + L".",
        L"iDeskRemote does not support iOS " + std::to_wstring(NewestSupportedIos + 1) + L" yet.\n\nThis phone runs " +
            version + L". The app currently works with iOS 17.4 to iOS " + newest + L"."};
}

const Text RetryHint{L"\n\nBấm “Kết nối” để thử lại.", L"\n\nPress “Connect” to try again."};
const Text NotConnected{L"Chưa kết nối.\n\nBấm “Kết nối” ở bảng bên trái để bắt đầu.",
    L"Not connected.\n\nPress “Connect” in the panel on the left to start."};

void fail_session(const Text& message) {
    app->phase = Phase::Failed;
    app->streaming = false;
    set_status({message.vi + RetryHint.vi, message.en + RetryHint.en});
    update_ui();
}

void on_session_created() {
    const auto result = std::move(app->creating);
    if (!result) return;
    if (result->code != 0) {
        const std::wstring code = std::to_wstring(result->code);
        fail_session({L"Không bắt đầu thu hình được (mã " + code + L").\n" + result->error,
            L"The screen capture could not start (code " + code + L").\n" + result->error});
        return;
    }
    app->session = result->handle;
    app->phase = Phase::Running;
    im_session_attach_preview(app->session, app->video);
    apply_corner_profile();
    // Low audio buffer, no A/V sync delay: favour responsiveness.
    im_session_set_audio_playback_preferences(app->session, 1, 0, 0);
    im_session_set_audio_enabled(app->session, app->config.audio);
    im_session_set_audio_volume(app->session, static_cast<float>(app->config.volume) / 100.0F);
    set_status({L"Đang chờ khung hình đầu tiên…\nHãy mở khoá iPhone nếu máy đang khoá.",
        L"Waiting for the first frame…\nUnlock the iPhone if it is locked."});
}

void start_session() {
    app->phase = Phase::Starting;
    set_status({L"Đang bắt đầu thu hình…", L"Starting the screen capture…"});
    std::int32_t driver_ready = 0;
    im_is_libusb0_device_available(app->udid.c_str(), &driver_ready);
    if (!driver_ready) {
        // The check screen has the install button; go there unless the user
        // already left it for this phone during this run.
        if (app->udid != app->setup.skipped_udid) {
            set_status({});
            start_setup(!device_known(app->udid));
            return;
        }
        fail_session({L"iPhone này chưa được gắn driver thu hình USB.\n\nMở Cài đặt (nút bánh răng) > Cửa sổ > "
            L"“Chạy lại thiết lập iPhone” để cài.",
            L"The USB capture driver is not attached to this iPhone.\n\nOpen Settings (the gear button) > "
            L"Window > “Run the iPhone setup again” to install it."});
        return;
    }
    im::CaptureOptions options{};
    options.struct_size = sizeof(options);
    options.api_version = im::ApiVersion;
    options.play_audio = app->config.audio;
    options.audio_volume = static_cast<float>(app->config.volume) / 100.0F;
    // reserved[2] = 0 selects the plain QuickTime stream: ordinary H.264 the
    // GPU decodes, with no helper process in the video path.
    options.reserved[3] = static_cast<std::uint32_t>(app->config.decoder);
    auto result = std::make_shared<SessionResult>();
    app->creating = result;
    run_async([result, udid = app->udid, options] {
        result->code = im_session_create(udid.c_str(), &options, &result->handle);
        if (result->code != 0)
            if (const wchar_t* error = im_last_error()) result->error = error;
    }, on_session_created);
    update_ui();
}

// Stops control and the capture in the background (handing the USB link back
// takes several seconds), then enters `next` with `message` in the view.
void disconnect(Phase next, Text message) {
    release_inputs();
    set_edit_mode(false);
    app->streaming = false;
    const auto session = app->session;
    app->session = 0;
    if (!session && app->bridge.state() == BridgeState::Stopped) {
        app->phase = next;
        set_status(message);
        update_ui();
        return;
    }
    if (session) im_session_detach_preview(session, app->video);
    app->phase = Phase::Stopping;
    set_status({L"Đang ngắt kết nối…\nĐang trả lại kết nối USB cho iPhone, mất vài giây.",
        L"Disconnecting…\nHanding the USB connection back to the iPhone takes a few seconds."});
    run_async([session] {
        // Control first: the bridge shares the phone's USB link with the capture.
        app->bridge.stop();
        if (session) {
            im_session_stop(session);
            im_session_destroy(session);
        }
    }, [next, message = std::move(message)] {
        app->bridge_started = false;
        app->phase = next;
        set_status(message);
    });
    update_ui();
}

void connect() {
    if (app->demo || app->busy) return;
    app->device_poll = 0;
    app->phase = Phase::WaitingForDevice;
    set_status({L"Đang tìm iPhone trên USB…\n\nCắm cáp, mở khoá máy và chọn “Tin cậy máy tính này”.",
        L"Looking for an iPhone on USB…\n\nConnect the cable, unlock the phone and choose "
        L"“Trust This Computer”."});
    update_ui();
}

void start_bridge() {
    app->bridge_started = true;
    if (app->config.bridge_python.empty() || app->config.bridge_script.empty()) {
        log_line("control disabled: bridge_python / bridge_script not set in idesk.cfg");
        return;
    }
    BridgeOptions options;
    options.python = app->config.bridge_python;
    options.script = app->config.bridge_script;
    options.udid = app->udid;
    options.rate_hz = app->config.rate_hz;
    options.stderr_log = app->directory + L"\\bridge.log";
    std::wstring error;
    const HWND window = app->main;
    if (!app->bridge.start(options, [window] { PostMessageW(window, MsgBridgeChanged, 0, 0); }, error))
        log_line("bridge start failed: " + narrow(error));
}

void set_control(bool enabled) {
    app->config.control = enabled;
    mark_config_dirty();
    if (!enabled && app->bridge.state() != BridgeState::Stopped && !app->busy) {
        release_inputs();
        run_async([] { app->bridge.stop(); }, [] { app->bridge_started = false; });
    }
    update_ui(); // when enabled, the next status poll starts the bridge
}

bool own_device() {
    const DWORD wait = WaitForSingleObject(app->device_mutex, 0);
    return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
}

void poll_status() {
    if (app->config_dirty) {
        app->config_dirty = false;
        save_config(app->directory, app->config);
    }
    if (app->keymap_dirty && app->drag_part == NoDrag && GetCapture() != app->sidebar.window()) save_keymap();
    if (app->demo || app->setup.active) return;
    // The setup screen's background checks (device queries, a bridge probe)
    // must be completely finished before a capture touches the same phone.
    if (app->setup.probing || app->setup.revealing) return;
    if (app->phase == Phase::WaitingForPrevious) {
        if (!own_device()) return;
        app->phase = Phase::Idle;
        if (app->config.auto_connect) connect();
        else set_status(NotConnected);
    }
    if (app->phase == Phase::Idle || app->phase == Phase::Failed || app->phase == Phase::WaitingForDevice) {
        // Keep the device card current; connect when asked to.
        if (app->busy || app->device_poll++ % 4 != 0) return;
        const bool found = find_device();
        // A phone on an iOS version the app cannot work with is reported as
        // such: no setup steps, no capture attempt.
        const bool unsupported = found && ios_unsupported(app->device_model);
        if (unsupported != app->unsupported_shown) {
            app->unsupported_shown = unsupported;
            if (unsupported) {
                app->phase = Phase::Idle;
                set_status(unsupported_ios_text());
            } else if (app->phase == Phase::Idle) {
                set_status(NotConnected);
            }
        }
        if (unsupported) {
            update_ui();
            return;
        }
        // A phone that has never been set up here gets walked through it
        // (trust, Developer Mode, driver) before anything else.
        if (found && !device_known(app->udid) && app->udid != app->setup.skipped_udid) start_setup(true);
        else if (found && app->phase == Phase::WaitingForDevice) start_session();
        else update_ui();
        return;
    }
    if (app->phase != Phase::Running) return;
    im::CaptureStatus status{};
    status.struct_size = sizeof(status);
    if (im_session_get_status(app->session, &status) != 0) return;
    app->fps = status.fps;
    if (status.state == im::CaptureState::Streaming && status.width && status.height) {
        if (status.width != app->video_width || status.height != app->video_height) {
            app->video_width = status.width;
            app->video_height = status.height;
            app->mapper.set_aspect(static_cast<float>(status.width) / static_cast<float>(status.height));
            fit_keymap_to_picture();
            release_inputs();
            apply_touch_turns();
            fit_windows();
            refresh_overlay();
        }
        if (!app->streaming) {
            app->streaming = true;
            set_status({});
        }
        if (app->config.control && !app->bridge_started && !app->busy) start_bridge();
    } else if (status.state == im::CaptureState::Error || status.state == im::CaptureState::Stopped) {
        if (app->busy) return; // another job is finishing; handle this on the next poll
        const std::wstring message = status.message;
        // The phone switched to the capture configuration and then never
        // spoke on it. That is a state of the phone, not of this PC; the
        // remedy the video core's authors found is a restart of the phone,
        // failing that another cable.
        const bool silent_phone = message.find(L"sent no PING") != std::wstring::npos;
        // A locked iPhone (screen off) connects and plays audio but sends no picture.
        const Text reason = status.failure_kind == im::CaptureFailureKind::NoVideoFrames
            ? Text{L"iPhone đã kết nối nhưng không gửi hình.\n\nCó thể máy đang khoá: hãy mở khoá và "
                   L"giữ màn hình sáng.",
                   L"The iPhone connected but sent no picture.\n\nIt is probably locked: unlock it "
                   L"and keep the screen on."}
            : silent_phone
            ? Text{L"iPhone đã nhận chế độ thu hình nhưng không trả lời.\n\n"
                   L"1. Khởi động lại iPhone, mở khoá rồi cắm lại cáp.\n"
                   L"2. Nếu vẫn vậy: đổi sang cáp Apple hoặc cáp MFi, hoặc cổng USB khác.\n"
                   L"3. Giữ máy mở khoá và màn hình sáng trong lúc kết nối.",
                   L"The iPhone accepted the capture mode but did not answer.\n\n"
                   L"1. Restart the iPhone, unlock it and plug the cable back in.\n"
                   L"2. If that does not help: use an Apple or MFi cable, or another USB port.\n"
                   L"3. Keep the phone unlocked with its screen on while connecting."}
            : Text{L"Thu hình đã dừng.\n" + message, L"The screen capture stopped.\n" + message};
        disconnect(Phase::Failed, {reason.vi + RetryHint.vi, reason.en + RetryHint.en});
        return;
    }
    update_ui();
}

void shutdown() {
    KillTimer(app->main, TimerStatus);
    release_inputs();
    app->overlay.hide();
    if (app->worker.joinable()) app->worker.join();
    app->setup.stop = true;
    if (app->setup.prober.joinable()) app->setup.prober.join();
    if (app->setup.revealer.joinable()) app->setup.revealer.join();
    // A session the worker finished creating but the UI never adopted.
    if (app->creating && app->creating->code == 0) app->session = app->creating->handle;
    if (app->config_dirty) save_config(app->directory, app->config);
    if (app->demo) return;
    // Control first: the bridge shares the phone's USB link with the capture.
    app->bridge.stop();
    if (app->session) {
        im_session_detach_preview(app->session, app->video);
        im_session_stop(app->session);
        im_session_destroy(app->session);
    }
    im_shutdown();
}

// ------------------------------------------------------------ view actions

void toggle_popout() {
    release_inputs();
    if (app->fullscreen) toggle_fullscreen();
    if (!app->popout) {
        // No frame, title bar or buttons: a capture of this window is the
        // picture and nothing else. It appears where it was last left, or
        // beside the main window the first time.
        RECT main_rect{};
        GetWindowRect(app->main, &main_rect);
        POINT origin{main_rect.left + scaled(40), main_rect.top + scaled(40)};
        const POINT saved{app->config.popout_x, app->config.popout_y};
        if (app->config.popout_placed && MonitorFromPoint(saved, MONITOR_DEFAULTTONULL)) origin = saved;
        app->popout = CreateWindowExW(WS_EX_APPWINDOW, PopoutClass, PopoutTitle, WS_POPUP | WS_CLIPCHILDREN,
            origin.x, origin.y, scaled(360), scaled(780), nullptr, nullptr, app->instance, nullptr);
        if (!app->popout) return;
        dress_window(app->popout);
        SetParent(app->panel, app->popout);
        RECT client{};
        GetClientRect(app->popout, &client);
        MoveWindow(app->panel, 0, 0, client.right, client.bottom, TRUE);
        app->overlay.set_owner(app->popout);
        fit_windows();
        ShowWindow(app->popout, SW_SHOW);
    } else {
        const HWND window = app->popout;
        SetParent(app->panel, app->main);
        app->popout = nullptr;
        app->overlay.set_owner(app->main);
        DestroyWindow(window);
        fit_windows();
    }
    apply_corner_profile();
    layout_main();
    apply_always_on_top();
    refresh_overlay();
    update_ui();
}

void take_screenshot() {
    if (!app->session || !app->streaming) {
        notify(tr(L"Chưa có hình để chụp", L"No picture to capture yet"));
        return;
    }
    im::VideoFrameInfo info{};
    info.struct_size = sizeof(info);
    std::uint32_t size = app->video_width * app->video_height * 4;
    std::vector<std::uint8_t> pixels(size);
    auto result = im_session_copy_latest_video_frame(app->session, &info, pixels.data(), &size, 0, 0);
    if (result == static_cast<std::int32_t>(im::Result::BufferTooSmall)) {
        pixels.resize(size);
        result = im_session_copy_latest_video_frame(app->session, &info, pixels.data(), &size, 0, 0);
    }
    const std::wstring directory = screenshot_directory();
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t name[64];
    std::swprintf(name, std::size(name), L"iPhone-%04u%02u%02u-%02u%02u%02u.png", now.wYear, now.wMonth,
        now.wDay, now.wHour, now.wMinute, now.wSecond);
    if (result != 0 || directory.empty() || info.stride != info.width * 4 ||
        !save_png(directory + L"\\" + name, info.width, info.height, pixels)) {
        notify(tr(L"Không lưu được ảnh chụp", L"Could not save the screenshot"));
        return;
    }
    notify(tr(L"Đã lưu ", L"Saved ") + name);
}

void open_path(const std::wstring& path) {
    ShellExecuteW(host_window(), L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void set_audio(bool enabled) {
    app->config.audio = enabled;
    mark_config_dirty();
    if (app->session) im_session_set_audio_enabled(app->session, enabled);
    update_ui();
}

void set_volume(float position) {
    app->config.volume = std::clamp(static_cast<int>(std::lround(position * 100)), 0, 100);
    mark_config_dirty();
    if (app->session) im_session_set_audio_volume(app->session, static_cast<float>(app->config.volume) / 100.0F);
    update_ui();
}

// The touch-rotation setting (-1 automatic, else quarter turns) for the
// orientation the picture currently has.
int& current_turns() {
    return app->video_width > app->video_height ? app->config.landscape_turns : app->config.portrait_turns;
}

// Quarter turns from picture coordinates to the phone's touch panel, whose
// coordinates always follow the portrait panel however the picture is turned.
int touch_turns() {
    if (current_turns() >= 0) return current_turns();
    const int orientation = app->bridge.orientation();
    if (app->video_width > app->video_height)
        // Home side right (3, also assumed while unknown): the panel's top is
        // the picture's left edge. Home side left (4): it is the right edge.
        return orientation == 4 ? 3 : 1;
    return orientation == 2 ? 2 : 0;
}

void apply_touch_turns() {
    const int turns = touch_turns();
    if (turns == app->applied_turns) return;
    release_inputs(); // a held finger must not jump to the new mapping
    app->applied_turns = turns;
    app->sink.set_turns(turns);
    log_line("touch rotation: " + std::to_string(turns * 90) + " degrees (orientation " +
        std::to_string(app->bridge.orientation()) + ")");
}

// Rounded like the phone's glass when docked (unless switched off in
// Settings), always square in the pop-out view.
void apply_corner_profile() {
    if (app->session)
        im_session_set_corner_profile(app->session,
            app->popout || !app->config.round_corners ? 0.0F : ScreenCornerRadius, ScreenCornerExponent);
}

// Applies the theme and accent to every window that draws with them.
void apply_theme() {
    app->sidebar.set_theme(theme(), accent());
    app->setup_panel.set_theme(theme(), accent());
    for (const HWND window : {app->main, app->popout}) {
        if (!window) continue;
        const BOOL dark = theme().dark;
        DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        // The title bar only repaints its colours on a frame change.
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    for (const HWND window : {app->main, app->status, app->handle})
        if (window) InvalidateRect(window, nullptr, TRUE);
}

// The edge tab is shown only while the panel is hidden in the main window.
void update_handle() {
    if (!app->handle) return;
    const bool wanted = app->panel_hidden && !app->popout && !app->fullscreen;
    if (wanted) {
        RECT client{};
        GetClientRect(app->panel, &client);
        const int width = scaled(16), height = scaled(64);
        SetWindowPos(app->handle, HWND_TOP, 0, (client.bottom - height) / 2, width, height,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(app->handle, nullptr, FALSE);
    } else {
        ShowWindow(app->handle, SW_HIDE);
    }
}

// --------------------------------------------------------- control panel

// Shows a drop-down under a panel item; returns the chosen index or -1.
int choose(int item_id, const std::vector<std::wstring>& options, int current) {
    const HMENU menu = CreatePopupMenu();
    for (std::size_t index = 0; index < options.size(); ++index) {
        if (options[index].empty()) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        else AppendMenuW(menu, MF_STRING | (static_cast<int>(index) == current ? MF_CHECKED : 0),
            index + 1, options[index].c_str());
    }
    const RECT anchor = app->sidebar.item_screen_rect(item_id);
    const int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN,
        anchor.right, anchor.bottom, 0, app->main, nullptr);
    DestroyMenu(menu);
    return chosen - 1;
}

std::wstring phase_text() {
    switch (app->phase) {
    case Phase::WaitingForPrevious: return tr(L"Chờ phiên trước", L"Waiting for last session");
    case Phase::Idle: return tr(L"Chưa kết nối", L"Not connected");
    case Phase::WaitingForDevice: return tr(L"Đang tìm iPhone…", L"Looking for iPhone…");
    case Phase::Starting: return tr(L"Đang kết nối…", L"Connecting…");
    case Phase::Running: return app->streaming ? tr(L"Đang phát", L"Live") : tr(L"Chờ khung hình", L"Waiting for video");
    case Phase::Stopping: return tr(L"Đang ngắt…", L"Disconnecting…");
    case Phase::Failed: return tr(L"Lỗi", L"Error");
    }
    return {};
}

// When control could not start for a reason the user can fix on the phone:
// what to tell them. Empty for any other state or failure.
Text control_guidance() {
    if (app->bridge.state() != BridgeState::Failed) return {};
    const std::string code = app->bridge.status();
    if (code.rfind("developer_mode", 0) == 0)
        return {L"Chế độ nhà phát triển chưa bật trên iPhone này nên chưa điều khiển được (hình vẫn xem "
                L"bình thường). Bấm nút dưới để xem hướng dẫn bật từng bước.",
                L"Developer Mode is off on this iPhone, so it cannot be controlled yet (viewing still "
                L"works). Press the button below for step-by-step instructions."};
    if (code == "apple_device_not_trusted")
        return {L"iPhone chưa tin cậy máy tính này nên chưa điều khiển được. Bấm nút dưới để xem hướng dẫn.",
                L"The iPhone does not trust this computer yet, so it cannot be controlled. Press the "
                L"button below for instructions."};
    if (code == "apple_device_locked")
        return {L"iPhone đang khoá. Mở khoá máy, rồi tắt và bật lại “Gửi chạm và phím”.",
                L"The iPhone is locked. Unlock it, then switch “Send touches and keys” off and on again."};
    return {};
}

std::wstring control_text() {
    const auto state = app->bridge.state();
    wchar_t text[96];
    if (!control_guidance().vi.empty()) return tr(L"Cần thao tác trên iPhone", L"Needs action on the iPhone");
    switch (state) {
    case BridgeState::Ready:
        if (const auto delay = app->bridge.queue_delay_us()) {
            std::swprintf(text, std::size(text), L"%s · %.2f ms", tr(L"Sẵn sàng", L"Ready").c_str(), delay / 1000.0);
            return text;
        }
        return tr(L"Sẵn sàng", L"Ready");
    case BridgeState::Starting: return tr(L"Đang khởi động…", L"Starting…");
    case BridgeState::Recovering: return tr(L"Đang khôi phục…", L"Recovering…");
    case BridgeState::Failed: return tr(L"Lỗi: ", L"Error: ") + widen(app->bridge.status());
    default: return app->config.control ? tr(L"Chưa chạy", L"Not running") : tr(L"Tắt", L"Off");
    }
}

std::wstring turns_label() {
    return app->video_width > app->video_height ? tr(L"Xoay chạm (ngang)", L"Turn (landscape)")
                                                : tr(L"Xoay chạm (dọc)", L"Turn (portrait)");
}

std::wstring decoder_name(int decoder) {
    switch (decoder) {
    case 1: return tr(L"Ưu tiên GPU", L"Prefer GPU");
    case 2: return tr(L"Phần mềm", L"Software");
    default: return tr(L"Tự động", L"Automatic");
    }
}

// Collects the panel's items; the helpers keep the page descriptions readable.
struct Panel {
    std::vector<ui::Item> items;

    void section(std::wstring label) { items.push_back({ui::Kind::Section, 0, std::move(label)}); }
    void info(std::wstring label, std::wstring value, bool accented = false) {
        items.push_back({ui::Kind::Info, 0, std::move(label), std::move(value), accented});
    }
    // Returns the button so the caller can adjust enabled / on / hold / primary / tall.
    ui::Item& button(int id, std::wstring label, wchar_t icon, int columns) {
        items.push_back({ui::Kind::Button, id, std::move(label), {}, false, true, false, 0, columns, icon});
        return items.back();
    }
    void icon_button(int id, wchar_t icon, bool enabled = true) {
        items.push_back({ui::Kind::IconButton, id, {}, {}, false, enabled, false, 0, 1, icon});
    }
    void toggle(int id, std::wstring label, bool on, bool enabled = true) {
        items.push_back({ui::Kind::Toggle, id, std::move(label), {}, on, enabled});
    }
    void choice(int id, std::wstring label, std::wstring value) {
        items.push_back({ui::Kind::Choice, id, std::move(label), std::move(value)});
    }
    void slider(int id, std::wstring label, float position, bool enabled) {
        items.push_back({ui::Kind::Slider, id, std::move(label), {}, false, enabled, false, position});
    }
    void note(std::wstring text) { items.push_back({ui::Kind::Note, 0, std::move(text)}); }
};

void build_main_page(Panel& panel) {
    namespace icon = ui::icon;
    const bool connected = app->phase == Phase::Running || app->demo;
    const bool streaming = app->streaming || app->demo;
    const bool ready = app->bridge.state() == BridgeState::Ready;
    const bool notice = !app->notice.empty() && GetTickCount64() < app->notice_until;

    panel.items.push_back({ui::Kind::Title, 0, L"iDeskRemote", {}, true}); // the logo
    panel.icon_button(IdSettings, icon::Settings);
    panel.icon_button(IdHidePanel, icon::ChevronLeft, !app->popout);

    panel.section(tr(L"Thiết bị", L"Device"));
    panel.info(tr(L"Máy", L"Phone"), app->device_name.empty() ? tr(L"Chưa thấy iPhone", L"No iPhone found")
                                                              : app->device_name);
    if (!app->device_model.empty()) panel.info(tr(L"Phiên bản", L"Version"), app->device_model);
    panel.info(tr(L"Trạng thái", L"Status"), notice ? app->notice : phase_text(), notice || app->streaming);
    const bool searching = app->phase == Phase::WaitingForDevice;
    auto& connect_button = app->phase == Phase::Running
        ? panel.button(IdConnect, tr(L"Ngắt kết nối", L"Disconnect"), icon::Unlink, 1)
        : searching ? panel.button(IdConnect, tr(L"Dừng tìm", L"Stop looking"), icon::Close, 1)
                    : panel.button(IdConnect, tr(L"Kết nối", L"Connect"), icon::Link, 1);
    connect_button.primary = app->phase != Phase::Running && !searching;
    const bool unsupported = ios_unsupported(app->device_model);
    connect_button.enabled = !app->busy && !app->demo && !unsupported && app->phase != Phase::WaitingForPrevious &&
        app->phase != Phase::Starting && app->phase != Phase::Stopping;
    if (unsupported)
        panel.items.push_back({ui::Kind::Note, 0, tr(unsupported_ios_text()), {}, true});

    panel.section(tr(L"Màn hình", L"Screen"));
    wchar_t picture[64] = L"—";
    if (streaming && app->video_width)
        std::swprintf(picture, std::size(picture), L"%u×%u · %.0f fps", app->video_width,
            app->video_height, app->fps);
    panel.info(tr(L"Hình ảnh", L"Picture"), picture);
    panel.button(IdPopOut, app->popout ? tr(L"Gắn lại", L"Dock back") : tr(L"Tách cửa sổ", L"Pop out"),
        app->popout ? icon::Dock : icon::PopOut, 2).on = app->popout != nullptr;
    panel.button(IdFullscreen, tr(L"Toàn màn hình", L"Full screen"), icon::FullScreen, 2).on = app->fullscreen;
    panel.button(IdScreenshot, tr(L"Chụp ảnh", L"Screenshot"), icon::Camera, 2).enabled = connected && streaming;
    panel.button(IdOpenShots, tr(L"Thư mục ảnh", L"Pictures"), icon::Folder, 2);
    panel.choice(IdScale, tr(L"Kích thước", L"Size"), app->popout && app->config.popout_size
        ? tr(L"Tuỳ chỉnh", L"Custom")
        : app->config.window_scale ? std::to_wstring(app->config.window_scale) + L"%"
                                   : tr(L"Vừa màn hình", L"Fit screen"));
    if (app->popout)
        panel.note(tr(L"Cửa sổ xem rời không có viền: giữ Alt và kéo chuột để di chuyển, Alt + cuộn "
                      L"chuột để đổi cỡ, Alt+F4 để gắn lại.",
                      L"The pop-out view has no frame: hold Alt and drag to move it, Alt + wheel to "
                      L"resize, Alt+F4 to dock it back."));
    panel.toggle(IdAudio, tr(L"Âm thanh trên PC", L"Sound on PC"), app->config.audio != 0);
    panel.slider(IdVolume, tr(L"Âm lượng", L"Volume"), static_cast<float>(app->config.volume) / 100.0F,
        app->config.audio != 0);

    panel.section(tr(L"Điều khiển", L"Control"));
    panel.info(tr(L"Trạng thái", L"Status"), control_text(), ready);
    panel.toggle(IdControl, tr(L"Gửi chạm và phím", L"Send touches and keys"), app->config.control != 0, !app->busy);
    if (const Text guidance = control_guidance(); !guidance.vi.empty()) {
        panel.items.push_back({ui::Kind::Note, 0, tr(guidance), {}, true});
        if (app->bridge.status() != "apple_device_locked")
            panel.button(IdSetupGuide, tr(L"Xem hướng dẫn thiết lập", L"Show the setup steps"), icon::Check, 1)
                .enabled = !app->busy;
    }
    const auto phone_button = [&](int id, std::wstring label, wchar_t glyph, bool hold) {
        auto& item = panel.button(id, std::move(label), glyph, 3);
        item.tall = true;
        item.enabled = ready;
        item.hold = hold;
    };
    phone_button(IdHome, L"Home", icon::Home, true);
    phone_button(IdSwitcher, tr(L"Đa nhiệm", L"Apps"), icon::Switcher, false);
    phone_button(IdLock, tr(L"Khoá", L"Lock"), icon::Lock, true);
    phone_button(IdVolumeDown, tr(L"Âm −", L"Vol −"), icon::VolumeDown, true);
    phone_button(IdVolumeUp, tr(L"Âm +", L"Vol +"), icon::VolumeUp, true);
    phone_button(IdMute, tr(L"Tắt tiếng", L"Mute"), icon::Mute, true);

    panel.section(tr(L"Map phím", L"Key mapping"));
    panel.toggle(IdMapping, tr(L"Dùng map phím (F1)", L"Use key map (F1)"), app->mapping_on);
    panel.choice(IdProfile, tr(L"Hồ sơ", L"Profile"), profile_name(app->config.keymap));
    panel.info(tr(L"Nội dung", L"Contents"), keymap_summary());
    panel.button(IdEdit, app->edit_mode ? tr(L"Xong (F2)", L"Done (F2)") : tr(L"Sửa map (F2)", L"Edit map (F2)"),
        app->edit_mode ? icon::Check : icon::Edit, 2).on = app->edit_mode;
    panel.button(IdReload, tr(L"Nạp lại (F5)", L"Reload (F5)"), icon::Refresh, 2);
    panel.toggle(IdTouchTest, tr(L"Hiện điểm chạm (thử map)", L"Show touches (map test)"), app->touch_test);
    if (app->pad.connected) panel.info(tr(L"Tay cầm", L"Gamepad"), tr(L"Đã kết nối", L"Connected"), true);
}

std::wstring key_label(KeyCode key) {
    return key == KeyNone ? tr(L"chưa gán", L"not set") : widen(key_name(key));
}

// The key in one of a control's slots; a button's main key may be a combination.
std::wstring slot_label(const Binding& binding, int slot) {
    const KeyCode key = slot_key(binding, slot);
    return slot == SlotKey && binding.mod != KeyNone && key != KeyNone
        ? widen(key_name(binding.mod)) + L"+" + widen(key_name(key)) : key_label(key);
}

std::wstring layer_name(int layer) {
    return layer == 0 ? tr(L"Mọi lớp", L"Every layer")
        : layer == 1 ? tr(L"Lớp 1 (chính)", L"Layer 1 (main)") : tr(L"Lớp ", L"Layer ") + std::to_wstring(layer);
}

const Text PressNames[]{{L"Thường", L"Normal"}, {L"Nhấn đúp", L"Double press"},
    {L"Nhấn giữ (0,3 giây)", L"Long press (0.3 s)"}, {L"Nhấn nhanh rồi nhả", L"Short press"}};

// A one-line text prompt (the panel itself never takes the keyboard).
struct PromptState {
    std::wstring title;
    std::wstring* text;
};

INT_PTR CALLBACK prompt_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    constexpr int EditId = 100;
    switch (message) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dialog, DWLP_USER, lparam);
        const auto* state = reinterpret_cast<const PromptState*>(lparam);
        SetWindowTextW(dialog, state->title.c_str());
        SetDlgItemTextW(dialog, EditId, state->text->c_str());
        SendDlgItemMessageW(dialog, EditId, EM_SETLIMITTEXT, 24, 0);
        SendDlgItemMessageW(dialog, EditId, EM_SETSEL, 0, -1);
        RECT owner{}, self{};
        GetWindowRect(GetParent(dialog), &owner);
        GetWindowRect(dialog, &self);
        SetWindowPos(dialog, nullptr, owner.left + ((owner.right - owner.left) - (self.right - self.left)) / 2,
            owner.top + ((owner.bottom - owner.top) - (self.bottom - self.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == IDOK) {
            auto* state = reinterpret_cast<PromptState*>(GetWindowLongPtrW(dialog, DWLP_USER));
            wchar_t buffer[64]{};
            GetDlgItemTextW(dialog, EditId, buffer, static_cast<int>(std::size(buffer)));
            *state->text = buffer;
            EndDialog(dialog, 1);
            return TRUE;
        }
        if (LOWORD(wparam) == IDCANCEL) {
            EndDialog(dialog, 0);
            return TRUE;
        }
        break;
    default:
        break;
    }
    return FALSE;
}

bool prompt_text(const std::wstring& title, std::wstring& text) {
    // The dialog is described in memory: an edit box, OK and Cancel.
    alignas(DWORD) std::uint8_t buffer[640]{};
    std::uint8_t* cursor = buffer;
    const auto put = [&](const void* data, std::size_t size) {
        std::memcpy(cursor, data, size);
        cursor += size;
    };
    const auto put_word = [&](WORD value) { put(&value, sizeof(value)); };
    const auto put_text = [&](const wchar_t* value) { put(value, (std::wcslen(value) + 1) * sizeof(wchar_t)); };
    DLGTEMPLATE dialog{};
    dialog.style = DS_MODALFRAME | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU;
    dialog.cdit = 3;
    dialog.cx = 190;
    dialog.cy = 54;
    put(&dialog, sizeof(dialog));
    put_word(0); // no menu
    put_word(0); // default dialog class
    put_text(L"");
    put_word(9);
    put_text(L"Segoe UI");
    const auto item = [&](DWORD style, short x, short y, short width, short height, WORD id, WORD window_class,
                          const wchar_t* caption) {
        cursor = buffer + ((cursor - buffer + 3) & ~static_cast<std::ptrdiff_t>(3)); // items start on DWORDs
        DLGITEMTEMPLATE control{};
        control.style = style | WS_CHILD | WS_VISIBLE;
        control.x = x;
        control.y = y;
        control.cx = width;
        control.cy = height;
        control.id = id;
        put(&control, sizeof(control));
        put_word(0xFFFF);
        put_word(window_class);
        put_text(caption);
        put_word(0); // no creation data
    };
    const std::wstring cancel = tr(L"Huỷ", L"Cancel");
    item(WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 8, 8, 174, 13, 100, 0x0081, L"");
    item(WS_TABSTOP | BS_DEFPUSHBUTTON, 78, 32, 50, 14, IDOK, 0x0080, L"OK");
    item(WS_TABSTOP, 132, 32, 50, 14, IDCANCEL, 0x0080, cancel.c_str());
    PromptState state{title, &text};
    return DialogBoxIndirectParamW(app->instance, reinterpret_cast<const DLGTEMPLATE*>(buffer), host_window(),
        prompt_proc, reinterpret_cast<LPARAM>(&state)) == 1;
}

std::wstring percent(float fraction) { return std::to_wstring(std::lround(fraction * 100.0F)) + L"%"; }

// The panel while the key map is being edited: the palette of controls, the
// selected control's settings, and the profile.
void build_editor_page(Panel& panel) {
    namespace icon = ui::icon;
    panel.items.push_back({ui::Kind::Title, 0, tr(L"Sửa map phím", L"Edit key map")});
    panel.icon_button(IdUndo, icon::Undo, !app->undo.empty());
    panel.icon_button(IdRedo, icon::Redo, !app->redo.empty());
    panel.icon_button(IdEditDone, icon::Check);

    panel.section(tr(L"Thêm nút", L"Add a control"));
    for (int index = 0; index < static_cast<int>(std::size(Palette)); ++index) {
        auto& entry = panel.button(IdAddFirst + index, tr(Palette[index].label), 0, 3);
        entry.hold = true;
        entry.art = Palette[index].art;
    }
    panel.note(tr(L"Giữ chuột trên một loại nút rồi kéo thả vào đúng vị trí trên màn hình (hoặc bấm để thêm "
                  L"vào giữa màn hình rồi kéo sau).",
                  L"Press a kind of control and drag it onto its place on the screen (or click to add it "
                  L"in the middle and drag it later)."));

    panel.section(tr(L"Lớp phím", L"Key layers"));
    for (int layer = 1; layer <= LayerCount; ++layer)
        panel.button(IdEditLayerFirst + layer - 1, std::to_wstring(layer), 0, LayerCount).on = layer == app->edit_layer;
    panel.note(tr(L"Lớp 1 là bố cục bình thường. Lớp 2–4 là bố cục thay thế (lái xe, mở balo…), bật bằng nút "
                  L"\"Đổi lớp\". Nút thêm khi đang xem lớp 2–4 chỉ có tác dụng ở lớp đó.",
                  L"Layer 1 is the normal layout. Layers 2–4 are alternative layouts (driving, the backpack…) "
                  L"brought up by a \"Switch layer\" control. A control added while viewing layer 2–4 only "
                  L"works there."));

    const Binding* binding = selected_binding();
    if (app->edit_selected == OriginIndex) {
        panel.section(tr(L"Vị trí nhân vật", L"Character position"));
        panel.note(tr(L"Hướng của kỹ năng định hướng được tính từ điểm này tới con trỏ chuột. Kéo nó vào "
                      L"chỗ nhân vật của bạn đứng trên màn hình (thường là giữa, hơi lệch xuống).",
                      L"Aimed skills point from here towards the mouse cursor. Drag it onto the spot where "
                      L"your character stands on screen (usually the middle, slightly below)."));
    } else if (binding) {
        static const Text TypeNames[]{{L"Nút chạm", L"Button"}, {L"Cần di chuyển", L"Move stick"},
            {L"Ngắm bằng chuột", L"Mouse look"}, {L"Kỹ năng định hướng", L"Aimed skill"},
            {L"Huỷ chiêu", L"Cancel skill"}, {L"Vuốt", L"Swipe"}, {L"Đổi lớp phím", L"Layer switch"},
            {L"Chuỗi chạm", L"Tap sequence"}, {L"Chụm / xoè hai ngón", L"Two-finger pinch"},
            {L"Gõ chữ (chat)", L"Chat typing"}};
        static const Text ModeNames[]{{L"Giữ phím = giữ ngón", L"Hold key = hold finger"},
            {L"Bật / tắt", L"Toggle"}, {L"Bắn liên tục khi giữ", L"Rapid fire while held"},
            {L"Bấm nhanh một lần", L"One quick tap"}};
        panel.section(tr(L"Nút đang chọn", L"Selected control"));
        panel.info(tr(L"Loại", L"Type"), tr(TypeNames[static_cast<int>(binding->type)]));
        for (int slot = SlotKey; slot <= SlotAlt; ++slot) {
            if (!has_slot(binding->type, slot)) continue;
            static const Text Directions[]{{L"Lên", L"Up"}, {L"Trái", L"Left"}, {L"Xuống", L"Down"}, {L"Phải", L"Right"}};
            const bool stick = binding->type == BindingType::Stick;
            const std::wstring name = slot >= SlotUp && slot < SlotExtra ? tr(Directions[slot - SlotUp])
                : binding->type == BindingType::Pinch
                    ? (slot == SlotKey ? tr(L"Xoè (phóng to)", L"Spread (zoom in)") : tr(L"Chụm (thu nhỏ)", L"Pinch (zoom out)"))
                : slot == SlotExtra ? (stick ? tr(L"Chạy nhanh", L"Sprint") : tr(L"Thả chuột", L"Free cursor"))
                : slot == SlotAlt ? (stick ? tr(L"Đi theo chuột", L"Follow cursor") : tr(L"Ngắm kỹ", L"Aim down sights"))
                : binding->type == BindingType::Look ? tr(L"Bật/tắt ngắm", L"Look on/off") : tr(L"Phím", L"Key");
            // The four directions pair up; every other slot gets a full row.
            panel.button(IdSlotFirst + slot, name + L": " + slot_label(*binding, slot), 0,
                slot >= SlotUp && slot < SlotExtra ? 2 : 1).on = slot == app->edit_slot;
        }
        panel.note(tr(L"Ô được tô sáng sẽ nhận phím bạn nhấn tiếp theo (kể cả chuột phải, chuột giữa, nút "
                      L"cạnh). Chuột trái và con lăn: chọn ở dưới.",
                      L"The highlighted slot takes the next key you press (also the right, middle and side "
                      L"mouse buttons). For the left button and the wheel use the list below."));
        panel.choice(IdSpecialKey, tr(L"Gán chuột / con lăn", L"Mouse / wheel"), L"…");
        if (takes_press_style(binding->type)) {
            panel.choice(IdPress, tr(L"Kiểu nhấn", L"Press"), tr(PressNames[static_cast<int>(binding->press)]));
            panel.note(tr(L"Giữ Ctrl, Shift hoặc Alt rồi nhấn phím để gán tổ hợp (ví dụ Ctrl+1).",
                          L"Hold Ctrl, Shift or Alt and press a key to assign a combination (Ctrl+1, say)."));
        }
        if (binding->type == BindingType::Tap) {
            panel.choice(IdTapMode, tr(L"Kiểu", L"Mode"), tr(ModeNames[static_cast<int>(binding->mode)]));
            if (binding->mode == TapMode::Hold) {
                panel.toggle(IdDrag, tr(L"Kéo theo chuột khi giữ", L"Mouse drags it while held"), binding->drag);
                panel.note(tr(L"Dành cho nút bắn: khi đang ngắm bằng chuột và giữ phím này, chuột kéo chính "
                              L"ngón tay đang bắn để ghìm và lia tâm.",
                              L"For the fire button: in mouse look, while this key is held the mouse drags "
                              L"the firing finger itself, to hold and steer the aim."));
            }
            if (binding->mode == TapMode::Turbo)
                panel.slider(IdTurboRate, tr(L"Tốc độ · ", L"Rate · ") + std::to_wstring(std::lround(binding->value)) +
                    tr(L" lần/giây", L" per second"), TurboRate.to_slider(binding->value), true);
        } else if (binding->type == BindingType::Stick) {
            panel.slider(IdSize, tr(L"Kích thước · ", L"Size · ") + percent(binding->radius),
                PadSize.to_slider(binding->radius), true);
            wchar_t boost[32];
            std::swprintf(boost, std::size(boost), L"×%.1f", binding->value);
            panel.slider(IdBoost, tr(L"Chạy nhanh · ", L"Sprint · ") + boost,
                SprintBoost.to_slider(binding->value), binding->extra != KeyNone);
            panel.note(tr(L"\"Đi theo chuột\": giữ phím đó (thường là chuột phải) thì cần chỉ từ dấu nhân vật "
                          L"về phía con trỏ, như di chuyển trong game MOBA trên máy tính.",
                          L"\"Follow cursor\": while that key (usually the right button) is held, the stick "
                          L"points from the character marker towards the cursor, like moving in a PC MOBA."));
            panel.slider(IdRamp, tr(L"Tăng dần · ", L"Ramp · ") + std::to_wstring(std::lround(binding->ramp)) + L" ms",
                StickRamp.to_slider(binding->ramp), true);
            panel.choice(IdPad, tr(L"Cần tay cầm", L"Gamepad stick"), binding->pad == 1 ? tr(L"Cần trái", L"Left stick")
                : binding->pad == 2 ? tr(L"Cần phải", L"Right stick") : tr(L"Không", L"None"));
            panel.note(tr(L"\"Tăng dần\" là thời gian cần đi từ giữa ra hết tầm, dành cho game đua xe cần bẻ lái "
                          L"từ từ; 0 là tới ngay. Cần tay cầm điều khiển theo lực đẩy.",
                          L"\"Ramp\" is the time the stick takes from rest to the full throw, for racing games "
                          L"that want gradual steering; 0 is at once. A gamepad stick drives it by how far it is pushed."));
        } else if (binding->type == BindingType::Look) {
            wchar_t sensitivity[32];
            std::swprintf(sensitivity, std::size(sensitivity), L"%.2f", binding->value);
            panel.slider(IdSensitivity, tr(L"Độ nhạy · ", L"Sensitivity · ") + sensitivity,
                LookSensitivity.to_slider(binding->value), true);
            wchar_t vertical[32], sights[32];
            std::swprintf(vertical, std::size(vertical), L"×%.2f", binding->value2);
            std::swprintf(sights, std::size(sights), L"×%.2f", binding->value3);
            panel.slider(IdSensY, tr(L"Độ nhạy dọc · ", L"Vertical · ") + vertical,
                LookVertical.to_slider(binding->value2), true);
            panel.toggle(IdInvert, tr(L"Đảo trục dọc", L"Invert vertical"), binding->invert);
            panel.slider(IdAdsSens, tr(L"Khi ngắm kỹ · ", L"Aiming down sights · ") + sights,
                AdsFactor.to_slider(binding->value3), binding->alt != KeyNone);
            panel.slider(IdSize, tr(L"Vùng ngắm · ", L"Look area · ") + percent(binding->radius),
                LookSize.to_slider(binding->radius), true);
            panel.note(tr(L"Đặt vùng ngắm vào khoảng trống bên phải màn hình, tránh đè lên các nút của game. "
                          L"Giữ phím \"thả chuột\" để tạm lấy lại con trỏ.",
                          L"Put the look area over free space on the right of the screen, clear of the game's "
                          L"buttons. Hold the \"free cursor\" key to get the pointer back for a moment."));
            panel.choice(IdPad, tr(L"Cần tay cầm", L"Gamepad stick"), binding->pad == 1 ? tr(L"Cần trái", L"Left stick")
                : binding->pad == 2 ? tr(L"Cần phải", L"Right stick") : tr(L"Không", L"None"));
        } else if (binding->type == BindingType::Aim) {
            panel.slider(IdSize, tr(L"Tầm kéo · ", L"Throw · ") + percent(binding->radius),
                PadSize.to_slider(binding->radius), true);
            panel.slider(IdReach, tr(L"Tầm chuột · ", L"Cursor reach · ") +
                percent(binding->value), AimReach.to_slider(binding->value), true);
            panel.choice(IdCast, tr(L"Tung chiêu", L"Cast"), binding->quick
                ? tr(L"Ngay khi nhấn", L"On press") : tr(L"Khi nhả phím", L"On release"));
            panel.note(tr(L"Hướng tính từ dấu \"nhân vật\" (hình thoi) tới con trỏ. \"Khi nhả phím\": giữ để "
                          L"ngắm, nhả để tung. \"Ngay khi nhấn\": tung luôn về phía con trỏ.",
                          L"The direction runs from the \"character\" marker (the diamond) to the cursor. "
                          L"\"On release\": hold to aim, release to cast. \"On press\": cast towards the "
                          L"cursor at once."));
        } else if (binding->type == BindingType::Swipe) {
            panel.slider(IdDuration, tr(L"Thời gian vuốt · ", L"Duration · ") +
                std::to_wstring(std::lround(binding->value)) + L" ms", SwipeDuration.to_slider(binding->value), true);
            panel.note(tr(L"Kéo chấm tròn ở đầu mũi tên để đổi điểm kết thúc.",
                          L"Drag the dot at the arrow's tip to move where the swipe ends."));
        } else if (binding->type == BindingType::Cancel) {
            panel.note(tr(L"Đặt vào vùng \"huỷ\" mà game hiện ra khi đang giữ kỹ năng. Nhấn phím này lúc đang "
                          L"giữ kỹ năng sẽ kéo ngón tay vào đó rồi nhả.",
                          L"Put it on the cancel area the game shows while a skill is held. Pressing its key "
                          L"then drags the skill's finger there and lifts it."));
        } else if (binding->type == BindingType::Scene) {
            panel.choice(IdSceneTarget, tr(L"Chuyển tới", L"Switches to"), layer_name(static_cast<int>(binding->value)));
            panel.choice(IdSceneMode, tr(L"Cách đổi", L"How"), binding->mode == TapMode::Toggle
                ? tr(L"Nhấn để bật / tắt", L"Press to switch on / off") : tr(L"Chỉ khi giữ phím", L"Only while held"));
            panel.note(tr(L"Nút này không chạm vào màn hình: nó đổi bộ phím đang dùng. Vị trí của nó chỉ để hiển thị.",
                          L"This control touches nothing: it changes which keys are in force. Its position is "
                          L"only where its marker is shown."));
        }
        if (binding->type == BindingType::Macro) {
            panel.slider(IdMacroMs, tr(L"Nhịp · ", L"Step · ") + std::to_wstring(std::lround(binding->value)) + L" ms",
                MacroStep.to_slider(binding->value), true);
            panel.toggle(IdLoop, tr(L"Lặp lại khi giữ phím", L"Repeat while the key is held"), binding->loop);
            panel.button(IdAddPoint, tr(L"Thêm điểm", L"Add a point"), 0, 2).enabled = binding->path.size() < 22;
            panel.button(IdRemovePoint, tr(L"Bớt điểm", L"Remove a point"), 0, 2).enabled = !binding->path.empty();
            panel.note(tr(L"Một lần nhấn sẽ chạm lần lượt các điểm 1, 2, 3… cách nhau một nhịp. Kéo từng chấm số "
                          L"vào vị trí của nó.",
                          L"One press taps points 1, 2, 3… one step apart. Drag each numbered dot onto its spot."));
        } else if (binding->type == BindingType::Pinch) {
            panel.slider(IdSize, tr(L"Độ rộng · ", L"Spread · ") + percent(binding->radius),
                PinchSize.to_slider(binding->radius), true);
            panel.note(tr(L"Hai ngón tay xoè ra hoặc chụm lại quanh điểm này, để phóng to / thu nhỏ bản đồ hay "
                          L"ống ngắm. Mặc định gắn vào con lăn chuột.",
                          L"Two fingers spread or close around this point, to zoom a map or a scope. Bound to "
                          L"the mouse wheel by default."));
        } else if (binding->type == BindingType::Chat) {
            panel.note(tr(L"Đặt vào ô chat của game. Nhấn phím này: app chạm vào đó rồi để bàn phím gõ chữ vào "
                          L"iPhone; Enter gửi và quay lại map phím, Esc quay lại không gửi.",
                          L"Put it on the game's chat box. Pressing its key taps there and lets the keyboard "
                          L"type into the iPhone; Enter sends and returns to the key map, Esc just returns."));
        }
        if (binding->type != BindingType::Scene)
            panel.choice(IdLayerOf, tr(L"Thuộc lớp", L"Layer"), layer_name(binding->layer));
        panel.button(IdRename, binding->name.empty() ? tr(L"Đặt tên…", L"Name…") : widen(binding->name),
            icon::Rename, 2);
        panel.button(IdDeleteBinding, tr(L"Xoá (Del)", L"Delete (Del)"), icon::Close, 2);
    } else {
        panel.section(tr(L"Cách dùng", L"How to"));
        panel.note(tr(L"• Bấm vào một nút trên màn hình để chọn, kéo để dời.\n• Nhấn phím để gán cho nút "
                      L"đang chọn.\n• Cuộn chuột để đổi cỡ cần / kỹ năng / vùng ngắm.\n• Del xoá, Esc bỏ chọn, "
                      L"Ctrl+Z hoàn tác, F2 xong.",
                      L"• Click a control on the screen to select it, drag to move it.\n• Press a key to "
                      L"assign it to the selected control.\n• Use the wheel to size a stick, skill or look "
                      L"area.\n• Del removes, Esc deselects, Ctrl+Z undoes, F2 finishes."));
    }

    panel.section(tr(L"Hồ sơ", L"Profile"));
    panel.choice(IdProfile, tr(L"Hồ sơ", L"Profile"), profile_name(app->config.keymap));
    panel.info(tr(L"Nội dung", L"Contents"), keymap_summary());
    panel.button(IdNewProfile, tr(L"Hồ sơ mẫu…", L"From template…"), icon::Document, 2);
    panel.button(IdEditDone, tr(L"Xong (F2)", L"Done (F2)"), icon::Check, 2).primary = true;
}

void build_settings_page(Panel& panel) {
    namespace icon = ui::icon;
    panel.items.push_back({ui::Kind::Title, 0, tr(L"Cài đặt", L"Settings")});
    panel.icon_button(IdCloseSettings, icon::Close);

    panel.section(tr(L"Giao diện", L"Appearance"));
    panel.choice(IdLanguage, tr(L"Ngôn ngữ", L"Language"), english() ? L"English" : L"Tiếng Việt");
    const auto& current_theme = theme();
    panel.choice(IdTheme, tr(L"Chủ đề", L"Theme"), tr(current_theme.name_vi, current_theme.name_en));
    const auto& current_accent = by_key(ui::Accents, app->config.accent);
    panel.choice(IdAccent, tr(L"Màu nhấn", L"Accent"), tr(current_accent.name_vi, current_accent.name_en));
    panel.toggle(IdCorners, tr(L"Bo góc hình như màn hình máy", L"Round picture corners"),
        app->config.round_corners != 0);
    panel.note(tr(L"Cửa sổ xem rời luôn dùng góc vuông để ảnh bắt được sạch.",
                  L"The pop-out view always uses square corners for a clean capture."));

    panel.section(tr(L"Cửa sổ", L"Window"));
    panel.toggle(IdOnTop, tr(L"Luôn trên cùng", L"Always on top"), app->config.always_on_top != 0);
    panel.toggle(IdAutoConnect, tr(L"Tự kết nối khi mở app", L"Connect on launch"), app->config.auto_connect != 0);
    // Only while disconnected: the setup screen takes the place of the view.
    panel.button(IdRerunSetup, tr(L"Chạy lại thiết lập iPhone", L"Run the iPhone setup again"), icon::Refresh, 1)
        .enabled = !app->busy && !app->demo && !app->popout &&
            (app->phase == Phase::Idle || app->phase == Phase::Failed || app->phase == Phase::WaitingForDevice);

    panel.section(tr(L"Hiệu năng", L"Performance"));
    panel.choice(IdRate, tr(L"Tần số di chuyển", L"Move rate"), std::to_wstring(app->config.rate_hz) + L" Hz");
    panel.choice(IdDecoder, tr(L"Bộ giải mã", L"Decoder"), decoder_name(app->config.decoder));
    panel.toggle(IdLowLatency, tr(L"Giảm trễ hình (hiện khung ngay)", L"Low-latency video (no frame delay)"),
        app->config.low_latency_video != 0);
    panel.note(tr(L"Hiện mỗi khung hình ngay khi giải mã xong thay vì chậm một khung (bớt khoảng 17 ms). Có "
                  L"hiệu lực từ lần kết nối sau. Tắt đi nếu hình bị giật khi GPU đang bận (quay, phát trực tiếp).",
                  L"Shows each frame as soon as it is decoded instead of one frame later (about 17 ms less "
                  L"delay). Takes effect at the next connection. Turn it off if the picture stutters while "
                  L"the GPU is busy (recording, streaming)."));
    panel.note(tr(L"Tần số di chuyển là số lần gửi vị trí ngón tay mỗi giây khi kéo; nhấn và nhả luôn "
                  L"được gửi ngay.",
                  L"Move rate is how often a dragging finger's position is sent per second; presses "
                  L"and releases are always sent at once."));

    panel.section(tr(L"Cảm ứng", L"Touch"));
    panel.choice(IdTurns, turns_label(), current_turns() < 0
        ? tr(L"Tự động (", L"Automatic (") + std::to_wstring(touch_turns() * 90) + L"°)"
        : std::to_wstring(current_turns() * 90) + L"°");
    panel.note(tr(L"Đổi khi điểm chạm bị lệch hướng. Thiết lập được nhớ riêng cho hình dọc và hình ngang.",
                  L"Change this if touches land rotated. It is remembered separately for portrait and "
                  L"landscape pictures."));
    panel.toggle(IdEdgeSwipe, tr(L"Vuốt lên từ mép dưới (về Home)", L"Swipe up from the bottom (Home)"),
        app->config.edge_swipe != 0);
    panel.note(tr(L"Bấm chuột ở dải sát đáy hình rồi kéo lên và thả: về Home. Kéo lên rồi giữ yên một "
                  L"chút: mở đa nhiệm. Bấm tại chỗ hoặc kéo ngang ở dải đó vẫn là chạm bình thường.",
                  L"Press in the strip at the bottom of the picture, drag up and release: Home. Drag up "
                  L"and hold still for a moment: app switcher. A plain click or a sideways drag there is "
                  L"still an ordinary touch."));

    panel.section(tr(L"Map phím", L"Key mapping"));
    panel.toggle(IdKeyHints, tr(L"Hiện gợi ý phím khi chơi", L"Show key hints while playing"),
        app->config.key_hints != 0);
    panel.note(tr(L"Vẽ mờ các phím đã gán lên hình. Lớp phủ này có thể làm hình chậm thêm đôi chút và không "
                  L"xuất hiện trong ảnh bắt cửa sổ.",
                  L"Draws the assigned keys faintly over the picture. The overlay can add a little display "
                  L"delay and does not appear in window captures."));

    panel.section(tr(L"Tệp", L"Files"));
    // Three to a row: no icons, so the labels fit.
    panel.button(IdOpenLog, tr(L"Nhật ký", L"Log"), 0, 3);
    panel.button(IdOpenConfig, tr(L"Cấu hình", L"Config"), 0, 3);
    panel.button(IdOpenFolder, tr(L"Thư mục", L"Folder"), 0, 3);

    panel.section(tr(L"Giới thiệu", L"About"));
    panel.info(tr(L"Phiên bản", L"Version"), std::wstring(L"iDeskRemote ") + AppVersion);
    panel.note(tr(L"Phím tắt: F1 map phím · F2 sửa map · F3 Home · F4 ẩn/hiện bảng · F5 nạp lại · "
                  L"F11 toàn màn hình.\nDựa trên iPhoneMirror, giấy phép GPL-3.0.",
                  L"Shortcuts: F1 key map · F2 edit map · F3 Home · F4 hide/show panel · F5 reload · "
                  L"F11 full screen.\nBased on iPhoneMirror, licensed GPL-3.0."));
}

// ------------------------------------------------------- start-up checks
//
// Every launch opens on a check screen: Apple's USB service, the capture
// driver and the control bridge. When all three are fine it gives way to the
// app by itself; otherwise each failed item offers a fix. The first launch
// (until completed once) also walks through the phone: cable, trust and
// Developer Mode.

bool file_exists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring parent_directory(const std::wstring& path) {
    const auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

// Asks the bridge whether Developer Mode is on: 1 yes, 0 no, 2 could not tell.
int query_developer_mode(const std::wstring& python, const std::wstring& script, const std::wstring& udid) {
    const std::string output = run_and_capture(python, L"\"" + script + L"\" --check-setup --udid " + udid,
        parent_directory(script), 15000);
    if (output.find("\"Completed\"") != std::string::npos) return 1;
    if (output.find("developer_mode_required") != std::string::npos) return 0;
    return 2;
}

// Runs on its own thread while the check screen is up: gathers a snapshot
// about once a second and posts it to the window.
void probe_loop(HWND window, std::wstring python, std::wstring script, std::wstring only_udid) {
    wchar_t system[MAX_PATH]{};
    GetSystemDirectoryW(system, MAX_PATH);
    const std::wstring system_directory = system;
    std::wstring checked_udid;
    int developer = -1;
    const auto post = [&](const SetupSnapshot& snapshot) {
        if (app->setup.stop) return;
        auto copy = std::make_unique<SetupSnapshot>(snapshot);
        if (PostMessageW(window, MsgSetupSnapshot, 0, reinterpret_cast<LPARAM>(copy.get()))) copy.release();
    };
    while (!app->setup.stop) {
        SetupSnapshot snapshot;
        im::EnvironmentInfo environment{};
        environment.struct_size = sizeof(environment);
        if (im_get_environment(&environment) == 0) {
            snapshot.apple_installed = environment.apple_mobile_device_service_installed != 0;
            snapshot.apple_running = environment.apple_mobile_device_service_running != 0;
        }
        snapshot.driver_files = file_exists(system_directory + L"\\drivers\\libusb0.sys") &&
            file_exists(system_directory + L"\\libusb0.dll");
        snapshot.bridge_script = file_exists(script);
        snapshot.bridge_ready = snapshot.bridge_script && file_exists(python);
        // For looking at states that cannot be produced at will, without
        // breaking the machine. IDESK_SETUP_TEST may contain: a (service
        // stopped), A (not installed), d (driver missing), b (bridge
        // environment missing); and p for a pretend phone, with t (trusted),
        // f (driver attached), 0 / 1 (Developer Mode off / on).
        wchar_t pretend_flags[16]{};
        GetEnvironmentVariableW(L"IDESK_SETUP_TEST", pretend_flags, 16);
        const std::wstring pretend = pretend_flags;
        const auto has = [&](wchar_t flag) { return pretend.find(flag) != std::wstring::npos; };
        if (has(L'a') || has(L'A')) snapshot.apple_running = false;
        if (has(L'A')) snapshot.apple_installed = false;
        if (has(L'd')) snapshot.driver_files = false;
        if (has(L'b')) snapshot.bridge_ready = false;
        if (has(L'p')) {
            snapshot.phone = true;
            snapshot.udid = L"00000000-PRETENDPRETEND00";
            snapshot.name = L"iPhone";
            snapshot.model = L"iPhone15,2 · iOS 26.2";
            snapshot.trusted = has(L't');
            snapshot.filter = has(L'f');
            snapshot.developer = has(L'1') ? 1 : has(L'0') ? 0 : -1;
            post(snapshot);
            for (int waited = 0; waited < 900 && !app->setup.stop; waited += 50) Sleep(50);
            continue;
        }

        im::DeviceInfo devices[8]{};
        std::uint32_t count = static_cast<std::uint32_t>(std::size(devices));
        if (im_refresh_devices_ex(devices, &count, 1) == 0) {
            for (std::uint32_t index = 0; index < std::min<std::uint32_t>(count, 8); ++index) {
                const auto& device = devices[index];
                if (!device.usb_connected || !device.udid[0]) continue;
                if (!only_udid.empty() && only_udid != device.udid) continue;
                snapshot.phone = true;
                snapshot.udid = device.udid;
                snapshot.name = device.name[0] ? device.name : device.product_type;
                snapshot.model = device.product_type;
                if (device.os_version[0]) snapshot.model += std::wstring(L" · iOS ") + device.os_version;
                snapshot.trusted = device.pair_record_present != 0;
                break;
            }
        }
        if (snapshot.phone) {
            std::int32_t available = 0;
            im_is_libusb0_device_available(snapshot.udid.c_str(), &available);
            snapshot.filter = available != 0;
        }
        if (snapshot.phone && snapshot.trusted && snapshot.bridge_ready) {
            if (snapshot.udid != checked_udid || app->setup.recheck.exchange(false)) {
                snapshot.developer = -1;
                post(snapshot); // show the spinner while the bridge answers
                developer = query_developer_mode(python, script, snapshot.udid);
                checked_udid = snapshot.udid;
            }
            snapshot.developer = developer;
        } else {
            checked_udid.clear();
            developer = -1;
        }
        post(snapshot);
        for (int waited = 0; waited < 900 && !app->setup.stop; waited += 50) Sleep(50);
    }
    app->setup.probing = false;
}

bool system_ready(const SetupSnapshot& snapshot) {
    return snapshot.apple_running && snapshot.driver_files && (!snapshot.phone || snapshot.filter) &&
        snapshot.bridge_ready;
}

bool phone_ready(const SetupSnapshot& snapshot) {
    return snapshot.phone && snapshot.trusted && snapshot.filter && snapshot.developer == 1;
}

void rebuild_setup_panel() {
    namespace icon = ui::icon;
    const auto& setup = app->setup;
    const auto& now = setup.snapshot;
    const bool known = setup.have_snapshot;
    const bool fixing = setup.fixer != nullptr;
    Panel panel;
    const auto check = [&](std::wstring label, std::wstring detail, int state) {
        panel.items.push_back({ui::Kind::Check, 0, std::move(label), std::move(detail), false, true, false, 0, 1,
            0, false, false, state});
    };
    const std::wstring checking = tr(L"Đang kiểm tra…", L"Checking…");
    const std::wstring working = tr(L"Đang cài, hãy làm theo cửa sổ vừa mở…", L"Installing, follow the window that opened…");

    panel.items.push_back({ui::Kind::Title, 0, L"iDeskRemote", {}, true}); // the logo
    panel.section(tr(L"Kiểm tra hệ thống", L"System check"));

    // Apple's USB service
    if (!known) check(tr(L"Dịch vụ Apple", L"Apple service"), checking, ui::CheckPending);
    else if (now.apple_running) check(tr(L"Dịch vụ Apple", L"Apple service"), tr(L"Đang chạy", L"Running"), ui::CheckOk);
    else if (fixing && setup.fixing == IdFixApple)
        check(tr(L"Dịch vụ Apple", L"Apple service"), tr(L"Đang khởi động…", L"Starting…"), ui::CheckPending);
    else {
        check(tr(L"Dịch vụ Apple", L"Apple service"), now.apple_installed
            ? tr(L"Dịch vụ Apple Mobile Device đang tắt", L"Apple Mobile Device Service is stopped")
            : tr(L"Chưa cài Apple Devices hoặc iTunes", L"Apple Devices or iTunes is not installed"), ui::CheckFailed);
        panel.button(IdFixApple, now.apple_installed ? tr(L"Khởi động dịch vụ", L"Start the service")
                                                     : tr(L"Mở Microsoft Store để cài", L"Open Microsoft Store to install"),
            0, 1).enabled = !fixing;
    }

    // Capture driver
    const std::wstring driver = tr(L"Driver thu hình USB", L"USB capture driver");
    if (!known) check(driver, checking, ui::CheckPending);
    else if (fixing && setup.fixing == IdFixDriver) check(driver, working, ui::CheckPending);
    else if (now.driver_files && (!now.phone || now.filter))
        check(driver, tr(L"Đã cài", L"Installed"), ui::CheckOk);
    else if (now.driver_files && setup.replug_needed) {
        check(driver, tr(L"Đã cài: cần cắm lại iPhone", L"Installed: reconnect the iPhone"), ui::CheckAction);
        panel.items.push_back({ui::Kind::Note, 0,
            tr(L"1. Rút cáp iPhone khỏi máy tính.\n2. Chờ vài giây rồi cắm lại.\n3. Mở khoá iPhone. Mục này sẽ tự "
               L"chuyển sang đạt.",
               L"1. Unplug the iPhone from the PC.\n2. Wait a few seconds and plug it back in.\n3. Unlock the "
               L"iPhone. This item then passes by itself."), {}, true});
    } else {
        check(driver, !now.driver_files ? tr(L"Chưa cài trên máy tính này", L"Not installed on this PC")
            : tr(L"Chưa gắn cho iPhone đang cắm", L"Not attached to the connected iPhone"), ui::CheckFailed);
        panel.items.push_back({ui::Kind::Note, 0, now.phone
            ? tr(L"Driver được gắn riêng cho từng iPhone.\n1. Bấm “Cài driver” và chọn Yes ở hộp thoại xin "
                 L"quyền quản trị.\n2. Chờ cửa sổ cài báo xong rồi nhấn Enter để đóng.\n3. Rút cáp iPhone ra "
                 L"và cắm lại.",
                 L"The driver is attached to one iPhone at a time.\n1. Press “Install the driver” and choose "
                 L"Yes in the administrator prompt.\n2. Wait for the installer window to finish, then press "
                 L"Enter to close it.\n3. Unplug the iPhone and plug it back in.")
            : tr(L"Driver được gắn riêng cho từng iPhone: hãy cắm iPhone bằng cáp trước, rồi bấm “Cài driver”.",
                 L"The driver is attached to one iPhone: connect it by cable first, then press “Install the "
                 L"driver”."), {}, true});
        auto& install = panel.button(IdFixDriver, tr(L"Cài driver", L"Install the driver"), 0, 1);
        install.enabled = now.phone && !fixing;
        install.primary = install.enabled;
    }

    // Control bridge
    const std::wstring bridge = tr(L"Bộ điều khiển (chạm và phím)", L"Control bridge (touch and keys)");
    if (!known) check(bridge, checking, ui::CheckPending);
    else if (fixing && setup.fixing == IdFixBridge) check(bridge, working, ui::CheckPending);
    else if (now.bridge_ready) check(bridge, tr(L"Sẵn sàng", L"Ready"), ui::CheckOk);
    else if (now.bridge_script) {
        check(bridge, tr(L"Chưa có môi trường Python", L"Its Python environment is missing"), ui::CheckFailed);
        panel.button(IdFixBridge, tr(L"Cài bộ điều khiển", L"Install the bridge"), 0, 1).enabled = !fixing;
    } else {
        check(bridge, tr(L"Không tìm thấy file bridge", L"The bridge files were not found"), ui::CheckFailed);
        panel.note(tr(L"Kiểm tra bridge_python và bridge_script trong idesk.cfg.",
                      L"Check bridge_python and bridge_script in idesk.cfg."));
    }

    if (setup.wizard) {
        // Each unfinished step carries its instructions in a box right under it.
        const auto steps = [&](std::wstring text) {
            panel.items.push_back({ui::Kind::Note, 0, std::move(text), {}, true});
        };
        panel.section(tr(L"Thiết lập iPhone (một lần cho mỗi máy)", L"iPhone setup (once per phone)"));

        const std::wstring cable = tr(L"Bước 1 · Kết nối iPhone", L"Step 1 · Connect the iPhone");
        if (!known) check(cable, checking, ui::CheckPending);
        else if (now.phone) check(cable, now.name + L" · " + now.model, ui::CheckOk);
        else {
            check(cable, tr(L"Chưa thấy iPhone nào", L"No iPhone found yet"), ui::CheckAction);
            steps(tr(L"1. Dùng cáp truyền được dữ liệu (cáp chỉ sạc sẽ không nhận).\n"
                     L"2. Cắm iPhone vào cổng USB của máy tính.\n"
                     L"3. Mở khoá iPhone và để ở màn hình chính.",
                     L"1. Use a cable that carries data (a charge-only cable will not work).\n"
                     L"2. Plug the iPhone into a USB port of this PC.\n"
                     L"3. Unlock the iPhone and leave it on the Home Screen."));
        }

        const std::wstring trust = tr(L"Bước 2 · Tin cậy máy tính này", L"Step 2 · Trust this computer");
        if (!known || !now.phone) check(trust, tr(L"Sau khi cắm máy", L"After the phone is connected"), ui::CheckTodo);
        else if (now.trusted) check(trust, tr(L"Đã tin cậy", L"Trusted"), ui::CheckOk);
        else {
            check(trust, tr(L"Đang chờ bạn chọn Tin cậy trên iPhone", L"Waiting for you to tap Trust on the iPhone"),
                ui::CheckAction);
            steps(tr(L"1. Mở khoá iPhone.\n"
                     L"2. iPhone hiện hộp thoại “Tin cậy máy tính này?”: chọn Tin cậy.\n"
                     L"3. Nhập mật mã iPhone để xác nhận.\n"
                     L"Không thấy hộp thoại? Rút cáp rồi cắm lại trong lúc iPhone đang mở khoá.",
                     L"1. Unlock the iPhone.\n"
                     L"2. The iPhone asks “Trust This Computer?”: tap Trust.\n"
                     L"3. Enter the iPhone passcode to confirm.\n"
                     L"No prompt? Unplug the cable and plug it back in while the iPhone is unlocked."));
        }

        const std::wstring developer = tr(L"Bước 3 · Bật Chế độ nhà phát triển", L"Step 3 · Turn on Developer Mode");
        if (!known || !now.phone || !now.trusted)
            check(developer, tr(L"Sau khi máy đã tin cậy", L"After the phone is trusted"), ui::CheckTodo);
        else if (!now.bridge_ready)
            check(developer, tr(L"Cần bộ điều khiển để kiểm tra", L"Needs the control bridge to check"), ui::CheckAction);
        else if (now.developer < 0) check(developer, checking, ui::CheckPending);
        else if (now.developer == 1) check(developer, tr(L"Đã bật", L"On"), ui::CheckOk);
        else if (now.developer == 0) {
            check(developer, tr(L"Chưa bật trên iPhone này", L"Off on this iPhone"), ui::CheckAction);
            steps(tr(L"Cần cho việc điều khiển bằng chuột và phím (chỉ xem màn hình thì không cần).\n"
                     L"1. Bấm “Hiện công tắc” bên dưới: mục này mặc định bị ẩn trên iPhone.\n"
                     L"2. Trên iPhone mở Cài đặt > Quyền riêng tư & Bảo mật, kéo xuống cuối, vào "
                     L"Chế độ nhà phát triển và bật lên.\n"
                     L"3. iPhone hỏi khởi động lại: chọn Khởi động lại.\n"
                     L"4. Khi máy lên lại, mở khoá, chọn Bật trong hộp thoại xác nhận rồi nhập mật mã.\n"
                     L"5. Quay lại đây và bấm “Kiểm tra lại”.",
                     L"Needed to control the phone with mouse and keys (not needed just to view it).\n"
                     L"1. Press “Show the switch” below: the item is hidden on the iPhone by default.\n"
                     L"2. On the iPhone open Settings > Privacy & Security, scroll to the bottom, open "
                     L"Developer Mode and turn it on.\n"
                     L"3. The iPhone asks to restart: tap Restart.\n"
                     L"4. After it restarts, unlock it, tap Turn On in the prompt and enter the passcode.\n"
                     L"5. Come back here and press “Check again”."));
            if (setup.revealing)
                panel.note(tr(L"Đang gửi yêu cầu tới iPhone…", L"Asking the iPhone…"));
            else if (setup.reveal_code == "developer_mode_revealed")
                panel.note(tr(L"Đã xong: mục “Chế độ nhà phát triển” giờ có trong Cài đặt > Quyền riêng tư & "
                              L"Bảo mật trên iPhone.",
                              L"Done: “Developer Mode” is now listed under Settings > Privacy & Security on "
                              L"the iPhone."));
            else if (!setup.reveal_code.empty())
                panel.note(tr(L"Không hiện được công tắc (", L"The switch could not be shown (") +
                    widen(setup.reveal_code) + tr(L"). Mở khoá iPhone rồi thử lại.", L"). Unlock the iPhone and try again."));
            auto& reveal = panel.button(IdReveal, tr(L"Hiện công tắc", L"Show the switch"), 0, 2);
            reveal.enabled = !setup.revealing;
            reveal.primary = setup.reveal_code != "developer_mode_revealed"; // the next thing to press
            panel.button(IdRecheck, tr(L"Kiểm tra lại", L"Check again"), icon::Refresh, 2);
        } else {
            check(developer, tr(L"Không kiểm tra được", L"Could not be checked"), ui::CheckFailed);
            steps(tr(L"Mở khoá iPhone, giữ màn hình sáng rồi bấm “Kiểm tra lại”.",
                     L"Unlock the iPhone, keep its screen on, then press “Check again”."));
            panel.button(IdRecheck, tr(L"Kiểm tra lại", L"Check again"), icon::Refresh, 1);
        }
    }

    panel.section({});
    const bool ready = known && system_ready(now) && (!setup.wizard || phone_ready(now));
    if (setup.wizard) {
        auto& start = panel.button(IdSetupStart, tr(L"Bắt đầu", L"Get started"), icon::Check, 2);
        start.primary = ready;
        start.enabled = ready;
        panel.button(IdSetupSkip, tr(L"Bỏ qua", L"Skip"), 0, 2);
        panel.note(ready ? tr(L"Mọi thứ đã sẵn sàng.", L"Everything is ready.")
                         : tr(L"Các bước thiết lập iPhone chỉ cần làm một lần. Bỏ qua sẽ vào app ngay và "
                              L"lần mở sau sẽ hỏi lại.",
                              L"The iPhone steps are needed only once. Skip opens the app now and asks "
                              L"again next time."));
    } else if (known && !ready) {
        panel.button(IdSetupSkip, tr(L"Vẫn vào app", L"Open the app anyway"), 0, 1);
        panel.note(tr(L"App sẽ tự vào khi các mục trên đều đạt.",
                      L"The app opens by itself once every item above passes."));
    } else {
        panel.note(tr(L"Đang khởi động…", L"Starting…"));
    }
    app->setup_panel.set_items(std::move(panel.items));

    // The window follows the list: no empty space, no scrolling unless the
    // screen is too small.
    RECT client{};
    GetClientRect(app->main, &client);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(app->main, MONITOR_DEFAULTTONEAREST), &monitor);
    const int limit = static_cast<int>((monitor.rcWork.bottom - monitor.rcWork.top) * 0.9);
    const int wanted = std::clamp(app->setup_panel.content_height() + scaled(8), scaled(300), limit);
    if (!IsZoomed(app->main) && std::abs(wanted - static_cast<int>(client.bottom)) > scaled(4))
        set_client_size(app->main, scaled(440), wanted);
}

void stop_prober() {
    app->setup.stop = true;
    // Not joined here: it may be waiting for the bridge. shutdown() joins it.
}

void finish_setup(bool completed) {
    if (!app->setup.active) return;
    app->setup.active = false;
    stop_prober();
    KillTimer(app->main, TimerSetup);
    if (app->setup.fixer) {
        CloseHandle(app->setup.fixer);
        app->setup.fixer = nullptr;
    }
    // Completed: this phone is not asked again. Skipped: not asked again
    // during this run, so the app does not keep bouncing back here.
    if (completed && app->setup.wizard) remember_device(app->setup.snapshot.udid);
    else app->setup.skipped_udid = app->setup.snapshot.phone ? app->setup.snapshot.udid : L"*";
    layout_main();
    fit_windows();
    if (!own_device()) {
        // An instance that was just closed is still handing the phone back.
        app->phase = Phase::WaitingForPrevious;
        set_status({L"Đang kết thúc phiên trước…\n\nKết nối USB của iPhone đang được trả lại, mất vài giây.",
            L"Finishing the previous session…\n\nThe iPhone's USB connection is being handed back; "
            L"this takes a few seconds."});
    } else if (app->config.auto_connect) {
        connect();
    } else {
        set_status(NotConnected);
    }
    update_ui();
}

// `wizard` adds the one-time phone steps to the system check.
void start_setup(bool wizard) {
    if (app->setup.active) return;
    app->setup.stop = true;
    if (app->setup.prober.joinable()) app->setup.prober.join();
    if (app->setup.revealer.joinable()) app->setup.revealer.join();
    app->setup.revealing = false;
    app->setup.reveal_code.clear();
    app->setup.open_after_stop = false;
    app->settings_page = false;
    app->panel_hidden = false;
    app->phase = Phase::Idle;
    app->setup.active = true;
    app->setup.wizard = wizard;
    app->setup.have_snapshot = false;
    app->setup.replug_needed = false;
    app->setup.shown_at = GetTickCount64();
    app->setup.stop = false;
    app->setup.recheck = false;
    app->setup.probing = true;
    app->setup.prober = std::thread(probe_loop, app->main, app->config.bridge_python,
        app->config.bridge_script, app->config.udid);
    set_client_size(app->main, scaled(440), scaled(wizard ? 600 : 400));
    layout_main();
    rebuild_setup_panel();
    SetTimer(app->main, TimerSetup, 50, nullptr);
}

void on_setup_snapshot(SetupSnapshot* raw) {
    const std::unique_ptr<SetupSnapshot> snapshot(raw);
    if (!app->setup.active) return;
    app->setup.snapshot = *snapshot;
    app->setup.have_snapshot = true;
    if (snapshot->filter) app->setup.replug_needed = false;
    // The main panel's device card starts out filled in.
    app->udid = snapshot->udid;
    app->device_name = snapshot->name;
    app->device_model = snapshot->model;
    // A phone that has not been through the one-time setup gets its steps,
    // even on a routine launch.
    if (snapshot->phone && !device_known(snapshot->udid) && !ios_unsupported(snapshot->model))
        app->setup.wizard = true;
    rebuild_setup_panel();
}

// "Show the switch": lets the bridge start far enough to make the Developer
// Mode item appear in the phone's Settings, off the UI thread.
void reveal_developer_mode() {
    if (app->setup.revealing || !app->setup.snapshot.phone) return;
    if (app->setup.revealer.joinable()) app->setup.revealer.join();
    app->setup.revealing = true;
    app->setup.reveal_code.clear();
    app->setup.revealer = std::thread([window = app->main, python = app->config.bridge_python,
                                       script = app->config.bridge_script, udid = app->setup.snapshot.udid] {
        auto code = std::make_unique<std::string>(
            probe_bridge_start(python, script, udid, 40000, app->setup.stop));
        if (PostMessageW(window, MsgSetupReveal, 0, reinterpret_cast<LPARAM>(code.get()))) code.release();
    });
    rebuild_setup_panel();
}

void on_setup_reveal(std::string* raw) {
    const std::unique_ptr<std::string> code(raw);
    app->setup.revealing = false;
    if (!app->setup.active) return;
    app->setup.reveal_code = code->empty() ? "timeout" : *code;
    // "ready" means the bridge got all the way: Developer Mode is already on.
    if (*code == "ready") {
        app->setup.reveal_code.clear();
        app->setup.recheck = true;
        app->setup.snapshot.developer = -1;
    }
    rebuild_setup_panel();
}

// Starts a repair script in its own PowerShell window (elevated when it must
// change the system) and remembers it so the screen can show "installing".
void run_fixer(int id, const std::wstring& command, bool elevated) {
    const std::wstring parameters = L"-NoProfile -ExecutionPolicy Bypass -Command \"& { try { " + command +
        L" } catch { Write-Host $_ -ForegroundColor Red }; Write-Host ''; Read-Host 'Enter' }\"";
    SHELLEXECUTEINFOW execute{};
    execute.cbSize = sizeof(execute);
    execute.fMask = SEE_MASK_NOCLOSEPROCESS;
    execute.hwnd = app->main;
    execute.lpVerb = elevated ? L"runas" : L"open";
    execute.lpFile = L"powershell.exe";
    execute.lpParameters = parameters.c_str();
    execute.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&execute) || !execute.hProcess) return; // e.g. the UAC prompt was declined
    app->setup.fixer = execute.hProcess;
    app->setup.fixing = id;
    rebuild_setup_panel();
}

// Single-quoted PowerShell literal.
std::wstring ps_quote(const std::wstring& value) {
    std::wstring quoted = L"'";
    for (const wchar_t character : value) quoted += character == L'\'' ? std::wstring(L"''") : std::wstring(1, character);
    return quoted + L"'";
}

void on_setup_panel(int id, ui::Event event, float) {
    if (event != ui::Event::Click) return;
    const auto& now = app->setup.snapshot;
    switch (id) {
    case IdSetupStart: finish_setup(true); break;
    case IdSetupSkip: finish_setup(false); break;
    case IdRecheck:
        app->setup.recheck = true;
        app->setup.snapshot.developer = -1;
        rebuild_setup_panel();
        break;
    case IdReveal: reveal_developer_mode(); break;
    case IdFixApple:
        if (now.apple_installed)
            run_fixer(id, L"Start-Service 'Apple Mobile Device Service'; Write-Host 'OK'", true);
        else
            ShellExecuteW(app->main, L"open", L"ms-windows-store://pdp/?ProductId=9NP83LWLPZ9K", nullptr, nullptr,
                SW_SHOWNORMAL);
        break;
    case IdFixDriver:
        run_fixer(id, L"& " + ps_quote(app->directory + L"\\setup\\install-driver.ps1"), true);
        break;
    case IdFixBridge: {
        // <venv>\Scripts\python.exe -> <venv>; requirements.txt sits beside the bridge script.
        const std::wstring venv = parent_directory(parent_directory(app->config.bridge_python));
        run_fixer(id, L"& " + ps_quote(app->directory + L"\\setup\\setup-bridge.ps1") + L" -Venv " + ps_quote(venv) +
            L" -Requirements " + ps_quote(parent_directory(app->config.bridge_script) + L"\\requirements.txt"), false);
        break;
    }
    default: break;
    }
}

void on_setup_timer() {
    app->setup_panel.animate();
    if (app->setup.fixer && WaitForSingleObject(app->setup.fixer, 0) == WAIT_OBJECT_0) {
        CloseHandle(app->setup.fixer);
        app->setup.fixer = nullptr;
        // A freshly attached filter only loads after the phone is re-plugged.
        if (app->setup.fixing == IdFixDriver) app->setup.replug_needed = true;
        app->setup.fixing = 0;
        rebuild_setup_panel();
    }
    // A routine launch with nothing to fix moves on by itself, once the screen
    // has been visible long enough to read as a start-up screen.
    if (!app->setup.wizard && app->setup.have_snapshot && system_ready(app->setup.snapshot) &&
        GetTickCount64() - app->setup.shown_at >= 900)
        finish_setup(false);
}

void rebuild_panel() {
    Panel panel;
    if (app->edit_mode) build_editor_page(panel);
    else if (app->settings_page) build_settings_page(panel);
    else build_main_page(panel);
    app->sidebar.set_items(std::move(panel.items));
}

void update_ui() {
    if (!app->main) return;
    if (app->setup.active) rebuild_setup_panel();
    rebuild_panel();
    std::wstring title = L"iDeskRemote";
    if (app->edit_mode) title += tr(L" — SỬA MAP", L" — EDITING MAP");
    else if (app->look_captured) title += tr(L" — NGẮM CHUỘT", L" — MOUSE LOOK");
    wchar_t current[128]{};
    GetWindowTextW(app->main, current, static_cast<int>(std::size(current)));
    if (title != current) SetWindowTextW(app->main, title.c_str());
}

void set_panel_hidden(bool hidden) {
    if (app->popout) return;
    app->panel_hidden = hidden;
    layout_main();
    fit_windows();
    update_handle();
    refresh_overlay();
    update_ui();
}

void show_settings(bool show) {
    app->settings_page = show;
    app->sidebar.scroll_to_top();
    update_ui();
}

void press_button(std::uint16_t usage, ui::Event event) {
    if (event == ui::Event::Press) app->bridge.button(ConsumerPage, usage, true);
    else if (event == ui::Event::Release) app->bridge.button(ConsumerPage, usage, false);
}

// Drop-down of named entries (themes, accents); returns the chosen entry or nullptr.
template <typename Entry, std::size_t Count>
const Entry* choose_entry(int id, const std::array<Entry, Count>& entries, const std::wstring& current_key) {
    std::vector<std::wstring> names;
    int current = 0;
    for (std::size_t index = 0; index < Count; ++index) {
        if (current_key == entries[index].key) current = static_cast<int>(index);
        names.push_back(tr(entries[index].name_vi, entries[index].name_en));
    }
    const int chosen = choose(id, names, current);
    return chosen < 0 ? nullptr : &entries[static_cast<std::size_t>(chosen)];
}

void on_panel(int id, ui::Event event, float value) {
    switch (id) {
    case IdHome: press_button(HomeUsage, event); return;
    case IdLock: press_button(LockUsage, event); return;
    case IdVolumeUp: press_button(VolumeUpUsage, event); return;
    case IdVolumeDown: press_button(VolumeDownUsage, event); return;
    case IdMute: press_button(MuteUsage, event); return;
    case IdVolume: set_volume(value); return;
    case IdSize:
    case IdSensitivity:
    case IdTurboRate:
    case IdDuration:
    case IdBoost:
    case IdReach:
    case IdSensY:
    case IdAdsSens:
    case IdMacroMs:
    case IdRamp:
        if (auto* binding = selected_binding(); binding && event == ui::Event::Slide) {
            editor_checkpoint(id);
            if (id == IdMacroMs) binding->value = std::round(MacroStep.from_slider(value) / 10.0F) * 10.0F;
            else if (id == IdRamp) binding->ramp = std::round(StickRamp.from_slider(value) / 20.0F) * 20.0F;
            else if (id == IdSize && binding->type == BindingType::Pinch) binding->radius = PinchSize.from_slider(value);
            else if (id == IdSensY) binding->value2 = std::round(LookVertical.from_slider(value) * 20.0F) / 20.0F;
            else if (id == IdAdsSens) binding->value3 = std::round(AdsFactor.from_slider(value) * 20.0F) / 20.0F;
            else if (id == IdSize)
                binding->radius = (binding->type == BindingType::Look ? LookSize : PadSize).from_slider(value);
            else if (id == IdSensitivity) binding->value = LookSensitivity.from_slider(value);
            else if (id == IdTurboRate) binding->value = std::round(TurboRate.from_slider(value));
            else if (id == IdDuration) binding->value = std::round(SwipeDuration.from_slider(value) / 10.0F) * 10.0F;
            else if (id == IdBoost) binding->value = std::round(SprintBoost.from_slider(value) * 10.0F) / 10.0F;
            else binding->value = AimReach.from_slider(value);
            editor_changed();
        }
        return;
    default: break;
    }
    if (id >= IdAddFirst && id < IdAddFirst + static_cast<int>(std::size(Palette))) {
        // Pressing a palette entry picks the control up: the mouse now
        // belongs to the view, which shows it under the cursor until it is
        // dropped. (Taking the mouse makes the panel report a Release at
        // once; that one is not the end of the drag.)
        if (event == ui::Event::Press && app->edit_mode) {
            const auto& entry = Palette[id - IdAddFirst];
            app->placing_cross = entry.art == ui::ArtCross;
            app->placing = make_binding(entry.type, 0.5F, 0.5F, entry.mode);
            app->placing_inside = false;
            SetCapture(app->video);
            refresh_overlay();
        }
        return;
    }
    if (event != ui::Event::Click) return;
    if (id >= IdSlotFirst && id <= IdSlotLast) {
        app->edit_slot = id - IdSlotFirst;
        refresh_overlay();
        update_ui();
        return;
    }
    if (id >= IdEditLayerFirst && id <= IdEditLayerLast) {
        app->edit_layer = id - IdEditLayerFirst + 1;
        app->edit_selected = -1;
        refresh_overlay();
        update_ui();
        return;
    }
    switch (id) {
    case IdEditDone: set_edit_mode(false); break;
    case IdDeleteBinding: editor_delete(); break;
    case IdUndo: editor_undo(false); break;
    case IdRedo: editor_undo(true); break;
    case IdRename:
        if (const auto* binding = selected_binding()) {
            std::wstring name = widen(binding->name);
            if (!prompt_text(tr(L"Tên của nút", L"Name of the control"), name)) break;
            auto* renamed = selected_binding(); // the prompt ran a message loop
            if (!renamed) break;
            while (!name.empty() && name.back() == L' ') name.pop_back();
            while (!name.empty() && name.front() == L' ') name.erase(name.begin());
            editor_checkpoint();
            renamed->name = narrow(name);
            editor_changed();
        }
        break;
    case IdDrag:
    case IdInvert:
    case IdLoop:
    case IdAddPoint:
    case IdRemovePoint:
        if (auto* binding = selected_binding()) {
            editor_checkpoint();
            if (id == IdDrag) binding->drag = !binding->drag;
            else if (id == IdInvert) binding->invert = !binding->invert;
            else if (id == IdLoop) binding->loop = !binding->loop;
            else if (id == IdAddPoint) {
                // The new point goes a little to the right of the last one.
                const float last_x = binding->path.empty() ? binding->x : binding->path[binding->path.size() - 2];
                const float last_y = binding->path.empty() ? binding->y : binding->path.back();
                binding->path.push_back(std::clamp(last_x + 0.05F, 0.02F, 0.98F));
                binding->path.push_back(last_y);
            } else if (binding->path.size() >= 2) {
                binding->path.resize(binding->path.size() - 2);
            }
            editor_changed();
        }
        break;
    case IdPad:
        if (const auto* shown = selected_binding()) {
            const int chosen = choose(id, {tr(L"Không", L"None"), tr(L"Cần trái", L"Left stick"),
                tr(L"Cần phải", L"Right stick")}, shown->pad);
            auto* binding = selected_binding(); // the menu ran a message loop
            if (chosen < 0 || !binding) break;
            editor_checkpoint();
            binding->pad = chosen;
            editor_changed();
        }
        break;
    case IdTouchTest:
        app->touch_test = !app->touch_test;
        if (app->touch_test) SetTimer(app->main, TimerTest, 33, nullptr);
        else KillTimer(app->main, TimerTest);
        refresh_overlay();
        update_ui();
        break;
    case IdPress:
    case IdCast:
    case IdSceneTarget:
    case IdSceneMode:
    case IdLayerOf:
        if (const auto* shown = selected_binding()) {
            std::vector<std::wstring> options;
            int current = 0;
            if (id == IdPress) {
                for (const auto& name : PressNames) options.push_back(tr(name));
                current = static_cast<int>(shown->press);
            } else if (id == IdCast) {
                options = {tr(L"Khi nhả phím", L"On release"), tr(L"Ngay khi nhấn", L"On press")};
                current = shown->quick ? 1 : 0;
            } else if (id == IdSceneTarget) {
                for (int layer = 2; layer <= LayerCount; ++layer) options.push_back(layer_name(layer));
                current = static_cast<int>(shown->value) - 2;
            } else if (id == IdSceneMode) {
                options = {tr(L"Chỉ khi giữ phím", L"Only while held"), tr(L"Nhấn để bật / tắt", L"Press to switch on / off")};
                current = shown->mode == TapMode::Toggle ? 1 : 0;
            } else {
                for (int layer = 0; layer <= LayerCount; ++layer) options.push_back(layer_name(layer));
                current = shown->layer;
            }
            const int chosen = choose(id, options, current);
            auto* binding = selected_binding(); // the menu ran a message loop
            if (chosen < 0 || !binding) break;
            editor_checkpoint();
            if (id == IdPress) binding->press = static_cast<PressStyle>(chosen);
            else if (id == IdCast) binding->quick = chosen == 1;
            else if (id == IdSceneTarget) binding->value = static_cast<float>(chosen + 2);
            else if (id == IdSceneMode) binding->mode = chosen == 1 ? TapMode::Toggle : TapMode::Hold;
            else binding->layer = chosen;
            // Moved to a layer that is not on show: follow it there.
            if (id == IdLayerOf && chosen != 0) app->edit_layer = chosen;
            editor_changed();
        }
        break;
    case IdNewProfile: {
        const int chosen = choose(id, {tr(L"Trống", L"Empty"),
            tr(L"Bắn súng (PUBG, Free Fire…)", L"Shooter (PUBG, Free Fire…)"),
            tr(L"MOBA (Liên Quân…)", L"MOBA (Arena of Valor…)")}, -1);
        if (chosen < 0) break;
        new_profile(chosen);
        if (chosen > 0)
            notify(tr(L"Vị trí nút chỉ là gợi ý: hãy kéo cho khớp với game", L"Positions are a starting point: drag them to match"));
        break;
    }
    case IdSpecialKey: {
        static constexpr KeyCode Keys[]{MouseLeft, MouseRight, MouseMiddle, WheelUp, WheelDown, KeyNone};
        const int chosen = choose(id, {tr(L"Chuột trái", L"Left button"), tr(L"Chuột phải", L"Right button"),
            tr(L"Chuột giữa", L"Middle button"), tr(L"Cuộn lên", L"Wheel up"), tr(L"Cuộn xuống", L"Wheel down"),
            L"", tr(L"Bỏ gán phím", L"Clear the key")}, -1);
        if (chosen >= 0) editor_assign(Keys[std::min(chosen, 5)]);
        break;
    }
    case IdTapMode:
        if (auto* binding = selected_binding(); binding && binding->type == BindingType::Tap) {
            const int chosen = choose(id, {tr(L"Giữ phím = giữ ngón", L"Hold key = hold finger"),
                tr(L"Bật / tắt", L"Toggle"), tr(L"Bắn liên tục khi giữ", L"Rapid fire while held"),
                tr(L"Bấm nhanh một lần", L"One quick tap")}, static_cast<int>(binding->mode));
            if (chosen < 0) break;
            binding = selected_binding(); // the menu ran a message loop
            if (!binding) break;
            editor_checkpoint();
            binding->mode = static_cast<TapMode>(chosen);
            if (binding->mode != TapMode::Hold) binding->drag = false;
            if (binding->mode == TapMode::Turbo && binding->value < TurboRate.low) binding->value = 10.0F;
            editor_changed();
        }
        break;
    case IdLowLatency:
        app->config.low_latency_video = !app->config.low_latency_video;
        SetEnvironmentVariableW(L"IDESK_IMMEDIATE_READBACK", app->config.low_latency_video ? L"1" : nullptr);
        mark_config_dirty();
        if (app->phase == Phase::Running)
            notify(tr(L"Có hiệu lực từ lần kết nối sau", L"Takes effect at the next connection"));
        update_ui();
        break;
    case IdKeyHints:
        app->config.key_hints = !app->config.key_hints;
        mark_config_dirty();
        refresh_overlay();
        update_ui();
        break;
    case IdConnect:
        if (app->phase == Phase::Running) {
            disconnect(Phase::Idle, {L"Đã ngắt kết nối.", L"Disconnected."});
        } else if (app->phase == Phase::WaitingForDevice) {
            app->phase = Phase::Idle;
            set_status(NotConnected);
            update_ui();
        } else {
            connect();
        }
        break;
    case IdAutoConnect:
        app->config.auto_connect = !app->config.auto_connect;
        mark_config_dirty();
        update_ui();
        break;
    case IdPopOut: toggle_popout(); break;
    case IdFullscreen: toggle_fullscreen(); break;
    case IdScreenshot: take_screenshot(); break;
    case IdOpenShots: open_path(screenshot_directory()); break;
    case IdScale: {
        static constexpr int Scales[]{0, 50, 75, 100};
        const int current = static_cast<int>(std::find(std::begin(Scales), std::end(Scales),
            app->config.window_scale) - std::begin(Scales));
        const int chosen = choose(id, {tr(L"Vừa màn hình", L"Fit screen"), L"50%", L"75%", L"100%"}, current);
        if (chosen < 0) break;
        app->config.window_scale = Scales[chosen];
        app->config.popout_size = 0; // a preset replaces the size set with Alt + wheel
        mark_config_dirty();
        fit_windows();
        update_ui();
        break;
    }
    case IdOnTop:
        app->config.always_on_top = !app->config.always_on_top;
        mark_config_dirty();
        apply_always_on_top();
        update_ui();
        break;
    case IdAudio: set_audio(!app->config.audio); break;
    case IdControl: set_control(!app->config.control); break;
    case IdSwitcher: app->bridge.home_double_press(); break;
    case IdMapping: set_mapping(!app->mapping_on); break;
    case IdProfile: {
        const auto profiles = list_profiles();
        std::vector<std::wstring> options;
        int current = -1;
        for (const auto& path : profiles) {
            if (path == app->config.keymap) current = static_cast<int>(options.size());
            options.push_back(profile_name(path));
        }
        const int count = static_cast<int>(options.size());
        options.insert(options.end(), {L"", tr(L"Hồ sơ mới", L"New profile"),
            tr(L"Nhập hồ sơ từ file…", L"Import a profile…"), tr(L"Xuất hồ sơ này…", L"Export this profile…"),
            tr(L"Mở file bằng Notepad", L"Open the file in Notepad"),
            tr(L"Mở thư mục hồ sơ", L"Open the profiles folder")});
        const int chosen = choose(id, options, current);
        if (chosen < 0) break;
        if (chosen < count) select_profile(profiles[static_cast<std::size_t>(chosen)]);
        else if (chosen == count + 1) new_profile(0);
        else if (chosen == count + 2) import_profile();
        else if (chosen == count + 3) export_profile();
        else if (chosen == count + 4) open_path(app->config.keymap);
        else if (chosen == count + 5) open_path(profile_directory());
        break;
    }
    case IdEdit: set_edit_mode(!app->edit_mode); break;
    case IdReload:
        set_edit_mode(false);
        load_keymap();
        notify(tr(L"Đã nạp lại hồ sơ", L"Profile reloaded"));
        break;
    case IdRate: {
        static constexpr int Rates[]{120, 240, 360, 500};
        const int current = static_cast<int>(std::find(std::begin(Rates), std::end(Rates),
            app->config.rate_hz) - std::begin(Rates));
        const int chosen = choose(id, {L"120 Hz", L"240 Hz", L"360 Hz", L"500 Hz"}, current);
        if (chosen < 0) break;
        app->config.rate_hz = Rates[chosen];
        app->bridge.set_rate(app->config.rate_hz);
        mark_config_dirty();
        update_ui();
        break;
    }
    case IdDecoder: {
        const int chosen = choose(id, {decoder_name(0), decoder_name(1), decoder_name(2)}, app->config.decoder);
        if (chosen < 0) break;
        app->config.decoder = chosen;
        mark_config_dirty();
        if (app->session) im_session_set_pipeline_preferences(app->session,
            static_cast<std::uint32_t>(chosen), 0);
        update_ui();
        break;
    }
    case IdTurns: {
        const int chosen = choose(id, {tr(L"Tự động", L"Automatic"), L"0°", L"90°", L"180°", L"270°"},
            current_turns() + 1);
        if (chosen < 0) break;
        current_turns() = chosen - 1; // -1 = automatic
        apply_touch_turns();
        mark_config_dirty();
        update_ui();
        break;
    }
    case IdHidePanel: set_panel_hidden(true); break;
    case IdSettings: show_settings(true); break;
    case IdCloseSettings: show_settings(false); break;
    case IdLanguage: {
        const int chosen = choose(id, {L"Tiếng Việt", L"English"}, english() ? 1 : 0);
        if (chosen < 0) break;
        app->config.language = chosen == 1 ? L"en" : L"vi";
        mark_config_dirty();
        InvalidateRect(app->status, nullptr, TRUE);
        refresh_overlay();
        update_ui();
        break;
    }
    case IdTheme:
        if (const auto* chosen = choose_entry(id, ui::Themes, app->config.theme)) {
            app->config.theme = chosen->key;
            mark_config_dirty();
            apply_theme();
            update_ui();
        }
        break;
    case IdAccent:
        if (const auto* chosen = choose_entry(id, ui::Accents, app->config.accent)) {
            app->config.accent = chosen->key;
            mark_config_dirty();
            apply_theme();
            update_ui();
        }
        break;
    case IdEdgeSwipe:
        app->config.edge_swipe = !app->config.edge_swipe;
        app->pointer.set_edge_assist(app->config.edge_swipe != 0);
        mark_config_dirty();
        update_ui();
        break;
    case IdCorners:
        app->config.round_corners = !app->config.round_corners;
        mark_config_dirty();
        apply_corner_profile();
        update_ui();
        break;
    case IdOpenLog: open_path(app->directory + L"\\idesk.log"); break;
    case IdOpenConfig:
        save_config(app->directory, app->config); // show what is in effect right now
        app->config_dirty = false;
        open_path(app->directory + L"\\idesk.cfg");
        break;
    case IdOpenFolder: open_path(app->directory); break;
    case IdRerunSetup:
        set_edit_mode(false);
        if (app->fullscreen) toggle_fullscreen();
        set_status({});
        start_setup(true);
        break;
    case IdSetupGuide:
        // The setup screen takes the place of the view, so the capture is
        // stopped first; it reconnects by itself when the setup is finished.
        set_edit_mode(false);
        if (app->fullscreen) toggle_fullscreen();
        if (app->popout) toggle_popout();
        app->setup.skipped_udid.clear();
        if (app->phase == Phase::Running) {
            app->setup.open_after_stop = true;
            disconnect(Phase::Idle, {});
        } else if (!app->busy) {
            start_setup(true);
        }
        break;
    default: break;
    }
}

// ------------------------------------------------------------------- input

// After the mapper has taken a key: the cursor may have been captured or
// freed, and the key layer may have changed.
void after_mapper_input() {
    apply_look_capture();
    if (const int layer = app->mapper.layer(); layer != app->shown_layer) {
        app->shown_layer = layer;
        refresh_overlay();
        notify(layer_name(layer));
    }
    if (const bool typing = app->mapper.typing(); typing != app->typing_shown) {
        app->typing_shown = typing;
        notify(typing ? tr(L"Đang gõ chữ · Enter để gửi và quay lại map", L"Typing · Enter sends and returns to the map")
                      : tr(L"Đã quay lại map phím", L"Back to the key map"));
    }
}

// Reads the gamepad: its buttons are keys, its sticks drive a stick or look
// binding that asks for them. Only while one of our windows is in front.
void poll_gamepad() {
    const ULONGLONG now = GetTickCount64();
    PadState pad;
    read_gamepad(pad, now);
    const HWND front = GetForegroundWindow();
    const bool ours = front == app->main || (app->popout && front == app->popout);
    if (pad.connected != app->pad.connected) {
        app->pad.connected = pad.connected;
        update_ui();
    }
    if (!pad.connected || !ours || app->setup.active) {
        // Let go of whatever the pad was holding.
        if (app->pad.buttons || app->pad.left_x != 0 || app->pad.left_y != 0 || app->pad.right_x != 0 ||
            app->pad.right_y != 0) {
            for (std::size_t bit = 0; bit < std::size(PadButtons); ++bit)
                if (app->pad.buttons & (1U << bit)) app->mapper.on_key(PadButtons[bit], false, now);
            app->mapper.on_pad_stick(1, 0, 0);
            app->mapper.on_pad_stick(2, 0, 0);
        }
        const bool connected = app->pad.connected;
        app->pad = PadState{};
        app->pad.connected = connected;
        return;
    }
    const std::uint32_t changed = pad.buttons ^ app->pad.buttons;
    const bool playing = app->mapping_on && !app->edit_mode;
    for (std::size_t bit = 0; bit < std::size(PadButtons); ++bit) {
        if (!(changed & (1U << bit))) continue;
        const bool down = (pad.buttons & (1U << bit)) != 0;
        if (app->edit_mode) {
            if (down) editor_assign(PadButtons[bit]); // a gamepad button is assigned like a key
        } else if (playing) {
            app->mapper.on_key(PadButtons[bit], down, now);
        }
    }
    if (playing) {
        if (pad.left_x != app->pad.left_x || pad.left_y != app->pad.left_y)
            app->mapper.on_pad_stick(1, pad.left_x, pad.left_y);
        if (pad.right_x != app->pad.right_x || pad.right_y != app->pad.right_y)
            app->mapper.on_pad_stick(2, pad.right_x, pad.right_y);
        if (changed) after_mapper_input();
    }
    app->pad = pad;
}

void send_typed(KeyCode key, bool down) {
    const auto usage = hid_usage(key);
    if (!usage) return;
    const auto held = std::find(app->typed.begin(), app->typed.end(), usage);
    if (down == (held != app->typed.end())) return;
    if (down) app->typed.push_back(usage);
    else app->typed.erase(held);
    app->bridge.keyboard(app->typed);
}

void on_key(UINT message, WPARAM wparam, LPARAM lparam) {
    const bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
    const bool repeat = down && (lparam & (1LL << 30));
    const auto scan = static_cast<KeyCode>((lparam >> 16) & 0xFF);
    const KeyCode key = scan ? static_cast<KeyCode>(scan | ((lparam & (1LL << 24)) ? KeyExtended : 0))
                             : KeyNone;
    const bool first = down && !repeat;

    switch (wparam) { // keys reserved for the app itself
    case VK_F1:
        if (first) set_mapping(!app->mapping_on);
        return;
    case VK_F2:
        if (first) set_edit_mode(!app->edit_mode);
        return;
    case VK_F3:
        if (!repeat && down != app->home_down) {
            app->home_down = down;
            app->bridge.button(ConsumerPage, HomeUsage, down);
        }
        return;
    case VK_F4:
        if (first) set_panel_hidden(!app->panel_hidden);
        return;
    case VK_F5:
        if (first) {
            set_edit_mode(false);
            load_keymap();
            if (app->phase == Phase::Failed) connect();
            else notify(tr(L"Đã nạp lại hồ sơ", L"Profile reloaded"));
        }
        return;
    case VK_F11:
        if (first) toggle_fullscreen();
        return;
    default:
        break;
    }

    if (app->edit_mode) {
        static const KeyCode Modifiers[]{key_from_name("LShift"), key_from_name("RShift"), key_from_name("LCtrl"),
            key_from_name("RCtrl"), key_from_name("LAlt"), key_from_name("RAlt")};
        const bool modifier = std::find(std::begin(Modifiers), std::end(Modifiers), key) != std::end(Modifiers);
        if (!down) {
            // A modifier pressed and let go by itself is a key like any other
            // (Shift to sprint); used with another key it made a combination.
            if (key != KeyNone && key == app->edit_mod) {
                app->edit_mod = KeyNone;
                if (!app->edit_mod_used) editor_assign(key);
            }
            return;
        }
        if (repeat) return;
        if (wparam == VK_ESCAPE) {
            if (app->edit_selected != -1) {
                app->edit_selected = -1;
                refresh_overlay();
                update_ui();
            } else {
                set_edit_mode(false);
            }
        } else if (wparam == VK_DELETE) {
            editor_delete();
        } else if (key == KeyNone) {
            // nothing to assign
        } else if (modifier) {
            app->edit_mod = key; // wait: what follows decides what this press means
            app->edit_mod_used = false;
        } else if (app->edit_mod != KeyNone) {
            app->edit_mod_used = true;
            const bool control = app->edit_mod == Modifiers[2] || app->edit_mod == Modifiers[3];
            if (control && wparam == 'Z') editor_undo(false);
            else if (control && wparam == 'Y') editor_undo(true);
            else editor_assign(key, app->edit_mod);
        } else {
            editor_assign(key);
        }
        return;
    }
    if (repeat || key == KeyNone) return;
    if (app->mapping_on) {
        const bool taken = app->mapper.on_key(key, down, GetTickCount64());
        after_mapper_input(); // also when the key was not taken: it may have ended chat typing
        if (taken) return;
    }
    send_typed(key, down); // unbound keys type on the phone
}

void on_mouse_button(KeyCode button, bool down, POINT point) {
    if (GetFocus() != host_window()) SetFocus(host_window());
    if (app->look_captured) return; // raw input reports the buttons
    float x = 0, y = 0;
    if (app->edit_mode) {
        if (button == MouseLeft) {
            if (down) editor_mouse_down(point);
            else editor_mouse_up();
        } else if (down) {
            // The other buttons are keys like any other, also in a combination.
            editor_assign(button, app->edit_mod);
            if (app->edit_mod != KeyNone) app->edit_mod_used = true;
        }
        return;
    }
    if (button != MouseLeft) {
        if (app->mapping_on && app->mapper.on_key(button, down, GetTickCount64())) after_mapper_input();
        return;
    }
    if (down && app->popout && !app->fullscreen && (GetKeyState(VK_MENU) & 0x8000)) {
        // Alt + drag moves the frameless pop-out window instead of touching.
        SendMessageW(app->popout, WM_SYSCOMMAND, SC_MOVE | HTCAPTION, 0);
        return;
    }
    if (down) {
        if (app->pointer.active() || !to_picture(point, false, x, y)) return;
        lift_wheel();
        SetCapture(app->video);
        app->pointer.press(x, y, GetTickCount64());
        // A press near the bottom edge waits briefly to see if it is the
        // Home swipe; the timer turns it into an ordinary touch otherwise,
        // and notices the pause that opens the app switcher.
        if (app->pointer.needs_tick()) SetTimer(app->main, TimerPointer, 30, nullptr);
    } else if (app->pointer.active()) {
        if (to_picture(point, true, x, y)) app->pointer.release(x, y);
        else app->pointer.cancel();
        KillTimer(app->main, TimerPointer);
        ReleaseCapture();
    }
}

void on_raw_input(HRAWINPUT handle) {
    RAWINPUT input{};
    UINT size = sizeof(input);
    if (GetRawInputData(handle, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1))
        return;
    if (input.header.dwType != RIM_TYPEMOUSE || !app->look_captured) return;
    const auto& mouse = input.data.mouse;
    if (!(mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
        app->mapper.on_mouse_delta(mouse.lLastX, mouse.lLastY, GetTickCount64());
    struct Button { USHORT down, up; KeyCode key; };
    static constexpr Button Buttons[]{
        {RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_LEFT_BUTTON_UP, MouseLeft},
        {RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_UP, MouseRight},
        {RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, MouseMiddle},
        {RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP, MouseX1},
        {RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP, MouseX2},
    };
    const auto now = GetTickCount64();
    for (const auto& button : Buttons) {
        if (mouse.usButtonFlags & button.down) app->mapper.on_key(button.key, true, now);
        if (mouse.usButtonFlags & button.up) app->mapper.on_key(button.key, false, now);
    }
    after_mapper_input(); // a button may be the key that frees the cursor, or switch the layer
}

// Messages both top-level windows (main and pop-out) treat the same way.
// Returns true when the message was handled.
bool on_host_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (app->setup.active) {
        // The check screen takes no phone input; only its own list scrolls.
        switch (message) {
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYUP:
            return true;
        case WM_SYSKEYDOWN:
            return wparam != VK_F4; // keep Alt+F4
        case WM_MOUSEWHEEL:
            app->setup_panel.scroll_by(GET_WHEEL_DELTA_WPARAM(wparam));
            return true;
        default:
            return false;
        }
    }
    switch (message) {
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        on_key(message, wparam, lparam);
        return true;
    case WM_SYSKEYDOWN:
        if (wparam == VK_F4) return false; // keep Alt+F4
        on_key(message, wparam, lparam);
        return true;
    case WM_SYSCOMMAND:
        return (wparam & 0xFFF0) == SC_KEYMENU; // Alt must not open the menu
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        const POINT screen{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        RECT sidebar{};
        GetWindowRect(app->sidebar.window(), &sidebar);
        if (window == app->main && IsWindowVisible(app->sidebar.window()) && PtInRect(&sidebar, screen)) {
            if (message == WM_MOUSEWHEEL) app->sidebar.scroll_by(GET_WHEEL_DELTA_WPARAM(wparam));
            return true;
        }
        const float notches = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) / WHEEL_DELTA;
        if (window == app->popout && !app->fullscreen && message == WM_MOUSEWHEEL &&
            (GetKeyState(VK_MENU) & 0x8000)) {
            // Alt + wheel resizes the frameless pop-out window.
            RECT client{};
            GetClientRect(app->popout, &client);
            const auto long_edge = static_cast<float>(std::max(client.right, client.bottom));
            app->config.popout_size = std::max<int>(scaled(320),
                static_cast<int>(long_edge * (1.0F + 0.06F * notches)));
            mark_config_dirty();
            fit_windows();
            return true;
        }
        if (app->edit_mode) {
            if (message == WM_MOUSEWHEEL) editor_resize(notches);
            return true;
        }
        // A wheel notch may be bound like a key (switching weapons, say).
        if (const KeyCode notch = notches > 0 ? WheelUp : WheelDown;
            message == WM_MOUSEWHEEL && app->mapping_on && app->keymap.uses(notch)) {
            const auto now = GetTickCount64();
            app->mapper.on_key(notch, true, now);
            app->mapper.on_key(notch, false, now);
            return true;
        }
        // A horizontal wheel pushed right scrolls right: the finger drags left.
        if (message == WM_MOUSEWHEEL) on_wheel(0, notches, screen);
        else on_wheel(-notches, 0, screen);
        return true;
    }
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE && app->video) release_inputs();
        return false; // the default handler gives the activated window the keyboard
    case WM_MOVE:
        if (app->video) refresh_overlay();
        return true;
    default:
        return false;
    }
}

// ----------------------------------------------------------------- windows

LRESULT CALLBACK video_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    const POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    switch (message) {
    case WM_LBUTTONDOWN: on_mouse_button(MouseLeft, true, point); return 0;
    case WM_LBUTTONUP: on_mouse_button(MouseLeft, false, point); return 0;
    case WM_RBUTTONDOWN: on_mouse_button(MouseRight, true, point); return 0;
    case WM_RBUTTONUP: on_mouse_button(MouseRight, false, point); return 0;
    case WM_MBUTTONDOWN: on_mouse_button(MouseMiddle, true, point); return 0;
    case WM_MBUTTONUP: on_mouse_button(MouseMiddle, false, point); return 0;
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
        on_mouse_button(GET_XBUTTON_WPARAM(wparam) == XBUTTON1 ? MouseX1 : MouseX2,
            message == WM_XBUTTONDOWN, point);
        return TRUE;
    case WM_MOUSEMOVE: {
        if (app->edit_mode) {
            editor_mouse_move(point);
            return 0;
        }
        float x = 0, y = 0;
        if (app->pointer.active() && !app->look_captured && to_picture(point, true, x, y))
            app->pointer.move(x, y, GetTickCount64());
        // Skills being aimed follow the cursor, also a little outside the picture.
        if (app->mapping_on && !app->look_captured) {
            const RECT picture = picture_rect();
            if (picture.right > picture.left && picture.bottom > picture.top)
                app->mapper.on_cursor(
                    static_cast<float>(point.x - picture.left) / static_cast<float>(picture.right - picture.left),
                    static_cast<float>(point.y - picture.top) / static_cast<float>(picture.bottom - picture.top));
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
        editor_cancel_drag();
        if (app->pointer.active()) {
            app->pointer.cancel();
            KillTimer(app->main, TimerPointer);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1; // the renderer owns every pixel
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

LRESULT CALLBACK status_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message != WM_PAINT) return DefWindowProcW(window, message, wparam, lparam);
    PAINTSTRUCT paint;
    const HDC dc = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    const HBRUSH background = CreateSolidBrush(theme().view);
    FillRect(dc, &client, background);
    DeleteObject(background);
    const std::wstring& message_text = tr(app->message);
    const int dpi = static_cast<int>(GetDpiForWindow(window));
    const HFONT font = CreateFontW(-MulDiv(11, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
        L"Segoe UI");
    const auto old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, theme().view_text);
    const int margin = MulDiv(24, dpi, 96);
    RECT text{margin, 0, std::max<LONG>(margin + 1, client.right - margin), 0};
    DrawTextW(dc, message_text.c_str(), -1, &text, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    const int height = text.bottom;
    text = {margin, (client.bottom - height) / 2, std::max<LONG>(margin + 1, client.right - margin),
        (client.bottom + height) / 2};
    DrawTextW(dc, message_text.c_str(), -1, &text, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old_font);
    DeleteObject(font);
    EndPaint(window, &paint);
    return 0;
}

// The view panel keeps the renderer window and the status text the same size.
LRESULT CALLBACK panel_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_SIZE && app->video) {
        MoveWindow(app->video, 0, 0, LOWORD(lparam), HIWORD(lparam), TRUE);
        MoveWindow(app->status, 0, 0, LOWORD(lparam), HIWORD(lparam), TRUE);
        update_handle();
        refresh_overlay();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

// The small tab at the view's left edge that brings a hidden panel back.
LRESULT CALLBACK handle_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        const HDC dc = BeginPaint(window, &paint);
        RECT client{};
        GetClientRect(window, &client);
        ui::draw_edge_handle(dc, client, theme(), accent(), app->handle_hover, GetDpiForWindow(window));
        EndPaint(window, &paint);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (!app->handle_hover) {
            app->handle_hover = true;
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSELEAVE:
        app->handle_hover = false;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP:
        app->handle_hover = false;
        set_panel_hidden(false);
        return 0;
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

LRESULT CALLBACK popout_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (on_host_message(window, message, wparam, lparam)) return 0;
    switch (message) {
    case WM_SIZE:
        if (app->popout == window) MoveWindow(app->panel, 0, 0, LOWORD(lparam), HIWORD(lparam), TRUE);
        return 0;
    case WM_CLOSE:
        if (app->popout == window) toggle_popout(); // closing the pop-out docks the view back
        return 0;
    case WM_EXITSIZEMOVE: {
        // Remember where the window was left.
        RECT rect{};
        if (app->popout == window && !app->fullscreen && GetWindowRect(window, &rect)) {
            app->config.popout_placed = true;
            app->config.popout_x = rect.left;
            app->config.popout_y = rect.top;
            mark_config_dirty();
        }
        return 0;
    }
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

LRESULT CALLBACK main_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (on_host_message(window, message, wparam, lparam)) return 0;
    switch (message) {
    case WM_SIZE:
        if (app->panel) layout_main();
        return 0;
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(lparam);
        limits->ptMinTrackSize.x = MulDiv(240, static_cast<int>(GetDpiForWindow(window)), 96);
        limits->ptMinTrackSize.y = MulDiv(260, static_cast<int>(GetDpiForWindow(window)), 96);
        return 0;
    }
    case WM_DPICHANGED: {
        const auto* suggested = reinterpret_cast<const RECT*>(lparam);
        SetWindowPos(window, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
            suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_TIMER:
        if (wparam == TimerStatus) {
            poll_status();
            if (!app->notice.empty() && GetTickCount64() >= app->notice_until) {
                app->notice.clear();
                update_ui();
            }
        } else if (wparam == TimerMapper) {
            app->mapper.tick(GetTickCount64());
        } else if (wparam == TimerPad) {
            poll_gamepad();
        } else if (wparam == TimerTest) {
            app->sink.forget_lifted(GetTickCount64());
            refresh_overlay();
        } else if (wparam == TimerPointer) {
            app->pointer.tick(GetTickCount64());
            if (!app->pointer.needs_tick()) KillTimer(window, TimerPointer);
        } else if (wparam == TimerWheel) {
            lift_wheel();
        } else if (wparam == TimerSetup) {
            on_setup_timer();
        }
        return 0;
    case WM_ERASEBKGND: {
        // Visible around the centred check screen; elsewhere children cover it.
        RECT client{};
        GetClientRect(window, &client);
        const HBRUSH background = CreateSolidBrush(theme().background);
        FillRect(reinterpret_cast<HDC>(wparam), &client, background);
        DeleteObject(background);
        return 1;
    }
    case MsgSetupSnapshot:
        on_setup_snapshot(reinterpret_cast<SetupSnapshot*>(lparam));
        return 0;
    case MsgSetupReveal:
        on_setup_reveal(reinterpret_cast<std::string*>(lparam));
        return 0;
    case WM_INPUT:
        on_raw_input(reinterpret_cast<HRAWINPUT>(lparam));
        break; // DefWindowProc releases the input buffer
    case WM_CLOSE:
        // Restoring the phone's USB configuration takes several seconds;
        // the windows should not sit there frozen while it happens.
        app->overlay.hide();
        if (app->popout) ShowWindow(app->popout, SW_HIDE);
        ShowWindow(window, SW_HIDE);
        break;
    case MsgWorkDone: {
        if (app->worker.joinable()) app->worker.join();
        app->busy = false;
        const auto done = std::move(app->work_done);
        app->work_done = nullptr;
        if (done) done();
        // The phone setup was requested while connected: it opens now that
        // the disconnect has finished.
        if (app->setup.open_after_stop && !app->busy && app->phase != Phase::Running) start_setup(true);
        update_ui();
        return 0;
    }
    case MsgBridgeChanged: {
        const auto state = app->bridge.state();
        if (state != app->last_bridge_state) {
            // Contacts do not survive a bridge restart or recovery.
            if (app->last_bridge_state == BridgeState::Ready) release_inputs();
            app->last_bridge_state = state;
        }
        apply_touch_turns(); // the bridge may have reported a new orientation
        update_ui();
        return 0;
    }
    case WM_DESTROY:
        shutdown();
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool create_windows() {
    WNDCLASSW window_class{};
    window_class.hInstance = app->instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    window_class.hIcon = LoadIconW(app->instance, MAKEINTRESOURCEW(IDI_APP));
    window_class.lpfnWndProc = main_proc;
    window_class.lpszClassName = MainClass;
    RegisterClassW(&window_class);
    window_class.lpfnWndProc = popout_proc;
    window_class.lpszClassName = PopoutClass;
    RegisterClassW(&window_class);
    window_class.lpfnWndProc = panel_proc;
    window_class.lpszClassName = PanelClass;
    RegisterClassW(&window_class);
    window_class.lpfnWndProc = status_proc;
    window_class.lpszClassName = StatusClass;
    window_class.style = CS_HREDRAW | CS_VREDRAW; // its centred text moves with every resize
    RegisterClassW(&window_class);
    window_class.style = 0;
    window_class.lpfnWndProc = video_proc;
    window_class.lpszClassName = VideoClass;
    window_class.hbrBackground = nullptr;
    RegisterClassW(&window_class);

    app->main = CreateWindowExW(0, MainClass, L"iDeskRemote", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 760, 800, nullptr, nullptr, app->instance, nullptr);
    if (!app->main) return false;
    dress_window(app->main);
    if (!app->sidebar.create(app->instance, app->main, on_panel)) return false;
    app->sidebar.set_logo(app->instance, IDR_LOGO);
    if (!app->setup_panel.create(app->instance, app->main, on_setup_panel)) return false;
    app->setup_panel.set_logo(app->instance, IDR_LOGO);
    ShowWindow(app->setup_panel.window(), SW_HIDE);
    app->panel = CreateWindowExW(0, PanelClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        0, 0, 0, 0, app->main, nullptr, app->instance, nullptr);
    if (!app->panel) return false;
    app->video = CreateWindowExW(0, VideoClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 0, 0, app->panel, nullptr, app->instance, nullptr);
    // Clip siblings: the edge tab sits on top of this window and must not be painted over.
    app->status = CreateWindowExW(0, StatusClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 0, 0, app->panel, nullptr, app->instance, nullptr);
    if (!app->video || !app->status) return false;
    SetWindowPos(app->status, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    window_class.lpfnWndProc = handle_proc;
    window_class.lpszClassName = HandleClass;
    window_class.hCursor = LoadCursorW(nullptr, IDC_HAND);
    RegisterClassW(&window_class);
    app->handle = CreateWindowExW(0, HandleClass, L"", WS_CHILD, 0, 0, 0, 0, app->panel, nullptr,
        app->instance, nullptr);
    app->sidebar.set_theme(theme(), accent());
    app->setup_panel.set_theme(theme(), accent());
    return app->handle && app->overlay.create(app->instance, app->main);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR command_line, int show) {
    App state;
    app = &state;
    app->instance = instance;
    app->directory = exe_directory();
    app->config = load_config(app->directory);
    app->demo = command_line && std::wcsstr(command_line, L"--demo") != nullptr;

    // One window at a time: two captures would fight over the same iPhone.
    // (The demo never touches a device, so it may run beside the real app.)
    if (const HWND running = FindWindowW(MainClass, nullptr);
        !app->demo && running && IsWindowVisible(running)) {
        if (IsIconic(running)) ShowWindow(running, SW_RESTORE);
        SetForegroundWindow(running);
        return 0;
    }
    app->device_mutex = CreateMutexW(nullptr, FALSE, DeviceMutexName);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); // image decoding and saving use COM
    timeBeginPeriod(1); // millisecond timers for the move-rate limiter
    // Input is handled on this thread; it should not wait behind background work.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    // Read by the video core when it creates its decoder.
    SetEnvironmentVariableW(L"IDESK_IMMEDIATE_READBACK", app->config.low_latency_video ? L"1" : nullptr);
    log_line("iDeskRemote " + narrow(AppVersion) +
        (app->demo ? " starting (demo: no device access)" : " starting"));

    if (!create_windows()) return 1;
    if (!app->demo) {
        if (const auto result = im_initialize(); result != 0) {
            const wchar_t* detail = im_last_error();
            MessageBoxW(nullptr, (tr(L"Lõi video không khởi động được.\n", L"The video core failed to start.\n") +
                (detail ? detail : L"")).c_str(), L"iDeskRemote", MB_ICONERROR);
            return 1;
        }
    }
    prepare_profiles();
    load_keymap();
    app->pointer.set_edge_assist(app->config.edge_swipe != 0);
    // iOS ignores injected touches as its bottom-edge gesture, so a mouse
    // swipe up from the bottom is answered with the Home button instead.
    app->pointer.set_gesture_handler([](SystemGesture gesture) {
        if (gesture == SystemGesture::Switcher) {
            app->bridge.home_double_press();
        } else {
            app->bridge.button(ConsumerPage, HomeUsage, true); // the bridge keeps it down long enough
            app->bridge.button(ConsumerPage, HomeUsage, false);
        }
        log_line(gesture == SystemGesture::Switcher ? "pointer gesture: switcher" : "pointer gesture: home");
    });
    if (app->demo) {
        // Enough fake state to look at every part of the interface.
        app->phase = Phase::Running;
        app->streaming = true;
        app->device_name = tr(L"iPhone (xem thử)", L"iPhone (demo)");
        app->device_model = L"iPhone14,7 · iOS 26.2";
        // "--demo --landscape" shows the view as a game would have it.
        const bool landscape = std::wcsstr(command_line, L"--landscape") != nullptr;
        app->video_width = landscape ? 2532 : 1170;
        app->video_height = landscape ? 1170 : 2532;
        app->mapper.set_aspect(static_cast<float>(app->video_width) / static_cast<float>(app->video_height));
        app->fps = 60;
        set_status({L"Chế độ xem thử giao diện.\nKhông kết nối tới iPhone.",
            L"Interface demo.\nNot connected to an iPhone."});
        if (std::wcsstr(command_line, L"--ios27")) {
            // "--demo --ios27": what the owner of an unsupported phone sees.
            app->phase = Phase::Idle;
            app->streaming = false;
            app->device_model = L"iPhone15,3 · iOS 27.1";
            app->unsupported_shown = true;
            set_status(unsupported_ios_text());
        }
    } else {
        // Every launch opens on the check screen; the first one (or --setup)
        // also walks through the phone steps.
        const bool forced = command_line && std::wcsstr(command_line, L"--setup") != nullptr;
        start_setup(forced || (app->config.known_devices.empty() && !app->config.legacy_setup_done));
    }
    layout_main();
    fit_windows();
    apply_always_on_top();
    update_ui();
    ShowWindow(app->main, show);
    SetTimer(app->main, TimerStatus, 250, nullptr);
    SetTimer(app->main, TimerPad, 10, nullptr);

    MSG message;
    // No TranslateMessage: keys are handled by scan code, never as characters.
    while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
    timeEndPeriod(1);
    return 0;
}
