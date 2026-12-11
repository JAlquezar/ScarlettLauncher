// SPDX-License-Identifier: Apache-2.0
// Clean-room zero-dependency Win32 keyboard VK + Xbox (XInput) + PlayStation (DualSense/DS4 winmm) reader.
#pragma once

#include <windows.h>

#include <cctype>
#include <cstdint>
#include <cstring>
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
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwXpos;
    DWORD dwYpos;
    DWORD dwZpos;
    DWORD dwRpos;
    DWORD dwUpos;
    DWORD dwVpos;
    DWORD dwButtons;
    DWORD dwButtonNumber;
    DWORD dwPOV;
    DWORD dwReserved1;
    DWORD dwReserved2;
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
        if (winmmMod_) {
            joyGetPosEx_ = reinterpret_cast<JoyGetPosExFn>(GetProcAddress(winmmMod_, "joyGetPosEx"));
        }
    }

    void Shutdown() {
        xinputGetState_ = nullptr;
        joyGetPosEx_ = nullptr;
        if (xinputMod_) { FreeLibrary(xinputMod_); xinputMod_ = nullptr; }
        if (winmmMod_) { FreeLibrary(winmmMod_); winmmMod_ = nullptr; }
        inited_ = false;
    }

    uint32_t PollMask() {
        InitOnce();
        uint32_t mask = PadNone;
        bool anyXInput = false;

        if (xinputGetState_) {
            for (DWORD i = 0; i < 4; ++i) {
                XInputStateRaw st{};
                if (xinputGetState_(i, &st) == 0) {
                    anyXInput = true;
                    WORD b = st.Gamepad.wButtons;
                    if (b & 0x0001) mask |= PadDpadUp;
                    if (b & 0x0002) mask |= PadDpadDown;
                    if (b & 0x0004) mask |= PadDpadLeft;
                    if (b & 0x0008) mask |= PadDpadRight;
                    if (b & 0x0010) mask |= PadStart;
                    if (b & 0x0020) mask |= PadBack;
                    if (b & 0x0040) mask |= PadL3;
                    if (b & 0x0080) mask |= PadR3;
                    if (b & 0x0100) mask |= PadLB;
                    if (b & 0x0200) mask |= PadRB;
                    if (b & 0x1000) mask |= PadA;
                    if (b & 0x2000) mask |= PadB;
                    if (b & 0x4000) mask |= PadX;
                    if (b & 0x8000) mask |= PadY;
                }
            }
        }

        // PlayStation DualSense / DualShock 4 HID fallback via winmm when XInput is not active.
        if (!anyXInput && joyGetPosEx_) {
            for (UINT id = 0; id < 4; ++id) {
                JoyInfoExRaw ji{};
                ji.dwSize = sizeof(ji);
                ji.dwFlags = 0x000000FFU;  // JOY_RETURNALL
                if (joyGetPosEx_(id, &ji) == 0) {
                    DWORD b = ji.dwButtons;
                    if (b & (1u << 0))  mask |= PadX;         // Square
                    if (b & (1u << 1))  mask |= PadA;         // Cross
                    if (b & (1u << 2))  mask |= PadB;         // Circle
                    if (b & (1u << 3))  mask |= PadY;         // Triangle
                    if (b & (1u << 4))  mask |= PadLB;        // L1
                    if (b & (1u << 5))  mask |= PadRB;        // R1
                    if (b & (1u << 8))  mask |= PadBack;      // Share
                    if (b & (1u << 9))  mask |= PadStart;     // Options
                    if (b & (1u << 10)) mask |= PadL3;        // L3
                    if (b & (1u << 11)) mask |= PadR3;        // R3
                    if (b & (1u << 13)) mask |= PadTouchpad;  // Touchpad

                    DWORD pov = ji.dwPOV;
                    if (pov < 36000) {
                        if (pov <= 4500 || pov >= 31500) mask |= PadDpadUp;
                        if (pov >= 4500 && pov <= 13500) mask |= PadDpadRight;
                        if (pov >= 13500 && pov <= 22500) mask |= PadDpadDown;
                        if (pov >= 22500 && pov <= 31500) mask |= PadDpadLeft;
                    }
                }
            }
        }
        return mask;
    }

private:
    using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XInputStateRaw*);
    using JoyGetPosExFn = UINT(WINAPI*)(UINT, JoyInfoExRaw*);

    bool inited_ = false;
    HMODULE xinputMod_ = nullptr;
    HMODULE winmmMod_ = nullptr;
    XInputGetStateFn xinputGetState_ = nullptr;
    JoyGetPosExFn joyGetPosEx_ = nullptr;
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

inline std::string FormatPadHint(uint32_t mask) {
    if (mask == (PadLB | PadDpadUp)) return "L1+\xE2\x86\x91";
    if (mask == (PadLB | PadDpadDown)) return "L1+\xE2\x86\x93";
    if (mask == (PadLB | PadDpadLeft)) return "L1+\xE2\x86\x90";
    if (mask == (PadLB | PadDpadRight)) return "L1+\xE2\x86\x92";
    if (mask == (PadRB | PadDpadUp)) return "R1+\xE2\x86\x91";
    if (mask == (PadRB | PadDpadDown)) return "R1+\xE2\x86\x93";
    if (mask == (PadRB | PadDpadLeft)) return "R1+\xE2\x86\x90";
    if (mask == (PadRB | PadDpadRight)) return "R1+\xE2\x86\x92";
    if (mask == PadBack) return "Share";
    if (mask == PadTouchpad) return "Touch";
    if (mask == (PadL3 | PadR3)) return "L3+R3";
    return "";
}

}  // namespace scarlett::input
