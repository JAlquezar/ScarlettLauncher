// SPDX-License-Identifier: Apache-2.0
// What flies and what floats. No ground holds a copy of them: whoever hovers is not parked, the water of each game has its own waves,
// and the game drops the anchor of a boat with nobody at its wheel, which then ignores the speed that it is given.
#pragma once

#include "CarControls.h"
#include "Turns.h"

#include <cstdint>

namespace scarlett::craft {

constexpr float kSwell = 1.0f;  // how far apart the same water may be in two games, in metres

/// What a copy needs now and then while it goes.
class Care {
public:
    static constexpr uint64_t kAnchorMs = 500, kRotorMs = 1000, kAloftMs = 300;

    /// @param goes whether its owner has it moving, or it is not in its place yet
    /// @returns whether it was at anchor until now
    bool LetGo(uintptr_t base, abi::NativeHandle veh, bool goes, uint64_t now) {
        if (!goes || now < anchorMs_) return false;
        anchorMs_ = now + kAnchorMs;
        if (!game::IsBoatAnchored(base, veh)) return false;
        game::SetBoatAnchor(base, veh, false);
        return true;
    }
    /// One that appears in the air appears flying, and not starting its engine. On the ground the game does it, with its own time.
    void KeepTurning(uintptr_t base, abi::NativeHandle veh, bool aloft, uint64_t now) {
        if (!aloft) { aloftMs_ = 0; return; }
        if (aloftMs_ == 0) aloftMs_ = now;
        if (now - aloftMs_ < kAloftMs || now < rotorMs_) return;
        rotorMs_ = now + kRotorMs;
        game::SetHeliBladesFullSpeed(base, veh);
    }

private:
    uint64_t anchorMs_ = 0, rotorMs_ = 0, aloftMs_ = 0;
};

// What the game answers about the landing gear: down, going up, going down, up, and broken.
constexpr int32_t kGearGoesUp = 1, kGearUp = 3, kGearBroken = 4;
inline bool GearUp(int32_t state) { return state == kGearGoesUp || state == kGearUp; }
/// @param now without the seconds that it takes to move
inline int32_t GearOrder(bool up, bool now) { return (up ? 1 : 0) + (now ? 2 : 0); }

}  // namespace scarlett::craft
