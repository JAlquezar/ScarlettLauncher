// SPDX-License-Identifier: Apache-2.0
// Where the steering wheel gets into the game: in the same question that PadGame.h answers, after what a menu keeps. Nothing of the
// game is changed for it, and without a wheel this does nothing.
#pragma once

#include "PadGame.h"
#include "WheelPort.h"

namespace scarlett::wheel {

/// Who adds up the gamepads also knows what it does not listen to: each number that the player chose, or the one of the game if the
/// first one is negative (0x001FED20, asked in 0x001FEC90 for the stick and in 0x007A4453 and after for the triggers).
inline Deaf DeafOf(const void* receiver) {
    constexpr size_t places[6][2] = {{0x470, 0x120}, {0x478, 0x1D0}, {0x480, 0x270}, {0x488, 0x398}, {0x484, 0x304}, {0x48C, 0x42C}};
    float v[6]{};
    if (receiver == nullptr) return {};
    __try {
        const auto* at = static_cast<const uint8_t*>(receiver);
        for (int i = 0; i < 6; ++i) {
            const float chosen = *reinterpret_cast<const float*>(at + places[i][0]);
            v[i] = chosen >= 0 ? chosen : *reinterpret_cast<const float*>(at + places[i][1]);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
    for (int i = 0; i < 6; i += 2) if (!(v[i] >= 0 && v[i + 1] >= 0 && v[i] + v[i + 1] < 0.9f)) return {};
    return {{v[0], v[1]}, {v[2], v[3]}, {v[4], v[5]}};
}

/// For PadGame::Also.
inline bool IntoGame(Desk& desk, uint64_t now, const pads::Holds& h, const void* receiver, bool said, pads::GameState& s, bool& pause) {
    static bool gave = false;  // only the thread of the game that asks
    if (!desk.Wants() && !gave) return said;
    pads::GameState with = said ? s : pads::GameState{};
    const bool gives = desk.Wants() && desk.Into(now, h, DeafOf(receiver), with, pause);
    // When nobody answers the game stays with the last thing that it heard. After the wheel, that is a pedal: it is told once that it is up.
    if (gives || (gave && !said)) s = with;
    const bool answer = said || gives || gave;
    gave = gives;
    return answer;
}

}  // namespace scarlett::wheel
