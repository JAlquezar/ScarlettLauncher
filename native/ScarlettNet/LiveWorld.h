// SPDX-License-Identifier: Apache-2.0
// What happens in the world and is not an entity of the registry: explosions, things in the air and broken objects.
#pragma once

#include "LiveBody.h"

#include <map>
#include <set>

namespace scarlett::live {

/// Explosions. The ones of this game are found and told; the ones of others are shown without hurting anybody, because the
/// damage was already decided in the game where it exploded.
class Blasts {
public:
    /// Two of this game may be close to each other. One of somebody else is looked for in a wider place, or it would be sent back.
    static constexpr double kFindMeters = 250.0, kBoxMeters = 0.5, kShieldMeters = 20.0, kFireMeters = 8.0, kOwnMeters = 2.0, kOtherMeters = 4.0;
    static constexpr uint64_t kLookMs = 50, kQuietLookMs = 150, kMovedMs = 400, kOwnOverMs = 500, kOtherOverMs = 3000, kLandedMs = 400, kRepeatedMs = 700;
    static constexpr float kTypeMeters = 2.0f;
    /// What burns in the engine of a damaged vehicle. For the game it is an explosion that goes on and on and moves with the vehicle.
    /// The other games light it by themselves from the damage, so telling it was a real explosion every few meters.
    static constexpr uint32_t kSmoulder = 57;
    static constexpr double kFastest = 45.0;       // meters a second, of the vehicle that carries one
    static constexpr double kMovesMeters = 0.6;    // from one look to the next
    static constexpr int kTypes = 83, kMaxAsks = 1000, kMaxFound = 10;
    /// Fire and explosions. The one of the explosions is known from tests; the one of the fire comes from the usual order of these bits.
    static constexpr int kProofs = 4 | 2;

    struct Found { uint32_t type = 0; abi::Vec3 at{}; };

    /// @param landed things of this player that were in the air and are not any more
    /// @param flying where the ones that are still in the air are
    /// @param ofCopy whether a copy that broke in this game is there. It stays here: its owner decides whether the real one explodes.
    template <class OfCopy> std::vector<Found> Look(uintptr_t base, uint64_t now, const abi::Vec3& me, const std::vector<NativeHandle>& also, const std::vector<abi::Vec3>& landed, const std::vector<abi::Vec3>& flying, OfCopy ofCopy) {
        std::vector<Found> out;
        for (const abi::Vec3& at : landed) landed_.push_back(Landed{at, now});
        if (now < lookMs_) return out;
        lookMs_ = now + (landed_.empty() && flying.empty() ? every_ : kLookMs);
        landed_.erase(std::remove_if(landed_.begin(), landed_.end(), [&](const Landed& l) { return now - l.atMs > kLandedMs; }), landed_.end());
        every_ = kLookMs;
        if (!game::IsExplosionInSphere(base, -1, me, static_cast<float>(kFindMeters))) return out;
        std::vector<abi::Vec3> fresh;
        bool moving = false;
        for (const abi::Vec3& at : Locate(base, me)) {
            const abi::Vec3 seen = at;
            if (One* known = Touch(at, now, &moving)) {
                if (known->type == kSmoulder) {
                    // What was smoking blows up where its smoke is.
                    if (now - known->askedMs < kQuietLookMs) continue;
                    known->askedMs = now;
                    if (RealTypeAt(base, seen) >= 0) fresh.push_back(seen);
                    continue;
                }
                // A fire lasts long after it began, and the one of somebody else must not burn here either.
                // When a rocket of this player is about to arrive, whatever it hits must feel it.
                const bool mine = std::any_of(flying.begin(), flying.end(), [&](const abi::Vec3& f) { return Apart(f, at.x, at.y, at.z) < 40.0; });
                if (!known->own && !mine && now - known->shieldMs >= 250) { known->shieldMs = now; Shield(base, now, known->at, also, kFireMeters); }
                continue;
            }
            fresh.push_back(at);
        }
        // Finding them asks the game a lot. While everything that burns is known there is no hurry.
        if (fresh.empty() && !moving) every_ = kQuietLookMs;
        for (const abi::Vec3& at : fresh) {
            const bool thrown = std::any_of(landed_.begin(), landed_.end(), [&](const Landed& l) { return Apart(l.at, at.x, at.y, at.z) < kOtherMeters; });
            const uint32_t type = TypeAt(base, at);
            if (!thrown && Moved(at, type, now)) continue;
            if (type == kSmoulder || (!thrown && ofCopy(at))) { Remember(at, now, true, type); ++kept; continue; }
            Tell(now, at, type, out);
        }
        // Something of this player landed where another one was already burning: from outside they look like only one.
        for (auto it = landed_.begin(); it != landed_.end();) {
            const bool told = std::any_of(ones_.begin(), ones_.end(), [&](const One& o) { return o.own && o.type != kSmoulder && o.sinceMs + 100 >= it->atMs && Apart(o.at, it->at.x, it->at.y, it->at.z) < kOtherMeters; });
            const uint32_t type = told ? kPlain : TypeAt(base, it->at);
            const bool burning = !told && type != kSmoulder && std::any_of(ones_.begin(), ones_.end(), [&](const One& o) { return now - o.seenMs < 200 && Apart(o.at, it->at.x, it->at.y, it->at.z) < kOtherMeters; });
            if (burning) Tell(now, it->at, type, out);
            it = told || burning ? landed_.erase(it) : std::next(it);
        }
        return out;
    }

    uint32_t kept = 0;  // explosions of copies that were not told

    /// Returns false when this game already had the same one.
    bool Show(uintptr_t base, uint64_t now, const WorldEvent& e, const abi::Vec3& me, const std::vector<NativeHandle>& also) {
        if (e.what == kSmoulder) return false;
        const abi::Vec3 at = At(e.x, e.y, e.z);
        for (const One& o : ones_) if (o.own && o.type != kSmoulder && now - o.sinceMs < kRepeatedMs && Apart(o.at, e.x, e.y, e.z) < kOtherMeters) return false;
        Remember(at, now, false, e.what);
        if (Apart(me, e.x, e.y, e.z) > 400.0) return false;
        Shield(base, now, at, also, kShieldMeters);
        game::AddExplosion(base, at, e.what < static_cast<uint32_t>(kTypes) ? static_cast<int32_t>(e.what) : static_cast<int32_t>(kPlain), 1.0f, true, false, 1.0f);
        return true;
    }

    /// Something of this game is going to explode as a repetition, like the wreck of a copy.
    void Expect(uintptr_t base, uint64_t now, const abi::Vec3& at, NativeHandle what) {
        Remember(at, now, false, kPlain);
        // The message of its explosion came first, and protected it.
        for (auto it = shields_.begin(); it != shields_.end();) {
            if (it->who != what && !(abi::DoesEntityExist(base, it->who) && abi::GetVehiclePedIsIn(base, it->who) == what)) { ++it; continue; }
            Release(base, *it);
            it = shields_.erase(it);
        }
        Shield(base, now, at, {}, kShieldMeters, what);
    }

    bool Near(const abi::Vec3& at, uint64_t now, double meters, uint64_t ms) const {
        for (const One& o : ones_) if (o.type != kSmoulder && now - o.sinceMs < ms && Apart(o.at, at.x, at.y, at.z) < meters) return true;
        return false;
    }

    /// Every frame: takes the protection away when the explosion is over.
    void Step(uintptr_t base, uint64_t now) {
        for (auto it = shields_.begin(); it != shields_.end();) {
            ++it->frames;
            if (now < it->untilMs || it->frames < 30) { ++it; continue; }
            Release(base, *it);
            it = shields_.erase(it);
        }
        for (auto it = ones_.begin(); it != ones_.end();) it = now - it->seenMs > (it->own ? kOwnOverMs : kOtherOverMs) ? ones_.erase(it) : std::next(it);
    }

    void Clear(uintptr_t base) {
        for (const Shielded& s : shields_) Release(base, s);
        shields_.clear();
        ones_.clear();
        landed_.clear();
    }

private:
    static constexpr uint32_t kPlain = 2;
    struct One { abi::Vec3 at{}; uint64_t sinceMs = 0, seenMs = 0; bool own = false; uint64_t shieldMs = 0; uint32_t type = 0; uint64_t askedMs = 0; };
    struct Landed { abi::Vec3 at{}; uint64_t atMs = 0; };
    struct Shielded { NativeHandle who{}; uint64_t untilMs = 0; int frames = 0, added = 0; };

    void Remember(const abi::Vec3& at, uint64_t now, bool own, uint32_t type) { ones_.push_back(One{at, now, now, own, now, type}); if (ones_.size() > 64) ones_.erase(ones_.begin()); }

    static uint32_t TypeAt(uintptr_t base, const abi::Vec3& at) {
        for (int t = 0; t < kTypes; ++t) if (game::IsExplosionInSphere(base, t, at, kTypeMeters)) return static_cast<uint32_t>(t);
        return kPlain;
    }

    /// Something besides the smoke, or -1. The ones of a car that blows up, 7 and 10, come before it in the list.
    static int RealTypeAt(uintptr_t base, const abi::Vec3& at) {
        for (int t = 0; t < static_cast<int>(kSmoulder); ++t) if (game::IsExplosionInSphere(base, t, at, kTypeMeters)) return t;
        return -1;
    }

    void Tell(uint64_t now, const abi::Vec3& at, uint32_t type, std::vector<Found>& out) {
        Remember(at, now, true, type);
        out.push_back(Found{type, at});
    }

    /// The smoke of a car was close a moment ago, and in this look there is nothing in its place: it goes with a car that moves.
    /// Only the smoke: of any other type it may be the next car of a row that blows up.
    bool Moved(const abi::Vec3& at, uint32_t type, uint64_t now) {
        if (type != kSmoulder) return false;
        for (One& o : ones_) {
            if (o.type != type || o.seenMs == now || now - o.seenMs > kMovedMs) continue;
            if (Apart(o.at, at.x, at.y, at.z) > kOtherMeters + kFastest * static_cast<double>(now - o.seenMs) * 0.001) continue;
            o.at = at;
            o.seenMs = now;
            return true;
        }
        return false;
    }

    /// The same explosion is seen in many frames. While it lasts it stays known, also when it goes with a vehicle that moves.
    /// @param moving one that is not smoke goes with something that moves: it has to be looked for often, or it would be lost
    One* Touch(const abi::Vec3& at, uint64_t now, bool* moving) {
        One* best = nullptr;
        double meters = 0;
        for (One& o : ones_) {
            const double d = Apart(o.at, at.x, at.y, at.z);
            if (d >= (o.own ? kOwnMeters : kOtherMeters)) continue;
            // The smoke goes on while its car blows up. There, the explosion is the one that counts.
            const bool smoke = o.type == kSmoulder, bestSmoke = best != nullptr && best->type == kSmoulder;
            if (best == nullptr || (smoke == bestSmoke ? d < meters : bestSmoke)) { best = &o; meters = d; }
        }
        if (best == nullptr) return nullptr;
        best->seenMs = now;
        if (best->own) {
            if (best->type != kSmoulder && meters > kMovesMeters) *moving = true;
            best->at = at;
        }
        return best;
    }

    /// The game only answers yes or no for a box, so boxes with an explosion are cut in eight until they are small.
    static std::vector<abi::Vec3> Locate(uintptr_t base, const abi::Vec3& me) {
        struct Box { double x, y, z, half; };
        std::vector<Box> open{Box{me.x, me.y, me.z, kFindMeters}};
        std::vector<abi::Vec3> out;
        for (int asks = 0; !open.empty() && asks < kMaxAsks && out.size() < kMaxFound; ++asks) {
            const Box b = open.back();
            open.pop_back();
            if (!game::IsExplosionInArea(base, -1, At(b.x - b.half, b.y - b.half, b.z - b.half), At(b.x + b.half, b.y + b.half, b.z + b.half))) continue;
            if (b.half <= kBoxMeters) {
                const bool known = std::any_of(out.begin(), out.end(), [&](const abi::Vec3& o) { return Apart(o, b.x, b.y, b.z) < kOwnMeters; });
                if (!known) out.push_back(At(b.x, b.y, b.z));
                continue;
            }
            const double h = b.half / 2;
            for (int i = 0; i < 8; ++i) open.push_back(Box{b.x + ((i & 1) != 0 ? h : -h), b.y + ((i & 2) != 0 ? h : -h), b.z + ((i & 4) != 0 ? h : -h), h});
        }
        return out;
    }

    void Shield(uintptr_t base, uint64_t now, const abi::Vec3& at, const std::vector<NativeHandle>& also, double meters, NativeHandle except = NativeHandle{}) {
        NativeHandle around[96]{};
        int n = abi::EnumNearbyPeds(base, at, static_cast<float>(meters), around, 48);
        n += abi::EnumNearbyVehicles(base, at, static_cast<float>(meters), around + n, 96 - n);
        std::vector<NativeHandle> all(around, around + n);
        for (NativeHandle h : also) if (h.IsValid() && std::find(all.begin(), all.end(), h) == all.end()) all.push_back(h);
        for (NativeHandle h : all) {
            // Whoever is inside goes with the vehicle.
            if (except.IsValid() && (h == except || abi::GetVehiclePedIsIn(base, h) == except)) continue;
            const auto it = std::find_if(shields_.begin(), shields_.end(), [&](const Shielded& s) { return s.who == h; });
            if (it != shields_.end()) { it->untilMs = now + 700; it->frames = 0; continue; }
            const int32_t proofs = game::GetEntityProofs(base, h), added = kProofs & ~proofs;
            if (added == 0) continue;  // somebody else protects it
            game::SetEntityProofs(base, h, proofs | added, false);
            shields_.push_back(Shielded{h, now + 700, 0, added});
        }
    }

    static void Release(uintptr_t base, const Shielded& s) {
        if (base != 0 && abi::DoesEntityExist(base, s.who)) game::SetEntityProofs(base, s.who, game::GetEntityProofs(base, s.who) & ~s.added, false);
    }

    std::vector<One> ones_;
    std::vector<Landed> landed_;
    std::vector<Shielded> shields_;
    uint64_t lookMs_ = 0;
    uint64_t every_ = kLookMs;
};

/// Grenades, bottles and rockets in the air. The game of whoever throws them says where they are; the others move an object with
/// the same look, that touches nothing and never explodes.
class Flights {
public:
    static constexpr uint64_t kTellMs = 150, kSlowMs = 1000, kLongestMs = 60000, kSilenceMs = 2600;

    // ---- What this player throws

    /// @param landed where the ones that are gone were last seen
    void Sample(uintptr_t base, uint64_t now, NativeHandle ped, uint32_t weapon, uint32_t& ids, std::vector<WorldEvent>& out, std::vector<abi::Vec3>& landed) {
        const NativeHandle launched = game::GetProjectileOfPed(base, ped);
        if (launched.IsValid() && own_.size() < 4 && std::none_of(own_.begin(), own_.end(), [&](const Own& o) { return o.what == launched; })) {
            Own o;
            o.what = launched;
            o.sinceMs = now;
            o.event.id = ++ids;
            o.event.kind = Event::Thrown;
            o.event.what = weapon;
            o.event.model = abi::GetEntityModel(base, launched);
            if (o.event.model != 0) own_.push_back(o);
        }
        for (auto it = own_.begin(); it != own_.end();) {
            if (!abi::DoesEntityExist(base, it->what)) { landed.push_back(it->at); it = own_.erase(it); continue; }
            if (now - it->sinceMs > kLongestMs) { it = own_.erase(it); continue; }
            const abi::Vec3 at = it->at = abi::GetEntityCoords(base, it->what, true);
            if (it->tells == 0 || now - it->toldMs >= (now - it->sinceMs < 5000 ? kTellMs : kSlowMs)) {
                const abi::Vec3 v = abi::GetEntityVelocity(base, it->what);
                WorldEvent& e = it->event;
                e.x = at.x; e.y = at.y; e.z = at.z;
                e.vx = v.x; e.vy = v.y; e.vz = v.z;
                it->toldMs = now;
                ++it->tells;
                out.push_back(e);
            }
            ++it;
        }
    }

    std::vector<abi::Vec3> Flying() const { std::vector<abi::Vec3> out; for (const Own& o : own_) out.push_back(o.at); return out; }

    // ---- What others throw

    /// Returns true the first time, when the copy should make the gesture.
    bool Tell(const WorldEvent& e, uint64_t now) {
        const Key key{e.player, e.id};
        const auto it = flights_.find(key);
        const bool first = it == flights_.end();
        if (first && flights_.size() >= 16) return false;
        Flight& f = flights_[key];
        f.event = e;
        f.newsMs = now;
        return first;
    }

    void Step(uintptr_t base, uint64_t now) {
        for (auto it = flights_.begin(); it != flights_.end();) {
            Flight& f = it->second;
            Receive(base, now, f);
            if (f.over || now - f.newsMs > kSilenceMs) {
                if (f.task != 0) { if (now - f.askedMs < 2000) { ++it; continue; } f.task = 0; }  // what it makes has to be deleted too
                Remove(base, f.object);
                it = flights_.erase(it);
                continue;
            }
            if (f.object.IsValid()) {
                const double t = (std::min)(0.4, (now - f.newsMs) / 1000.0);
                const WorldEvent& e = f.event;
                const bool moves = e.vx * e.vx + e.vy * e.vy + e.vz * e.vz > 0.05;
                const double fall = moves && !f.straight ? 4.9 * t * t : 0.0;
                abi::SetEntityCoordsNoOffset(base, f.object, static_cast<float>(e.x + e.vx * t), static_cast<float>(e.y + e.vy * t), static_cast<float>(e.z + e.vz * t - fall));
                abi::SetEntityVelocity(base, f.object, 0.0f, 0.0f, 0.0f);
            }
            ++it;
        }
    }

    /// It exploded: the object goes away with it.
    void Exploded(const abi::Vec3& at) {
        for (auto& kv : flights_) if (Apart(at, kv.second.event.x, kv.second.event.y, kv.second.event.z) < 8.0) kv.second.over = true;
    }

    bool WantsToCreate() const {
        for (const auto& kv : flights_) if (kv.second.task == 0 && !kv.second.object.IsValid() && !kv.second.over && kv.second.tries < 3) return true;
        return false;
    }

    /// Only with the script that knows the type of the task.
    void Create(uintptr_t base, uint64_t now, int32_t taskType) {
        for (auto& kv : flights_) {
            Flight& f = kv.second;
            if (f.task != 0 || f.object.IsValid() || f.over || f.tries >= 3) continue;
            const uint64_t model = f.event.model;
            if (!abi::IsModelInCdImage64(base, model)) { f.tries = 3; continue; }
            if (!abi::HasModelLoaded64(base, model)) { abi::RequestModel64(base, model); continue; }
            f.straight = game::IsWeaponThrowable(base, f.event.what) == false;
            f.task = abi::CreateObjectAsync(base, model, static_cast<float>(f.event.x), static_cast<float>(f.event.y), static_cast<float>(f.event.z), taskType);
            f.askedMs = now;
            f.madeAt = At(f.event.x, f.event.y, f.event.z);
            ++f.tries;
            return;
        }
    }

    void Clear(uintptr_t base) {
        for (auto& kv : flights_) Remove(base, kv.second.object);
        flights_.clear();
        own_.clear();
    }
    size_t Shown() const { return flights_.size(); }

private:
    using Key = std::pair<std::string, uint32_t>;
    struct Own { NativeHandle what{}; WorldEvent event; abi::Vec3 at{}; uint64_t sinceMs = 0, toldMs = 0; int tells = 0; };
    struct Flight {
        WorldEvent event;
        uint64_t newsMs = 0, task = 0, askedMs = 0;
        NativeHandle object{};
        abi::Vec3 madeAt{};
        int tries = 0;
        bool over = false, straight = false;
    };

    static void Remove(uintptr_t base, NativeHandle& h) {
        if (base != 0 && h.IsValid() && abi::DoesEntityExist(base, h)) { alignas(16) NativeHandle copy = h; game::DeleteObject(base, &copy); }
        h = NativeHandle{};
    }

    static void Receive(uintptr_t base, uint64_t now, Flight& f) {
        if (f.task == 0) return;
        NativeHandle h{};
        uint8_t state = 0;
        const bool done = abi::ReadCompletedPedTask(base, f.task, h, state);
        const bool swept = !done && state == 0 && now - f.askedMs > 450;
        if (!done && !swept && state != 6 && state != 7 && now - f.askedMs < 1500) return;
        f.task = 0;
        if (!h.IsValid() || !abi::DoesEntityExist(base, h) || abi::GetEntityModel(base, h) != f.event.model) {
            // The answer was missed, but the object may be there: it is still where it was asked for.
            h = NativeHandle{};
            game::ObjectSeen around[16];
            const int n = game::ObjectsNear(base, f.madeAt, 3.0f, false, around, 16);
            for (int i = 0; i < n && !h.IsValid(); ++i)
                if (abi::GetEntityModel(base, around[i].handle) == f.event.model && abi::IsEntityAMissionEntity(base, around[i].handle)) h = around[i].handle;
            if (!h.IsValid()) return;
        }
        f.object = h;
        abi::SetEntityAsMissionEntity(base, h, true, true);
        abi::SetEntityCollision(base, h, false);
    }

    std::vector<Own> own_;
    std::map<Key, Flight> flights_;
};

/// Objects of the map that somebody broke: fences, lamp posts, bins. Both games have the same ones, so a model and a place are enough.
class BrokenThings {
public:
    static constexpr uint64_t kScanMs = 500;
    static constexpr float kScanMeters = 60.0f, kSameMeters = 2.5f, kSureMeters = 1.0f;
    static constexpr int kTries = 3, kTold = 6;

    void Sample(uintptr_t base, uint64_t now, const abi::Vec3& me, uint32_t& ids, std::vector<WorldEvent>& out) {
        if (now < nextMs_) return;
        nextMs_ = now + kScanMs;
        Apply(base, now, me);
        game::ObjectSeen seen[64];
        const int n = game::ObjectsNear(base, me, kScanMeters, true, seen, 64);
        std::set<uint64_t> there;
        for (int i = 0; i < n; ++i) {
            if (known_.count(seen[i].key) != 0) { there.insert(seen[i].key); continue; }
            if (started_ && out.size() >= kTold) continue;  // it will be news again next time
            there.insert(seen[i].key);
            const uint64_t model = abi::GetEntityModel(base, seen[i].handle);
            // What was already broken when the session began, or was broken by somebody else, is not news.
            if (!started_ || model == 0 || Told(model, seen[i])) continue;
            WorldEvent e;
            e.id = ++ids;
            e.kind = Event::ObjectBroken;
            e.model = model;
            e.x = seen[i].x; e.y = seen[i].y; e.z = seen[i].z;
            out.push_back(e);
            Tell(e);  // if this game makes it again it is still broken
            list_.back().key = seen[i].key;
            list_.back().tries = kTries;
        }
        known_ = std::move(there);
        started_ = true;
    }

    void Tell(const WorldEvent& e) {
        if (list_.size() >= 256) list_.erase(list_.begin());
        One o;
        o.model = e.model;
        o.at = At(e.x, e.y, e.z);
        list_.push_back(o);
    }

    void Clear() { known_.clear(); list_.clear(); started_ = false; }
    size_t Known() const { return list_.size(); }

private:
    struct One { uint64_t model = 0; abi::Vec3 at{}; uint64_t key = 0, nextMs = 0; int tries = 0, misses = 0; };

    bool Told(uint64_t model, const game::ObjectSeen& s) const {
        for (const One& o : list_) if (o.model == model && (o.key == s.key || Apart(o.at, s.x, s.y, s.z) < (o.key == 0 ? kSameMeters : kSureMeters))) return true;
        return false;
    }

    void Apply(uintptr_t base, uint64_t now, const abi::Vec3& me) {
        // Looking for one goes through every object of the game: a few each time, and next time the following ones.
        int looks = 3;
        for (size_t i = 0; i < list_.size() && looks > 0; ++i) {
            One& o = list_[turn_++ % list_.size()];
            if (Apart(o.at, me.x, me.y, me.z) > kScanMeters) { o.key = 0; o.nextMs = 0; o.misses = 0; continue; }
            if ((o.tries >= kTries && o.key != 0) || now < o.nextMs) continue;
            --looks;
            game::ObjectSeen around[12];
            const int n = game::ObjectsNear(base, o.at, kSameMeters, false, around, 12);
            const game::ObjectSeen* best = nullptr;
            int same = 0;
            for (int k = 0; k < n; ++k) {
                if (abi::GetEntityModel(base, around[k].handle) != o.model) continue;
                ++same;
                if (best == nullptr || Apart(o.at, around[k].x, around[k].y, around[k].z) < Apart(o.at, best->x, best->y, best->z)) best = &around[k];
            }
            // In a row of equal ones, the one that is not in its place must not be taken for the next one.
            if (best == nullptr || (same > 1 && !best->broken && Apart(o.at, best->x, best->y, best->z) > kSureMeters)) {
                o.nextMs = now + (std::min)(10000ull, 500ull << (std::min)(5, o.misses++));
                continue;
            }
            // The game made it again after the player went away and came back.
            if (o.key != best->key) { o.key = best->key; o.tries = 0; }
            if (best->broken) { o.tries = kTries; continue; }
            if (++o.tries == 1) game::DamageObjectPart(base, best->handle, 0);
            else game::BreakWholeObject(base, best->handle);
        }
    }

    std::set<uint64_t> known_;
    std::vector<One> list_;
    size_t turn_ = 0;
    uint64_t nextMs_ = 0;
    bool started_ = false;
};

}  // namespace scarlett::live
