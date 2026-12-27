// SPDX-License-Identifier: Apache-2.0
// The lights of vehicles. For this game 2 lights them and 1 puts them out; 0 does nothing. Without a driver of its own and with the
// engine off they stay dark, whatever is asked. Afterwards a vehicle has to be told to decide by itself again.
// Lighting them is not enough: until its switch is moved, the game goes on deciding by the hour and undoes it at once.
#pragma once

#include "GameReads.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace scarlett::live {

constexpr int32_t kLightsOff = 1, kLightsOn = 2;

/// Whoever drives it decides again.
inline void FreeLights(uintptr_t base, abi::NativeHandle veh) {
    abi::SetVehicleFullbeam(base, veh, false);
    game::SetVehicleLightSwitch(base, veh, 0, 0, 0);
}

/// The lights of a copy. One that is already dark is not touched.
/// @param hold moves the switch too, so they stay as they are told until FreeLights().
inline void ShowLights(uintptr_t base, abi::NativeHandle veh, bool low, bool high, bool hold) {
    if (hold) game::SetVehicleLightSwitch(base, veh, low || high ? kLightsOn : kLightsOff, 0, 0);
    if (low || high) abi::SetVehicleLights(base, veh, kLightsOn);
    else if (game::VehicleMark(base, veh, game::kMarkLow)) abi::SetVehicleLights(base, veh, kLightsOff);
    abi::SetVehicleFullbeam(base, veh, high);
}

/// The lights of the vehicle that this player drives. The key gives them in turn: lit, long, dark. If the game already answered to
/// the key, it is left as the game wants.
class OwnLights {
public:
    static constexpr uint64_t kWaitMs = 250, kTellMs = 60000;

    bool Low() const { return low_; }
    bool High() const { return high_; }

    void Step(uintptr_t base, uint64_t now, abi::NativeHandle veh, bool pressed, bool engine, std::vector<std::string>& log) {
        if (veh != veh_) {
            if (chosen_ && veh_.IsValid() && abi::DoesEntityExist(base, veh_)) FreeLights(base, veh_);
            veh_ = veh;
            chosen_ = long_ = false;
            pressedMs_ = 0;
            toldMs_ = 0;
        }
        low_ = high_ = false;
        if (!veh.IsValid()) return;
        low_ = game::VehicleMark(base, veh, game::kMarkLow);
        high_ = game::VehicleMark(base, veh, game::kMarkHighBeam);
        if (pressed && pressedMs_ == 0) { pressedMs_ = now; wasLow_ = low_; wasHigh_ = high_; }
        if (pressedMs_ != 0 && now - pressedMs_ >= kWaitMs) {
            pressedMs_ = 0;
            const bool answered = low_ != wasLow_ || high_ != wasHigh_;
            if (answered) { chosen_ = long_ = false; }
            else Turn(base, engine);
            low_ = game::VehicleMark(base, veh, game::kMarkLow);
            high_ = game::VehicleMark(base, veh, game::kMarkHighBeam);
            Tell(base, answered ? "the game answered to the key" : "the key was answered here", engine, log);
            toldMs_ = now;
        }
        // The game chooses the long ones again about once a second.
        if (chosen_ && long_ && !high_) abi::SetVehicleFullbeam(base, veh, true);
        if (toldMs_ == 0 || now - toldMs_ >= kTellMs) {
            if (toldMs_ != 0 || engine) { Tell(base, "state", engine, log); toldMs_ = now; }
        }
    }

private:
    void Turn(uintptr_t base, bool engine) {
        const bool lit = low_ || high_;
        chosen_ = true;
        long_ = low_ && !high_;
        const int32_t mode = !lit || long_ ? kLightsOn : kLightsOff;
        game::SetVehicleLightSwitch(base, veh_, mode, 0, 0);
        if (engine || mode == kLightsOff) abi::SetVehicleLights(base, veh_, mode);
        abi::SetVehicleFullbeam(base, veh_, long_);
    }
    void Tell(uintptr_t base, const char* what, bool engine, std::vector<std::string>& log) {
        if (++told_ > 40) return;
        char t[144];
        std::snprintf(t, sizeof(t), "[car-lights] %s: low=%d high=%d dark outside=%d engine=%d chosen=%d", what, low_ ? 1 : 0, high_ ? 1 : 0,
            game::VehicleMark(base, veh_, game::kMarkInDark) ? 1 : 0, engine ? 1 : 0, chosen_ ? 1 : 0);
        log.push_back(t);
    }

    abi::NativeHandle veh_{};
    bool low_ = false, high_ = false, wasLow_ = false, wasHigh_ = false, chosen_ = false, long_ = false;
    uint64_t pressedMs_ = 0, toldMs_ = 0;
    int told_ = 0;
};

}  // namespace scarlett::live
