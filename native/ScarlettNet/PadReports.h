// SPDX-License-Identifier: Apache-2.0
// What a gamepad of PlayStation or Switch says through Windows, byte by byte. The formats are the public ones: see NOTICE.md.
// Everything is by its place, with the numbers of XInput: the button of below is A, also where it is written B.
// Only reading, without Windows, so selfcheck_pads.cpp can run it.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace scarlett::pads {

enum class Kind : uint8_t { None, Xbox, DualShock4, DualSense, SwitchPro };

inline constexpr uint32_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kMenu = 0x0010, kView = 0x0020, kL3 = 0x0040, kR3 = 0x0080,
                          kL1 = 0x0100, kR1 = 0x0200, kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000, kTouch = 0x10000;  // the last one is not of XInput

struct State {
    uint32_t buttons = 0;
    float leftTrigger = 0, rightTrigger = 0;             // 0 to 1
    float leftX = 0, leftY = 0, rightX = 0, rightY = 0;  // -1 to 1, up and right are positive

    /// Whether somebody is touching it. A stick that nobody touches is not at rest exactly.
    bool Touched() const {
        return buttons != 0 || leftTrigger > 0.15f || rightTrigger > 0.15f || std::fabs(leftX) > 0.3f || std::fabs(leftY) > 0.3f || std::fabs(rightX) > 0.3f || std::fabs(rightY) > 0.3f;
    }
};

inline Kind KindOf(uint16_t vendor, uint16_t product) {
    if (vendor == 0x054C) {
        if (product == 0x05C4 || product == 0x09CC || product == 0x0BA0) return Kind::DualShock4;  // the last one is its wireless adapter
        if (product == 0x0CE6 || product == 0x0DF2) return Kind::DualSense;                        // and the Edge
    }
    return vendor == 0x057E && product == 0x2009 ? Kind::SwitchPro : Kind::None;
}

/// How far the sticks of a Switch gamepad go: each one is different, and what it measured in the factory stays inside of it.
struct Reach {
    float most[4] = {1200, 1200, 1200, 1200};
    float Of(int axis, int value) {
        const float away = float(value - 2048);
        most[axis] = (std::max)(most[axis], std::fabs(away));
        return away / most[axis];
    }
};

namespace detail {

inline float Axis(uint8_t v) { return (std::max)(-1.0f, (float(v) - 128.0f) / 127.0f); }

/// 0 is up and it goes round like a clock. 8 or more: nobody touches it.
inline uint32_t Hat(uint8_t v) {
    constexpr uint32_t way[8] = {kUp, kUp | kRight, kRight, kRight | kDown, kDown, kDown | kLeft, kLeft, kLeft | kUp};
    return v < 8 ? way[v] : 0;
}

struct Bit { uint8_t mask; uint32_t button; };
template <size_t N> uint32_t Of(uint8_t v, const Bit (&bits)[N]) {
    uint32_t all = 0;
    for (const Bit& b : bits) if ((v & b.mask) != 0) all |= b.button;
    return all;
}

/// @param sticks four bytes, @param buttons three, @param triggers two
inline void Sony(const uint8_t* sticks, const uint8_t* buttons, const uint8_t* triggers, State& out) {
    static constexpr Bit face[] = {{0x10, kX}, {0x20, kA}, {0x40, kB}, {0x80, kY}};
    static constexpr Bit rest[] = {{0x01, kL1}, {0x02, kR1}, {0x10, kView}, {0x20, kMenu}, {0x40, kL3}, {0x80, kR3}};
    out.buttons = Hat(buttons[0] & 0x0F) | Of(buttons[0], face) | Of(buttons[1], rest) | ((buttons[2] & 0x02) != 0 ? kTouch : 0);
    out.leftX = Axis(sticks[0]);
    out.leftY = -Axis(sticks[1]);
    out.rightX = Axis(sticks[2]);
    out.rightY = -Axis(sticks[3]);
    out.leftTrigger = float(triggers[0]) / 255.0f;
    out.rightTrigger = float(triggers[1]) / 255.0f;
}

inline bool Switch(const uint8_t* r, size_t n, Reach& reach, State& out) {
    if (n < 12) return false;
    if (r[0] == 0x3F) {  // the short one, by Bluetooth until somebody asks for the other
        static constexpr Bit first[] = {{0x01, kA}, {0x02, kB}, {0x04, kX}, {0x08, kY}, {0x10, kL1}, {0x20, kR1}};
        static constexpr Bit second[] = {{0x01, kView}, {0x02, kMenu}, {0x04, kL3}, {0x08, kR3}};
        const auto axis = [r](size_t at) { return (std::max)(-1.0f, float(int(r[at] | r[at + 1] << 8) - 32768) / 32767.0f); };
        out.buttons = Hat(r[3]) | Of(r[1], first) | Of(r[2], second);
        out.leftTrigger = (r[1] & 0x40) != 0 ? 1.0f : 0.0f;
        out.rightTrigger = (r[1] & 0x80) != 0 ? 1.0f : 0.0f;
        out.leftX = axis(4);
        out.leftY = -axis(6);
        out.rightX = axis(8);
        out.rightY = -axis(10);
        return true;
    }
    if (r[0] != 0x30 && r[0] != 0x21 && r[0] != 0x31) return false;
    static constexpr Bit right[] = {{0x01, kX}, {0x02, kY}, {0x04, kA}, {0x08, kB}, {0x40, kR1}};
    static constexpr Bit both[] = {{0x01, kView}, {0x02, kMenu}, {0x04, kR3}, {0x08, kL3}};
    static constexpr Bit left[] = {{0x01, kDown}, {0x02, kUp}, {0x04, kRight}, {0x08, kLeft}, {0x40, kL1}};
    out.buttons = Of(r[3], right) | Of(r[4], both) | Of(r[5], left);
    out.rightTrigger = (r[3] & 0x80) != 0 ? 1.0f : 0.0f;
    out.leftTrigger = (r[5] & 0x80) != 0 ? 1.0f : 0.0f;
    // Twelve bits for each axis, two in three bytes. Up is already positive.
    out.leftX = reach.Of(0, r[6] | (r[7] & 0x0F) << 8);
    out.leftY = reach.Of(1, r[7] >> 4 | r[8] << 4);
    out.rightX = reach.Of(2, r[9] | (r[10] & 0x0F) << 8);
    out.rightY = reach.Of(3, r[10] >> 4 | r[11] << 4);
    return true;
}

}  // namespace detail

/// @param cable  by USB the DualSense uses for its long report the number that by Bluetooth is the short one
/// @returns false for a report that says nothing of the buttons. Then `out` stays as it was.
inline bool ReadReport(Kind kind, bool cable, const uint8_t* r, size_t n, Reach& reach, State& out) {
    if (r == nullptr || n < 10) return false;
    if (kind == Kind::SwitchPro) return detail::Switch(r, n, reach, out);
    if (kind != Kind::DualShock4 && kind != Kind::DualSense) return false;
    const auto shortOne = [&](const uint8_t* p) { detail::Sony(p, p + 4, p + 7, out); return true; };
    const auto longOne = [&](const uint8_t* p) { detail::Sony(p, p + 7, p + 4, out); return true; };
    switch (r[0]) {
        case 0x01:
            if (kind == Kind::DualSense && cable) return n >= 11 && longOne(r + 1);
            // The adapter goes on speaking when its gamepad is off.
            if (cable && n > 31 && (r[31] & 0x04) != 0) { out = State{}; return true; }
            return shortOne(r + 1);
        case 0x11: return kind == Kind::DualShock4 && n >= 12 && shortOne(r + 3);
        case 0x31: return kind == Kind::DualSense && n >= 12 && longOne(r + 2);
        default: return false;
    }
}

/// Of the gamepads that are there, the one that the player uses. Some programs make an Xbox one out of a PlayStation one:
/// then both move at the same time, and the one of Xbox is the one that the game hears.
inline bool UseHid(uint64_t xboxMs, uint64_t hidMs, bool xbox, bool hid) { return hid && (!xbox || hidMs > xboxMs + 1000); }

/// What the player has in the hands, for what we draw. None until something is touched.
inline std::atomic<Kind>& InUse() { static std::atomic<Kind> kind{Kind::None}; return kind; }

/// As it is written on the gamepad.
inline const char* NameOf(Kind kind, uint32_t button) {
    struct Name { uint32_t button; const char *xbox, *sony, *nintendo; };
    static constexpr Name names[] = {
        {kA, "A", "\xE2\x9C\x95", "B"}, {kB, "B", "\xE2\x97\x8B", "A"}, {kX, "X", "\xE2\x96\xA1", "Y"}, {kY, "Y", "\xE2\x96\xB3", "X"},
        {kL1, "LB", "L1", "L"}, {kR1, "RB", "R1", "R"}, {kL3, "LS", "L3", "LS"}, {kR3, "RS", "R3", "RS"}, {kView, "View", "Share", "-"}, {kMenu, "Menu", "Options", "+"},
        {kUp, "\xE2\x86\x91", "\xE2\x86\x91", "\xE2\x86\x91"}, {kDown, "\xE2\x86\x93", "\xE2\x86\x93", "\xE2\x86\x93"}, {kLeft, "\xE2\x86\x90", "\xE2\x86\x90", "\xE2\x86\x90"},
        {kRight, "\xE2\x86\x92", "\xE2\x86\x92", "\xE2\x86\x92"}, {kTouch, "Touchpad", "Touchpad", "Touchpad"}};
    if (kind == Kind::DualSense && button == kView) return "Create";
    for (const Name& n : names) if (n.button == button) return kind == Kind::SwitchPro ? n.nintendo : kind == Kind::DualShock4 || kind == Kind::DualSense ? n.sony : n.xbox;
    return "";
}

/// For the log and for /pad.
inline const char* NameOf(Kind kind) {
    switch (kind) {
        case Kind::Xbox: return "Xbox";
        case Kind::DualShock4: return "DualShock 4";
        case Kind::DualSense: return "DualSense";
        case Kind::SwitchPro: return "Switch Pro";
        default: return "";
    }
}

}  // namespace scarlett::pads
