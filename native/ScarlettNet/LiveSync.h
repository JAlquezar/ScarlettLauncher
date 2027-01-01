// SPDX-License-Identifier: Apache-2.0
// The full synchronization inside the game: reads what this player and the characters of this game do, tells it, and makes the
// copies of the rest do the same. The server switches it on with /fullsync; while it is off nothing here runs.
#pragma once

#include "BodySync.h"
#include "EntitySync.h"
#include "CrashCamera.h"
#include "GameGuards.h"
#include "LiveBoard.h"
#include "LiveDents.h"
#include "LiveGuard.h"
#include "LiveMarks.h"
#include "LivePeople.h"
#include "LivePushed.h"
#include "ServerClock.h"
#include "StreetLights.h"
#include "TalkFace.h"
#include "LiveWorld.h"
#include "WorldLog.h"

#include <atomic>
#include <mutex>

namespace scarlett::live {

class LiveSync {
public:
    struct Frame {
        uintptr_t base = 0;
        uint64_t now = 0;
        NativeHandle ped{}, vehicle{};
        abi::Vec3 pos{};
        bool immortal = false, night = false;
        bool postures = false, people = false;  // the server speaks of them, and of the ones of the characters
        bool talks = false;     // this player, now
        std::vector<std::string> talking;  // the others that are heard
    };
    struct Out { uint8_t tag = 0; Bytes payload; bool reliable = false; };
    struct Wound { uint32_t netId = 0; int amount = 0; };
    struct Result {
        std::vector<std::pair<std::string, Hold>> holds;  // copies that nobody else may move
        std::vector<PosedCopy> posed;
        std::vector<Wound> wounds;                        // what characters of others did to this player
        std::vector<abi::Vec3> blasts;                    // explosions of this game
        std::vector<std::string> again;                   // copies that have to be made again
        std::vector<std::string> boards;                  // copies that get into a vehicle or out of it by themselves
    };

    explicit LiveSync(ent::EntitySync& entities) : entities_(entities) {}

    /// For the tests. Without this, the log of the session.
    void SetLog(scarlett::trace::WorldLog* log) { log_ = log; }

    // ---- Network thread

    void OnNewSession() { Push(0, {}); }
    void OnMessage(uint8_t tag, Bytes payload) { Push(tag, std::move(payload)); }
    std::vector<Out> TakeOutgoing() {
        std::lock_guard<std::mutex> lock(netMu_);
        return std::exchange(outbox_, {});
    }

    // ---- Any thread

    bool On() const { return on_.load(std::memory_order_acquire); }
    bool CatchesUp() const { return Has(kPartRunning); }
    bool WantsToCreate() const { return wants_.load(std::memory_order_relaxed); }

    // ---- Game thread

    /// Once per frame, before anything else moves the copies.
    Result Step(const Frame& f, const std::vector<PeerView>& peers) {
        Result out;
        Receive(f);
        if (!On() || f.base == 0 || !f.ped.IsValid()) return out;
        peers_ = peers;
        lastMs_ = f.now;
        Track(f, peers);
        const std::vector<NpcView> npcs = Characters(f.base);
        const std::vector<CarView> cars = Vehicles(f);

        guard_.Check(f.base, f.now, f.ped, peers, npcs);
        const std::set<uint32_t> hurt = entities_.TakeHurt();
        shelter_.Step(f.base, f.now, f.ped, f.vehicle, peers, npcs, cars, hurt);
        for (const CarView& c : cars) if (c.mine && hurt.count(c.netId) != 0) Ruin(f, c);
        for (const NpcHit& h : hits_) Suffer(f, h, out);
        hits_.clear();

        blasts_.Step(f.base, f.now);
        for (const WorldEvent& e : events_) Happen(f, e);
        events_.clear();

        const double fine = Fine();
        bodies_.Begin(f.base, fine, f.postures && Has(kPartPosture));
        for (std::string& note : bodies_.TakeNotes()) Log(note);
        for (const Heard& h : postures_) bodies_.Hear(h.payload, h.at);
        postures_.clear();
        bodies_.Move(f.base, fine);
        Local(f, peers, fine);
        usedDoors_.clear();
        for (const PeerView& p : peers) {
            BodyActor& a = actors_[p.id];
            a.Learn(&jumpWays_);
            const NativeHandle target = a.Act().strike != 0 ? Whom(f, a.Act()) : NativeHandle{};
            const bool heard = p.ped.IsValid() && a.Heard(f.now);
            Look& look = looks_[p.id];
            const bool tied = tied_.count(p.id) != 0;
            const bool rides = tied || (heard && look.rider.Carry(f.base, f.now, p, a.Act(), a.Act().ride != 0 ? Here(a.Act().ride) : NativeHandle{}));
            // Nothing is known of it: it is not left tied to a vehicle, nor burning.
            if (!heard || tied) look.rider.LetGo(f.base);
            if (!heard) look.marks.LetGo(f.base);
            PeerView still = p;
            if (rides) still.vx = still.vy = still.vz = 0;  // it does not walk: the vehicle goes
            const bool boards = heard && Has(kPartBoarding) && look.board.Step(f.base, f.now, p, a.Act(), a.Act().board != Board::None ? Here(a.Act().boardCar) : NativeHandle{});
            if (boards) { out.boards.push_back(p.id); usedDoors_.push_back(look.board.Car()); }
            const bool walks = heard && p.alive && p.seat < 0 && !boards && !abi::IsPedInAnyVehicle(f.base, p.ped);
            const scarlett::body::Shown* body = walks ? bodies_.Show(f.base, fine, p.id, p.ped) : nullptr;
            Hold hold = boards ? Hold::Body : body != nullptr ? a.StepPosed(f.base, f.now, still, (body->flags & (scarlett::body::kPoseAir | scarlett::body::kPoseLimp | scarlett::body::kPoseClimbs | scarlett::body::kPoseWater)) != 0)
                                        : a.Step(f.base, f.now, still, target, f.pos, Has(kPartBlows));
            if (rides && (hold == Hold::None || hold == Hold::Posed)) hold = Hold::Place;
            if (body != nullptr && hold != Hold::Body && hold != Hold::Place) Lead(f, p, *body, fine, look, out);
            else look.guide.Reset();
            for (const std::string& note : a.TakeNotes()) {
                Trace("copy", p.id, 0, At(p.x, p.y, p.z), note);
                if (log_->On()) log_->Write(scarlett::trace::WorldLog::Event("act", "shown").Text("who", p.id.substr(0, 8)).Text("why", note));
                if (++noted_ <= 60) Log("copy of " + p.id.substr(0, 8) + ": " + note);
            }
            GetUp(f, p, a.Act(), walks, body, look, out);
            if (heard && p.alive) {
                if (Has(kPartMarks)) look.marks.Show(f.base, f.now, p, a.Act());
                if (Has(kPartRooms)) look.marks.Enter(f.base, f.now, p, a.Act());
            }
            if (hold != Hold::None) out.holds.emplace_back(p.id, hold);
            // A copy that shoots with a launcher or throws makes a real projectile. The good one belongs to its player.
            const NativeHandle own = p.ped.IsValid() ? game::GetProjectileOfPed(f.base, p.ped) : NativeHandle{};
            if (own.IsValid()) { alignas(16) NativeHandle gone = own; game::DeleteObject(f.base, &gone); ++stats_.removed; }
        }

        People(f, npcs, peers, fine);
        bodies_.End(fine);
        Talk(f, peers);

        std::vector<PeerView> people = peers;
        PeerView me;
        me.ped = f.ped;
        me.alive = !abi::IsPedDeadOrDying(f.base, f.ped);
        me.x = f.pos.x; me.y = f.pos.y; me.z = f.pos.z;
        people.push_back(me);
        Fights(f, npcs, people);
        Cars(f, cars);
        if (Has(kPartDents)) Bodies(f, cars);
        if (Has(kPartObjects)) Objects(f);
        World(f, cars, out);
        Pursuit(f);
        guard_.Settle(f.base, f.ped);
        wants_.store(fights_.WantsWeapons() || flights_.WantsToCreate(), std::memory_order_relaxed);
        Summary(f, npcs.size(), cars.size());
        return out;
    }

    /// Weapons and objects need the script whose type table is known.
    void Create(uintptr_t base, uint64_t now, int32_t taskType) {
        if (!On() || taskType < 0) return;
        for (const NpcFights::Weapon& w : fights_.Wanted()) {
            if (!abi::IsWeaponValid(base, w.weapon)) { fights_.Given(w.ped, now + 60000); continue; }
            abi::GiveWeaponToPedAsync(base, w.ped, w.weapon, 250, taskType);
            fights_.Given(w.ped, now);
            break;  // one each time
        }
        flights_.Create(base, now, taskType);
    }

    /// The copies that hang from somebody or from a vehicle, as a resource says: nobody moves them here.
    void SetTied(std::set<std::string> ids) { tied_ = std::move(ids); }

    /// A movement of a resource on somebody of this game. False when the postures are not there: without them nobody would see it.
    bool Play(NativeHandle ped, std::shared_ptr<const motion::Motion> what, const motion::Places& where, const motion::How& how) {
        if (!bodies_.On()) return false;
        bodies_.Play(ped, std::move(what), where, how, Fine());
        return true;
    }
    void StopPlay(NativeHandle ped, double fadeMs) { bodies_.Stop(ped, Fine(), fadeMs); }
    bool Plays(NativeHandle ped, motion::Moving& out) const { return bodies_.Now(ped, Fine(), out); }

    /// This player was hurt for a good reason: that health is the right one from now on.
    void Settled(uintptr_t base, NativeHandle ped) { if (On()) guard_.Settle(base, ped, true); }

    void CleanupAll(uintptr_t base) {
        Reset(base);
        on_.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(netMu_);
        outbox_.clear();
    }

    /// Where it notes that the postures are being tried, and that the game closes in order.
    void OpenBodies(const std::wstring& directory, const std::string& version) { bodies_.Open(directory, version); }
    void OnExit() { bodies_.OnExit(); }

    std::vector<std::string> TakeLogs() { return std::exchange(logs_, {}); }

    // For the tests
    scarlett::body::BodySync& Bodies() { return bodies_; }
    bool Knows(const std::string& id) const { return actors_.count(id) != 0 && actors_.at(id).Act().seq != 0; }
    const PlayerAct& LocalAct() const { return tracker_.Now(); }
    Move DoingOf(const std::string& id) const { const auto it = actors_.find(id); return it == actors_.end() ? Move::Normal : it->second.Doing(); }

private:
    struct In { uint8_t tag = 0; Bytes payload; double at = 0; };
    struct Heard { Bytes payload; double at = 0; };
    struct Tracked { uint64_t ms = 0; abi::Vec3 at{}; };

    struct Stats { uint32_t acts = 0, actsIn = 0, npcs = 0, npcsIn = 0, hits = 0, hitsIn = 0, cars = 0, carsIn = 0, blasts = 0, blastsIn = 0, thrown = 0, thrownIn = 0, broken = 0, brokenIn = 0, removed = 0, pushed = 0, pushedIn = 0; };

    /// What is seen on a copy besides its movements.
    struct Look { Marks marks; Rider rider; Boarder board; scarlett::body::Guide guide; double guidedMs = 0; FallenWatch fallen; };

    bool Has(uint64_t part) const { return (off_ & part) == 0; }

    /// Nobody is left lying on the ground while its player walks.
    void GetUp(const Frame& f, const PeerView& p, const PlayerAct& act, bool walks, const scarlett::body::Shown* body, Look& look, Result& out) {
        const bool falls = act.move == Move::Ragdoll || act.move == Move::Fall || act.move == Move::FreeFall || act.move == Move::Parachute;
        const bool limp = body != nullptr && (body->flags & (scarlett::body::kPoseLimp | scarlett::body::kPoseAir)) != 0;
        switch (look.fallen.Step(walks && abi::IsPedRagdoll(f.base, p.ped), walks && !falls && !limp, f.now)) {
            case FallenWatch::Do::Nothing: return;
            case FallenWatch::Do::Free: abi::ClearPedTasksImmediately(f.base, p.ped); return;
            case FallenWatch::Do::Again:
                out.again.push_back(p.id);
                Log("copy of " + p.id.substr(0, 8) + ": it stayed on the ground while its player walks, so it is made again");
                return;
        }
    }

    void Talk(const Frame& f, const std::vector<PeerView>& peers) {
        if (!Has(kPartFaces)) { faces_.Clear(); return; }
        std::vector<std::pair<std::string, NativeHandle>> now;
        for (const std::string& id : f.talking)
            for (const PeerView& p : peers) if (p.id == id && p.alive && p.ped.IsValid() && std::hypot(p.x - f.pos.x, p.y - f.pos.y) < 40.0) now.emplace_back(id, p.ped);
        if (f.talks) now.emplace_back(std::string(), f.ped);
        faces_.Step(f.base, f.now, now);
    }

    static double Fine() {
#ifdef SCARLETT_FAKE_GAME
        return static_cast<double>(ent::EntitySync::Clock());
#else
        return scarlett::body::FineMs();
#endif
    }

    void Push(uint8_t tag, Bytes payload) {
        const double at = Fine();
        std::lock_guard<std::mutex> lock(netMu_);
        const bool again = tag == static_cast<uint8_t>(Tag::PlayerAct) || tag == static_cast<uint8_t>(Tag::NpcAct) || tag == static_cast<uint8_t>(Tag::Posture);
        if (inbox_.size() < 8000 || !again) inbox_.push_back(In{tag, std::move(payload), at});  // the rest is only told once
    }
    template <class M> void Send(Tag tag, const M& m, bool reliable) {
        Out o{static_cast<uint8_t>(tag), Encode(m), reliable};
        std::lock_guard<std::mutex> lock(netMu_);
        if (outbox_.size() < 4000) outbox_.push_back(std::move(o));
    }
    void Log(const std::string& text) { if (logs_.size() < 200) logs_.push_back("[live] " + text); }
    void Trace(const char* what, const std::string& who, uint32_t netId, const abi::Vec3& at, const std::string& extra) {
        scarlett::trace::GlobalSyncTrace().Emit("live", what, who, 0ULL, netId, at.x, at.y, at.z, extra);
    }

    void Reset(uintptr_t base) {
        entities_.SetPursuit(false);
        entities_.SetLiveParts(0);
        share::TheShare().On(true);
        guards::Now().on.store(1);
        crashcam::Now().on.store(false);
        lights::Shared().store(0);
        entities_.SetAttackers({});
        entities_.TakeHurt();
        if (base != 0) {
            for (const PeerView& p : peers_) {
                const auto it = actors_.find(p.id);
                if (it != actors_.end() && p.ped.IsValid() && abi::DoesEntityExist(base, p.ped)) it->second.LetGo(base, lastMs_, p);
            }
            for (auto& kv : looks_) { kv.second.marks.LetGo(base); kv.second.rider.LetGo(base); }
            fights_.LetGo(base);
            cars_.LetGo(base);
        }
        actors_.clear();
        tracked_.clear();
        looks_.clear();
        peers_.clear();
        bodies_.Clear();
        faces_.Clear();
        postures_.clear();
        street_.Clear();
        streetPoses_.clear();
        posed_.clear();
        dents_.Clear();
        pushed_.Clear();
        standing_ = Rider{};
        fights_.Clear();
        cars_.Clear();
        radios_.Clear();
        wrecks_.Clear();
        blasts_.Clear(base);
        flights_.Clear(base);
        broken_.Clear();
        guard_.Forget();
        shelter_.Clear();
        crouch_.Forget();
        events_.clear();
        hits_.clear();
        tracker_ = ActTracker{};
        wants_.store(false, std::memory_order_relaxed);
    }

    void Receive(const Frame& f) {
        std::vector<In> in;
        {
            std::lock_guard<std::mutex> lock(netMu_);
            in.swap(inbox_);
        }
        for (In& m : in) {
            if (m.tag == 0) {
                // Another session: whoever is there now does not know anything of this one.
                if (On()) Reset(f.base);
                on_.store(false, std::memory_order_release);
                continue;
            }
            if (m.tag == static_cast<uint8_t>(Tag::Hello)) { Offered(f, m.payload); continue; }
            if (!On()) continue;
            switch (static_cast<Tag>(m.tag)) {
                case Tag::PlayerAct: { PlayerAct a; if (Decode(m.payload, a)) {
                    ++stats_.actsIn;
                    BodyActor& actor = actors_[a.player];
                    const PlayerAct before = actor.Act();
                    actor.Tell(a, f.now);
                    if (Differs(before, actor.Act())) Write("heard", a.player, actor.Act());
                } break; }
                case Tag::WorldEvent: { WorldEvent e; if (Decode(m.payload, e)) events_.push_back(e); break; }
                case Tag::NpcAct: {
                    NpcAct a;
                    if (!Decode(m.payload, a)) break;
                    ++stats_.npcsIn;
                    // Here inside this player has no name. On the wire everybody has one.
                    if (a.targetPlayer == entities_.Self()) a.targetPlayer.clear();
                    else if (a.targetPlayer.empty()) a.targetPlayer = "?";
                    fights_.Tell(a, f.now);
                    break;
                }
                case Tag::NpcHit: { NpcHit h; if (Decode(m.payload, h)) { ++stats_.hitsIn; hits_.push_back(h); } break; }
                case Tag::VehicleAct: { VehicleAct a; if (Decode(m.payload, a)) { ++stats_.carsIn; cars_.Tell(a, f.now); } break; }
                case Tag::VehicleShape: { ShapePart p; if (Decode(m.payload, p)) dents_.Tell(p, f.now); break; }
                case Tag::PlayerCard: { PlayerCard c; if (Decode(m.payload, c)) bodies_.Card(c.slot, c.player); break; }
                case Tag::Posture: postures_.push_back(Heard{std::move(m.payload), m.at}); break;
                case Tag::NpcPosture: streetPoses_.push_back(Heard{std::move(m.payload), m.at}); break;
                case Tag::ObjectMove: { ObjectMove o; if (Decode(m.payload, o)) { ++stats_.pushedIn; pushed_.Tell(o, f.now); } break; }
                default: break;
            }
        }
    }

    void Offered(const Frame& f, const Bytes& payload) {
        Hello h;
        if (!Decode(payload, h)) return;
        const bool on = h.on && h.version == kVersion;
        if (On()) Reset(f.base);
        on_.store(on, std::memory_order_release);
        off_ = h.off;
        char without[40]{};
        if (on && off_ != 0) std::snprintf(without, sizeof(without), ", without parts 0x%llX", static_cast<unsigned long long>(off_));
        Log(std::string(on ? "full synchronization on" : "full synchronization off") + without);
        if (h.on && !on) Log("the server speaks version " + std::to_string(h.version) + " of it and this game version " + std::to_string(kVersion) + ": update both");
        if (!on) return;
        entities_.SetLiveParts(~off_);
        entities_.SetAttackers([this](const std::string& id) { return CopyOf(id); });
        Hello answer;
        answer.on = true;
        answer.generation = h.generation;
        Send(Tag::Hello, answer, true);
    }

    NativeHandle CopyOf(const std::string& id) const {
        for (const PeerView& p : peers_) if (p.id == id) return p.ped;
        return NativeHandle{};
    }

    /// The game may have removed something in this same frame, and then every answer about it would be a lie.
    std::vector<NpcView> Characters(uintptr_t base) {
        std::vector<NpcView> out;
        known_ = entities_.List();
        for (const auto& k : known_) {
            if (k.kind != ent::Kind::Ped || !k.handle.IsValid() || !abi::DoesEntityExist(base, k.handle)) continue;
            NpcView n;
            n.netId = k.netId;
            n.ped = k.handle;
            n.mine = k.mine;
            n.owner = k.owner;
            n.alive = k.alive;
            n.x = k.pose.x; n.y = k.pose.y; n.z = k.pose.z;
            n.vx = k.pose.vx; n.vy = k.pose.vy;
            out.push_back(n);
        }
        return out;
    }
    std::vector<CarView> Vehicles(const Frame& f) const {
        std::vector<CarView> out;
        for (const auto& k : known_)
            if (k.kind == ent::Kind::Vehicle && k.handle.IsValid() && abi::DoesEntityExist(f.base, k.handle)) out.push_back(CarView{k.netId, k.handle, k.mine, k.mine && k.handle == f.vehicle, k.tough, k.origin == ent::Origin::Script});
        return out;
    }

    NativeHandle Here(uint32_t netId) const {
        for (const auto& k : known_) if (k.netId == netId) return k.handle;
        return NativeHandle{};
    }

    NativeHandle Whom(const Frame& f, const PlayerAct& a) const {
        if (!a.targetPlayer.empty()) return a.targetPlayer == entities_.Self() ? f.ped : CopyOf(a.targetPlayer);
        for (const auto& k : known_) if (a.targetNet != 0 && k.netId == a.targetNet) return k.handle;
        return NativeHandle{};
    }

    void Suffer(const Frame& f, const NpcHit& h, Result& out) {
        const int before = abi::GetEntityHealth(f.base, f.ped), armour = abi::GetPedArmour(f.base, f.ped);
        if (f.immortal || before <= 0) return;
        NativeHandle by{};
        for (const auto& k : known_) if (k.netId == h.netId) by = k.handle;
        abi::ApplyDamageToPed(f.base, f.ped, h.amount, by, h.weapon);
        if (abi::GetEntityHealth(f.base, f.ped) == before && abi::GetPedArmour(f.base, f.ped) == armour)
            abi::SetEntityHealth(f.base, f.ped, (std::max)(0, before - static_cast<int>(h.amount)));
        abi::ClearEntityLastDamageEntity(f.base, f.ped);
        out.wounds.push_back(Wound{h.netId, h.amount});
    }

    void Happen(const Frame& f, const WorldEvent& e) {
        const abi::Vec3 at = At(e.x, e.y, e.z);
        if (e.kind == Event::Blast) {
            ++stats_.blastsIn;
            flights_.Exploded(at);
            const bool shown = blasts_.Show(f.base, f.now, e, f.pos, {f.ped, f.vehicle});
            Trace("blast-in", e.player, e.what, at, shown ? "" : "already here");
        } else if (e.kind == Event::Thrown) {
            if (!flights_.Tell(e, f.now)) return;
            ++stats_.thrownIn;
            Trace("thrown-in", e.player, e.what, at, "");
            // The arm of the copy does not move: the order to fire would throw another one, and that one would explode here too.
        } else {
            ++stats_.brokenIn;
            broken_.Tell(e);
        }
    }

    // ---- This player

    static bool Direction(uintptr_t base, abi::Vec3& at) {
        const abi::Vec3 c = abi::GetGameplayCamCoord(base), r = abi::GetGameplayCamRot(base, 2);
        const double flat = std::cos(r.x);
        at = At(c.x - std::sin(r.z) * flat * 40.0, c.y + std::cos(r.z) * flat * 40.0, c.z + std::sin(r.x) * 40.0);
        return std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z);
    }

    RawAct Read(const Frame& f, const std::vector<PeerView>& peers) {
        const uintptr_t b = f.base;
        const NativeHandle me = f.ped;
        RawAct r;
        r.seated = f.vehicle.IsValid();
        r.dead = abi::IsPedDeadOrDying(b, me);
        r.x = f.pos.x; r.y = f.pos.y; r.z = f.pos.z;
        r.heading = abi::GetEntityHeading(b, me);
        const abi::Vec3 v = abi::GetEntityVelocity(b, me);
        r.vz = v.z;
        r.firing = abi::IsPedShooting(b, me);
        if (r.firing) firedMs_ = f.now;
        r.firing = firedMs_ != 0 && f.now - firedMs_ < 200;
        if (r.seated) {
            r.driveBy = game::IsPedDoingDriveby(b, me) || r.firing;
            r.horn = game::IsPedPressingHorn(b, me);
        } else {
            r.jumping = game::IsPedJumping(b, me);
            r.climbing = game::IsPedClimbing(b, me) || game::IsPedVaulting(b, me);
            r.ladder = game::IsPedClimbingLadder(b, me);
            r.falling = game::IsPedFalling(b, me);
            r.ragdoll = abi::IsPedRagdoll(b, me);
            r.inAir = game::IsEntityInAir(b, me);
            r.swimming = game::IsPedSwimming(b, me);
            r.underWater = game::IsPedSwimmingUnderWater(b, me);
            r.freeFall = game::IsPedInParachuteFreeFall(b, me);
            const int32_t chute = game::GetPedParachuteState(b, me);
            r.parachute = chute == 1 || chute == 2;
            r.cover = game::GetIsTaskActive(b, me, kCoverTask);
            if (r.cover && !coverSeen_) { coverSeen_ = true; Log("cover: task 413 seen in this player"); }
            r.reloading = game::IsPedReloading(b, me);
            const bool steady = !r.inAir && !r.climbing && !r.ladder && !r.ragdoll && !r.swimming && !r.cover && !r.dead;
            const abi::Vec3 head = abi::GetPedBoneCoords(b, me, abi::kBoneHead, 0.0f, 0.0f, 0.0f);
            r.crouch = crouch_.Update(head.z - r.z, steady, steady && std::hypot(v.x, v.y) > 2.5, f.now);
            // How a body takes a blow is a blow too for the game. The copy already takes it here from whoever hits it.
            const game::Melee blow = game::MeleeNow(b, me);
            r.strike = blow.taken ? 0u : blow.action;
            r.strikeSet = blow.plays ? blow.set : 0u;
            if (blow.taken && blow.action != taken_) Trace("blow-taken", "", 0, f.pos, Hex(blow.action));
            taken_ = blow.taken ? blow.action : 0u;
            if (r.strike != 0) {
                const NativeHandle whom = game::GetMeleeTargetForPed(b, me);
                for (const PeerView& p : peers) if (whom.IsValid() && p.ped == whom) r.targetPlayer = p.id;
                if (r.targetPlayer.empty() && whom.IsValid()) r.targetNet = entities_.NetIdOf(whom, 0);
            }
            if (abi::IsPedActiveInScenario(b, me, false)) r.scenario = abi::GetPedScenarioType(b, me);
        }
        if (Has(kPartMarks)) ownMarks_.Read(b, lastMs_, me, r);
        r.indoors = Has(kPartRooms) && !r.seated && game::GetInteriorFromEntity(b, me) != 0;
        if (Has(kPartRiding)) {
            std::vector<std::pair<uint32_t, NativeHandle>> cars;
            for (const auto& k : known_) if (k.kind == ent::Kind::Vehicle && k.handle.IsValid()) cars.emplace_back(k.netId, k.handle);
            standing_.Read(b, f.now, me, cars, r);
        }
        if (Has(kPartBoarding)) door_.Read(b, me, f.vehicle, [this](NativeHandle car) { return car.IsValid() ? entities_.NetIdOf(car, 0) : 0u; }, r);
        const bool company = std::any_of(peers.begin(), peers.end(), [&](const PeerView& p) { return std::hypot(p.x - r.x, p.y - r.y) < 60.0; });
        abi::Vec3 at{};
        r.looks = (r.driveBy || company) && Direction(b, at);
        r.aimX = at.x; r.aimY = at.y; r.aimZ = at.z;
        return r;
    }

    scarlett::trace::WorldLog* log_ = &scarlett::trace::WorldLog::Global();
    std::map<std::string, Tracked> tracked_;
    std::set<std::string> tied_;

    static bool Differs(const PlayerAct& a, const PlayerAct& b) {
        return a.move != b.move || a.jumps != b.jumps || a.climbs != b.climbs || a.strikes != b.strikes || a.reloads != b.reloads;
    }

    /// In the log of the world: "did" where it happens and "heard" in the other games, with the same numbers.
    void Write(const char* what, const std::string& who, const PlayerAct& a) const {
        if (!log_->On()) return;
        scarlett::trace::JsonLine l = scarlett::trace::WorldLog::Event("act", what);
        if (!who.empty()) l.Text("who", who.substr(0, 8));
        l.Int("move", static_cast<int>(a.move)).Int("jumps", a.jumps).Int("climbs", a.climbs).Int("strikes", a.strikes).Int("reloads", a.reloads).Int("flags", a.flags);
        l.Num("x", a.x, 2).Num("y", a.y, 2).Num("z", a.z, 2);
        log_->Write(l);
    }

    /// The way of this player, and the way that the others are drawn here. In two logs, one against the other: what each one sees wrong.
    void Track(const Frame& f, const std::vector<PeerView>& peers) {
        if (!log_->On()) return;
        const auto line = [&](Tracked& t, const char* tag, const std::string& who, NativeHandle ped, NativeHandle vehicle) {
            if (!ped.IsValid() || f.now - t.ms < 100 || !abi::DoesEntityExist(f.base, ped)) return;
            const abi::Vec3 at = abi::GetEntityCoords(f.base, ped, true);
            if (f.now - t.ms < 1000 && std::hypot(at.x - t.at.x, at.y - t.at.y) + std::fabs(at.z - t.at.z) < 0.05f) return;
            t.ms = f.now;
            t.at = at;
            scarlett::trace::JsonLine l = scarlett::trace::WorldLog::Event(tag, "pos");
            if (!who.empty()) l.Text("who", who.substr(0, 8)).Num("d", std::hypot(at.x - f.pos.x, at.y - f.pos.y));
            l.Num("x", at.x, 2).Num("y", at.y, 2).Num("z", at.z, 2).Num("h", abi::GetEntityHeading(f.base, ped), 2);
            if (vehicle.IsValid()) l.Hex("car", entities_.NetIdOf(vehicle, 0));
            log_->Write(l);
        };
        line(tracked_[""], "me", "", f.ped, f.vehicle);
        for (const PeerView& p : peers) line(tracked_[p.id], "peer", p.id, p.ped, p.vehicle);
    }

    static std::string Hex(uint32_t v) { char t[12]; std::snprintf(t, sizeof(t), "%08X", v); return t; }

    /// The place of a copy goes with its posture: both are of the same instant, and that is why its feet do not slide.
    void Lead(const Frame& f, const PeerView& p, const scarlett::body::Shown& s, double fine, Look& look, Result& out) {
        const abi::Vec3 at = abi::GetEntityCoords(f.base, p.ped, true);
        const scarlett::body::Guide::Move m = look.guide.Step((fine - look.guidedMs) / 1000.0, s, at.x, at.y, at.z);
        look.guidedMs = fine;
        Place(f.base, p.ped, s, m);
        out.posed.push_back(PosedCopy{p.id, s.x, s.y, s.vx, s.vy});
    }
    static void Place(uintptr_t base, NativeHandle ped, const scarlett::body::Shown& s, const scarlett::body::Guide::Move& m) {
        if (m.any) abi::SetEntityCoordsNoOffset(base, ped, static_cast<float>(m.x), static_cast<float>(m.y), static_cast<float>(m.z));
        // In the air its own game would make it fall at its own pace.
        if ((s.flags & (scarlett::body::kPoseAir | scarlett::body::kPoseClimbs | scarlett::body::kPoseWater)) != 0)
            abi::SetEntityVelocity(base, ped, static_cast<float>(s.vx), static_cast<float>(s.vy), static_cast<float>(s.vz));
        abi::SetEntityHeading(base, ped, static_cast<float>(s.heading));
    }

    /// The characters of the street: how the ones of this game have the body, and the same on the copies of the others.
    void People(const Frame& f, const std::vector<NpcView>& npcs, const std::vector<PeerView>& peers, double fine) {
        posed_.clear();
        if (!bodies_.On() || !f.people || !Has(kPartPeople)) { if (street_.Any()) street_.Clear(); streetPoses_.clear(); return; }
        for (const Heard& h : streetPoses_) street_.Hear(h.payload, h.at);
        streetPoses_.clear();
        std::vector<Bytes> told;
        street_.Tell(f.base, fine, bodies_.Where(), npcs, peers, told);
        if (!told.empty()) {
            std::lock_guard<std::mutex> lock(netMu_);
            for (Bytes& b : told) if (outbox_.size() < 4000) outbox_.push_back(Out{static_cast<uint8_t>(Tag::NpcPosture), std::move(b), false});
        }
        street_.Begin(fine);
        for (const NpcView& n : npcs) {
            const scarlett::body::Shown* s = n.mine ? nullptr : street_.Show(f.base, fine, bodies_.Where(), n);
            if (s == nullptr) continue;
            Place(f.base, n.ped, *s, street_.Lead(n.netId, fine, abi::GetEntityCoords(f.base, n.ped, true)));
            posed_.push_back(n.netId);
        }
        if (!posed_.empty()) entities_.Posed(posed_, 300);
    }

    /// The posture of this player, for whoever is near enough to see it.
    void Pose(const Frame& f, const RawAct& r, const std::vector<PeerView>& peers, double fine) {
        if (!bodies_.On()) return;
        const bool seen = !r.seated && !r.dead && std::any_of(peers.begin(), peers.end(), [&](const PeerView& p) { return Apart(f.pos, p.x, p.y, p.z) < 65.0; });
        scarlett::body::BodySync::Me me;
        me.ped = f.ped;
        me.x = f.pos.x; me.y = f.pos.y; me.z = f.pos.z;
        me.heading = r.heading;
        const abi::Vec3 v = abi::GetEntityVelocity(f.base, f.ped);
        me.vx = v.x; me.vy = v.y; me.vz = v.z;
        using namespace scarlett::body;
        me.flags = static_cast<uint8_t>((r.inAir || r.jumping || r.falling || r.freeFall || r.parachute ? kPoseAir : 0) | (r.ragdoll ? kPoseLimp : 0) | (r.climbing || r.ladder ? kPoseClimbs : 0) |
                                        (r.swimming || r.underWater ? kPoseWater : 0));
        Bytes b;
        if (!bodies_.Tell(f.base, fine, me, seen, b)) return;
        std::lock_guard<std::mutex> lock(netMu_);
        if (outbox_.size() < 4000) outbox_.push_back(Out{static_cast<uint8_t>(Tag::Posture), std::move(b), false});
    }

    void Local(const Frame& f, const std::vector<PeerView>& peers, double fine) {
        const Move before = tracker_.Now().move;
        const uint8_t jumps = tracker_.Now().jumps, strikes = tracker_.Now().strikes, reloads = tracker_.Now().reloads;
        const RawAct raw = Read(f, peers);
        Pose(f, raw, peers, fine);
        tracker_.Update(raw, f.now);
        const PlayerAct& a = tracker_.Now();
        if (a.move != before || a.jumps != jumps || a.strikes != strikes || a.reloads != reloads) {
            char t[96];
            std::snprintf(t, sizeof(t), "move=%d flags=%d jumps=%d strikes=%d reloads=%d blow=%08X", static_cast<int>(a.move), a.flags, a.jumps, a.strikes, a.reloads, a.strike);
            Trace("act", "", 0, f.pos, t);
            Write("did", "", a);
        }
        if (!tracker_.Due(f.now)) return;
        Send(Tag::PlayerAct, a, false);
        ++stats_.acts;
    }

    // ---- The rest

    void Fights(const Frame& f, const std::vector<NpcView>& npcs, const std::vector<PeerView>& people) {
        std::vector<NpcAct> acts;
        fights_.Sample(f.base, f.now, npcs, people, acts);
        for (NpcAct& a : acts) {
            if (a.flags != 0 && a.targetPlayer.empty()) a.targetPlayer = entities_.Self();
            Send(Tag::NpcAct, a, false);
            ++stats_.npcs;
        }
        std::vector<NpcHit> hits;
        fights_.Wounds(f.base, f.now, npcs, people, f.ped, hits);
        for (const NpcHit& h : hits) { Send(Tag::NpcHit, h, true); ++stats_.hits; Trace("npc-hit", h.victim, h.netId, f.pos, std::to_string(h.amount)); }
        std::vector<uint32_t> busy;
        fights_.Play(f.base, f.now, npcs, people, posed_, busy);
        entities_.KeepOff(busy, 600);
    }

    void Cars(const Frame& f, const std::vector<CarView>& cars) {
        std::vector<VehicleAct> acts;
        cars_.Extras(Has(kPartCabin));
        cars_.Fuel(Has(kPartFuel));
        cars_.Papers(Has(kPartPapers));
        cars_.Craft(Has(kPartCraft));
        share::TheShare().On(Has(kPartShare));
        guards::Now().on.store(Has(kPartGuards) ? 1 : 0);
        crashcam::Now().on.store(Has(kPartCrashcam));
        const auto& clock = trace::ServerClock::Global();
        const int64_t serverMs = clock.Known() ? clock.NowMs() : 0;
        lights::Shared().store(Has(kPartLights) ? serverMs : 0);
        cars_.Radio(Has(kPartRadio), serverMs);
        cars_.Sample(f.base, f.now, cars, f.night, acts);
        for (const VehicleAct& a : acts) { Send(Tag::VehicleAct, a, true); ++stats_.cars; }
        // While this player gets in or out, the doors belong to this game.
        const NativeHandle entering = abi::GetVehiclePedIsEntering(f.base, f.ped);
        if (entering.IsValid()) { doors_ = entering; doorsMs_ = f.now; }
        if (f.vehicle != seatedIn_) { doors_ = f.vehicle.IsValid() ? f.vehicle : seatedIn_; doorsMs_ = f.now; seatedIn_ = f.vehicle; }
        if (f.now - doorsMs_ < 2500) usedDoors_.push_back(doors_);
        std::vector<uint32_t> lit;
        cars_.Play(f.base, f.now, cars, usedDoors_, [&](const abi::Vec3& at, NativeHandle what) {
            const bool shown = blasts_.Near(at, f.now, 8.0, 3000);
            blasts_.Expect(f.base, f.now, at, what);
            return shown;
        }, lit);
        if (const std::string note = cars_.TakeNote(); !note.empty()) Log(note);
        entities_.KeepLights(lit, 600);
        if (!Has(kPartRadio)) return;
        std::vector<Radios::One> heard;
        cars_.Heard(cars, heard);
        const bool driving = std::any_of(cars.begin(), cars.end(), [&](const CarView& c) { return c.driven && c.vehicle == f.vehicle; });
        radios_.Play(f.base, f.now, serverMs, f.pos, f.vehicle, driving, heard);
    }

    void Bodies(const Frame& f, const std::vector<CarView>& cars) {
        std::vector<ShapePart> parts;
        dents_.Sample(f.base, f.now, f.pos, cars, parts);
        for (const ShapePart& p : parts) Send(Tag::VehicleShape, p, true);
        std::vector<uint32_t> repaired;
        dents_.Play(f.base, f.now, f.pos, cars, repaired);
        for (uint32_t id : repaired) cars_.Again(id);
        entities_.Redo(repaired);
    }

    void Objects(const Frame& f) {
        std::vector<ObjectMove> moves;
        pushed_.Sample(f.base, f.now, f.pos, f.vehicle.IsValid(), moves);
        for (const ObjectMove& m : moves) { Send(Tag::ObjectMove, m, m.rest); ++stats_.pushed; }
        pushed_.Play(f.base, f.now, f.pos);
    }

    /// Somebody blew it up in another game: the hits left nothing of it, so it explodes here, and from here for everybody.
    void Ruin(const Frame& f, const CarView& c) {
        if (abi::IsEntityDead(f.base, c.vehicle) || !carhealth::NothingLeft(f.base, c.vehicle)) return;
        abi::SetEntityInvincible(f.base, c.vehicle, false);
        game::ExplodeVehicle(f.base, c.vehicle, false, NativeHandle{});
        Trace("ruined", "", c.netId, abi::GetEntityCoords(f.base, c.vehicle, true), "");
    }

    void World(const Frame& f, const std::vector<CarView>& cars, Result& result) {
        std::vector<WorldEvent> out;
        std::vector<abi::Vec3> landed;
        flights_.Sample(f.base, f.now, f.ped, abi::GetCurrentPedWeapon(f.base, f.ped), ids_, out, landed);
        wrecks_.Look(f.base, f.now, cars);
        for (const Blasts::Found& b : blasts_.Look(f.base, f.now, f.pos, {f.ped, f.vehicle}, landed, flights_.Flying(), [&](const abi::Vec3& at) {
                 return wrecks_.OnlyHere(f.base, f.now, cars, at, [&](uint32_t netId) { return cars_.WreckForOwner(netId); });
             })) {
            WorldEvent e;
            e.id = ++ids_;
            e.kind = Event::Blast;
            e.what = b.type;
            e.x = b.at.x; e.y = b.at.y; e.z = b.at.z;
            Send(Tag::WorldEvent, e, true);
            result.blasts.push_back(b.at);
            ++stats_.blasts;
            Trace("blast", "", b.type, b.at, "");
        }
        stats_.thrown += static_cast<uint32_t>(out.size());
        const size_t thrown = out.size();
        broken_.Sample(f.base, f.now, f.pos, ids_, out);
        stats_.broken += static_cast<uint32_t>(out.size() - thrown);
        for (const WorldEvent& e : out) Send(Tag::WorldEvent, e, true);
        flights_.Step(f.base, f.now);
    }

    /// The police that comes for this player belongs to this game, wherever it is, and everybody has to see it.
    void Pursuit(const Frame& f) {
        if (f.now < wantedMs_) return;
        wantedMs_ = f.now + 500;
        const bool wanted = abi::GetPlayerWantedLevel(f.base, f.ped) > 0;
        if (wanted) lastWantedMs_ = f.now;
        entities_.SetPursuit(wanted || (lastWantedMs_ != 0 && f.now - lastWantedMs_ < 10000));
    }

    void Summary(const Frame& f, size_t npcs, size_t cars) {
        while (const char* name = game::TakeBroken()) Log(std::string(name) + " cannot be used in this build");
        while (const char* name = game::TakeMissing()) Log(std::string(name) + " cannot be read in this build");
        if (f.now < summaryMs_) return;
        summaryMs_ = f.now + 10000;
        char t[320];
        std::snprintf(t, sizeof(t), "players=%zu acts=%u/%u npcs=%zu fighting=%zu copies=%zu told=%u/%u hits=%u/%u cars=%zu told=%u/%u blasts=%u/%u thrown=%u/%u broken=%u/%u undone=%u/%u removed=%u",
            peers_.size(), stats_.acts, stats_.actsIn, npcs, fights_.Fighting(), fights_.Playing(), stats_.npcs, stats_.npcsIn, stats_.hits, stats_.hitsIn,
            cars, stats_.cars, stats_.carsIn, stats_.blasts, stats_.blastsIn, stats_.thrown, stats_.thrownIn, stats_.broken, stats_.brokenIn, guard_.undone, shelter_.undone, stats_.removed);
        Log(t);
        if (const std::string said = bodies_.Summary(Fine()); !said.empty()) Log(said);
        if (const std::string said = street_.Summary(); !said.empty()) Log(said);
        if (const std::string said = share::TheShare().Told(); !said.empty()) Log("waited for a frame with time / went without it: " + said);
        if (const std::string said = guards::Now().Told(); !said.empty()) Log(said);
        if (const std::string said = crashcam::Now().Told(); !said.empty()) Log(said);
        if (const Radios::Stats& r = radios_.Told(); r.tuned + r.songs + r.refused + r.moved != 0) {
            std::snprintf(t, sizeof(t), "radio tuned=%u songs=%u refused=%u moved=%u", r.tuned, r.songs, r.refused, r.moved);
            Log(t);
        }
        const Dents::Stats& d = dents_.Numbers();
        if (d.told + d.heard + d.failed + stats_.pushed + stats_.pushedIn == 0) return;
        std::snprintf(t, sizeof(t), "dents told=%u/%u bent=%u repaired=%u failed=%u pushed=%u/%u", d.told, d.heard, d.bent, d.repaired, d.failed, stats_.pushed, stats_.pushedIn);
        Log(t);
    }

    static constexpr int32_t kCoverTask = 413;

    ent::EntitySync& entities_;
    std::mutex netMu_;
    std::vector<In> inbox_;
    std::vector<Out> outbox_;
    std::atomic<bool> on_{false}, wants_{false};

    std::vector<PeerView> peers_;
    std::vector<ent::EntitySync::Known> known_;
    std::map<std::string, BodyActor> actors_;
    JumpWays jumpWays_;
    std::map<std::string, Look> looks_;
    scarlett::body::BodySync bodies_;
    TalkFace faces_;
    DoorWatch door_;
    std::vector<NativeHandle> usedDoors_;  // vehicles whose doors are being used here, by this player or by a copy
    PeoplePoses street_;
    std::vector<Heard> streetPoses_;
    std::vector<uint32_t> posed_;          // characters whose copy has their posture in this frame
    std::vector<Heard> postures_;          // those that arrived since the last frame
    Rider standing_;                       // this player
    Dents dents_;
    PushedThings pushed_;
    uint64_t off_ = 0;                     // parts that the server switched off
    ActTracker tracker_;
    CrouchWatch crouch_;
    Guard guard_;
    Shelter shelter_;
    NpcFights fights_;
    CarStates cars_;
    Radios radios_;
    NewWrecks wrecks_;
    Blasts blasts_;
    Flights flights_;
    BrokenThings broken_;
    std::vector<WorldEvent> events_;
    std::vector<NpcHit> hits_;
    std::vector<std::string> logs_;
    Stats stats_;
    NativeHandle doors_{}, seatedIn_{};
    uint32_t ids_ = 0, taken_ = 0;
    Marks ownMarks_;                       // what the others have to see on this player
    int noted_ = 0;                        // lines of the log about jumps and blows: the rest only go to the trace
    uint64_t firedMs_ = 0, doorsMs_ = 0, wantedMs_ = 0, lastWantedMs_ = 0, summaryMs_ = 0, lastMs_ = 0;
    bool coverSeen_ = false;
};

}  // namespace scarlett::live
