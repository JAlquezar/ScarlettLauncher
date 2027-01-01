// SPDX-License-Identifier: Apache-2.0
// When a car crashes, the game shows it from another camera. In the story time slows down meanwhile; in a server the race goes on and
// whoever drives does not see the road. Here that camera does not come in by itself. With its button, the player has it as always.
#pragma once

#ifndef SCARLETT_FAKE_GAME
#include "InlineHook.h"
#include "Trial.h"
#endif

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

namespace scarlett::crashcam {

/// The name of that camera in the settings of the game, as they saw it in a crash (see NOTICE.md). If it were another one, nothing is
/// kept out and the log says which ones came in.
inline constexpr uint32_t kCrash = 0x8EDAEADB;
/// Of a camera: what it wants in this frame. To be seen, and to be seen without anybody having asked for it.
inline constexpr size_t kWishes = 0x34;
inline constexpr uint8_t kSeen = 1, kByItself = 8;
/// Of whoever chooses among them: what the player has asked for with the button.
inline constexpr size_t kAsked = 0x3F6;
inline constexpr uint8_t kButton = 4;

struct State {
    std::atomic<bool> on{false};
    std::atomic<uint64_t> kept{0};
    std::atomic<uint32_t> other{0};  // the last one, of another name, that came in by itself

    /// For the log. Empty if nothing is new since the last time.
    std::string Told() {
        const std::pair<uint64_t, uint32_t> now{kept.load(), other.load()};
        if (now == std::exchange(told_, now)) return {};
        char t[120];
        std::snprintf(t, sizeof(t), "crash camera: kept out in %llu frames, last other one by itself %08X", static_cast<unsigned long long>(now.first), now.second);
        return t;
    }

private:
    std::pair<uint64_t, uint32_t> told_;
};
inline State& Now() { static State s; return s; }

/// What is left of its wishes.
inline uint8_t Wishes(uint8_t wishes, uint32_t name, bool button, State& s) {
    if ((wishes & kByItself) == 0 || button) return wishes;
    if (name != kCrash) { s.other.store(name, std::memory_order_relaxed); return wishes; }
    if (!s.on.load(std::memory_order_relaxed)) return wishes;
    s.kept.fetch_add(1, std::memory_order_relaxed);
    return static_cast<uint8_t>(wishes & ~(kSeen | kByItself));
}

#ifndef SCARLETT_FAKE_GAME

/// Asks a camera what it wants. Only whoever chooses among them calls it (0x050697FA, in 0x050696F0), and looks at its wishes right after.
inline constexpr uint32_t kAsk = 0x05069930;
inline constexpr uint8_t kAskStart[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28};
/// Gives whoever chooses. 0x00071C60 takes from it the list of the cameras, which is where 0x050696F0 has it.
inline constexpr uint32_t kChooser = 0x04E761D0;
inline constexpr uint8_t kChooserCode[] = {0x48, 0x8B, 0x05, 0xA1, 0xB2, 0xA4, 0x04, 0xC3};

class CrashCamera {
public:
    /// @returns what the log says about it
    static std::string Open(const std::wstring& directory, const std::string& version, uintptr_t base, ULONGLONG nowMs) {
        if (!tried_.Begin(directory, L"scarlett_crashcam.trial", version, nowMs)) return "the game closed twice while it was tried: with this version it comes in as in the story";
        return Install(reinterpret_cast<uint8_t*>(base)) ? "a crash does not change the camera in a server" : "this build is another one: a crash changes the camera";
    }
    static bool Install(uint8_t* base) {
        if (!Same(base + kChooser, kChooserCode, sizeof(kChooserCode))) return false;
        chooser_ = reinterpret_cast<ChooserFn>(base + kChooser);
        return hook_.Install(base + kAsk, kAskStart, sizeof(kAskStart), reinterpret_cast<void*>(&OnAsk), reinterpret_cast<void**>(&ask_));
    }

private:
    using AskFn = void(__fastcall*)(uint8_t* camera, uint32_t asked, uint32_t left);
    using ChooserFn = const uint8_t*(__fastcall*)();

    static void __fastcall OnAsk(uint8_t* camera, uint32_t asked, uint32_t left) {
        ask_(camera, asked, left);
        const uint8_t wishes = camera[kWishes];
        if ((wishes & kByItself) == 0) return;
        const uint8_t* chooser = chooser_();
        const auto* settings = *reinterpret_cast<const uint32_t* const*>(camera);  // the game has just read them
        if (chooser == nullptr || settings == nullptr) return;
        if (const uint8_t now = Wishes(wishes, *settings, (chooser[kAsked] & kButton) != 0, Now()); now != wishes) camera[kWishes] = now;
    }
    static bool Same(const uint8_t* at, const uint8_t* want, size_t n) noexcept {
        __try { return std::memcmp(at, want, n) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    static inline hook::InlineHook hook_;
    static inline AskFn ask_ = nullptr;
    static inline ChooserFn chooser_ = nullptr;
    static inline Tried tried_;
};

#endif

}  // namespace scarlett::crashcam
