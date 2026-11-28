// Edit-mode overlay: draws the key map on top of the picture.
//
// It is a separate click-through layered window and is only shown while
// editing. A window over the video would otherwise force the desktop
// compositor into the present path and cost latency during play.
#pragma once

#include "keymap.h"

#include <windows.h>

#include <optional>
#include <string>

namespace idesk {

class Overlay {
public:
    bool create(HINSTANCE instance, HWND owner);
    // The overlay stays above its owner: the window currently hosting the view.
    void set_owner(HWND owner);
    // `picture` is the on-screen rectangle of the video picture.
    void show(const RECT& picture, const KeyMap& map, std::optional<POINTFLOAT> pending,
              const std::wstring& hint);
    void hide();

private:
    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void paint(HDC dc, const RECT& client) const;

    HWND window_{};
    KeyMap map_;
    std::optional<POINTFLOAT> pending_;
    std::wstring hint_;
};

} // namespace idesk
