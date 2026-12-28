// SPDX-License-Identifier: Apache-2.0
// What a vehicle has lost, its doors and its glass: how to know it, and how to take it off a copy.
// It goes after the functions of the game: GameAbi.h, or the invented ones of fake_game.h.
#pragma once

#include <cstdint>

namespace scarlett::parts {

inline constexpr int kDoors = 6, kGlass = 6;

/// The doors that came off. Not those that are open: until v2.6.4 getting out of a car tore its door off for everybody else.
inline uint8_t LostDoors(uintptr_t base, abi::NativeHandle veh) {
    uint8_t lost = 0;
    for (int d = 0; d < kDoors; ++d) if (abi::IsVehicleDoorBroken(base, veh, d)) lost = static_cast<uint8_t>(lost | 1u << d);
    return lost;
}

inline uint8_t MissingGlass(uintptr_t base, abi::NativeHandle veh) {
    uint8_t gone = 0;
    for (int w = 0; w < kGlass; ++w) if (!abi::IsVehicleWindowIntact(base, veh, w)) gone = static_cast<uint8_t>(gone | 1u << w);
    return gone;
}

/// The door goes away and leaves no piece on the ground. To make a piece the game breaks the whole car in parts, and in a copy, that
/// others move, it read memory that was not there: the crash of the sixth game between two.
inline void LoseDoors(uintptr_t base, abi::NativeHandle veh, uint8_t want, uint8_t had) {
    for (int d = 0; d < kDoors; ++d) {
        if (((want & ~had) >> d & 1) != 0 && !abi::IsVehicleDoorBroken(base, veh, d)) abi::SetVehicleDoorBroken(base, veh, d, true);
    }
}

inline void BreakGlass(uintptr_t base, abi::NativeHandle veh, uint8_t want, uint8_t had) {
    for (int w = 0; w < kGlass; ++w) {
        if (((want & ~had) >> w & 1) != 0 && abi::IsVehicleWindowIntact(base, veh, w)) abi::SmashVehicleWindow(base, veh, w);
    }
}

}  // namespace scarlett::parts
