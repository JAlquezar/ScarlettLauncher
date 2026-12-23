// SPDX-License-Identifier: Apache-2.0
// The copies are only to be seen. What one of them does here to this player, or to what this game simulates, does not count:
// the game that simulates whoever attacks decides the damage, and tells it with a message.
#pragma once

#include "LiveCars.h"
#include "LiveNpc.h"

#include <map>
#include <set>

namespace scarlett::live {

/// Whether a copy, of a player or of a character, hurt this entity since its mark was cleaned.
inline bool HurtByCopy(uintptr_t base, NativeHandle what, const std::vector<PeerView>& peers, const std::vector<NpcView>& npcs, NativeHandle except = NativeHandle{}) {
    for (const PeerView& p : peers) if (p.ped.IsValid() && p.ped != except && abi::HasEntityBeenDamagedByEntity(base, what, p.ped, true, true)) return true;
    for (const NpcView& n : npcs) if (!n.mine && n.ped.IsValid() && n.ped != except && abi::HasEntityBeenDamagedByEntity(base, what, n.ped, true, true)) return true;
    return false;
}

/// This player.
class Guard {
public:
    void Check(uintptr_t base, uint64_t now, NativeHandle ped, const std::vector<PeerView>& peers, const std::vector<NpcView>& npcs) {
        const int health = abi::GetEntityHealth(base, ped), armour = abi::GetPedArmour(base, ped);
        if (ped != ped_ || health_ <= 0) return;
        if (health >= health_ && armour >= armour_) {
            // A hit that took nothing also leaves its mark, and the next fall would seem to be its fault.
            if (now - cleanMs_ < 250) return;
            cleanMs_ = now;
            if (HurtByCopy(base, ped, peers, npcs)) abi::ClearEntityLastDamageEntity(base, ped);
            return;
        }
        if (!HurtByCopy(base, ped, peers, npcs)) return;
        if (health <= 0) abi::ResurrectPed(base, ped);
        abi::SetEntityHealth(base, ped, health_);
        if (armour < armour_) abi::SetPedArmour(base, ped, static_cast<float>(armour_));
        abi::ClearEntityLastDamageEntity(base, ped);
        ++undone;
    }
    void Settle(uintptr_t base, NativeHandle ped, bool forget = false) {
        ped_ = ped;
        health_ = abi::GetEntityHealth(base, ped);
        armour_ = abi::GetPedArmour(base, ped);
        if (forget) abi::ClearEntityLastDamageEntity(base, ped);
    }
    void Forget() { ped_ = NativeHandle{}; health_ = 0; }
    uint32_t undone = 0;

private:
    NativeHandle ped_{};
    int health_ = 0, armour_ = 0;
    uint64_t cleanMs_ = 0;
};

/// The characters and vehicles of this game. Otherwise a blow would count twice: the one that its player tells, and the one that
/// the copy gives here.
class Shelter {
public:
    /// @param told what was hurt by a message since the last time
    void Step(uintptr_t base, uint64_t now, NativeHandle ped, NativeHandle vehicle, const std::vector<PeerView>& peers, const std::vector<NpcView>& npcs, const std::vector<CarView>& cars, const std::set<uint32_t>& told) {
        if (peers.empty()) { was_.clear(); return; }
        for (const NpcView& n : npcs) if (n.mine) One(base, now, n.netId, n.ped, false, ped, vehicle, peers, npcs, told);
        for (const CarView& c : cars) if (c.mine) One(base, now, c.netId, c.vehicle, true, ped, vehicle, peers, npcs, told);
        for (auto it = was_.begin(); it != was_.end();) it = it->second.seenMs != now ? was_.erase(it) : std::next(it);
    }
    void Clear() { was_.clear(); }
    uint32_t undone = 0;

private:
    struct Was { NativeHandle what{}; int health = 0; float body = 0, engine = 0; uint64_t seenMs = 0; };

    void One(uintptr_t base, uint64_t now, uint32_t id, NativeHandle what, bool car, NativeHandle ped, NativeHandle vehicle, const std::vector<PeerView>& peers, const std::vector<NpcView>& npcs, const std::set<uint32_t>& told) {
        Was is{what, abi::GetEntityHealth(base, what), 0, 0, now};
        if (car) { is.body = scarlett::carhealth::Body(base, what); is.engine = scarlett::carhealth::Engine(base, what); }
        Was& was = was_[id];
        const bool known = was.what == what;
        if (known && told.count(id) != 0) {
            abi::ClearEntityLastDamageEntity(base, what);
        } else if (known && is.health > 0 && (is.health < was.health || is.body < was.body || is.engine < was.engine) && HurtByCopy(base, what, peers, npcs)) {
            const bool alsoHere = abi::HasEntityBeenDamagedByEntity(base, what, ped, true, true) ||
                (vehicle.IsValid() && vehicle != what && abi::HasEntityBeenDamagedByEntity(base, what, vehicle, true, true));
            if (!alsoHere) {
                if (is.health < was.health) abi::SetEntityHealth(base, what, was.health);
                if (is.body < was.body) scarlett::carhealth::SetBody(base, what, was.body);
                if (is.engine < was.engine) scarlett::carhealth::SetEngine(base, what, was.engine);
                was.seenMs = now;
                ++undone;
                abi::ClearEntityLastDamageEntity(base, what);
                return;
            }
            abi::ClearEntityLastDamageEntity(base, what);
        }
        was = is;
    }

    std::map<uint32_t, Was> was_;
};

}  // namespace scarlett::live
