// SPDX-License-Identifier: Apache-2.0
// Getting into a vehicle and out of it at the same time in every game. Whoever reaches for the door says which vehicle and which seat, and
// the copy gets the same task of the game at once: it walks to the door, opens it and sits down while its player does. Without this the
// others only knew of it once the player was seated, and the copy appeared inside.
#pragma once

#include "LiveBody.h"

namespace scarlett::live {

/// What this player does at the door of a vehicle that everybody has.
class DoorWatch {
public:
    /// @param netOf the number that everybody gives to a vehicle, or 0
    template <class NetOf> void Read(uintptr_t base, NativeHandle me, NativeHandle inside, NetOf netOf, RawAct& r) {
        if (r.dead || r.ragdoll) { sat_ = NativeHandle{}; return; }
        if (!inside.IsValid()) {
            sat_ = NativeHandle{};
            if (!game::IsPedGettingIntoAVehicle(base, me)) return;
            Say(r, Board::In, netOf(abi::GetVehiclePedIsEntering(base, me)), abi::GetSeatPedIsTryingToEnter(base, me));  // the seat means nothing at any other time
            return;
        }
        // Seated, and then no longer seated but still in it: the way out. Before the first time it is the end of the way in.
        if (game::IsPedSittingInAnyVehicle(base, me)) { sat_ = inside; seat_ = abi::GetSeatPedIsUsing(base, me); return; }
        if (sat_ == inside) Say(r, Board::Out, netOf(inside), seat_);
    }

private:
    static void Say(RawAct& r, Board way, uint32_t car, int32_t seat) {
        if (car == 0 || seat < -1 || seat >= kMostSeats) return;
        r.board = way;
        r.boardCar = car;
        r.boardSeat = static_cast<uint8_t>(seat + 1);
    }

    NativeHandle sat_{};
    int32_t seat_ = 0;
};

/// The same on the copy.
class Boarder {
public:
    static constexpr double kNear = 12.0, kStill = 1.0;
    static constexpr uint64_t kTaskMs = 600, kInMs = 10000, kOutMs = 4000;

    /// @param car the vehicle of the act in this game
    /// @returns true while the copy is on its way: nobody moves it, nor puts it in a seat
    bool Step(uintptr_t base, uint64_t now, const PeerView& p, const PlayerAct& a, NativeHandle car) {
        if (!p.ped.IsValid() || !p.alive) { way_ = Board::None; return false; }
        const bool told = a.board != Board::None;
        if (told && (way_ != a.board || net_ != a.boardCar || seat_ != a.boardSeat || ped_ != p.ped)) {
            if (!Begins(base, p, a, car)) { way_ = Board::None; return false; }
            way_ = a.board; net_ = a.boardCar; seat_ = a.boardSeat; ped_ = p.ped; car_ = car;
            sinceMs_ = now;
            over_ = false;
            if (way_ == Board::In) abi::TaskEnterVehicle(base, p.ped, car, static_cast<int32_t>(kInMs), seat_ - 1, 1.0f, 1);
            else game::TaskLeaveVehicle(base, p.ped, car, 0);
            return true;
        }
        if (way_ == Board::None) return false;
        if (ped_ != p.ped || !abi::DoesEntityExist(base, car_)) { way_ = Board::None; return false; }
        const bool goes = !over_ && (way_ == Board::In ? Enters(base, now, p, told) : Leaves(base, now, p, told));
        if (goes) return true;
        if (told) { over_ = true; return false; }  // it is not begun again for the same door
        // Its player thought better of it: so does the copy, before it walks.
        if (way_ == Board::In && !over_ && p.seat < 0 && game::IsPedGettingIntoAVehicle(base, p.ped)) abi::ClearPedTasks(base, p.ped);
        way_ = Board::None;
        return false;
    }

    /// The vehicle whose doors it is using.
    NativeHandle Car() const { return way_ != Board::None && !over_ ? car_ : NativeHandle{}; }

private:
    bool Begins(uintptr_t base, const PeerView& p, const PlayerAct& a, NativeHandle car) const {
        if (!car.IsValid() || !abi::DoesEntityExist(base, car) || Speed(base, car) >= kStill || abi::IsPedRagdoll(base, p.ped)) return false;
        const NativeHandle there = abi::GetPedInVehicleSeat(base, car, a.boardSeat - 1);
        if (a.board == Board::Out) return there == p.ped;
        const abi::Vec3 c = abi::GetEntityCoords(base, car, true), at = abi::GetEntityCoords(base, p.ped, true);
        return !there.IsValid() && !abi::IsPedInAnyVehicle(base, p.ped) && std::hypot(c.x - at.x, c.y - at.y) < kNear && std::fabs(c.z - at.z) < 4.0;
    }
    /// Its player may be seated already: the copy has until the vehicle moves.
    bool Enters(uintptr_t base, uint64_t now, const PeerView& p, bool told) const {
        if (abi::GetPedInVehicleSeat(base, car_, seat_ - 1) == p.ped && game::IsPedSittingInAnyVehicle(base, p.ped)) return told;
        const bool wanted = told || p.seat == seat_;
        return wanted && now - sinceMs_ < kInMs && Speed(base, car_) < kStill && (now - sinceMs_ < kTaskMs || game::IsPedGettingIntoAVehicle(base, p.ped) || abi::IsPedInAnyVehicle(base, p.ped));
    }
    bool Leaves(uintptr_t base, uint64_t now, const PeerView& p, bool told) const {
        return (told || p.seat < 0) && now - sinceMs_ < kOutMs && abi::IsPedInAnyVehicle(base, p.ped);
    }
    static double Speed(uintptr_t base, NativeHandle car) {
        const abi::Vec3 v = abi::GetEntityVelocity(base, car);
        return std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y + static_cast<double>(v.z) * v.z);
    }

    Board way_ = Board::None;
    uint32_t net_ = 0;
    uint8_t seat_ = 0;
    NativeHandle ped_{}, car_{};
    uint64_t sinceMs_ = 0;
    bool over_ = false;
};

}  // namespace scarlett::live
