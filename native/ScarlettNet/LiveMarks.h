// SPDX-License-Identifier: Apache-2.0
// What is seen on the copy of a player besides its movements: water, blood, fire, the torch of its weapon, the building it is in
// and the vehicle it stands on.
#pragma once

#include "LiveBody.h"

namespace scarlett::live {

/// Water, blood, fire, torch and building.
class Marks {
public:
    static constexpr uint64_t kReadMs = 100, kLookMs = 250, kWetAgainMs = 5000, kDryMs = 3000, kFlamesMs = 1500, kRoomMs = 1000;
    static constexpr int kWetStep = 20, kRoomTries = 4;
    static constexpr uint32_t kBloodPack = 0xFA2CAD42u;

    /// None of this changes from one frame to the next.
    void Read(uintptr_t base, uint64_t now, NativeHandle me, RawAct& r) {
        if (now >= readMs_ || me != read_) { readMs_ = now + kReadMs; read_ = me; Look(base, me, r.seated); }
        r.wet = own_.wet; r.bloody = own_.bloody; r.burning = own_.burning; r.torch = own_.torch;
    }

    void Show(uintptr_t base, uint64_t now, const PeerView& p, const PlayerAct& a) {
        if (p.ped != body_) { Forget(); body_ = p.ped; }
        if (now < marksMs_) return;
        marksMs_ = now + kLookMs;
        const auto on = [&](uint16_t f) { return (a.flags & f) != 0; };
        const int is = static_cast<int>((std::max)(0.0f, (std::min)(1.0f, game::GetPedWetness(base, p.ped))) * 255.0f);
        if (std::abs(is - a.wet) > kWetStep && (std::abs(wet_ - a.wet) > kWetStep || now - wetMs_ > kWetAgainMs)) {
            wet_ = a.wet;
            wetMs_ = now;
            if (a.wet < kWetStep) game::ClearPedWetness(base, p.ped);
            else game::SetPedWetness(base, p.ped, a.wet / 255.0f);
        }
        if (on(kActBloody)) {
            cleanMs_ = 0;
            if (!blood_ && !game::IsPedBloody(base, p.ped)) game::ApplyPedDamagePack(base, p.ped, kBloodPack, 0.0f, 1.0f);
            blood_ = true;
        } else {
            // What the bullets of this game leave on it is not on its player.
            if (cleanMs_ == 0) cleanMs_ = now;
            if (now - cleanMs_ > kDryMs) { cleanMs_ = now; if (game::IsPedBloody(base, p.ped)) game::ClearPedBloodDamage(base, p.ped); blood_ = false; }
        }
        if (on(kActBurning) != fire_) {
            fire_ = on(kActBurning);
            if (!fire_) game::StopEntityFire(base, p.ped, false, false);
            else if (!game::IsEntityOnFire(base, p.ped)) game::StartEntityFire(base, p.ped, 1.0f, -1, 0);
        }
        // The flames of this game may reach a copy whose player got away from them.
        if (fire_ || !game::IsEntityOnFire(base, p.ped)) flamesMs_ = 0;
        else if (flamesMs_ == 0) flamesMs_ = now;
        else if (now - flamesMs_ > kFlamesMs) { flamesMs_ = 0; game::StopEntityFire(base, p.ped, false, false); }
        if (on(kActTorch) != torch_ && p.seat < 0) {
            const NativeHandle weapon = game::GetCurrentPedWeaponEntity(base, p.ped, 0);
            if (weapon.IsValid()) { torch_ = on(kActTorch); game::SetWeaponFlashlight(base, weapon, torch_); }
        }
    }

    /// A body that was moved into a building goes on belonging to the street, and then it is not drawn.
    void Enter(uintptr_t base, uint64_t now, const PeerView& p, const PlayerAct& a) {
        if (p.ped != body_) { Forget(); body_ = p.ped; }
        if (now < roomMs_) return;
        roomMs_ = now + kLookMs;
        const bool want = (a.flags & kActIndoors) != 0 && p.seat < 0;
        if (want != wanted_) { wanted_ = want; tries_ = 0; apartMs_ = 0; }
        if ((game::GetInteriorFromEntity(base, p.ped) != 0) == want || p.seat >= 0) { apartMs_ = 0; return; }
        if (apartMs_ == 0) apartMs_ = now;
        if (now - apartMs_ < kRoomMs || tries_ >= kRoomTries) return;
        apartMs_ = now;
        ++tries_;
        if (!want) { game::ClearRoomForEntity(base, p.ped); return; }
        const int32_t room = game::GetInteriorAtCoords(base, At(p.x, p.y, p.z));
        if (room != 0 && game::IsValidInterior(base, room) && game::IsInteriorReady(base, room)) game::ForceRoomForEntity(base, p.ped, room);
    }

    void LetGo(uintptr_t base) {
        if (body_.IsValid() && fire_ && abi::DoesEntityExist(base, body_)) game::StopEntityFire(base, body_, false, false);
        Forget();
    }

private:
    void Look(uintptr_t base, NativeHandle me, bool seated) {
        own_.wet = static_cast<uint8_t>((std::max)(0.0f, (std::min)(1.0f, game::GetPedWetness(base, me))) * 255.0f);
        own_.bloody = game::IsPedBloody(base, me);
        own_.burning = game::IsEntityOnFire(base, me);
        const NativeHandle weapon = seated ? NativeHandle{} : game::GetCurrentPedWeaponEntity(base, me, 0);
        own_.torch = weapon.IsValid() && game::IsWeaponFlashlightOn(base, weapon);
    }

    void Forget() { *this = Marks{}; }

    NativeHandle body_{};
    int wet_ = 0, tries_ = 0;
    bool blood_ = false, fire_ = false, torch_ = false, wanted_ = false;
    uint64_t marksMs_ = 0, wetMs_ = 0, cleanMs_ = 0, flamesMs_ = 0, roomMs_ = 0, apartMs_ = 0;
    struct { uint8_t wet = 0; bool bloody = false, burning = false, torch = false; } own_;
    NativeHandle read_{};
    uint64_t readMs_ = 0;
};

/// Somebody that stands on a vehicle goes with it. By its place alone it would always be a bit behind, and it would fall off.
class Rider {
public:
    static constexpr uint64_t kSureMs = 300, kAgainMs = 100, kCheckMs = 500;

    /// @param cars vehicles that everybody has
    void Read(uintptr_t base, uint64_t now, NativeHandle me, const std::vector<std::pair<uint32_t, NativeHandle>>& cars, RawAct& r) {
        uint32_t on = 0;
        NativeHandle under{};
        if (!r.seated && !r.dead && !r.ragdoll && !r.inAir && !r.climbing && !r.ladder && !r.swimming && game::IsPedOnVehicle(base, me, false)) {
            for (const auto& c : cars) {
                const abi::Vec3 at = abi::GetEntityCoords(base, c.second, true);
                if (std::hypot(at.x - r.x, at.y - r.y) > 12.0 || !game::IsPedOnSpecificVehicle(base, me, c.second)) continue;
                on = c.first;
                under = c.second;
                break;
            }
        }
        if (on != candidate_) { candidate_ = on; sinceMs_ = now; }
        if (on == 0 || now - sinceMs_ < kSureMs) return;
        const abi::Vec3 o = game::GetOffsetFromEntity(base, under, At(r.x, r.y, r.z));
        if (!(std::fabs(o.x) < 15.0f && std::fabs(o.y) < 15.0f && std::fabs(o.z) < 8.0f)) return;
        r.ride = on;
        r.rideX = o.x; r.rideY = o.y; r.rideZ = o.z;
        r.rideTurn = r.heading - abi::GetEntityHeading(base, under);
    }

    /// True while it goes on a vehicle: nobody else moves it.
    bool Carry(uintptr_t base, uint64_t now, const PeerView& p, const PlayerAct& a, NativeHandle car) {
        if (p.ped != body_) { body_ = p.ped; car_ = NativeHandle{}; }
        const bool can = a.ride != 0 && a.move == Move::Normal && p.alive && p.seat < 0 && car.IsValid() && abi::DoesEntityExist(base, car);
        if (!can) { LetGo(base); return false; }
        const double moved = std::hypot(std::hypot(a.rideX - x_, a.rideY - y_), a.rideZ - z_), turned = std::fabs(std::remainder(a.rideTurn - turn_, 6.283185307179586));
        bool put = car != car_;
        if (!put && now - checkMs_ >= kCheckMs) { checkMs_ = now; put = !game::IsAttachedToEntity(base, p.ped, car); }
        if (!put && (moved < 0.05 && turned < 0.1)) return true;
        if (!put && now - putMs_ < kAgainMs) return true;
        car_ = car;
        putMs_ = checkMs_ = now;
        x_ = a.rideX; y_ = a.rideY; z_ = a.rideZ; turn_ = a.rideTurn;
        game::AttachEntityToEntity(base, p.ped, car, 0, At(x_, y_, z_), At(0, 0, turn_), false, false, false, true, 2);
        return true;
    }

    void LetGo(uintptr_t base) {
        if (car_.IsValid() && body_.IsValid() && abi::DoesEntityExist(base, body_)) game::DetachEntity(base, body_, true, true);
        car_ = NativeHandle{};
    }

private:
    uint32_t candidate_ = 0;
    NativeHandle body_{}, car_{};
    uint64_t sinceMs_ = 0, putMs_ = 0, checkMs_ = 0;
    double x_ = 0, y_ = 0, z_ = 0, turn_ = 0;
};

}  // namespace scarlett::live
