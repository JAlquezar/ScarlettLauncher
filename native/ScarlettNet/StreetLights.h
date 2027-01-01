// SPDX-License-Identifier: Apache-2.0
// The traffic lights show the same in every game. A junction asks one small function how far it is in its cycle, and that function
// reads the clock of its own game, which began when that game did. Here it gets the clock of the server.
#pragma once

#ifndef SCARLETT_FAKE_GAME
#include "InlineHook.h"
#include "Trial.h"
#endif

#include <atomic>
#include <cstdint>
#include <string>

namespace scarlett::lights {

/// Milliseconds of the server in this frame. Zero: each game with its own.
inline std::atomic<int64_t>& Shared() { static std::atomic<int64_t> ms{0}; return ms; }

/// Each game also moves its junctions forward when its player waits at one. That is left out, or two games would part again.
inline uint32_t Phase(int64_t serverMs, uint32_t cycleMs) { return static_cast<uint32_t>(serverMs % cycleMs); }

#ifndef SCARLETT_FAKE_GAME

/// (the length of the cycle, how much this junction is ahead): where it is, in milliseconds. Only the junctions use it, all through
/// 0x051EBB70: 0x002FB870, 0x0032D200, 0x035F0340, 0x035F04F0 and 0x051EBAE0. The length is the sum of its phases and 3.5 s for each.
inline constexpr uint32_t kPhase = 0x051EBB90;
inline constexpr uint8_t kPhaseStart[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xD6, 0x89, 0xCF};

class StreetLights {
public:
    /// @returns what the log says about it
    static std::string Open(const std::wstring& directory, const std::string& version, uintptr_t base, ULONGLONG nowMs) {
        if (!tried_.Begin(directory, L"scarlett_lights.trial", version, nowMs)) return "the game closed twice while they were tried: with this version each game has its own";
        return hook_.Install(reinterpret_cast<uint8_t*>(base + kPhase), kPhaseStart, sizeof(kPhaseStart), reinterpret_cast<void*>(&OnPhase), reinterpret_cast<void**>(&phase_))
            ? "the junctions go by the clock of the server" : "this build is another one: each game has its own";
    }

private:
    using PhaseFn = uint32_t(__fastcall*)(uint32_t cycleMs, uint32_t aheadMs);
    static uint32_t __fastcall OnPhase(uint32_t cycleMs, uint32_t aheadMs) {
        const int64_t now = Shared().load(std::memory_order_relaxed);
        return now > 0 && cycleMs != 0 ? Phase(now, cycleMs) : phase_(cycleMs, aheadMs);
    }

    static inline hook::InlineHook hook_;
    static inline PhaseFn phase_ = nullptr;
    static inline Tried tried_;
};

#endif

}  // namespace scarlett::lights
