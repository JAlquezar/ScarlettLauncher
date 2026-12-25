// SPDX-License-Identifier: Apache-2.0
// The health of a vehicle. For the game it goes from 1, whole, to 0, ruined: 1 minus the damage of that group of parts. In our
// messages, and in the rest of this program, it goes from 1000 to 0. Only this file knows both.
// It goes after the functions of the game: GameAbi.h, or the invented ones of fake_game.h.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace scarlett::carhealth {

constexpr float kWhole = 1000.0f;

/// A vehicle without tank explodes at once. That is only decided in the game of its owner, so a copy always keeps a part.
constexpr float kLeastTankOfCopy = 0.25f;

/// Nor does a copy get to zero while its owner still has it in one piece.
/// With players, copies that got 15 of 1000 broke a third of a second later, again and again.
constexpr float kLeastOfCopy = 100.0f;

inline float FromGame(float v) { return std::isfinite(v) ? (std::max)(0.0f, (std::min)(kWhole, v * kWhole)) : kWhole; }
inline float ToGame(float v) { return std::isfinite(v) ? (std::max)(0.0f, (std::min)(1.0f, v / kWhole)) : 1.0f; }

inline float Engine(uintptr_t base, abi::NativeHandle veh) { return FromGame(abi::GetVehicleEngineHealth(base, veh)); }
inline float Body(uintptr_t base, abi::NativeHandle veh) { return FromGame(abi::GetVehicleBodyHealth(base, veh)); }
inline void SetEngine(uintptr_t base, abi::NativeHandle veh, float v) { abi::SetVehicleEngineHealth(base, veh, ToGame(v)); }
inline void SetBody(uintptr_t base, abi::NativeHandle veh, float v) { abi::SetVehicleBodyHealth(base, veh, ToGame(v)); }
inline int32_t Whole(float v) { return static_cast<int32_t>(std::lround(v)); }

}  // namespace scarlett::carhealth
