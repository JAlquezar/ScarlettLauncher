// SPDX-License-Identifier: Apache-2.0
// The state of a vehicle that the poses and the damage do not carry: doors, indicators, dirt, roof, siren sound, fire, wreck.
#pragma once

#include "CarControls.h"
#include "CarLights.h"
#include "CarPapers.h"
#include "Craft.h"
#include "LiveBody.h"
#include "LiveRadio.h"

#include <cstdio>
#include <map>

namespace scarlett::live {

/// @param driven by this player: the pose of the vehicle already says how its lights are.
/// @param tough what its owner says broke it here and not there, so it only gets what cannot break it.
/// @param given the server or a script made it: it is nobody's that was robbed.
struct CarView { uint32_t netId = 0; NativeHandle vehicle{}; bool mine = false, driven = false, tough = false, given = false; };

class CarStates {
public:
    static constexpr uint64_t kLookMs = 300, kDoorsMs = 700, kSlowMs = 5000, kOwedMs = 3000;
    static constexpr int kPlateTries = 4, kGearTries = 3;

    /// Its windows, the light inside, the searchlight and how the siren turns. Without it they are neither told nor shown.
    void Extras(bool on) { extras_ = on; }
    void Fuel(bool on) { fuel_ = on; }
    /// What its plate says, how its doors are locked, and that the ones of the server are nobody's.
    void Papers(bool on) { papers_ = on; }
    /// The landing gear.
    void Craft(bool on) { craft_ = on; }
    /// @param clock milliseconds of the server, or zero while nobody has told them
    void Radio(bool on, int64_t clock) { radio_ = on; clock_ = clock; }

    void Sample(uintptr_t base, uint64_t now, const std::vector<CarView>& cars, bool night, std::vector<VehicleAct>& out) {
        for (const CarView& v : cars) {
            if (!v.mine || !v.vehicle.IsValid()) continue;
            Car& c = cars_[v.netId];
            c.seenMs = now;
            if (v.driven) c.owed = false;  // whoever is at the wheel knows better
            if (c.owed) continue;
            if (!c.mine && c.vehicle == v.vehicle) Release(base, c);
            if (now < c.lookMs) continue;
            c.lookMs = now + kLookMs + v.netId % 50;
            VehicleAct a = Read(base, v.vehicle, night, v.driven, extras_);
            a.netId = v.netId;
            ReadPapers(base, now, v, c, a);
            if (craft_ && craft::GearUp(game::GetLandingGearState(base, v.vehicle))) a.flags |= kCarGearUp;
            // The one of a street car is of whoever lives there. From the moment that a player has been at its wheel, it is told.
            if (radio_ && (v.driven || v.given || c.act.radio.station != 0)) a.radio = ReadRadio(base, v.vehicle, clock_);
            // A new owner tells everything: the server only keeps what the current one says.
            const bool first = !c.told || !c.mine || c.vehicle != v.vehicle;
            c.mine = true;
            c.vehicle = v.vehicle;
            if (!first && !Differs(a, c.act)) continue;
            a.seq = c.act.seq == 0 ? FirstSeq(now) : c.act.seq + 1;
            if (a.seq == 0) a.seq = 1;
            c.act = a;
            c.told = true;
            out.push_back(a);
        }
        for (auto it = cars_.begin(); it != cars_.end();) it = now - it->second.seenMs > 30000 ? cars_.erase(it) : std::next(it);
    }

    void Tell(const VehicleAct& a, uint64_t now) {
        Car& c = cars_[a.netId];
        c.seenMs = now;
        c.act = a;
        c.known = c.owed = true;
        c.told = false;
    }

    /// @param handsOff vehicle whose doors this player is using
    /// @param blownNear whether an explosion was already shown there
    /// @param lit vehicles whose lights are given here, and nowhere else
    template <class Blown> void Play(uintptr_t base, uint64_t now, const std::vector<CarView>& cars, const std::vector<NativeHandle>& handsOff, Blown blownNear, std::vector<uint32_t>& lit) {
        for (const CarView& v : cars) {
            const auto it = cars_.find(v.netId);
            if (it == cars_.end()) continue;
            Car& c = it->second;
            // One that waited alone is of whoever makes it again, who is told how it was: it is given to it once, as to any copy.
            if ((v.mine && !c.owed) || !v.vehicle.IsValid() || !c.known) continue;
            c.seenMs = now;
            c.mine = false;
            if (v.tough) { c.act.flags &= ~kCarFire; c.act.tank = 255; }
            if (!extras_) c.act.flags &= ~kCarExtras;
            if (!fuel_) c.act.fuel = game::kNoFuel;
            if (!papers_) { c.act.flags &= ~kCarLock; std::memset(c.act.plate, 0, sizeof(c.act.plate)); }
            if (!craft_) c.act.flags &= ~kCarGearUp;
            const bool first = c.vehicle != v.vehicle || !c.applied;
            if (first) { c.vehicle = v.vehicle; c.shown = VehicleAct{}; c.shown.flags = 0; c.held = false; c.sinceMs = now; c.wreckMs = 0; c.wrecks = 0; }
            if (v.given && papers_) KeepPapers(base, now, v, c);
            Apply(base, now, v.vehicle, c, first, std::find(handsOff.begin(), handsOff.end(), v.vehicle) != handsOff.end(), blownNear);
            c.applied = true;
            c.owed = v.mine && papers_ && now - c.sinceMs < kOwedMs && !HasPlate(base, v.vehicle, c.act);
            if (c.owed) c.slowMs = (std::min)(c.slowMs, now + 500);
            if ((c.act.flags & (kCarLights | kCarHighBeam)) != 0) lit.push_back(v.netId);
        }
    }

    /// What the copies should be playing.
    void Heard(const std::vector<CarView>& cars, std::vector<Radios::One>& out) const {
        for (const CarView& v : cars) {
            const auto it = cars_.find(v.netId);
            if (it != cars_.end() && !v.mine && it->second.known && it->second.act.radio.station != 0 && (it->second.act.flags & kCarWreck) == 0) out.push_back({v.netId, v.vehicle, it->second.act.radio});
        }
    }

    /// Takes away what only makes sense in a copy.
    void LetGo(uintptr_t base) { for (auto& kv : cars_) if (kv.second.vehicle.IsValid() && abi::DoesEntityExist(base, kv.second.vehicle)) Release(base, kv.second); }
    void Clear() { cars_.clear(); }
    /// It has just been made whole: everything has to be given to it again.
    void Again(uint32_t netId) { const auto it = cars_.find(netId); if (it != cars_.end()) it->second.applied = false; }
    size_t Known() const { return cars_.size(); }
    /// Something worth writing in the log, once. Empty when there is nothing.
    std::string TakeNote() { return std::exchange(note_, {}); }
    bool WreckForOwner(uint32_t netId) const { const auto it = cars_.find(netId); return it != cars_.end() && it->second.known && (it->second.act.flags & kCarWreck) != 0; }

private:
    struct Car {
        VehicleAct act, shown;
        bool told = false, mine = false, known = false, applied = false, held = false;
        bool owed = false;  // the last news of it has not been given to it yet
        NativeHandle vehicle{};
        uint64_t seenMs = 0, lookMs = 0, doorsMs = 0, sinceMs = 0, lightsMs = 0, wreckMs = 0;
        int wrecks = 0;
        uint64_t plateMs = 0, slowMs = 0, lockMs = 0;
        int plates = 0, gears = 0;
        uint64_t gearMs = 0;
        game::Plate plate{};
        game::GivenCar given;
        int forgotten = 0;
    };

    static void Release(uintptr_t base, Car& c) {
        if (!c.applied) return;
        c.applied = false;
        if ((c.shown.flags & kCarSirenAudio) == 0) game::SetSirenMuted(base, c.vehicle, false);
        if (c.held) FreeLights(base, c.vehicle);
        c.held = false;
    }

    static uint8_t Share(float v, float whole) { return static_cast<uint8_t>((std::max)(0.0f, (std::min)(255.0f, v / whole * 255.0f + 0.5f))); }

    static VehicleAct Read(uintptr_t base, NativeHandle h, bool night, bool driven, bool extras) {
        VehicleAct a;
        if (abi::IsEntityDead(base, h)) a.flags |= kCarWreck;
        if (game::IsEntityOnFire(base, h)) a.flags |= kCarFire;
        const bool both = game::VehicleMark(base, h, game::kMarkHazard);
        if (both || game::VehicleMark(base, h, game::kMarkLeft)) a.flags |= kCarLeft;
        if (both || game::VehicleMark(base, h, game::kMarkRight)) a.flags |= kCarRight;
        if (!driven && game::VehicleMark(base, h, game::kMarkHighBeam)) a.flags |= kCarHighBeam;
        if (!driven && (game::VehicleMark(base, h, game::kMarkLow) || (night && abi::GetIsVehicleEngineRunning(base, h)))) a.flags |= kCarLights;
        if (abi::IsVehicleSirenOn(base, h) && game::IsSirenAudioOn(base, h)) a.flags |= kCarSirenAudio;
        if (game::IsVehicleAlarmActivated(base, h)) a.flags |= kCarAlarm;
        if (extras) {
            if (game::VehicleMark(base, h, game::kMarkCabin)) a.flags |= kCarCabin;
            if (game::IsVehicleSearchlightOn(base, h)) a.flags |= kCarSearchlight;
            a.flags |= static_cast<uint32_t>(game::SirenPattern(base, h)) << 12 & kCarPattern;
            a.flags |= static_cast<uint32_t>((std::max)(0, game::WindowsDown(base, h))) << 16 & kCarRolled;
        }
        const int32_t roof = game::GetRoofState(base, h);
        if (roof == 1 || roof == 2) a.flags |= kCarRoofDown;
        for (int i = 0; i < kDoors; ++i) a.doors[i] = Share(game::GetVehicleDoorAngle(base, h, i), 1.0f);
        for (int i = 0; i < kWindows; ++i) if (!abi::IsVehicleWindowIntact(base, h, i)) a.windows = static_cast<uint16_t>(a.windows | 1u << i);
        a.dirt = Share(game::GetVehicleDirt(base, h), 1.0f);
        a.tank = Share(game::GetPetrolTankHealth(base, h), 1.0f);
        return a;
    }

    template <class Blown> static void Apply(uintptr_t base, uint64_t now, NativeHandle h, Car& c, bool first, bool handsOff, Blown blownNear) {
        const VehicleAct& want = c.act;
        VehicleAct& shown = c.shown;
        const uint32_t changed = first ? ~0u : want.flags ^ shown.flags;
        const auto on = [&](uint32_t f) { return (want.flags & f) != 0; };

        // It is tried again when it stays in one piece: something may have been protecting it.
        if (on(kCarWreck) && !abi::IsEntityDead(base, h) && c.wrecks < 4 && (c.wrecks == 0 || now - c.wreckMs > 1200)) {
            const abi::Vec3 at = abi::GetEntityCoords(base, h, true);
            abi::SetEntityInvincible(base, h, false);
            const bool quiet = blownNear(at, h) || first || c.wrecks > 0;
            c.wreckMs = now;
            ++c.wrecks;
            game::ExplodeVehicle(base, h, quiet, NativeHandle{});
        } else if ((changed & kCarWreck) != 0 && !on(kCarWreck) && !first) {
            abi::SetVehicleFixed(base, h);
            c.wrecks = 0;
        }
        if (on(kCarWreck)) { shown = want; return; }
        if ((changed & (kCarLeft | kCarRight)) != 0 && !(first && !on(kCarLeft | kCarRight))) {
            abi::SetVehicleIndicatorLights(base, h, true, on(kCarLeft));
            abi::SetVehicleIndicatorLights(base, h, false, on(kCarRight));
        }
        // The game lowers the lights of a car without a driver of its own, so they are given again now and then.
        if (((changed & (kCarLights | kCarHighBeam)) != 0 && !(first && !on(kCarLights | kCarHighBeam))) || (on(kCarLights | kCarHighBeam) && now - c.lightsMs > 2000)) {
            c.lightsMs = now;
            ShowLights(base, h, on(kCarLights), on(kCarHighBeam), true);
            c.held = true;
        } else if (on(kCarHighBeam) && !game::VehicleMark(base, h, game::kMarkHighBeam)) {
            abi::SetVehicleFullbeam(base, h, true);  // the game chooses again about once a second
        }
        ApplyExtras(base, h, want.flags, changed, first);
        ApplyPapers(base, now, h, c, first);
        ApplyGear(base, now, h, c, first, (changed & kCarGearUp) != 0);
        if ((changed & kCarSirenAudio) != 0) game::SetSirenMuted(base, h, !on(kCarSirenAudio));
        if ((changed & kCarAlarm) != 0 && !(first && !on(kCarAlarm))) {
            game::SetVehicleAlarm(base, h, on(kCarAlarm));
            if (on(kCarAlarm)) game::StartVehicleAlarm(base, h);
        }
        if ((changed & kCarRoofDown) != 0 && !(first && !on(kCarRoofDown))) {
            if (on(kCarRoofDown)) game::LowerRoof(base, h, first);
            else game::RaiseRoof(base, h, first);
        }
        if ((changed & kCarFire) != 0) {
            if (on(kCarFire)) game::StartEntityFire(base, h, 1.0f, -1, 0);
            else if (!first) game::StopEntityFire(base, h, false, false);
        }
        if (first || std::abs(want.dirt - shown.dirt) > 12) game::SetVehicleDirt(base, h, want.dirt / 255.0f);
        if ((first && want.tank != 255) || std::abs(want.tank - shown.tank) > 12) game::SetPetrolTankHealth(base, h, (std::max)(carhealth::kLeastTankOfCopy, want.tank / 255.0f));
        for (int i = 0; i < kWindows; ++i) {
            const uint16_t bit = static_cast<uint16_t>(1u << i);
            if ((want.windows & bit) == 0 || (!first && (shown.windows & bit) != 0) || !abi::IsVehicleWindowIntact(base, h, i)) continue;
            // In a car that was broken long ago the glass is simply not there.
            if (now - c.sinceMs < 5000) game::RemoveVehicleWindow(base, h, i);
            else abi::SmashVehicleWindow(base, h, i);
        }
        const uint8_t doors[kDoors] = {shown.doors[0], shown.doors[1], shown.doors[2], shown.doors[3], shown.doors[4], shown.doors[5]};
        const uint32_t lock = shown.flags & kCarLock;  // ApplyPapers says when it is done
        shown = want;
        shown.flags = (want.flags & ~kCarLock) | lock;
        if (handsOff || (!first && now - c.doorsMs < kDoorsMs && std::memcmp(doors, want.doors, sizeof(doors)) == 0)) {
            std::memcpy(shown.doors, doors, sizeof(doors));
            return;
        }
        c.doorsMs = now;
        for (int i = 0; i < kDoors; ++i) {
            const bool open = want.doors[i] > 25, isOpen = game::GetVehicleDoorAngle(base, h, i) > 0.1f;
            if (open && !isOpen) abi::SetVehicleDoorOpen(base, h, i, false, first);
            else if (!open && isOpen) game::SetVehicleDoorShut(base, h, i, first);
        }
    }

    /// Of the vehicle that is moved here. Its plate hardly ever changes, so it is not read every time.
    void ReadPapers(uintptr_t base, uint64_t now, const CarView& v, Car& c, VehicleAct& a) {
        if (fuel_) {
            const float share = game::Fuel(base, v.vehicle);
            a.fuel = share < 0 ? game::kNoFuel : static_cast<uint8_t>(share * 254.0f + 0.5f);
        }
        if (!papers_) return;
        const int32_t lock = game::GetVehicleDoorLockStatus(base, v.vehicle);
        if (lock > game::kDoorsOpen && lock <= 15) a.flags |= static_cast<uint32_t>(lock) << 20;
        const bool first = !c.mine || c.vehicle != v.vehicle;
        if (first || now >= c.plateMs) {
            c.plateMs = now + (first ? 1000 : 2000) + v.netId % 300;
            c.plate = game::ReadPlate(base, v.vehicle);
        }
        std::memcpy(a.plate, c.plate.data(), sizeof(a.plate));
        if (v.given) KeepPapers(base, now, v, c);
    }

    void KeepPapers(uintptr_t base, uint64_t now, const CarView& v, Car& c) {
        if (!c.given.Look(base, now, v.vehicle, v.driven) || ++c.forgotten > 1 || !note_.empty()) return;
        char text[128];
        std::snprintf(text, sizeof(text), "vehicle 0x%08X: the game forgot whose it is, %llu ms after it was there. It is kept", v.netId, static_cast<unsigned long long>(c.given.AgeMs(now)));
        note_ = text;
    }

    static bool HasPlate(uintptr_t base, NativeHandle h, const VehicleAct& want) {
        game::Plate plate{};
        std::memcpy(plate.data(), want.plate, sizeof(want.plate));
        return !game::Written(plate) || game::ReadPlate(base, h) == plate;
    }

    static void ApplyPapers(uintptr_t base, uint64_t now, NativeHandle h, Car& c, bool first) {
        const VehicleAct& want = c.act;
        VehicleAct& shown = c.shown;
        if (first) { c.plates = 0; c.slowMs = now + kSlowMs; c.lockMs = 0; }
        // The engine of a copy burns too, and the game may give it another plate when it paints it again.
        const bool again = now >= c.slowMs;
        if (again) c.slowMs = now + kSlowMs;
        if (want.fuel != game::kNoFuel && (first || want.fuel != shown.fuel || (again && std::fabs(game::Fuel(base, h) * 254.0f - want.fuel) > 5.0f))) game::SetFuel(base, h, want.fuel / 254.0f);
        game::Plate plate{};
        std::memcpy(plate.data(), want.plate, sizeof(want.plate));
        if (game::Written(plate)) {
            if (std::memcmp(want.plate, shown.plate, sizeof(want.plate)) != 0) c.plates = 0;
            if ((first || again || c.plates == 0) && c.plates < kPlateTries && game::ReadPlate(base, h) != plate) { ++c.plates; game::WritePlate(base, h, plate); }
            else if (c.plates == 0) c.plates = 1;
        }
        if (((want.flags ^ shown.flags) & kCarLock) == 0 || now < c.lockMs) return;
        c.lockMs = now + 500;
        const int32_t lock = static_cast<int32_t>((want.flags & kCarLock) >> 20);
        if (game::LockDoors(base, h, (std::max)(lock, game::kDoorsOpen))) shown.flags = (shown.flags & ~kCarLock) | (want.flags & kCarLock);
    }

    /// It takes some seconds to move, and a vehicle that has none, or has it broken, is not told for ever.
    static void ApplyGear(uintptr_t base, uint64_t now, NativeHandle h, Car& c, bool first, bool changed) {
        if (changed) { c.gears = 0; c.gearMs = 0; }
        if (c.gears >= kGearTries || now < c.gearMs) return;
        c.gearMs = now + 3000;
        const bool up = (c.act.flags & kCarGearUp) != 0;
        const int32_t state = game::GetLandingGearState(base, h);
        if (state < craft::kGearBroken && craft::GearUp(state) != up) { ++c.gears; game::ControlLandingGear(base, h, craft::GearOrder(up, first)); }
    }

    static void ApplyExtras(uintptr_t base, NativeHandle h, uint32_t want, uint32_t changed, bool first) {
        // What was just made has them all off and shut.
        const auto turn = [&](uint32_t f) { return (changed & f) != 0 && !(first && (want & f) == 0); };
        if (turn(kCarCabin)) game::SetVehicleInteriorlight(base, h, (want & kCarCabin) != 0);
        if (turn(kCarSearchlight)) game::SetVehicleSearchlight(base, h, (want & kCarSearchlight) != 0, (want & kCarSearchlight) != 0);
        // The siren itself goes with the pose: this is only which of its ways, once it is on.
        const int pattern = static_cast<int>((want & kCarPattern) >> 12);
        if (pattern >= 1 && pattern <= game::kPatterns && abi::IsVehicleSirenOn(base, h) && game::SirenPattern(base, h) != pattern) game::SetVehicleSirenPattern(base, h, pattern);
        for (int i = 0; i < game::kRolling; ++i) {
            const uint32_t f = 1u << (16 + i);
            if (!turn(f) || !abi::IsVehicleWindowIntact(base, h, i)) continue;
            if ((want & f) != 0) game::RollDownWindow(base, h, i);
            else game::RollUpWindow(base, h, i);
        }
    }

    std::map<uint32_t, Car> cars_;
    std::string note_;
    bool extras_ = true, fuel_ = true, papers_ = true, craft_ = true, radio_ = true;
    int64_t clock_ = 0;
};

/// Vehicles that have just been destroyed. The explosion of a copy that its owner still has in one piece is not told to anybody.
class NewWrecks {
public:
    static constexpr uint64_t kNewMs = 1500;

    void Look(uintptr_t base, uint64_t now, const std::vector<CarView>& cars) {
        for (const CarView& c : cars) {
            if (!c.vehicle.IsValid() || !abi::IsEntityDead(base, c.vehicle)) { since_.erase(c.netId); continue; }
            since_.emplace(c.netId, One{now, now}).first->second.seenMs = now;
        }
        for (auto it = since_.begin(); it != since_.end();) it = now - it->second.seenMs > 5000 ? since_.erase(it) : std::next(it);
    }

    /// @param known whether its owner also has it destroyed
    template <class Known> bool OnlyHere(uintptr_t base, uint64_t now, const std::vector<CarView>& cars, const abi::Vec3& at, Known known) const {
        bool copy = false;
        for (const CarView& c : cars) {
            const auto it = since_.find(c.netId);
            if (it == since_.end() || now - it->second.sinceMs > kNewMs) continue;
            const abi::Vec3 p = abi::GetEntityCoords(base, c.vehicle, true);
            if (Apart(p, at.x, at.y, at.z) >= 5.0) continue;
            if (c.mine) return false;  // that one is the real one
            copy = copy || !known(c.netId);
        }
        return copy;
    }
    void Clear() { since_.clear(); }

private:
    struct One { uint64_t sinceMs = 0, seenMs = 0; };
    std::map<uint32_t, One> since_;
};

}  // namespace scarlett::live
