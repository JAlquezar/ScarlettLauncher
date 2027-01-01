// SPDX-License-Identifier: Apache-2.0
// Fights of the characters. The game that simulates one says at whom it aims, when it fires and which blow it gives; the others
// make their copy do the same, only to be seen. The damage is decided where the character is simulated.
#pragma once

#include "LiveBody.h"

#include <map>

namespace scarlett::live {

/// A registered character, as this game has it.
struct NpcView {
    uint32_t netId = 0;
    NativeHandle ped{};
    std::string owner;
    bool mine = false, alive = false;
    double x = 0, y = 0, z = 0, vx = 0, vy = 0;
};

class NpcFights {
public:
    static constexpr uint64_t kLookMs = 250, kTellMs = 200, kSilenceMs = 1500;

    struct Weapon { NativeHandle ped{}; uint32_t weapon = 0; };

    // ---- What is ours

    /// @param people everybody that a character can fight with: this player with an empty name, and the copies of the others.
    void Sample(uintptr_t base, uint64_t now, const std::vector<NpcView>& npcs, const std::vector<PeerView>& people, std::vector<NpcAct>& out) {
        for (const NpcView& n : npcs) {
            if (!n.mine || !n.ped.IsValid()) continue;
            Own& o = own_[n.netId];
            o.seenMs = now;
            if (now >= o.lookMs) {
                o.lookMs = now + kLookMs + n.netId % 40;  // not all in the same frame
                FindTarget(base, n, people, o);
            }
            NpcAct a = o.act;
            a.netId = n.netId;
            a.flags = 0;
            a.targetPlayer.clear();
            if (o.fighting) {
                if (abi::IsPedShooting(base, n.ped)) {
                    if (now - o.shotMs >= 60) { ++a.shots; o.shotMs = now; }
                    o.firedMs = now;
                }
                const game::Melee m = game::MeleeNow(base, n.ped);
                const uint32_t blow = m.taken ? 0u : m.action;
                if (blow != 0 && blow != o.blow) { ++a.strikes; a.strike = blow; a.strikeSet = 0; }
                if (blow != 0 && m.plays) a.strikeSet = m.set;
                o.blow = blow;
                if (now >= o.weaponMs) { o.weaponMs = now + 500; a.weapon = abi::GetCurrentPedWeapon(base, n.ped); }
                const bool gun = Armed(a.weapon);
                if (gun) a.flags |= kNpcAiming;
                if (gun && o.firedMs != 0 && now - o.firedMs < 350) a.flags |= kNpcFiring;
                if (blow != 0) a.flags |= kNpcStrike;
                if (gun && game::IsPedReloading(base, n.ped)) a.flags |= kNpcReload;
                a.targetPlayer = o.target;
                if (abi::DoesEntityExist(base, o.targetPed)) {
                    const abi::Vec3 at = abi::GetEntityCoords(base, o.targetPed, true);
                    a.aimX = at.x; a.aimY = at.y; a.aimZ = at.z + 0.3;
                }
            }
            const bool changed = a.flags != o.act.flags || a.shots != o.act.shots || a.strikes != o.act.strikes || a.strikeSet != o.act.strikeSet || a.weapon != o.act.weapon || a.targetPlayer != o.act.targetPlayer;
            if (changed) o.repeats = 0;
            const uint32_t seq = o.act.seq;
            o.act = a;
            o.act.seq = seq;
            const bool quiet = a.flags == 0;
            if (quiet && o.repeats >= 3) continue;  // everybody already knows that it stopped
            if (now - o.sentMs < (o.repeats < 2 ? 60u : kTellMs)) continue;
            ++o.repeats;
            o.sentMs = now;
            o.act.seq = o.act.seq == 0 ? FirstSeq(now) : o.act.seq + 1;
            if (o.act.seq == 0) o.act.seq = 1;
            out.push_back(o.act);
        }
        Forget(own_, now);
    }

    /// Characters of ours that hurt the copy of a player. Its health goes back: the real one is in the other computer.
    void Wounds(uintptr_t base, uint64_t now, const std::vector<NpcView>& npcs, const std::vector<PeerView>& people, NativeHandle localPed, std::vector<NpcHit>& out) {
        for (const PeerView& p : people) {
            if (p.id.empty()) continue;
            Health& h = health_[p.id];
            if (!p.alive || !p.ped.IsValid()) { h = Health{}; continue; }
            const int health = abi::GetEntityHealth(base, p.ped);
            const bool same = h.ped == p.ped && h.value > 0;
            if (same && health < h.value) {
                const NpcView* by = nullptr;
                for (const NpcView& n : npcs)
                    if (n.mine && n.ped.IsValid() && abi::HasEntityBeenDamagedByEntity(base, p.ped, n.ped, true, true)) { by = &n; break; }
                // What another copy did is told by its own game. Here it would pass for a hit of this player.
                bool copy = false;
                for (const NpcView& n : npcs) copy = copy || (by == nullptr && !n.mine && n.ped.IsValid() && abi::HasEntityBeenDamagedByEntity(base, p.ped, n.ped, true, true));
                for (const PeerView& q : people) copy = copy || (by == nullptr && !q.id.empty() && q.ped != p.ped && q.ped.IsValid() && abi::HasEntityBeenDamagedByEntity(base, p.ped, q.ped, true, true));
                if ((by != nullptr || copy) && !abi::HasEntityBeenDamagedByEntity(base, p.ped, localPed, true, true)) {
                    if (by != nullptr) {
                        NpcHit hit;
                        hit.netId = by->netId;
                        hit.victim = p.id;
                        hit.weapon = own_[by->netId].act.weapon;
                        hit.amount = static_cast<uint16_t>((std::min)(200, h.value - health));
                        out.push_back(hit);
                    }
                    if (health <= 0) abi::ResurrectPed(base, p.ped);
                    abi::SetEntityHealth(base, p.ped, h.value);
                    abi::ClearEntityLastDamageEntity(base, p.ped);
                    continue;
                }
            }
            h.ped = p.ped;
            h.value = health;
        }
        (void)now;
    }

    // ---- Copies

    void Tell(const NpcAct& a, uint64_t now) {
        Copy& c = copies_[a.netId];
        const bool first = c.news.At() == 0 || now - c.news.At() > 5000;
        if (!c.news.Accept(a.seq, now)) return;
        c.strikes += c.countStrikes.Take(a.strikes, first);
        c.shots += c.countShots.Take(a.shots, first);
        if ((a.flags & kNpcReload) != 0 && (c.act.flags & kNpcReload) == 0) c.reload = true;
        c.act = a;
    }

    /// @param posed the ones that have the posture of their character: a blow is already in it
    /// @param busy characters that must not get walking orders for a moment
    void Play(uintptr_t base, uint64_t now, const std::vector<NpcView>& npcs, const std::vector<PeerView>& people, const std::vector<uint32_t>& posed, std::vector<uint32_t>& busy) {
        wanted_.clear();
        for (const NpcView& n : npcs) {
            const auto it = copies_.find(n.netId);
            if (it == copies_.end() || !n.ped.IsValid()) continue;
            Copy& c = it->second;
            if (n.owner != c.owner) { if (!c.owner.empty()) c.news.Another(); c.owner = n.owner; }
            if (c.ped != n.ped) { c.ped = n.ped; c.playing = false; c.gun.Forget(); c.blow.Stop(); }
            // It is ours now, and it would stay aiming where it was told.
            if (n.mine && n.alive && c.playing) abi::ClearPedTasks(base, n.ped, false);
            if (n.mine || !n.alive) { c.playing = false; c.gun.Forget(); c.blow.Stop(); continue; }
            if (std::find(posed.begin(), posed.end(), n.netId) != posed.end()) { c.strikes = 0; if (c.blow.On()) c.blow.Stop(); }
            const bool fights = now - c.news.At() < kSilenceMs && c.act.flags != 0;
            if (!fights && !c.blow.On()) {
                c.strikes = c.shots = 0;
                if (c.playing) { abi::ClearPedTasks(base, n.ped, false); c.playing = false; c.gun.Forget(); }
                continue;
            }
            busy.push_back(n.netId);
            const PeerView* target = nullptr;
            for (const PeerView& p : people) if (p.id == c.act.targetPlayer) target = &p;
            const NativeHandle victim = target != nullptr ? target->ped : NativeHandle{};
            Fight(base, now, n, c, victim);
            // A real rocket would explode here too. The good one is in the game of its owner.
            const NativeHandle own = game::GetProjectileOfPed(base, n.ped);
            if (own.IsValid()) { alignas(16) NativeHandle gone = own; game::DeleteObject(base, &gone); }
        }
        Forget(copies_, now);
    }

    /// Weapons that the copies need and do not have. Giving one needs the script that knows the type of the task.
    std::vector<Weapon> Wanted() const { return wanted_; }
    bool WantsWeapons() const { return !wanted_.empty(); }
    void Given(NativeHandle ped, uint64_t now) { for (auto& kv : copies_) if (kv.second.ped == ped) kv.second.giveMs = now + 1500; }

    /// The copies stop fighting: nobody will say how it goes on.
    void LetGo(uintptr_t base) {
        for (auto& kv : copies_) {
            Copy& c = kv.second;
            if (c.playing && c.ped.IsValid() && abi::DoesEntityExist(base, c.ped)) abi::ClearPedTasks(base, c.ped, false);
            c.playing = false;
        }
    }
    void Clear() { own_.clear(); copies_.clear(); health_.clear(); wanted_.clear(); }
    size_t Fighting() const { size_t n = 0; for (const auto& kv : own_) n += kv.second.fighting ? 1u : 0u; return n; }
    size_t Playing() const { size_t n = 0; for (const auto& kv : copies_) n += kv.second.playing ? 1u : 0u; return n; }

private:
    struct Own {
        uint64_t seenMs = 0, lookMs = 0, sentMs = 0, shotMs = 0, firedMs = 0, weaponMs = 0;
        bool fighting = false;
        std::string target;
        NativeHandle targetPed{};
        uint32_t blow = 0;
        int repeats = 3;
        NpcAct act;
    };
    struct Copy {
        uint64_t seenMs = 0, orderMs = 0, giveMs = 0, reloadMs = 0;
        std::string owner;
        NpcAct act;
        Freshness news;
        Counter countShots, countStrikes;
        int shots = 0, strikes = 0;
        bool reload = false, playing = false, firing = false, moving = false;
        NativeHandle ped{};
        double aimX = 0, aimY = 0, aimZ = 0;
        Blow blow;
        SeatGun gun;
    };
    struct Health { NativeHandle ped{}; int value = 0; };

    template <class T> static void Forget(std::map<uint32_t, T>& all, uint64_t now) {
        for (auto it = all.begin(); it != all.end();) {
            if constexpr (std::is_same_v<T, Copy>) it = now - it->second.news.At() > 30000 ? all.erase(it) : std::next(it);
            else it = now - it->second.seenMs > 30000 ? all.erase(it) : std::next(it);
        }
    }

    static void FindTarget(uintptr_t base, const NpcView& n, const std::vector<PeerView>& people, Own& o) {
        const PeerView* best = nullptr;
        double bestMeters = 150.0;
        for (const PeerView& p : people) {
            if (!p.ped.IsValid() || !p.alive) continue;
            const double d = std::hypot(p.x - n.x, p.y - n.y);
            if (d < bestMeters && game::IsPedInCombat(base, n.ped, p.ped)) { best = &p; bestMeters = d; }
        }
        o.fighting = best != nullptr && n.alive;
        if (best == nullptr) return;
        o.target = best->id;
        o.targetPed = best->ped;
    }

    void Fight(uintptr_t base, uint64_t now, const NpcView& n, Copy& c, NativeHandle victim) {
        c.playing = true;
        const NpcAct& a = c.act;
        const bool seated = abi::IsPedInAnyVehicle(base, n.ped);
        double x = a.aimX, y = a.aimY, z = a.aimZ;
        if (victim.IsValid()) { const abi::Vec3 at = abi::GetEntityCoords(base, victim, true); x = at.x; y = at.y; z = at.z + 0.3; }
        if (c.strikes > 0) {
            c.strikes = 0;
            if (victim.IsValid() && !seated) c.blow.Start(a.strike, now);
        }
        if (c.blow.On()) {
            if (a.strike == c.blow.Which()) c.blow.Lend(a.strikeSet);
            c.blow.Step(base, n.ped, victim, now); c.orderMs = 0; return; }
        if (!Armed(a.weapon) || (a.flags & (kNpcAiming | kNpcFiring)) == 0) return;
        if (abi::GetCurrentPedWeapon(base, n.ped) != a.weapon) {
            if (abi::HasPedGotWeapon(base, n.ped, a.weapon)) abi::SetCurrentPedWeapon(base, n.ped, a.weapon, true);
            else if (now >= c.giveMs) wanted_.push_back(Weapon{n.ped, a.weapon});
            return;
        }
        // A single shot between two messages is also seen.
        const bool firing = ((a.flags & kNpcFiring) != 0 || c.shots > 0) && !game::IsWeaponThrowable(base, a.weapon);
        c.shots = 0;
        if (seated) { c.gun.Step(base, n.ped, firing, x, y, z, now); return; }
        c.gun.Forget();
        if (!game::IsWeaponAGun(base, a.weapon)) return;  // the orders to aim are only for guns
        const double speed = std::hypot(n.vx, n.vy);
        if (c.reload) { c.reload = false; if (speed < 0.4) { game::TaskReloadWeapon(base, n.ped); c.reloadMs = now; } }
        if (c.reloadMs != 0) {
            if (now - c.reloadMs < 2500 && (now - c.reloadMs < 300 || game::IsPedReloading(base, n.ped))) return;
            c.reloadMs = 0;
        }
        const bool moving = speed > 0.6;
        const double moved = std::sqrt((x - c.aimX) * (x - c.aimX) + (y - c.aimY) * (y - c.aimY) + (z - c.aimZ) * (z - c.aimZ));
        const uint64_t every = moving ? 550u : firing ? 260u : 3000u;
        const bool same = c.orderMs != 0 && firing == c.firing && moving == c.moving && moved < 2.0;
        if (now - c.orderMs < (same ? every : 120u) && c.orderMs != 0) return;
        const abi::Vec3 aim = At(x, y, z);
        uint64_t again = 0;  // how much sooner than usual it is asked
        if (moving) {
            const double lead = (std::max)(2.0, (std::min)(6.0, speed * 1.5));
            game::WalkAndAim(base, n.ped, At(n.x + n.vx / speed * lead, n.y + n.vy / speed * lead, n.z), aim, speed > 2.4 ? 2.0f : 1.0f, firing, kAnyPattern);
        } else if (firing) {
            if (!game::FireAt(base, n.ped, aim, 350, kAnyPattern)) again = 140;
        } else {
            game::AimAt(base, n.ped, aim);
        }
        c.orderMs = now - again;
        c.firing = firing;
        c.moving = moving;
        c.aimX = x; c.aimY = y; c.aimZ = z;
    }

    std::map<uint32_t, Own> own_;
    std::map<uint32_t, Copy> copies_;
    std::map<std::string, Health> health_;
    std::vector<Weapon> wanted_;
};

}  // namespace scarlett::live
