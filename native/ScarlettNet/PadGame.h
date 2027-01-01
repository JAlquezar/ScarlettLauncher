// SPDX-License-Identifier: Apache-2.0
// The gamepad of PlayStation or Switch also reaches the game, through the program that runs it, and there nobody kept it still while
// one of our menus was open. The game asks for its gamepads in one place, so it is there where what is not for it is taken away.
#pragma once

#include "PadReports.h"

#ifndef SCARLETT_FAKE_GAME
#include "InlineHook.h"
#include "InputBlocker.h"
#include "PadHid.h"
#include "Trial.h"
#endif

#include <atomic>
#include <cstdint>
#include <string>

namespace scarlett::pads {

/// As the game receives it (GameInputGamepadState): at 0x007A425B it reads the buttons in +0, the triggers in +4 and the sticks in +0xC.
struct GameState {
    uint32_t buttons = 0;
    float leftTrigger = 0, rightTrigger = 0, leftX = 0, leftY = 0, rightX = 0, rightY = 0;
};
static_assert(sizeof(GameState) == 28);

/// The same buttons with the numbers of the game: what each one is, is in 0x007A4327 and after.
inline uint32_t ToGame(uint32_t buttons) {
    constexpr uint32_t pairs[][2] = {{kMenu, 1}, {kView, 2}, {kA, 4}, {kB, 8}, {kX, 0x10}, {kY, 0x20}, {kUp, 0x40}, {kDown, 0x80}, {kLeft, 0x100}, {kRight, 0x200}, {kL1, 0x400}, {kR1, 0x800}, {kL3, 0x1000}, {kR3, 0x2000}};
    uint32_t all = 0;
    for (const auto& p : pairs) if ((buttons & p[0]) != 0) all |= p[1];
    return all;
}

/// What is not for the game now.
struct Holds {
    bool menu = false;     // one of ours is open, or has just closed
    bool page = false;     // a page has the keys
    bool phone = false;    // only the cross, A and B
    bool noPause = false;  // the button of the pause
};

class PadFilter {
public:
    static constexpr uint64_t kInUseMs = 5000;
    static constexpr uint32_t kPhone = kUp | kDown | kLeft | kRight | kA | kB;

    /// @param here     there is one of these gamepads. Without it nothing is touched: the keyboard also reaches the game this way.
    /// @param usedMs   since somebody touched it
    /// @returns whether the button of the pause was kept
    bool Apply(const Holds& h, bool here, uint64_t usedMs, const State& pad, GameState& s) {
        if (!here) { stale_ = 0; before_ = s.buttons; return false; }
        // The game may hear of a button a moment before we do: one that has just appeared waits for the next frame to know whose it is.
        const uint32_t young = s.buttons & ~before_;
        before_ = s.buttons;
        const bool all = h.menu || h.page;
        if (all) {
            stale_ = pad.buttons;
            if (usedMs < kInUseMs) { s = GameState{}; return false; }
            s.buttons &= ~young;
            return false;
        }
        // What closed the menu is not an order for the game until it is pressed again.
        stale_ &= pad.buttons;
        s.buttons &= ~ToGame(stale_);
        if (h.phone) {
            stale_ |= pad.buttons & kPhone;
            s.buttons &= ~(ToGame(pad.buttons & kPhone) | (young & ToGame(kPhone)));
        }
        if (!h.noPause || (s.buttons & ToGame(kMenu)) == 0) return false;
        s.buttons &= ~ToGame(kMenu);
        return (pad.buttons & kMenu) != 0;
    }

private:
    uint32_t stale_ = 0, before_ = 0;
};

#ifndef SCARLETT_FAKE_GAME

/// The game adds up its gamepads in 0x007A4150, and here it asks each one: IGameInputReading::GetGamepadState, number 22 of its table.
inline constexpr uint32_t kAsksPad = 0x007A4255;
inline constexpr uint8_t kAsksPadBytes[] = {0xFF, 0x90, 0xB0, 0x00, 0x00, 0x00};
/// Who adds them up stays in RSI from here on, and our function receives it in R8.
inline constexpr uint32_t kKeepsSelf = 0x007A418F;
inline constexpr uint8_t kKeepsSelfBytes[] = {0x48, 0x89, 0xCE}, kGivesSelf[] = {0x49, 0x89, 0xF0};

class PadGame {
public:
    /// What something else of ours adds to what the game hears: the steering wheel. Put before Open.
    /// @param receiver who adds up the gamepads, or nothing when it is not known
    /// @param said     whether this one had something to say
    /// @returns the same, for the game
    using AlsoFn = bool (*)(uint64_t now, const Holds& h, const void* receiver, bool said, GameState& s, bool& pause);
    static inline AlsoFn Also = nullptr;

    /// @returns what the log says about it
    static std::string Open(const std::wstring& directory, const std::string& version, uintptr_t base, ULONGLONG nowMs) {
        if (!tried_.Begin(directory, L"scarlett_pads.trial", version, nowMs)) return "the game closed twice while it was tried: with this version a menu does not keep a PlayStation or Switch gamepad from the game";
        self_ = hook::InlineHook::Same(reinterpret_cast<const uint8_t*>(base + kKeepsSelf), kKeepsSelfBytes, sizeof(kKeepsSelfBytes));
        return hook_.Install(reinterpret_cast<uint8_t*>(base + kAsksPad), kAsksPadBytes, sizeof(kAsksPadBytes), reinterpret_cast<void*>(&OnAsk), kGivesSelf, self_ ? sizeof(kGivesSelf) : 0)
            ? "a menu keeps the PlayStation and Switch gamepads from the game" : "this build is another one: a menu does not keep a PlayStation or Switch gamepad from the game";
    }
    /// What is ours now, and not of the game.
    static Holds HoldsNow() {
        namespace d = input::detail;
        Holds h;
        h.menu = d::IsCaptureOrGrace();
        h.page = d::g_pageKeys.load(std::memory_order_acquire);
        h.phone = d::g_phoneHeld.load(std::memory_order_acquire);
        h.noPause = d::g_antiPauseActive.load(std::memory_order_acquire);
        return h;
    }
    /// How many times something was kept from the game.
    static uint32_t Kept() { return kept_.load(std::memory_order_relaxed); }

private:
    static bool __fastcall OnAsk(void* reading, GameState* s, const void* receiver) {
        using AskFn = bool(__fastcall*)(void*, GameState*);
        const bool said = (*reinterpret_cast<AskFn**>(reading))[22](reading, s);
        if (s == nullptr || (!said && Also == nullptr)) return said;
        State pad;
        uint64_t usedMs = 0;
        const bool here = PadHid::The().Newest(GetTickCount64(), pad, usedMs);
        namespace d = input::detail;
        const Holds h = HoldsNow();
        if (said) {
            const GameState was = *s;
            if (filter_.Apply(h, here, usedMs, pad, *s)) d::MarkBlockedPause();
            if (was.buttons != s->buttons || was.leftX != s->leftX || was.leftY != s->leftY) kept_.fetch_add(1, std::memory_order_relaxed);
        }
        if (Also == nullptr) return said;
        bool pause = false;
        const bool answer = Also(GetTickCount64(), h, self_ ? receiver : nullptr, said, *s, pause);
        if (pause) d::MarkBlockedPause();
        return answer;
    }

    static inline hook::CallHook hook_;
    static inline PadFilter filter_;  // only the thread of the game that asks
    static inline Tried tried_;
    static inline std::atomic<uint32_t> kept_{0};
    static inline bool self_ = false;  // written before the hook is there
};

#endif

}  // namespace scarlett::pads
