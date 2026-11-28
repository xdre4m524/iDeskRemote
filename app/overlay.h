// Draws the key map on top of the picture: the editor's handles while editing,
// or faint key hints while playing (optional).
//
// It is a separate click-through layered window. A window over the video puts
// the desktop compositor into the present path, which can cost a little
// latency, so by default it is only shown while editing.
#pragma once

#include "keymap.h"

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

namespace idesk {

// What the mouse is over in the editor. `index` is a binding (or OriginIndex),
// `part` the piece of it: a key slot (SlotKey, SlotUp.., SlotExtra), PartBody
// for the rest of a pad, or PartEnd for a swipe's far end.
struct OverlayHit {
    int index{-1};
    int part{};
};
constexpr int OriginIndex = -2;
constexpr int PartBody = -1;
constexpr int PartEnd = 16;
constexpr int PartPath = 32; // PartPath + n: the n-th extra point of a macro

// Short captions drawn next to the markers, in the interface language.
struct OverlayLabels {
    std::wstring toggle, turbo, click, sprint, look, free_cursor, cancel, swipe, hero;
    std::wstring layer; // "layer", followed by the number a scene switches to
    std::wstring macro, pinch, chat;
};

// A finger currently on the screen, for the touch test view.
struct OverlayContact {
    float x{}, y{};
    bool down{}; // false: just lifted, drawn hollow for a moment
};

struct OverlayScene {
    bool editing{};               // full strength with handles; otherwise faint hints
    int selected{-1};             // highlighted binding (or OriginIndex)
    int slot{};                   // highlighted key slot of the selected binding
    int layer{1};                 // only bindings live in this layer are drawn
    std::wstring hint;            // shown at the top while editing
    std::optional<Binding> ghost; // a binding being dragged in from the palette
    bool test{};                  // touch test: full strength, with the fingers in `contacts`
    std::vector<OverlayContact> contacts;
};

class Overlay {
public:
    bool create(HINSTANCE instance, HWND owner);
    // The overlay stays above its owner: the window currently hosting the view.
    void set_owner(HWND owner);
    void set_labels(OverlayLabels labels) { labels_ = std::move(labels); }
    void set_accent(COLORREF accent) noexcept { accent_ = accent; }
    // `picture` is the on-screen rectangle of the video picture.
    void show(const RECT& picture, const KeyMap& map, const OverlayScene& scene);
    void hide();

    // What lies under `point` (pixels from the picture's top-left corner).
    // Only bindings live in `layer` can be hit.
    [[nodiscard]] static OverlayHit hit(const KeyMap& map, int layer, int width, int height, UINT dpi, POINT point);

private:
    HWND window_{};
    OverlayLabels labels_;
    COLORREF accent_{RGB(80, 160, 255)};
};

// Compact name of a key for the markers ("Shift", "LMB", "Whl+").
[[nodiscard]] std::wstring short_key_name(KeyCode key);
// The same for a binding's main key with its modifier ("Ctrl+1").
[[nodiscard]] std::wstring short_combo_name(const Binding& binding);

} // namespace idesk
