// The control panel: a custom-drawn column of cards holding buttons, switches,
// sliders and drop-downs, drawn anti-aliased in the active theme.
//
// It is drawn by hand rather than built from standard controls for one
// functional reason: standard child controls take the keyboard focus when
// clicked, and this app must keep delivering every key to the phone. Nothing
// in the panel ever takes focus.
#pragma once

#include "theme.h"

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace idesk::ui {

// Glyphs of the "Segoe MDL2 Assets" icon font that ships with Windows 10/11.
namespace icon {
inline constexpr wchar_t Settings = 0xE713, Close = 0xE711, ChevronLeft = 0xE76B, ChevronRight = 0xE76C,
    ChevronDown = 0xE70D, Link = 0xE71B, Unlink = 0xE7E8, PopOut = 0xE8A7, Dock = 0xE73F, FullScreen = 0xE740,
    Camera = 0xE722, Folder = 0xE838, Home = 0xE80F, Switcher = 0xE7C4, Lock = 0xE72E, VolumeDown = 0xE993,
    VolumeUp = 0xE995, Mute = 0xE74F, Edit = 0xE70F, Refresh = 0xE72C, Check = 0xE73E, Document = 0xE8A5,
    Undo = 0xE7A7, Redo = 0xE7A6, Rename = 0xE8AC;
}

enum class Kind {
    Title,      // header row: the logo (when `on`) or `label` as a page title
    IconButton, // round icon button; placed at the right of the preceding Title row
    Section,    // starts a card; `label` is its heading (may be empty)
    Info,       // "label ........ value"
    Button,     // consecutive buttons with the same `columns` share a row
    Toggle,     // label with an on/off switch
    Slider,     // label with a 0..1 slider
    Choice,     // label with a drop-down showing `value`
    Check,      // checklist row: status mark (`state`), `label`, and `value` as its detail line
    Note,       // wrapped secondary text; with `on`, a boxed block of instructions
    Gap,
};

// Small drawn illustrations for buttons (Item::art): the kinds of key-map
// control, pictured the way they behave.
enum Art : int {
    ArtNone,
    ArtTap,    // a finger resting on a spot
    ArtToggle, // a switch
    ArtTurbo,  // a tap echoing: repeated taps
    ArtClick,  // one quick tap
    ArtStick,  // a joystick pushed off-centre
    ArtLook,   // a crosshair
    ArtAim,    // a skill button pulled towards a direction
    ArtCancel, // a crossed-out circle
    ArtSwipe,  // a finger sliding along an arrow
    ArtScene,  // stacked sheets: a switch to another layer of keys
    ArtMacro,  // numbered steps: a sequence of taps
    ArtPinch,  // two fingers moving apart
    ArtChat,   // a speech bubble: typing
    ArtCross,  // four buttons in a cross
};

// Status of a Check row.
// Pending spins; Todo is a quiet empty ring for a step that is not reachable yet.
enum CheckState : int { CheckPending, CheckOk, CheckFailed, CheckAction, CheckTodo };

struct Item {
    Kind kind{};
    int id{};
    std::wstring label;
    std::wstring value;
    bool on{};          // Toggle: state. Button: drawn as active. Info: accent value. Title: logo.
    bool enabled{true};
    bool hold{};        // Button: report Press and Release instead of Click
    float position{};   // Slider: 0..1
    int columns{1};     // Button: how many share a row
    wchar_t icon{};     // Button / IconButton: glyph from ui::icon
    bool primary{};     // Button: filled with the accent colour
    bool tall{};        // Button: icon above the label
    int state{};        // Check: a CheckState
    int art{};          // Button: an Art illustration drawn above the label (a taller button)

    bool operator==(const Item&) const = default;
};

enum class Event { Click, Press, Release, Slide };

class Sidebar {
public:
    // `value` carries the slider position for Slide, otherwise 0.
    using Handler = std::function<void(int id, Event event, float value)>;

    bool create(HINSTANCE instance, HWND parent, Handler handler);
    [[nodiscard]] HWND window() const noexcept { return window_; }
    // The PNG resource (RCDATA) shown by a Title item whose `on` is set. On
    // dark themes its dark ink is drawn in the theme's text colour instead.
    void set_logo(HINSTANCE instance, int resource_id);
    void set_theme(const Theme& theme, COLORREF accent);
    // Replaces the content. Cheap to call with unchanged items: nothing repaints.
    void set_items(std::vector<Item> items);
    // On-screen rectangle of an item, for anchoring its drop-down menu.
    [[nodiscard]] RECT item_screen_rect(int id) const;
    void scroll_by(int wheel_delta);
    void scroll_to_top();
    // Height in pixels the current items need at the current width.
    [[nodiscard]] int content_height() const noexcept { return content_height_; }
    // Advances the spinner of pending Check rows; call it a few times a
    // second while such rows are on screen.
    void animate();
    // Width of the panel in pixels at the given DPI.
    [[nodiscard]] static int width_for_dpi(UINT dpi) noexcept;

private:
    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT handle(UINT message, WPARAM wparam, LPARAM lparam);
    void layout();
    void paint(HDC dc);
    [[nodiscard]] int hit(POINT point) const;
    [[nodiscard]] int scaled(int value) const noexcept;
    [[nodiscard]] RECT slider_track(const RECT& rect) const;
    void slide_to(int index, int x);
    void ensure_fonts();
    void clamp_scroll();

    HWND window_{};
    Handler handler_;
    Theme theme_{Themes[0]};
    COLORREF accent_{Accents[0].color};
    std::vector<Item> items_;
    std::vector<RECT> rects_; // content coordinates (before scrolling)
    std::vector<RECT> cards_; // card backgrounds, content coordinates
    int content_height_{};
    int scroll_{};
    int hover_{-1};
    int pressed_{-1};       // index of the item under the held mouse button
    int pressed_id_{};      // its id, kept even if the content is replaced meanwhile
    bool pressed_hold_{};
    bool tracking_leave_{};
    UINT font_dpi_{};
    HFONT font_{}, font_bold_{}, font_title_{}, font_icon_{}, font_icon_large_{};
    HINSTANCE logo_instance_{};
    int logo_id_{};
    // The logo scaled (and tinted) for the current header; rebuilt when that changes.
    HBITMAP logo_{};
    SIZE logo_size_{}, logo_box_{};
    COLORREF logo_ink_{CLR_INVALID};
};

// Draws the small edge tab that brings a hidden panel back.
void draw_edge_handle(HDC dc, const RECT& rect, const Theme& theme, COLORREF accent, bool hover, UINT dpi);

} // namespace idesk::ui
