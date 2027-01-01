// SPDX-License-Identifier: Apache-2.0
// The keys and the buttons that open what is ours. The gamepad may be of Xbox (XInput), PlayStation or Switch (PadHid.h), or another one (winmm).
#pragma once

#include "PadHid.h"
#include "WheelSetup.h"

#include <windows.h>

#include <mmsystem.h>

#include <cctype>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>

namespace scarlett::input {

enum PadBtn : uint32_t {
    PadNone      = 0,
    PadLB        = 1u << 0,   // Xbox LB / PS L1
    PadRB        = 1u << 1,   // Xbox RB / PS R1
    PadDpadUp    = 1u << 2,
    PadDpadDown  = 1u << 3,
    PadDpadLeft  = 1u << 4,
    PadDpadRight = 1u << 5,
    PadBack      = 1u << 6,   // View / Share
    PadStart     = 1u << 7,   // Menu / Options
    PadL3        = 1u << 8,
    PadR3        = 1u << 9,
    PadA         = 1u << 10,  // Xbox A / PS Cross
    PadB         = 1u << 11,  // Xbox B / PS Circle
    PadX         = 1u << 12,  // Xbox X / PS Square
    PadY         = 1u << 13,  // Xbox Y / PS Triangle
    PadTouchpad  = 1u << 14,  // PS4 / PS5 Touchpad click
};

struct XInputGamepadRaw {
    WORD  wButtons;
    BYTE  bLeftTrigger;
    BYTE  bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
};

struct XInputStateRaw {
    DWORD            dwPacketNumber;
    XInputGamepadRaw Gamepad;
};

struct JoyInfoExRaw {
    DWORD dwSize, dwFlags, dwXpos, dwYpos, dwZpos, dwRpos, dwUpos, dwVpos, dwButtons, dwButtonNumber, dwPOV, dwReserved1, dwReserved2;
};

class GamepadReader {
public:
    GamepadReader() = default;
    ~GamepadReader() { Shutdown(); }

    void InitOnce() {
        if (inited_) return;
        inited_ = true;
        xinputMod_ = LoadLibraryW(L"xinput1_4.dll");
        if (!xinputMod_) xinputMod_ = LoadLibraryW(L"xinput9_1_0.dll");
        if (xinputMod_) {
            xinputGetState_ = reinterpret_cast<XInputGetStateFn>(GetProcAddress(xinputMod_, "XInputGetState"));
        }
        winmmMod_ = LoadLibraryW(L"winmm.dll");
        if (winmmMod_) joyGetPosEx_ = reinterpret_cast<JoyGetPosExFn>(GetProcAddress(winmmMod_, "joyGetPosEx"));
        if (winmmMod_) joyGetCaps_ = reinterpret_cast<JoyGetCapsFn>(GetProcAddress(winmmMod_, "joyGetDevCapsW"));
    }

    void Shutdown() {
        xinputGetState_ = nullptr;
        joyGetPosEx_ = nullptr;
        joyGetCaps_ = nullptr;
        if (xinputMod_) { FreeLibrary(xinputMod_); xinputMod_ = nullptr; }
        if (winmmMod_) { FreeLibrary(winmmMod_); winmmMod_ = nullptr; }
        inited_ = false;
    }

    /// What is down in the gamepad that the player uses, of whichever maker.
    uint32_t PollMask() {
        InitOnce();
        pads::State xbox, now;
        bool any = false;
        for (DWORD i = 0; xinputGetState_ != nullptr && i < 4; ++i) {
            XInputStateRaw st{};
            if (xinputGetState_(i, &st) != 0) continue;
            any = true;
            xbox.buttons |= st.Gamepad.wButtons;
        }
        if (pads::PadHub::The().Read(GetTickCount64(), any ? &xbox : nullptr, now)) return MaskOf(now.buttons);
        return pads::PadHid::The().On() ? OtherPads() : PadNone;
    }

    static uint32_t MaskOf(uint32_t buttons) {
        constexpr uint32_t pairs[][2] = {{pads::kL1, PadLB}, {pads::kR1, PadRB}, {pads::kUp, PadDpadUp}, {pads::kDown, PadDpadDown}, {pads::kLeft, PadDpadLeft}, {pads::kRight, PadDpadRight}, {pads::kView, PadBack}, {pads::kMenu, PadStart},
                                         {pads::kL3, PadL3}, {pads::kR3, PadR3}, {pads::kA, PadA}, {pads::kB, PadB}, {pads::kX, PadX}, {pads::kY, PadY}, {pads::kTouch, PadTouchpad}};
        uint32_t mask = PadNone;
        for (const auto& p : pairs) if ((buttons & p[0]) != 0) mask |= p[1];
        return mask;
    }

private:
    /// What the buttons of a steering wheel do is decided in WheelSetup.h, and opening a menu is not one of those things.
    bool IsWheel(UINT id) {
        const ULONGLONG now = GetTickCount64();
        if (now >= wheelsMs_) {
            wheelsMs_ = now + 3000;
            wheels_ = 0;
            for (UINT i = 0; joyGetCaps_ != nullptr && i < 4; ++i) {
                JOYCAPSW caps{};
                if (joyGetCaps_(i, &caps, sizeof(caps)) == 0 && wheel::IsWheel(caps.wMid, caps.wPid)) wheels_ |= 1u << i;
            }
        }
        return (wheels_ >> id & 1) != 0;
    }

    /// A gamepad that nobody above knows, with the order that most of them copy from PlayStation.
    uint32_t OtherPads() {
        constexpr uint32_t order[] = {PadX, PadA, PadB, PadY, PadLB, PadRB, 0, 0, PadBack, PadStart, PadL3, PadR3, 0, PadTouchpad};
        uint32_t mask = PadNone;
        for (UINT id = 0; joyGetPosEx_ != nullptr && id < 4; ++id) {
            JoyInfoExRaw ji{};
            ji.dwSize = sizeof(ji);
            ji.dwFlags = 0xFF;  // JOY_RETURNALL
            if (joyGetPosEx_(id, &ji) != 0 || IsWheel(id)) continue;
            for (size_t i = 0; i < std::size(order); ++i) if ((ji.dwButtons >> i & 1) != 0) mask |= order[i];
            if (const DWORD pov = ji.dwPOV; pov < 36000) {
                if (pov <= 4500 || pov >= 31500) mask |= PadDpadUp;
                if (pov >= 4500 && pov <= 13500) mask |= PadDpadRight;
                if (pov >= 13500 && pov <= 22500) mask |= PadDpadDown;
                if (pov >= 22500 && pov <= 31500) mask |= PadDpadLeft;
            }
        }
        return mask;
    }

    using JoyGetPosExFn = UINT(WINAPI*)(UINT, JoyInfoExRaw*);
    using JoyGetCapsFn = UINT(WINAPI*)(UINT_PTR, JOYCAPSW*, UINT);
    using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XInputStateRaw*);

    bool inited_ = false;
    HMODULE xinputMod_ = nullptr;
    HMODULE winmmMod_ = nullptr;
    XInputGetStateFn xinputGetState_ = nullptr;
    JoyGetPosExFn joyGetPosEx_ = nullptr;
    JoyGetCapsFn joyGetCaps_ = nullptr;
    ULONGLONG wheelsMs_ = 0;
    uint32_t wheels_ = 0;
};

inline std::string NormUpper(const std::string& raw) {
    std::string out;
    for (char c : raw) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

inline int ParseKeyBindVk(const std::string& rawKey, int fallbackVk) {
    std::string k = NormUpper(rawKey);
    if (k.empty()) return fallbackVk;
    if (k == "NONE" || k == "OFF") return 0;
    if (k == "TAB") return VK_TAB;
    if (k == "INSERT" || k == "INS") return VK_INSERT;
    if (k == "HOME") return VK_HOME;
    if (k == "END") return VK_END;
    if (k == "PAGEUP" || k == "PGUP" || k == "PRIOR") return VK_PRIOR;
    if (k == "PAGEDOWN" || k == "PGDN" || k == "NEXT") return VK_NEXT;
    if (k == "TILDE" || k == "OEM3" || k == "OEM_3") return VK_OEM_3;
    if (k == "F1") return VK_F1;
    if (k == "F2") return VK_F2;
    if (k == "F3") return VK_F3;
    if (k == "F4") return VK_F4;
    if (k == "F5") return VK_F5;
    if (k == "F6") return VK_F6;
    if (k == "F7") return VK_F7;
    if (k == "F8") return VK_F8;
    if (k == "F9") return VK_F9;
    if (k == "F10") return VK_F10;
    if (k == "F11") return VK_F11;
    if (k == "F12") return VK_F12;
    if (k.size() == 1 && ((k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= '0' && k[0] <= '9'))) {
        return static_cast<unsigned char>(k[0]);
    }
    return fallbackVk;
}

inline uint32_t ParsePadBindMask(const std::string& rawPad, uint32_t fallbackMask) {
    std::string p = NormUpper(rawPad);
    if (p.empty()) return fallbackMask;
    if (p == "NONE" || p == "OFF") return PadNone;
    if (p == "LB_UP") return PadLB | PadDpadUp;
    if (p == "LB_DOWN") return PadLB | PadDpadDown;
    if (p == "LB_LEFT") return PadLB | PadDpadLeft;
    if (p == "LB_RIGHT") return PadLB | PadDpadRight;
    if (p == "RB_UP") return PadRB | PadDpadUp;
    if (p == "RB_DOWN") return PadRB | PadDpadDown;
    if (p == "RB_LEFT") return PadRB | PadDpadLeft;
    if (p == "RB_RIGHT") return PadRB | PadDpadRight;
    if (p == "BACK" || p == "SHARE") return PadBack;
    if (p == "TOUCHPAD") return PadTouchpad;
    if (p == "L3_R3") return PadL3 | PadR3;
    return fallbackMask;
}

/// The buttons as they are written on the gamepad that is in use.
inline std::string FormatPadHint(uint32_t mask) {
    constexpr uint32_t pairs[][2] = {{PadLB, pads::kL1}, {PadRB, pads::kR1}, {PadDpadUp, pads::kUp}, {PadDpadDown, pads::kDown}, {PadDpadLeft, pads::kLeft}, {PadDpadRight, pads::kRight}, {PadBack, pads::kView}, {PadStart, pads::kMenu},
                                     {PadL3, pads::kL3}, {PadR3, pads::kR3}, {PadA, pads::kA}, {PadB, pads::kB}, {PadX, pads::kX}, {PadY, pads::kY}, {PadTouchpad, pads::kTouch}};
    std::string out;
    for (const auto& p : pairs) if ((mask & p[0]) != 0) out += (out.empty() ? "" : "+") + std::string(pads::NameOf(pads::InUse().load(), p[1]));
    return out;
}

}  // namespace scarlett::input
