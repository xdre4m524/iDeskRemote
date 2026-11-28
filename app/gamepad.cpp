#include "gamepad.h"

#include <windows.h>
#include <xinput.h>

#include <algorithm>

namespace idesk {
namespace {

using GetStateFunction = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

GetStateFunction load_xinput() {
    for (const wchar_t* library : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        if (const HMODULE module = LoadLibraryW(library)) {
            if (const auto function = reinterpret_cast<GetStateFunction>(
                    reinterpret_cast<void*>(GetProcAddress(module, "XInputGetState"))))
                return function;
            FreeLibrary(module);
        }
    }
    return nullptr;
}

float axis(SHORT value) { return std::clamp(static_cast<float>(value) / 32767.0F, -1.0F, 1.0F); }

} // namespace

void read_gamepad(PadState& state, std::uint64_t now_ms) {
    static const GetStateFunction get_state = load_xinput();
    static int slot = -1;                 // the controller in use, or -1
    static std::uint64_t next_search = 0; // when to look for one again
    state = PadState{};
    if (!get_state) return;

    XINPUT_STATE raw{};
    if (slot >= 0 && get_state(static_cast<DWORD>(slot), &raw) != ERROR_SUCCESS) slot = -1;
    if (slot < 0) {
        if (now_ms < next_search) return;
        next_search = now_ms + 2000;
        for (int candidate = 0; candidate < XUSER_MAX_COUNT && slot < 0; ++candidate)
            if (get_state(static_cast<DWORD>(candidate), &raw) == ERROR_SUCCESS) slot = candidate;
        if (slot < 0) return;
    }

    const auto& pad = raw.Gamepad;
    static constexpr WORD Masks[]{XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
        XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START,
        XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN,
        XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT};
    state.connected = true;
    for (std::size_t bit = 0; bit < std::size(Masks); ++bit)
        if (Masks[bit] && (pad.wButtons & Masks[bit])) state.buttons |= 1U << bit;
    // The triggers are buttons once pulled about a third of the way.
    constexpr BYTE Pulled = 80;
    if (pad.bLeftTrigger >= Pulled) state.buttons |= 1U << 6;
    if (pad.bRightTrigger >= Pulled) state.buttons |= 1U << 7;
    state.left_x = axis(pad.sThumbLX);
    state.left_y = -axis(pad.sThumbLY);
    state.right_x = axis(pad.sThumbRX);
    state.right_y = -axis(pad.sThumbRY);
}

} // namespace idesk
