// SPDX-License-Identifier: Apache-2.0
// Joins the entity registry with the game: registers what this player drives and what this game generates,
// creates the copies of the rest and moves them. The rules are in EntityRules.h.
#pragma once

#include "EntityBody.h"
#include "EntityJournal.h"
#include "FrameShare.h"
#include "GameCalls.h"
#include "GameRoom.h"
#include "Streets.h"

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <utility>

namespace scarlett::ent {

class EntitySync {
public:
    struct Frame {
        uintptr_t base = 0;
        ULONGLONG now = 0;
        NativeHandle ped{}, vehicle{};
        int32_t nativeSeat = -99;   // -1 is the driver
        abi::Vec3 pos{};
        uint32_t weapon = 0;
        bool studio = false;
    };
    struct Driving { uint32_t flags = 0; float steer = 0.0f, forward = 0.0f; };
    using EvictFn = std::function<void(uintptr_t, uint64_t, float, float, float, NativeHandle)>;
    using ForgetFn = std::function<void(NativeHandle)>;

    /// Milliseconds that advance one by one. GetTickCount64 jumps 15 at a time, which is 60 cm at 140 km/h.
    static ULONGLONG Clock() {
        static const LONGLONG frequency = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return f.QuadPart; }();
        LARGE_INTEGER c{};
        QueryPerformanceCounter(&c);
        const ULONGLONG ms = 100000ULL + static_cast<ULONGLONG>(c.QuadPart / frequency * 1000 + c.QuadPart % frequency * 1000 / frequency);
#ifdef SCARLETT_FAKE_GAME
        return ms + abi::ClockAhead();
#else
        return ms;
#endif
    }

    EntitySync() : rules_(FirstRequest()) {}

    void Configure(scarlett::backend::IGameBackend* backend, EvictFn evict, ForgetFn forget) {
        std::lock_guard<std::mutex> lock(mu_);
        backend_ = backend;
        forget_ = std::move(forget);
        evict_ = std::move(evict);
    }

    /// For the tests. Without this, the log of the session.
    void SetLog(scarlett::trace::WorldLog* log) { std::lock_guard<std::mutex> lock(mu_); journal_.SetLog(log); }

    // ---- Network thread. It only touches the queues.

    void OnNewSession() { Push(In{0, {}, Clock()}); }
    void OnMessage(uint8_t tag, std::vector<uint8_t> payload) { Push(In{tag, std::move(payload), Clock()}); }
    std::vector<Registry::Out> TakeOutgoing() {
        std::lock_guard<std::mutex> lock(netMu_);
        std::vector<Registry::Out> out;
        out.swap(outbox_);
        return out;
    }

    // ---- Any thread.

    Mode CurrentMode() const { return mode_.load(std::memory_order_acquire); }
    bool Active() const { return CurrentMode() != Mode::Off; }
    bool HandlesTraffic() const { return CurrentMode() >= Mode::Traffic; }
    bool HandlesPeds() const { return CurrentMode() == Mode::All; }
    bool SuppressVehicles() const { return HandlesTraffic() && othersCell_.load(std::memory_order_relaxed); }
    bool SuppressPeds() const { return HandlesPeds() && othersCell_.load(std::memory_order_relaxed); }
    /// In this dimension there is no traffic, or there are no people.
    void SetEmpty(bool traffic, bool people) { noTraffic_.store(traffic, std::memory_order_relaxed); noPeople_.store(people, std::memory_order_relaxed); }
    /// And the places that have their own amount.
    void SetAreas(const std::vector<streets::Area>& all) { std::lock_guard<std::mutex> lock(areasMu_); areas_ = all; }
    /// How much of its own traffic, and of its own people, the game should make: from 0 to 1.
    float ShareOfCars() const { return HandlesTraffic() ? carShare_.load(std::memory_order_relaxed) : 1.0f; }
    float ShareOfPeds() const { return HandlesPeds() ? pedShare_.load(std::memory_order_relaxed) : 1.0f; }

    // ---- Game thread.

    bool HasActiveTask() const { return busy_.load(std::memory_order_relaxed); }
    bool WantsToCreate() const { return Active() && wants_.load(std::memory_order_relaxed); }

    /// True when the registry takes care of that vehicle. The handle stays empty until it exists here.
    bool ResolveVehicle(uint32_t netId, NativeHandle& out) const {
        out = NativeHandle{};
        if (!Active() || (netId != 0 && !IsRegistryId(netId))) return false;
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = bodies_.find(netId);
        if (it != bodies_.end()) out = it->second.handle;
        return true;
    }

    /// This player wants the wheel of a car that another one drives. WheelAnswer says what the server thinks of it.
    void AskForWheel(uint32_t netId) {
        wantedId_ = netId;
        wheelAnswer_ = 0;
        rules_.Claim(netId, ClaimReason::Steal);
    }
    /// @returns 1 it is theirs, -1 no, 0 nothing yet
    int WheelAnswer() const { return wheelAnswer_; }
    void Note(const std::string& text) { Log(text); }
    /// Who took the car of this player, once.
    std::string TakeRobber() { return std::exchange(robber_, {}); }

    /// The number that others know this vehicle by. Zero while the server has not answered.
    /// If the server refuses it, the previous system carries it.
    uint32_t NetIdOf(NativeHandle h, uint32_t previousSystem) const {
        std::lock_guard<std::mutex> lock(mu_);
        const uint32_t id = IdOf(h);
        return id == 0 && refusedCar_ == h ? previousSystem : id;
    }

    struct Known { uint32_t netId = 0; NativeHandle handle{}; bool mine = false; Kind kind = Kind::Vehicle; Origin origin = Origin::Player; Pose pose; bool alive = true; std::string owner; bool tough = false; };
    /// Everything registered. The handle is empty while this game has not created it.
    std::vector<Known> List() const {
        std::lock_guard<std::mutex> lock(mu_);
        std::vector<Known> out;
        for (const auto& kv : rules_.Copies()) {
            const auto it = bodies_.find(kv.first);
            out.push_back(Known{kv.first, it == bodies_.end() ? NativeHandle{} : it->second.handle, rules_.Mine(kv.second), kv.second.kind, kv.second.origin,
                kv.second.pose, kv.second.health > 0 && (kv.second.stateFlags & kFlagDead) == 0, kv.second.owner, it != bodies_.end() && it->second.tough});
        }
        return out;
    }

    struct Around { int cars = 0, people = 0, carCopies = 0, peopleCopies = 0; };
    /// How full the world is around a place, for whoever reads why a game closed.
    Around CrowdAround(uintptr_t base, const abi::Vec3& at) const {
        NativeHandle raw[256]{};
        Around c;
        c.cars = abi::EnumNearbyVehicles(base, at, 400.0f, raw, 256);
        c.people = abi::EnumNearbyPeds(base, at, 400.0f, raw, 256);
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : rules_.Copies()) {
            const auto it = bodies_.find(kv.first);
            if (it == bodies_.end() || !it->second.handle.IsValid() || rules_.Mine(kv.second)) continue;
            ++(kv.second.kind == Kind::Vehicle ? c.carCopies : c.peopleCopies);
        }
        return c;
    }

    bool Simulates(uint32_t netId) const {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = rules_.Copies().find(netId);
        return it != rules_.Copies().end() && rules_.Mine(it->second);
    }

    /// A script made it for everybody: the server is asked for it although nobody drives it.
    void Share(NativeHandle h) {
        std::lock_guard<std::mutex> lock(mu_);
        if (h.IsValid() && sharing_.size() < 32) sharing_.push_back(Sharing{h, Clock() + 15000ULL});
    }

    bool Knows(NativeHandle h) const {
        if (!Active()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        return IdOf(h) != 0;
    }

    void CollectHandles(std::vector<NativeHandle>& out) const {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : byHandle_) out.push_back(NativeHandle{kv.first.first, kv.first.second});
        for (const Leaving& l : leaving_) out.push_back(l.handle);
        for (NativeHandle h : kept_) out.push_back(h);
        for (const Task& t : tasks_) if (t.made.IsValid()) out.push_back(t.made);
    }

    /// These copies are fighting: for a moment they get no walking orders.
    void KeepOff(const std::vector<uint32_t>& ids, ULONGLONG ms) {
        std::lock_guard<std::mutex> lock(mu_);
        const ULONGLONG until = Clock() + ms;
        for (uint32_t id : ids) { const auto it = bodies_.find(id); if (it != bodies_.end()) it->second.busyUntilMs = until; }
    }

    /// These copies have the posture of their character, and go where it says: here they only get the orders to walk.
    void Posed(const std::vector<uint32_t>& ids, ULONGLONG ms) {
        std::lock_guard<std::mutex> lock(mu_);
        const ULONGLONG until = Clock() + ms;
        for (uint32_t id : ids) { const auto it = bodies_.find(id); if (it != bodies_.end()) it->second.posedUntilMs = until; }
    }

    /// The characters that do what the server says while they are of this game: here nobody sends them walking, nor lets them run away from a shot.
    void Tasked(const std::vector<uint32_t>& ids) {
        std::lock_guard<std::mutex> lock(mu_);
        taskedIds_ = {ids.begin(), ids.end()};
    }

    /// How often the server wants to know about the player, on foot and moving.
    int FootMs() const { return footMs_.load(std::memory_order_relaxed); }

    /// The lights of these copies are given by the full synchronization.
    void KeepLights(const std::vector<uint32_t>& ids, ULONGLONG ms) {
        std::lock_guard<std::mutex> lock(mu_);
        const ULONGLONG until = Clock() + ms;
        for (uint32_t id : ids) { const auto it = bodies_.find(id); if (it != bodies_.end()) it->second.lightsUntilMs = until; }
    }

    /// What was hurt here because its attacker said so, since the last question. Only while there is somebody to ask.
    std::set<uint32_t> TakeHurt() {
        std::lock_guard<std::mutex> lock(mu_);
        return std::exchange(hurt_, {});
    }

    /// Parts of the full synchronization that change how vehicles are treated. Zero while it is off.
    bool HasPart(uint64_t part) const { return Has(part); }
    void SetLiveParts(uint64_t parts) { liveParts_.store(parts, std::memory_order_relaxed); }

    /// These copies have just been repaired: all their damage is given to them again.
    void Redo(const std::vector<uint32_t>& ids) {
        std::lock_guard<std::mutex> lock(mu_);
        for (uint32_t id : ids) {
            const auto it = bodies_.find(id);
            if (it == bodies_.end()) continue;
            it->second.damage = scarlett::backend::VehicleVisualDamageState{};
            it->second.stateApplied = false;
            it->second.probeEngine = it->second.probeBody = 1000.0f;
            it->second.probeTyres = it->second.probeGlass = 0;
        }
    }

    /// The paint and the parts that this vehicle has now. Its owner tells them when they change, and the server every now and then.
    /// @param server it is not its driver who says it, so it is also for its driver
    void LookOf(uint32_t netId, const std::vector<uint32_t>& items, uint32_t preset, bool server = false) {
        std::lock_guard<std::mutex> lock(netMu_);
        looks_[netId] = Look{LookFrom(items, preset), Clock(), server};
    }

    /// Whether this vehicle still has what it was given when it was made, or is being given it. Then there is no news of it to tell: the server
    /// would take the parts of the factory for the ones that its owner wants. Once its driver changes something, this is never true again.
    bool AsGiven(uint32_t netId, const std::vector<uint32_t>& items, uint32_t preset) {
        std::lock_guard<std::mutex> lock(netMu_);
        const auto it = given_.find(netId);
        if (it == given_.end()) return false;
        if (it->second.empty() || LooksApart(it->second, LookFrom(items, preset)) == 0) return true;
        given_.erase(it);
        return false;
    }

    /// Somebody is after this player: whoever chases is registered here, also in the cells of others.
    void SetPursuit(bool on) { pursuit_.store(on, std::memory_order_relaxed); }

    /// Gives the copy of a player, so that a character of ours knows who hurt it and answers.
    void SetAttackers(std::function<NativeHandle(const std::string&)> find) {
        std::lock_guard<std::mutex> lock(mu_);
        attackers_ = std::move(find);
    }

    void SetDriving(const Driving& d) {
        std::lock_guard<std::mutex> lock(mu_);
        driving_ = d;
    }

    /// Creation needs the script whose type table is known, so it runs apart from the rest. The game takes some frames for each one,
    /// so there are several on their way at the same time. "most": fewer when somebody else has something to create.
    /// @param most at the same time. At speed a car appears closer the longer it waits for the ones before.
    void Create(uintptr_t base, int32_t taskType, size_t most = kMostTasksFast) {
        std::lock_guard<std::mutex> lock(mu_);
        const ULONGLONG now = Clock();
        if (!base || taskType < 0 || !Active() || tasks_.size() >= (std::min)(most, Fast() ? kMostTasksFast : kMostTasks)) return;
        std::set<uint32_t> waiting;  // their vehicle goes first
        for (const auto& kv : rules_.Copies()) {
            const auto it = bodies_.find(kv.first);
            if (it == bodies_.end() || !it->second.handle.IsValid()) for (const Seat& s : kv.second.seats) waiting.insert(s.netId);
        }
        std::vector<std::pair<float, uint32_t>> wanted;
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& c = kv.second;
            Body& b = bodies_[kv.first];
            if ((b.handle.IsValid() && !b.replacing) || rules_.Mine(c) || !b.retry.Due(now) || waiting.count(kv.first) != 0) continue;
            if (std::any_of(tasks_.begin(), tasks_.end(), [&](const Task& t) { return t.netId == kv.first; })) continue;
            float order = F(Soon(c.pose));
            if (c.origin == Origin::Ambient) order += 1000.0f;       // a player's car never waits for traffic
            if (c.kind == Kind::Ped) order += 60.0f;
            if (b.replacing) order += 300.0f;
            wanted.emplace_back(order, kv.first);
        }
        std::sort(wanted.begin(), wanted.end());
        size_t asked = 0;
        for (const auto& w : wanted) {
            const Registry::Copy& c = *rules_.Find(w.second);
            Body& b = bodies_[w.second];
            // Before its model is asked for: that already takes a place.
            const room::For who = c.origin == Origin::Ambient ? room::For::Traffic : c.origin == Origin::Script ? room::For::Script : room::For::Player;
            if (!(c.kind == Kind::Vehicle ? room::TheRoom().ForCar(who) : room::TheRoom().ForPerson(who))) continue;
            if (!abi::IsModelInCdImage64(base, c.model)) { CreateFailed(w.second, "not in the image yet", now); continue; }
            if (!abi::HasModelLoaded64(base, c.model)) {
                if (++asked > kMostModels) break;
                abi::RequestModel64(base, c.model);
                if (b.modelAskedMs == 0) b.modelAskedMs = now;
                else if (now - b.modelAskedMs > 5000ULL) { b.modelAskedMs = 0; CreateFailed(w.second, "model does not load", now); }
                continue;
            }
            b.modelAskedMs = 0;
            const float x = F(c.pose.x), y = F(c.pose.y), z = F(c.pose.z), yaw = F(c.pose.yaw);
            if (BeingMade(c.kind, c.model, x, y)) continue;
            if (!share::TheShare().May(share::Work::Making)) return;
            const std::vector<NativeHandle> before = LikeIt(base, c.kind, c.model, x, y, z);
            const uint64_t ptr = c.kind == Kind::Vehicle
                ? abi::CreateVehicleAsync(base, c.model, x, y, z, yaw, taskType)
                : abi::CreatePedOutfitAsync(base, c.model, x, y, z, yaw, taskType);
            if (ptr == 0) { CreateFailed(w.second, "the game refused", now); continue; }
            tasks_.push_back(Task{w.second, c.kind, c.model, ptr, now, 0, x, y, z, abi::TaskSlots::Global().Turn(ptr), before});
            busy_.store(true, std::memory_order_relaxed);
            return;
        }
    }

    /// Every frame: news from the network, movement of the copies and poses of what is ours.
    void Fast(const Frame& f) {
        std::lock_guard<std::mutex> lock(mu_);
        Here(f);
        Receive(f);
        if (CurrentMode() == Mode::Off && bodies_.empty() && leaving_.empty() && orphans_.empty() && lost_.empty() && tasks_.empty()) return;
        PollTasks(f);
        FindLost(f);
        busy_.store(!tasks_.empty(), std::memory_order_relaxed);
        bool wants = false;
        int loading = 0;
        for (const auto& kv : bodies_) loading += kv.second.dresser.Loading() ? 1 : 0;
        std::vector<uint32_t> lost;
        for (auto& kv : rules_.Copies()) {
            Registry::Copy& c = kv.second;
            Body& b = bodies_[kv.first];
            const bool mine = rules_.Mine(c);
            wants = wants || (!mine && (!b.handle.IsValid() || b.replacing));
            if (!b.handle.IsValid()) {
                if (mine) lost.push_back(kv.first);
                continue;
            }
            if (!abi::DoesEntityExist(f.base, b.handle) || abi::GetEntityModel(f.base, b.handle) != c.model) {
                if (mine) lost.push_back(kv.first);
                Unbind(b);
                continue;
            }
            if (c.kind == Kind::Ped && b.created) Dress(f, c, b, loading);
            if (mine) SampleOwned(f, c, b);
            else if (c.kind == Kind::Vehicle) MoveVehicle(f, c, b);
            else MovePed(f, c, b);
        }
        for (uint32_t id : lost) {
            const Registry::Copy& c = *rules_.Find(id);
            Tell("gone", c, [&](Journal::Line& l) { l.Int("age", static_cast<long long>(f.now - c.heardMs)).Text("why", "the game removed it"); });
            rules_.Report(id, StateKind::Gone);
            bodies_.erase(id);
        }
        View(f);
        wants_.store(wants, std::memory_order_relaxed);
        Send(f.now, true);
    }

    /// 30 times per second at most: registration, seats, damage, traffic and cleaning.
    void Slow(const Frame& f, bool peersCar, const std::vector<NativeHandle>& foreign, std::vector<std::string>& logs) {
        std::lock_guard<std::mutex> lock(mu_);
        Here(f);
        foreign_.clear();
        for (NativeHandle h : foreign) foreign_.insert(KeyOf(h));
        Receive(f);
        FinishLeaving(f);
        if (Active() && !f.studio) {
            if (!peersCar) RegisterLocalVehicle(f);
            for (auto it = sharing_.begin(); it != sharing_.end();) {
                const bool over = IdOf(it->handle) != 0 || f.now > it->until || !abi::DoesEntityExist(f.base, it->handle);
                if (!over) Ask(f, it->handle, Kind::Vehicle, Origin::Player, 0);  // the answer, and a wait after a no, are in there
                it = over ? sharing_.erase(it) : std::next(it);
            }
            TakeTheOtherSeat(f);
            if (abi::ElapsedMs(f.now, lastSeatsMs_) >= 200ULL) {
                lastSeatsMs_ = f.now;
                SeatPeds(f);
                AttachTrailers(f);
                Paint(f);
                Dress(f);
                SendHits(f);  // before the news of its owner, which would wipe a hit of this same moment
                ApplyDamage(f);
                if (Has(kCrashes)) TakeBeforeCrash(f);
            }
            TakeHits(f);
            RetireInherited(f);
            if (HandlesTraffic() && abi::ElapsedMs(f.now, lastScanMs_) >= (Fast() ? 250ULL : 400ULL) && share::TheShare().May(share::Work::Looking)) {
                lastScanMs_ = f.now;
                ScanTraffic(f, foreign);
            }
            Summary(f.now);
        }
        // At speed the game makes its traffic where this player is going to be. If that place is of another, it makes none.
        const bool there = Fast() && !rules_.OwnsCellAt(f.pos.x + lastSpeed_.x * 2.0f, f.pos.y + lastSpeed_.y * 2.0f);
        othersCell_.store(HandlesTraffic() && rules_.ShareAmbient() && (there || !rules_.OwnsCellAt(f.pos.x, f.pos.y)), std::memory_order_relaxed);
        Send(f.now, false);
        logs.insert(logs.end(), logs_.begin(), logs_.end());
        logs_.clear();
    }

    void SetSelf(const std::string& id) {
        std::lock_guard<std::mutex> lock(mu_);
        if (rules_.Self() != id) rules_.SetSelf(id);
    }

    std::string Self() const {
        std::lock_guard<std::mutex> lock(mu_);
        return rules_.Self();
    }

    /// Without a server: what was on its way when the session ended, and the car of somebody else where this player was, once it is left behind.
    void StepAlone(uintptr_t base) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!base || (tasks_.empty() && orphans_.empty() && lost_.empty() && leaving_.empty() && kept_.empty())) return;
        Frame f;
        f.base = base;
        f.now = Clock();
        f.ped = abi::GetLocalPlayerPed(base);
        if (!f.ped.IsValid()) return;
        if (abi::IsPedInAnyVehicle(base, f.ped)) f.vehicle = abi::GetVehiclePedIsIn(base, f.ped);
        f.pos = abi::GetEntityCoords(base, f.ped, true);
        PollTasks(f);
        FindLost(f);
        FinishLeaving(f);
    }

    /// The player left the server: nothing of the others stays in the world.
    void CleanupAll(uintptr_t base) {
        std::lock_guard<std::mutex> lock(mu_);
        const NativeHandle ped = base ? abi::GetLocalPlayerPed(base) : NativeHandle{};
        const NativeHandle inside = ped.IsValid() && abi::IsPedInAnyVehicle(base, ped) ? abi::GetVehiclePedIsIn(base, ped) : NativeHandle{};
        NativeHandle stays{};
        for (const auto& kv : rules_.Copies()) {
            const auto it = bodies_.find(kv.first);
            if (it == bodies_.end() || (!it->second.created && rules_.Mine(kv.second))) continue;
            if (inside.IsValid() && it->second.handle == inside && base) {
                // Nobody moves it any more, and the one of somebody else goes away once it is left behind.
                LetGo(base, it->second);
                if (!rules_.Mine(kv.second)) stays = inside;
            } else {
                DeleteNow(base, it->second.handle, kv.second.kind, inside);
            }
        }
        for (Leaving& l : leaving_) DeleteNow(base, l.handle, l.kind, inside);
        for (NativeHandle h : kept_) if (h == inside) stays = h; else DeleteNow(base, h, Kind::Vehicle, inside);
        leaving_.clear();
        sharing_.clear();
        kept_.clear();
        if (stays.IsValid()) kept_.push_back(stays);
        bodies_.clear();
        byHandle_.clear();
        asked_.clear();
        waitUntil_.clear();
        refusals_.clear();
        carCrowd_.Forget();
        pedCrowd_.Forget();
        carShare_.store(1.0f, std::memory_order_relaxed);
        pedShare_.store(1.0f, std::memory_order_relaxed);
        toClear_.clear();
        lost_.clear();
        journal_.Clear();
        refusedCar_ = NativeHandle{};
        const std::string self = rules_.Self();
        rules_ = Registry(FirstRequest());
        rules_.SetSelf(self);
        mode_.store(Mode::Off, std::memory_order_release);
        othersCell_.store(false, std::memory_order_relaxed);
        busy_.store(false, std::memory_order_relaxed);
        wants_.store(false, std::memory_order_relaxed);
        std::lock_guard<std::mutex> net(netMu_);
        outbox_.clear();
        looks_.clear();
        given_.clear();
        // What came after the last connection already belongs to the next server.
        size_t from = inbox_.size();
        while (from > 0 && inbox_[from - 1].tag != 0) --from;
        inbox_.erase(inbox_.begin(), inbox_.begin() + static_cast<std::ptrdiff_t>(from > 0 ? from - 1 : inbox_.size()));
    }

private:
    /// The same bits as kPart... in LiveWire.h.
    static constexpr uint32_t kDents = 1, kCrashes = 64, kGlass = 128, kContact = 4096, kCabin = 8192, kCraft = 65536, kTasks = 1073741824u;
    bool Has(uint64_t part) const { return (liveParts_.load(std::memory_order_relaxed) & part) != 0; }

    using Key = std::pair<uint64_t, uint64_t>;
    struct In { uint8_t tag = 0; std::vector<uint8_t> payload; ULONGLONG at = 0; };
    struct Look { Bytes bytes; ULONGLONG at = 0; bool server = false; };
    static Bytes LookFrom(const std::vector<uint32_t>& items, uint32_t preset) {
        detail::Writer w;
        w.U32(preset);
        for (const uint32_t v : items) w.U32(v);
        return std::move(w.b);
    }
    struct Task {
        uint32_t netId = 0;
        Kind kind = Kind::Vehicle;
        uint64_t model = 0;
        uint64_t ptr = 0;
        ULONGLONG since = 0;
        uint8_t peak = 0;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        uint32_t turn = 0;                  // of its slot
        std::vector<NativeHandle> before;   // equal ones that were already there
        NativeHandle made{};                // it is there, and waits for a frame with time to be dressed
    };
    /// The game made it and the answer was missed. It appears later with nobody in charge of it.
    struct Lost { Task task; ULONGLONG since = 0, nextMs = 0; };
    /// Not to be asked for until then. A player that gets into it does not wait for what was said to the traffic.
    struct Wait { ULONGLONG until = 0; bool traffic = false; };
    /// How often there was no room for one of the traffic, and since when.
    struct Refusals { int times = 0; ULONGLONG since = 0; };
    struct Sharing { NativeHandle handle{}; ULONGLONG until = 0; };
    struct Leaving { NativeHandle handle{}; Kind kind = Kind::Vehicle; ULONGLONG since = 0; const char* why = ""; uint32_t netId = 0; };
    struct Asked { NativeHandle handle{}; ULONGLONG since = 0; };

    // The server says when there is no room, and makes it when the new one is closer. These only keep a client from asking for a city.
    // The server decides how many: see /trafficlimit. With 72 here, the 90 that it allows were never reached, and it was never asked
    // to change one that was far away for one that is near.
    static constexpr size_t kMaxOwnTraffic = 128, kMaxOwnPeds = 128;
    static constexpr double kRegisterMeters = 180.0, kRegisterPedMeters = 110.0, kRemoveMeters = 180.0;
    static constexpr int kAsksPerScan = 12, kRefusedMost = 3;
    static constexpr double kRefusedMeters = 60.0;
    static constexpr ULONGLONG kRefusedMs = 6000ULL;
    static constexpr size_t kMostTasks = 3, kMostTasksFast = 5, kMostModels = 12, kMostBrisk = 32;
    static constexpr double kBriskSpeed = 8.0, kFastSpeed = 12.0, kFarthestRegister = 270.0;

    bool Fast() const { return std::hypot(lastSpeed_.x, lastSpeed_.y) > kFastSpeed; }
    /// How far it is for what matters: what comes counts as nearer.
    double Soon(const Pose& p) const { return NearSoon(p.x - lastPos_.x, p.y - lastPos_.y, p.vx - lastSpeed_.x, p.vy - lastSpeed_.y); }
    /// At speed the others have to be told of what is farther away, so that it is there when they arrive.
    double ReachMeters() const { return (std::min)(kFarthestRegister, kRegisterMeters + 1.5 * std::hypot(lastSpeed_.x, lastSpeed_.y)); }
    /// Two equal ones in one place could not be told apart when the answer of the game is missed.
    bool BeingMade(Kind kind, uint64_t model, float x, float y) const {
        return std::any_of(tasks_.begin(), tasks_.end(), [&](const Task& t) { return t.kind == kind && t.model == model && std::hypot(t.x - x, t.y - y) < 12.0f; });
    }
    // How the traffic of the game itself drives: the value that its own code gives to drivers without a destination.
    static constexpr uint32_t kDriveLikeTraffic = 0x00104083;
    static constexpr int kMostOrders = 3;
    static constexpr ULONGLONG kOrderAgainMs = 5000ULL, kIdleMs = 8000ULL, kStandingMs = 45000ULL;
    static constexpr ULONGLONG kTaskTimeoutMs = 1500ULL, kLostMs = 10000ULL;

    static bool IsRegistryId(uint32_t id) { return (id & 0xFFF00000u) == 0xE0000000u; }
    static Key KeyOf(NativeHandle h) { return {h.lo, h.hi}; }
    static uint32_t FirstRequest() {
        LARGE_INTEGER q{};
        QueryPerformanceCounter(&q);
        return static_cast<uint32_t>(q.QuadPart * 2654435761ULL) & 0x3FFFFFFFu;
    }

    void Push(In in) {
        std::lock_guard<std::mutex> lock(netMu_);
        // While the game loads nobody reads. A pose can be lost; who appears, leaves or changes hands is only told once.
        if (inbox_.size() < 20000 || in.tag != static_cast<uint8_t>(Msg::Snapshot)) inbox_.push_back(std::move(in));
    }

    void Log(const std::string& text) { if (logs_.size() < 200) logs_.push_back("[ent] " + text); }

    // ---- The log of the world: scarlett_world.jsonl

    void Here(const Frame& f) {
        lastPos_ = f.pos;
        lastSpeed_ = abi::GetEntityVelocity(f.base, f.vehicle.IsValid() ? f.vehicle : f.ped);
        journal_.Here(f.pos, lastSpeed_);
    }

    template <class More>
    void Tell(const char* what, const Registry::Copy& c, More more) const {
        journal_.Tell(what, c.kind, c.netId, c.model, F(c.pose.x), F(c.pose.y), F(c.pose.z), [&](Journal::Line& l) {
            l.Text("own", c.owner.substr(0, 8));
            if (c.origin != Origin::Ambient) l.Int("o", static_cast<int>(c.origin));
            more(l);
        });
    }
    void Trace(const char* what, uint32_t netId, const std::string& extra) {
        const Registry::Copy* c = rules_.Find(netId);
        if (c != nullptr) Tell(what, *c, [&](Journal::Line& l) { if (!extra.empty()) l.Text("why", extra); });
    }

    /// Once per second, at the same time in every game: all there is and where. The differences between two games come from here.
    /// Each one: number, 1 of this game, 0 a copy or 2 not made yet, and its place.
    void View(const Frame& f) {
        ++frames_;
        const int64_t second = scarlett::trace::ServerClock::Global().NowMs() / 1000;
        if (second == viewed_ || !journal_.On() || !HandlesTraffic()) return;
        viewed_ = second;
        const auto place = [&](const abi::Vec3& at) {
            using L = Journal::Line;
            return L::Number(at.x, 1) + "," + L::Number(at.y, 1) + "," + L::Number(at.z, 1) + "]";
        };
        std::string cars, npcs, own;
        int waiting = 0, empty = 0;
        std::vector<double> delays;
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& c = kv.second;
            const auto b = bodies_.find(kv.first);
            const bool here = b != bodies_.end() && b->second.handle.IsValid();
            abi::Vec3 at{F(c.pose.x), F(c.pose.y), F(c.pose.z), 0.0f};
            if (here) at = abi::GetEntityCoords(f.base, b->second.handle, true);
            waiting += here ? 0 : 1;
            if (here && !rules_.Mine(c) && c.pose.Moving()) delays.push_back(c.playback.DelayMs());
            empty += here && c.kind == Kind::Vehicle && c.origin == Origin::Ambient && c.pose.Speed() > 3.0 && !abi::GetPedInVehicleSeat(f.base, b->second.handle, -1).IsValid() ? 1 : 0;
            if (std::hypot(at.x - f.pos.x, at.y - f.pos.y) > 400.0f) continue;
            std::string& to = c.kind == Kind::Vehicle ? cars : npcs;
            to += (to.empty() ? "[" : ",[") + std::to_string(kv.first & 0xFFFFFu) + (rules_.Mine(c) ? ",1," : here ? ",0," : ",2,") + place(at);
        }
        for (const auto& kv : journal_.Locals()) {
            const NativeHandle h{kv.first.first, kv.first.second};
            if (!abi::DoesEntityExist(f.base, h)) continue;
            own += (own.empty() ? "[" : ",[") + std::string(kv.second.kind == Kind::Vehicle ? "0," : "1,") + place(abi::GetEntityCoords(f.base, h, true));
        }
        Journal::Line l = scarlett::trace::WorldLog::Event("me", "view");
        l.Text("who", rules_.Self().substr(0, 8));
        journal_.Place(l, f.pos.x, f.pos.y, f.pos.z);
        if (f.vehicle.IsValid()) l.Hex("car", IdOf(f.vehicle)).Int("seat", f.nativeSeat);
        l.Int("fps", frames_).Int("cell", rules_.OwnsCellAt(f.pos.x, f.pos.y) ? 1 : 0).Int("company", rules_.ShareAmbient() ? 1 : 0).Int("waiting", waiting).Int("empty", empty);
        l.Raw("share", "[" + std::to_string(static_cast<int>(carCrowd_.Share() * 100)) + "," + std::to_string(static_cast<int>(pedCrowd_.Share() * 100)) + "]");
        std::sort(delays.begin(), delays.end());
        l.Raw("hz", "[" + std::to_string(pace_.foot) + "," + std::to_string(pace_.cars) + "," + std::to_string(pace_.traffic) + "]").Int("delay", delays.empty() ? 0 : static_cast<int>(delays[delays.size() / 2]));
        l.Raw("cars", "[" + cars + "]").Raw("npcs", "[" + npcs + "]").Raw("own", "[" + own + "]");
        journal_.Write(l);
        frames_ = 0;
    }

    uint32_t IdOf(NativeHandle h) const {
        const auto it = byHandle_.find(KeyOf(h));
        return h.IsValid() && it != byHandle_.end() ? it->second : 0;
    }

    void Bind(uint32_t netId, Body& b, NativeHandle h) {
        b.handle = h;
        b.rideKnown = false;
        b.pedals = game::CopyPedals{};
        byHandle_[KeyOf(h)] = netId;
    }

    void Unbind(Body& b) {
        byHandle_.erase(KeyOf(b.handle));
        b.handle = NativeHandle{};
        b.placed = false;
        b.replacing = false;
        b.stateApplied = b.lightsHeld = false;
        b.attachedTo = 0;
        b.seatedIn = 0;
        b.dresser = PedDresser{};
        b.damage = scarlett::backend::VehicleVisualDamageState{};
    }

    void Send(ULONGLONG now, bool poses) {
        std::vector<Registry::Out> out;
        rules_.Step(now, out, poses);
        mode_.store(rules_.CurrentMode(), std::memory_order_release);
        if (!(rules_.Pace() == pace_)) {
            pace_ = rules_.Pace();
            footMs_.store(1000 / pace_.foot, std::memory_order_relaxed);
            Log("this server wants: on foot " + std::to_string(pace_.foot) + " Hz, cars " + std::to_string(pace_.cars) + " Hz, traffic and NPCs " + std::to_string(pace_.traffic) + " Hz");
        }
        if (out.empty()) return;
        std::lock_guard<std::mutex> lock(netMu_);
        if (outbox_.size() > 4000) outbox_.clear();
        for (Registry::Out& o : out) {
            if (o.tag == static_cast<uint8_t>(Msg::Snapshot)) ++poses_;
            outbox_.push_back(std::move(o));
        }
    }

    // ---- News from the server

    void Receive(const Frame& f) {
        std::vector<In> in;
        {
            std::lock_guard<std::mutex> lock(netMu_);
            in.swap(inbox_);
        }
        const Mode before = rules_.CurrentMode();
        for (const In& m : in) {
            if (m.tag == 0) rules_.OnNewSession(m.at);
            else rules_.OnMessage(m.tag, m.payload.data(), m.payload.size(), m.at);
        }
        if (rules_.CurrentMode() != before) {
            static const char* kNames[] = {"off", "vehicles", "traffic", "all"};
            Log(std::string("mode ") + kNames[static_cast<int>(before)] + " -> " + kNames[static_cast<int>(rules_.CurrentMode())] +
                " generation=" + std::to_string(rules_.Generation()));
            mode_.store(rules_.CurrentMode(), std::memory_order_release);
        }
        for (const Registry::News& n : rules_.TakeNews()) {
            const Registry::Copy* c = rules_.Find(n.netId);
            if (c == nullptr) continue;
            if (n.appeared) Tell("heard", *c, [](Journal::Line&) {});
            else Tell("owner", *c, [&](Journal::Line& l) { l.Text("before", n.before.substr(0, 8)).Text("why", NamedTransfer(n.reason)); });
            if (n.reason == static_cast<uint8_t>(TransferReason::Stolen)) Stolen(f, *c);
        }
        for (const Registry::Removed& r : rules_.TakeRemoved()) Dispose(f, r);
        for (const Registry::Answer& a : rules_.TakeAnswers()) Answered(f, a);
        // It got the wheel after all, or left it: what was refused before says nothing of the next time.
        if (const Registry::Copy* c = deniedId_ != 0 ? rules_.Find(deniedId_) : nullptr; c == nullptr || rules_.Mine(*c) || f.nativeSeat != -1) deniedId_ = 0;
        for (uint32_t id : rules_.TakeDenied()) {
            Trace("denied", id, "");
            if (id == wantedId_ && wheelAnswer_ == 0) wheelAnswer_ = -1;
            const auto it = bodies_.find(id);
            if (it == bodies_.end() || !it->second.handle.IsValid() || it->second.handle != f.vehicle || f.nativeSeat != -1) continue;
            // The first refusals may only mean that the news of the previous driver leaving is still on its way.
            // The server says no once a second, and the network may lose some of them for a moment.
            if (deniedId_ != id || f.now - lastDeniedMs_ > 4000ULL) { deniedId_ = id; deniedSinceMs_ = f.now; }
            lastDeniedMs_ = f.now;
            moveOver_ = f.now - deniedSinceMs_ >= 700ULL;
        }
    }

    /// The wheel changed hands by force: either this player got it, or whoever took it is about to pull this player out.
    void Stolen(const Frame& f, const Registry::Copy& c) {
        if (rules_.Mine(c)) { if (c.netId == wantedId_) wheelAnswer_ = 1; return; }
        const auto it = bodies_.find(c.netId);
        if (it == bodies_.end() || !it->second.handle.IsValid() || it->second.handle != f.vehicle || f.nativeSeat != -1) return;
        robber_ = c.owner;
        moveOver_ = false;
        game::TaskLeaveAnyVehicle(f.base, f.ped, 0, 0);
        Log("somebody took this car: getting out");
    }

    void Dispose(const Frame& f, const Registry::Removed& r) {
        const auto it = bodies_.find(r.copy.netId);
        const char* why = r.why == Registry::Gone::Reset ? "another mode or session" : NamedDespawn(r.reason);
        Tell("despawn", r.copy, [&](Journal::Line& l) {
            l.Text("why", why).Int("mine", r.mine ? 1 : 0).Int("here", it != bodies_.end() && it->second.handle.IsValid() ? 1 : 0).Int("age", static_cast<long long>(f.now - r.copy.heardMs));
        });
        if (it == bodies_.end()) return;
        const Body b = it->second;
        bodies_.erase(it);
        if (!b.handle.IsValid()) return;
        byHandle_.erase(KeyOf(b.handle));
        // What this game generated and is still ours stays in the world, like before being registered.
        if (!b.created && (r.mine || r.why == Registry::Gone::Reset)) return;
        if (b.handle == f.vehicle && r.mine) { kept_.push_back(b.handle); return; }
        leaving_.push_back(Leaving{b.handle, r.copy.kind, f.now, why, r.copy.netId});
    }

    void Answered(const Frame& f, const Registry::Answer& a) {
        const auto it = asked_.find(a.request.requestId);
        if (it == asked_.end()) return;
        const NativeHandle h = it->second.handle;
        const ULONGLONG waited = f.now - it->second.since;
        asked_.erase(it);
        const auto tell = [&](const char* what, uint32_t netId) {
            const SpawnReq& q = a.request;
            journal_.Tell(what, q.kind, netId, q.model, F(q.x), F(q.y), F(q.z), [&](Journal::Line& l) {
                Journal::Handled(l, KeyOf(h));
                l.Int("rq", q.requestId).Int("ms", static_cast<long long>(waited));
                if (netId == 0) l.Text("why", Named(a.permit.result));
            });
        };
        if (a.permit.result != Permit::Granted) {
            const bool traffic = a.request.origin == Origin::Ambient;
            tell("refused", 0);
            if (traffic && a.permit.result == Permit::Quota && refusals_.size() < 400) {
                Refusals& r = refusals_[KeyOf(h)];
                if (r.times++ == 0) r.since = f.now;
            }
            // What comes at speed is here before the usual wait is over, and what was refused was the moment and not the car.
            const Pose there = abi::DoesEntityExist(f.base, h) ? ReadPose(f.base, h) : Pose{};
            const bool comes = traffic && Fast() && Soon(there) + 20.0 < std::hypot(there.x - f.pos.x, there.y - f.pos.y);
            const ULONGLONG wait = comes ? 500ULL : a.permit.result == Permit::Quota ? (traffic ? 3000ULL : 8000ULL) : 2500ULL;
            waitUntil_[KeyOf(h)] = Wait{f.now + wait, traffic};
            ++refused_;
            // One of the traffic that had no room. Now that a player is in it, it is asked for again as the car of a player.
            if (h == f.vehicle && !traffic) {
                refusedCar_ = h;
                Log("the server refused this vehicle, result=" + std::to_string(static_cast<int>(a.permit.result)));
            }
            return;
        }
        if (refusedCar_ == h) refusedCar_ = NativeHandle{};
        waitUntil_.erase(KeyOf(h));
        Registry::Copy* c = rules_.Find(a.permit.netId);
        if (c == nullptr) return;
        if (IdOf(h) != 0 || !abi::DoesEntityExist(f.base, h)) {
            rules_.Report(a.permit.netId, StateKind::Gone);
            return;
        }
        Body b;
        // One of our copies can end up registered as the player's car. It is still not a car of the game.
        b.created = made_.count(KeyOf(h)) != 0;
        Bind(a.permit.netId, b, h);
        b.placed = true;
        b.lookMs = f.now;
        bodies_[a.permit.netId] = b;
        if (forget_) forget_(h);
        if (c->origin != Origin::Ambient) Log("registered 0x" + Hex(a.permit.netId) + " model=0x" + Hex(c->model));
        tell("registered", a.permit.netId);
        journal_.Numbered(KeyOf(h));
    }

    static std::string Hex(uint64_t v) {
        char b[24];
        std::snprintf(b, sizeof(b), "%llX", static_cast<unsigned long long>(v));
        return b;
    }

    // ---- Creation of copies

    void CreateFailed(uint32_t netId, const char* why, ULONGLONG now) {
        const auto it = bodies_.find(netId);
        if (it == bodies_.end()) return;
        ++failed_;
        const bool again = it->second.retry.Failed(now);
        const Registry::Copy* c = rules_.Find(netId);
        if (c != nullptr) Tell("failed", *c, [&](Journal::Line& l) { l.Text("why", why).Int("times", it->second.retry.Fails()); });
        Log("create 0x" + Hex(netId) + " model=0x" + Hex(c ? c->model : 0) + " failed (" + why + ") attempt " +
            std::to_string(it->second.retry.Fails()) + (again ? "" : ", giving up"));
        if (again) return;
        if (it->second.replacing) { it->second.replacing = false; return; }
        rules_.Report(netId, StateKind::Failed);
        bodies_.erase(it);
    }

    void PollTasks(const Frame& f) {
        for (auto it = orphans_.begin(); it != orphans_.end();) {
            NativeHandle h{};
            uint8_t state = 0;
            const bool reused = abi::TaskSlots::Global().Turn(it->ptr) != it->turn;
            const bool done = !reused && abi::ReadCompletedPedTask(f.base, it->ptr, h, state);
            // Recycled without an answer: what it made may still appear, and nobody else would look for it.
            if (reused || (!done && state == 0 && f.now - it->since >= 450ULL)) {
                lost_.push_back(Lost{*it, f.now, 0});
                it = orphans_.erase(it);
                continue;
            }
            if (done && h.IsValid() && IdOf(h) == 0 && foreign_.count(KeyOf(h)) == 0 && h != f.vehicle && h != f.ped && abi::DoesEntityExist(f.base, h) &&
                abi::GetEntityModel(f.base, h) == it->model)
                leaving_.push_back(Leaving{h, it->kind, f.now, "its answer came late", it->netId});
            if (done || state == 6 || state == 7 || f.now - it->since > 20000ULL) it = orphans_.erase(it);
            else ++it;
        }
        for (size_t i = 0; i < tasks_.size();) {
            const size_t before = tasks_.size();
            PollTask(f, i);
            if (tasks_.size() == before) ++i;
        }
    }

    /// It takes it out of the list when there is an answer, or when there will be none.
    void PollTask(const Frame& f, size_t index) {
        Task& task = tasks_[index];
        const auto take = [&] { const Task t = task; tasks_.erase(tasks_.begin() + static_cast<std::ptrdiff_t>(index)); return t; };
        const Registry::Copy* c = rules_.Find(task.netId);
        const auto it = bodies_.find(task.netId);
        if (c == nullptr || it == bodies_.end() || rules_.Mine(*c)) {
            const Task t = take();
            if (t.made.IsValid()) leaving_.push_back(Leaving{t.made, t.kind, f.now, "its answer came late", t.netId});
            else orphans_.push_back(t);
            return;
        }
        if (task.made.IsValid()) {
            const bool there = abi::DoesEntityExist(f.base, task.made);
            if (there && !share::TheShare().May(share::Work::Arriving)) return;
            const Task t = take();
            if (there) Created(f, *c, it->second, t.made, t);
            else CreateFailed(t.netId, "the game removed it", f.now);
            return;
        }
        NativeHandle h{};
        uint8_t state = 0;
        // With several on their way, the game may give the slot of one that it has recycled to the next one.
        const bool reused = abi::TaskSlots::Global().Turn(task.ptr) != task.turn;
        const bool done = !reused && abi::ReadCompletedPedTask(f.base, task.ptr, h, state);
        const ULONGLONG age = abi::ElapsedMs(f.now, task.since);
        task.peak = (std::max)(task.peak, state);
        const bool swept = reused || (state == 0 && (task.peak != 0 || age >= 450ULL));  // the game already recycled the task
        if (!done && !swept && state != 6 && state != 7 && age <= kTaskTimeoutMs) return;
        const Task t = take();
        if (!done && swept) h = FindUnclaimed(f, t);
        const bool good = h.IsValid() && IdOf(h) == 0 && h != f.vehicle && h != f.ped && abi::DoesEntityExist(f.base, h) &&
            abi::GetEntityModel(f.base, h) == t.model;
        if (!good) {
            if (!done && state != 6 && state != 7) {
                if (swept) lost_.push_back(Lost{t, f.now, 0});
                else orphans_.push_back(t);
            }
            CreateFailed(t.netId, done ? "another entity came back" : state >= 6 ? "the game cancelled it" : "no answer", f.now);
            return;
        }
        if (!share::TheShare().May(share::Work::Arriving)) {
            // The game may give its slot to another one: from here on only what it made counts.
            tasks_.insert(tasks_.begin() + static_cast<std::ptrdiff_t>(index), t)->made = h;
            return;
        }
        Created(f, *c, it->second, h, t);
    }

    /// We are in this vehicle, or on our way in.
    static bool Uses(const Frame& f, NativeHandle h) { return h == f.vehicle || abi::GetVehiclePedIsEntering(f.base, f.ped) == h; }

    /// Everything with that model around a place.
    static std::vector<NativeHandle> LikeIt(uintptr_t base, Kind kind, uint64_t model, float x, float y, float z) {
        NativeHandle around[48]{};
        const abi::Vec3 at{x, y, z, 0.0f};
        const int n = kind == Kind::Vehicle ? abi::EnumNearbyVehicles(base, at, 6.0f, around, 48) : abi::EnumNearbyPeds(base, at, 4.0f, around, 48);
        std::vector<NativeHandle> out;
        for (int i = 0; i < n; ++i)
            if (around[i].IsValid() && abi::DoesEntityExist(base, around[i]) && abi::GetEntityModel(base, around[i]) == model) out.push_back(around[i]);
        return out;
    }

    /// What appeared where we asked for it. Taking one that was already there gave parked cars that did not obey.
    NativeHandle FindUnclaimed(const Frame& f, const Task& t) const {
        for (NativeHandle h : LikeIt(f.base, t.kind, t.model, t.x, t.y, t.z)) {
            if (h == f.ped || h == f.vehicle || IdOf(h) != 0 || foreign_.count(KeyOf(h)) != 0) continue;
            if (std::find(t.before.begin(), t.before.end(), h) != t.before.end()) continue;
            if (std::any_of(leaving_.begin(), leaving_.end(), [&](const Leaving& l) { return l.handle == h; })) continue;
            if (t.kind == Kind::Vehicle ? HasOccupant(f.base, h) : abi::IsPedAPlayer(f.base, h) || abi::IsPedInAnyVehicle(f.base, h)) continue;
            return h;
        }
        return NativeHandle{};
    }

    /// An entity whose answer was missed used to stay in the world for good: a duplicate that nobody moves or deletes.
    void FindLost(const Frame& f) {
        for (auto it = lost_.begin(); it != lost_.end();) {
            if (f.now - it->since > kLostMs) { it = lost_.erase(it); continue; }
            const Task& t = it->task;
            // Another equal one is being made right there. It could be that one.
            const bool wait = f.now < it->nextMs || BeingMade(t.kind, t.model, t.x, t.y);
            if (wait) { ++it; continue; }
            it->nextMs = f.now + 200ULL;
            const NativeHandle h = FindUnclaimed(f, t);
            if (!h.IsValid()) { ++it; continue; }
            const Registry::Copy* c = rules_.Find(t.netId);
            const auto b = bodies_.find(t.netId);
            const bool useful = c != nullptr && !rules_.Mine(*c) && c->model == t.model && b != bodies_.end() && !b->second.handle.IsValid();
            ++late_;
            if (useful) Created(f, *c, b->second, h, t);
            else leaving_.push_back(Leaving{h, t.kind, f.now, "found late and not needed", t.netId});
            it = lost_.erase(it);
        }
    }

    void Created(const Frame& f, const Registry::Copy& c, Body& b, NativeHandle h, const Task& t) {
        abi::SetEntityAsMissionEntity(f.base, h, true, true);
        if (b.replacing && b.handle.IsValid() && Uses(f, b.handle)) {
            // We got in while the new one was on its way. Changing it now would leave us in a car that nobody else sees.
            b.replacing = false;
            Trace("kept", c.netId, "we are in it");
            leaving_.push_back(Leaving{h, c.kind, f.now, "we are in the old one", c.netId});
            return;
        }
        const int replaced = b.replaced, rebuilt = b.rebuilt;
        const bool tough = b.tough || (b.replacing && b.unexplained);
        if (b.replacing && b.handle.IsValid()) {
            const NativeHandle old = b.handle;
            Unbind(b);
            abi::SetEntityCollision(f.base, old, false);  // both are in the same place for a moment
            leaving_.push_back(Leaving{old, c.kind, f.now, "replaced", c.netId});
        }
        const int fails = b.retry.Fails();
        b = Body{};
        b.replaced = replaced;
        b.rebuilt = rebuilt;
        b.tough = tough;
        if (tough) abi::SetEntityInvincible(f.base, h, true);
        b.created = true;
        b.createdMs = f.now;
        made_.insert(KeyOf(h));
        Bind(c.netId, b, h);
        if (c.kind == Kind::Vehicle) {
            if (evict_ && c.origin != Origin::Ambient) evict_(f.base, c.model, F(c.pose.x), F(c.pose.y), F(c.pose.z), h);
            for (int32_t s = -1; s <= 3; ++s) {
                NativeHandle who = abi::GetPedInVehicleSeat(f.base, h, s);
                if (who.IsValid() && who != f.ped && IdOf(who) == 0 && !abi::IsPedAPlayer(f.base, who) && !abi::IsEntityAMissionEntity(f.base, who))
                    abi::SafeDeletePed(f.base, who);
            }
            {
                std::lock_guard<std::mutex> net(netMu_);
                const auto now = looks_.find(c.netId);
                b.look = now != looks_.end() ? now->second.bytes : c.metadata;
                if (now != looks_.end()) now->second.server = false;
            }
            WearVehicleLook(f.base, h, b.look);
            if (c.origin != Origin::Ambient) StartDressing(f, c.netId, b);
            Hurt(f, c, b);  // in a moment it may be ours, and then nobody tells it any more
            RemoveTwin(f, c, h);
        } else {
            abi::SetBlockingOfNonTemporaryEvents(f.base, h, true);
            abi::SetPedFleeAttributes(f.base, h, 0, false);
            abi::SetPedCanRagdoll(f.base, h, true);
            b.probeHealth = c.health > 0 ? c.health : 200;
        }
        ++created_;
        rules_.Ready(c.netId);
        if (c.origin != Origin::Ambient) Log("copy 0x" + Hex(c.netId) + " of " + c.owner + " created, model=0x" + Hex(c.model));
        Tell("made", c, [&](Journal::Line& l) {
            // Since this game knew of it, since the game was asked for it, and how often that went wrong before.
            l.Int("ms", static_cast<long long>(f.now - c.heardMs)).Int("task", static_cast<long long>(f.now - t.since));
            if (fails > 0) l.Int("fails", fails);
            if (replaced > 0 || rebuilt > 0) l.Text("why", "instead of another one");
        });
    }

    /// This game may have generated the same parked car on its own. Two in one place would push each other away.
    void RemoveTwin(const Frame& f, const Registry::Copy& c, NativeHandle keep) {
        NativeHandle around[32]{};
        const abi::Vec3 at{F(c.pose.x), F(c.pose.y), F(c.pose.z), 0.0f};
        const int n = abi::EnumNearbyVehicles(f.base, at, 3.0f, around, 32);
        for (int i = 0; i < n; ++i) {
            const NativeHandle h = around[i];
            if (!h.IsValid() || h == keep || h == f.vehicle || IdOf(h) != 0 || !abi::DoesEntityExist(f.base, h) ||
                abi::GetEntityModel(f.base, h) != c.model || abi::IsEntityAMissionEntity(f.base, h) || HasOccupant(f.base, h)) continue;
            leaving_.push_back(Leaving{h, Kind::Vehicle, f.now, "twin of a copy", c.netId});
        }
    }

    static bool HasOccupant(uintptr_t base, NativeHandle veh) {
        for (int32_t s = -1; s <= 3; ++s) if (abi::GetPedInVehicleSeat(base, veh, s).IsValid()) return true;
        return false;
    }

    /// What is kept on the copy of somebody else, and the game would keep for ever.
    static void LetGo(uintptr_t base, Body& b) {
        if (b.lightsHeld) { b.lightsHeld = false; live::FreeLights(base, b.handle); }
        b.pedals.Release(base, b.handle);
        if (b.tough) { b.tough = false; abi::SetEntityInvincible(base, b.handle, false); }
    }

    static void DeleteNow(uintptr_t base, NativeHandle h, Kind kind, NativeHandle inside) {
        if (!base || !h.IsValid() || h == inside || !abi::DoesEntityExist(base, h)) return;
        if (kind == Kind::Vehicle) abi::SafeDeleteVehicle(base, h);
        else abi::SafeDeletePed(base, h);
    }

    /// Vehicles wait until whoever is inside has been moved out. Deleting them earlier would take that person too.
    void FinishLeaving(const Frame& f) {
        for (auto it = made_.begin(); it != made_.end();)
            it = byHandle_.count(*it) == 0 && !abi::DoesEntityExist(f.base, NativeHandle{it->first, it->second}) ? made_.erase(it) : std::next(it);
        // The car that the player was driving when the registry was switched off. It goes away once it is left behind.
        for (auto it = kept_.begin(); it != kept_.end();) {
            const bool gone = !abi::DoesEntityExist(f.base, *it);
            if (!gone && IdOf(*it) == 0) {
                if (*it == f.vehicle || HasOccupant(f.base, *it) || Seen(f, ReadPose(f.base, *it), 150.0f)) { ++it; continue; }
                leaving_.push_back(Leaving{*it, Kind::Vehicle, f.now, "left behind"});
            }
            it = kept_.erase(it);
        }
        int budget = 4;
        for (auto it = leaving_.begin(); it != leaving_.end();) {
            if (!it->handle.IsValid() || !abi::DoesEntityExist(f.base, it->handle) || IdOf(it->handle) != 0) { it = leaving_.erase(it); continue; }
            // Nor while this player gets in: it would disappear with the door open.
            const bool wait = it->kind == Kind::Vehicle ?
                Uses(f, it->handle) || (f.now - it->since < 3000ULL && HasOccupant(f.base, it->handle)) : it->handle == f.vehicle;
            if (wait || budget <= 0) { ++it; continue; }
            --budget;
            if (journal_.On()) {
                const abi::Vec3 at = abi::GetEntityCoords(f.base, it->handle, true);
                Pose p;
                p.x = at.x; p.y = at.y; p.z = at.z;
                journal_.Tell("deleted", it->kind, it->netId, abi::GetEntityModel(f.base, it->handle), at.x, at.y, at.z, [&](Journal::Line& l) {
                    l.Text("why", it->why).Int("sight", Seen(f, p, 150.0f) ? 1 : 0);
                    if (it->netId == 0) Journal::Handled(l, KeyOf(it->handle));
                });
                journal_.Ours(KeyOf(it->handle));
            }
            DeleteNow(f.base, it->handle, it->kind, f.vehicle);
            it = leaving_.erase(it);
        }
    }

    // ---- What is ours

    bool Ask(const Frame& f, NativeHandle h, Kind kind, Origin origin, uint16_t flags) {
        const Key key = KeyOf(h);
        for (const auto& kv : asked_) if (kv.second.handle == h) return false;
        const auto wait = waitUntil_.find(key);
        const bool traffic = origin == Origin::Ambient;
        if (wait != waitUntil_.end() && f.now < wait->second.until && (traffic || !wait->second.traffic)) return false;
        SpawnReq q;
        q.kind = kind;
        q.origin = origin;
        q.flags = flags;
        q.model = abi::GetEntityModel(f.base, h);
        if (q.model == 0) return false;
        const Pose p = ReadPose(f.base, h);
        q.x = p.x; q.y = p.y; q.z = p.z;
        q.heading = p.yaw;
        q.health = (std::max)(1, abi::GetEntityHealth(f.base, h));
        q.metadata = kind == Kind::Vehicle ? VehicleLook(f.base, h) : Encode(ReadPedLook(f.base, h));
        asked_[rules_.RequestSpawn(q)] = Asked{h, f.now};
        waitUntil_[key] = Wait{f.now + 6000ULL, traffic};  // the answer normally arrives long before
        return true;
    }

    void RegisterLocalVehicle(const Frame& f) {
        if (asked_.size() > rules_.PendingRequests()) {
            // A change of mode discarded them.
            asked_.clear();
            waitUntil_.clear();
        }
        if (!f.vehicle.IsValid() || !abi::DoesEntityExist(f.base, f.vehicle)) return;
        for (auto it = leaving_.begin(); it != leaving_.end(); ++it) {
            if (it->handle != f.vehicle) continue;
            if (f.nativeSeat != -1) return;
            leaving_.erase(it);  // it was going away, but somebody drives it now
            break;
        }
        if (IdOf(f.vehicle) == 0) Ask(f, f.vehicle, Kind::Vehicle, Origin::Player, 0);
        NativeHandle trailer{};
        if (HandlesPeds() && f.nativeSeat == -1 && abi::GetVehicleTrailerVehicle(f.base, f.vehicle, trailer) && IdOf(trailer) == 0)
            Ask(f, trailer, Kind::Vehicle, Origin::Player, kSpawnTrailer);
    }

    /// The server gave the wheel to somebody who sat down first.
    void TakeTheOtherSeat(const Frame& f) {
        if (!moveOver_) return;
        moveOver_ = false;
        deniedId_ = 0;
        const Registry::Copy* c = rules_.Find(IdOf(f.vehicle));
        if (c == nullptr || rules_.Mine(*c)) return;
        if (!f.vehicle.IsValid() || f.nativeSeat != -1) return;
        const int32_t seats = abi::GetVehicleMaxNumberOfPassengers(f.base, f.vehicle);
        for (int32_t s = 0; s < seats; ++s) {
            if (!abi::IsVehicleSeatFree(f.base, f.vehicle, s)) continue;
            abi::TaskWarpPedIntoVehicle(f.base, f.ped, f.vehicle, s);
            Log("the wheel belongs to somebody else: moved to seat " + std::to_string(s + 1));
            return;
        }
        abi::ClearPedTasksImmediately(f.base, f.ped);  // no room: out of the vehicle
    }

    void SampleOwned(const Frame& f, Registry::Copy& c, Body& b) {
        const bool atWheel = b.handle == f.vehicle && f.nativeSeat == -1;
        LetGo(f.base, b);
        // In between it is enough to notice that something parked starts to move.
        if (!rules_.PoseDue(c, f.now) && abi::ElapsedMs(f.now, b.sampledMs) < 90ULL) return;
        b.sampledMs = f.now;
        if (b.created && b.inheritedMs == 0) {
            b.inheritedMs = f.now;
            // As a copy it only listened to orders. Now nobody gives them.
            if (attackers_ && c.kind == Kind::Ped && taskedIds_.count(c.netId) == 0) abi::SetBlockingOfNonTemporaryEvents(f.base, b.handle, false);
        }
        if (b.inheritedMs != 0 && attackers_ && c.kind == Kind::Ped) SendOnItsWay(f, c, b);
        const float steer = c.pose.steer;
        c.pose = ReadPose(f.base, b.handle);
        // Whoever travels in a registered vehicle is moved by it: once per second is enough.
        if (c.kind == Kind::Ped && IdOf(abi::GetVehiclePedIsIn(f.base, b.handle)) != 0) c.pose = Still(c.pose);
        c.health = abi::GetEntityHealth(f.base, b.handle);
        const bool dead = abi::IsEntityDead(f.base, b.handle);
        if (c.kind == Kind::Vehicle) {
            c.pose.forward = atWheel ? driving_.forward : F(-std::sin(c.pose.yaw) * c.pose.vx + std::cos(c.pose.yaw) * c.pose.vy);
            c.pose.steer = atWheel ? driving_.steer : steer * 0.8f;
            if (atWheel) c.stateFlags = driving_.flags;
        }
        if (abi::ElapsedMs(f.now, b.detailsMs) >= 400ULL) {
            b.detailsMs = f.now;
            if (c.kind == Kind::Vehicle) SampleVehicleDetails(f, c, b, atWheel);
            else SamplePedDetails(f, c, b);
        }
        c.stateFlags = dead ? (c.stateFlags | kFlagDead) : (c.stateFlags & ~kFlagDead);
    }

    void SampleVehicleDetails(const Frame& f, Registry::Copy& c, Body& b, bool atWheel) {
        using namespace scarlett::peers;
        if (!atWheel) {
            c.stateFlags = (abi::GetIsVehicleEngineRunning(f.base, b.handle) ? kVehFlagEngineOn : 0u) |
                (abi::IsVehicleSirenOn(f.base, b.handle) ? kVehFlagSiren : 0u);
        }
        std::vector<Seat> seats;
        for (int32_t s = -1; s <= 3; ++s) {
            const uint32_t id = IdOf(abi::GetPedInVehicleSeat(f.base, b.handle, s));
            const Registry::Copy* ped = id != 0 ? rules_.Find(id) : nullptr;
            if (ped == nullptr || ped->kind != Kind::Ped) continue;
            Seat seat;
            seat.seat = static_cast<int8_t>(s + 1);
            seat.netId = id;
            seats.push_back(seat);
        }
        bool changed = seats.size() != c.seats.size();
        for (size_t i = 0; !changed && i < seats.size(); ++i) changed = seats[i].netId != c.seats[i].netId || seats[i].seat != c.seats[i].seat;
        c.seats = std::move(seats);
        scarlett::backend::VehicleVisualDamageState now{};
        if (backend_ != nullptr && backend_->SampleVehicleVisualDamage(b.handle, now)) {
            const VehicleDamage d = FromGame(now);
            changed = changed || !c.hasDamage || std::abs(d.engine - c.damage.engine) > 35 || std::abs(d.body - c.damage.body) > 35 ||
                d.tyres != c.damage.tyres || d.doors != c.damage.doors || d.windows != c.damage.windows;
            c.damage = d;
            c.hasDamage = true;
            b.damage = now;
        }
        c.detailsChanged = c.detailsChanged || changed;
        NativeHandle trailer{};
        if (abi::GetVehicleTrailerVehicle(f.base, b.handle, trailer)) {
            Registry::Copy* t = rules_.Find(IdOf(trailer));
            if (t != nullptr && rules_.Mine(*t)) t->linked = c.netId;
        }
        if (c.linked != 0) {
            const auto truck = bodies_.find(c.linked);
            NativeHandle pulled{};
            if (truck == bodies_.end() || !truck->second.handle.IsValid() ||
                !abi::GetVehicleTrailerVehicle(f.base, truck->second.handle, pulled) || pulled != b.handle) c.linked = 0;
        }
    }

    /// A copy puts on what its original wears, also when it goes in a car.
    void Dress(const Frame& f, const Registry::Copy& c, Body& b, int& loading) {
        const bool before = b.dresser.Loading();
        PedDresser::Result r;
        if (b.dresser.Step(f.base, b.handle, c.metadata, c.lookVersion, b.createdMs, f.now, loading, r)) {
            ++(r.exact ? alike_ : unlike_);
            Tell("dressed", c, [&](Journal::Line& l) {
                l.Text("how", r.how).Int("exact", r.exact ? 1 : 0).Int("same", r.same).Int("of", r.of).Int("ms", static_cast<long long>(r.ms)).Int("tries", r.tries);
            });
        }
        loading += (b.dresser.Loading() ? 1 : 0) - (before ? 1 : 0);
    }

    /// What it wears was read when it was registered, and one that has just appeared may still be without clothes.
    void ReadLookAgain(const Frame& f, Registry::Copy& c, Body& b) {
        if (b.created || b.looks >= 4 || abi::ElapsedMs(f.now, b.lookMs) < 2000ULL) return;
        b.lookMs = f.now;
        ++b.looks;
        const PedLook look = ReadPedLook(f.base, b.handle);
        if (look.Empty()) return;
        const Bytes now = Encode(look);
        const bool other = now != c.metadata;
        if (other) {
            c.metadata = now;
            c.lookLeft = 3;  // a message may get lost
            c.detailsChanged = true;
        } else {
            b.looks = 4;
        }
        Tell("look", c, [&](Journal::Line& l) {
            l.Int("changed", other ? 1 : 0).Int("pieces", static_cast<long long>(look.pieces.size())).Int("outfits", static_cast<long long>(look.assets.size()));
            if (!look.assets.empty()) l.Hex("outfit", look.assets.front().w[0]);
        });
    }

    void SamplePedDetails(const Frame& f, Registry::Copy& c, Body& b) {
        ReadLookAgain(f, c, b);
        const bool walking = !abi::IsPedInAnyVehicle(f.base, b.handle);
        if (walking) c.linked = 0;  // it got out: before, it went on belonging to that vehicle and never got the order to walk
        c.scenario = walking && abi::IsPedActiveInScenario(f.base, b.handle, false) ? abi::GetPedScenarioType(f.base, b.handle) : 0u;
        const bool cop = abi::GetPedRelationshipGroupHash(f.base, b.handle) == abi::JoaatLower("COP");
        c.stateFlags = (cop ? kFlagCop : 0u) | (walking && abi::IsPedFleeing(f.base, b.handle) ? kFlagFleeing : 0u);
    }

    /// A copy does nothing by itself. When it changes hands, its driver goes on driving and whoever walked goes on walking.
    void SendOnItsWay(const Frame& f, const Registry::Copy& c, Body& b) {
        // The one of a resource stays where it was put until it is told something else. It is not somebody of the street.
        if (taskedIds_.count(c.netId) != 0 || (c.origin == Origin::Script && Has(kTasks))) return;
        const NativeHandle car = abi::GetVehiclePedIsIn(f.base, b.handle);
        const abi::Vec3 v = abi::GetEntityVelocity(f.base, car.IsValid() ? car : b.handle);
        const float speed = std::hypot(v.x, v.y);
        // What it still moves at the beginning is what it had as a copy.
        if (b.sent > 0 && f.now - b.sentMs > 2500ULL && speed > 0.6f) b.wentMs = f.now;
        const ULONGLONG last = (std::max)(b.sentMs, b.wentMs);
        if (b.sent >= kMostOrders || (b.sent > 0 && f.now - last < kOrderAgainMs)) return;
        if (f.now < b.busyUntilMs || abi::IsPedDeadOrDying(f.base, b.handle)) return;
        if (car.IsValid()) {
            const uint32_t id = IdOf(car);
            const Registry::Copy* ride = id != 0 ? rules_.Find(id) : nullptr;
            if (ride == nullptr || !rules_.Mine(*ride) || abi::GetPedInVehicleSeat(f.base, car, -1) != b.handle || abi::IsEntityDead(f.base, car)) return;
            // As a copy its engine was off.
            abi::SetVehicleEngineOn(f.base, car, true, true, false);
            const auto body = bodies_.find(id);
            if (body != bodies_.end()) body->second.stateApplied = false;
            game::TaskVehicleDriveWander(f.base, b.handle, car, (std::max)(9.0f, (std::min)(28.0f, speed)), kDriveLikeTraffic, false);
        } else if (c.linked == 0) {
            game::TaskWanderStandard(f.base, b.handle, 10.0f, 10);
        } else {
            return;
        }
        ++b.sent;
        b.sentMs = f.now;
        Trace("sent", c.netId, car.IsValid() ? "drives on" : "walks on");
    }

    /// It is somebody else's again: from here on it only does what arrives.
    void BackToCopy(const Frame& f, Body& b) {
        if (b.inheritedMs != 0) abi::SetBlockingOfNonTemporaryEvents(f.base, b.handle, true);
        if (b.sent > 0) abi::ClearPedTasks(f.base, b.handle, false);
        b.inheritedMs = b.sentMs = b.wentMs = 0;
        b.sent = 0;
    }

    /// What it did not manage to make go on, or got stuck, is removed when nobody here is looking.
    void RetireInherited(const Frame& f) {
        if (abi::ElapsedMs(f.now, lastRetireMs_) < 1000ULL) return;
        lastRetireMs_ = f.now;
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& c = kv.second;
            const auto it = bodies_.find(kv.first);
            if (it == bodies_.end() || c.origin != Origin::Ambient || !rules_.Mine(c)) continue;
            Body& b = it->second;
            const bool idle = c.kind == Kind::Vehicle && c.seats.empty();
            if (!b.created || idle || b.inheritedMs == 0 || f.now - b.inheritedMs < kIdleMs || b.handle == f.vehicle) continue;
            if (Goes(f, c, b) || Waits(c)) continue;
            const bool seated = c.kind == Kind::Ped && abi::IsPedInAnyVehicle(f.base, b.handle);
            if (seated || Seen(f, c.pose, 60.0f)) continue;
            const uint32_t id = kv.first;
            std::vector<uint32_t> group{id};
            for (const Seat& s : c.seats) group.push_back(s.netId);
            for (uint32_t member : group) {
                const auto m = bodies_.find(member);
                const Registry::Copy* mc = rules_.Find(member);
                if (m == bodies_.end() || mc == nullptr) continue;
                leaving_.push_back(Leaving{m->second.handle, mc->kind, f.now - 3000ULL, "it stood still", member});
                byHandle_.erase(KeyOf(m->second.handle));
                bodies_.erase(m);
                rules_.Report(member, StateKind::Gone);
            }
            return;  // the list changed
        }
    }

    /// A resource stopped it, or whoever drives it: it stands still because it was told to.
    bool Waits(const Registry::Copy& c) const {
        return taskedIds_.count(c.netId) != 0 || std::any_of(c.seats.begin(), c.seats.end(), [&](const Seat& s) { return taskedIds_.count(s.netId) != 0; });
    }

    /// It does what it was told, or it is only waiting for a moment, as at a traffic light.
    bool Goes(const Frame& f, const Registry::Copy& c, const Body& b) const {
        const Body* who = &b;
        if (c.kind == Kind::Vehicle) {
            who = nullptr;
            for (const Seat& s : c.seats) {
                const auto it = bodies_.find(s.netId);
                if (s.seat == 0 && it != bodies_.end()) who = &it->second;
            }
        }
        return who != nullptr && who->wentMs != 0 && f.now - who->wentMs < kStandingMs;
    }

    static bool Seen(const Frame& f, const Pose& p, float closeMeters) {
        const float d = std::hypot(F(p.x) - f.pos.x, F(p.y) - f.pos.y);
        if (d < 15.0f) return true;
        float sx = 0.0f, sy = 0.0f;
        return d < closeMeters && abi::GetScreenCoordFromWorldCoord(f.base, F(p.x), F(p.y), F(p.z) + 0.8f, sx, sy) &&
            sx > -0.05f && sx < 1.05f && sy > -0.05f && sy < 1.05f;
    }

    // ---- Copies

    /// Without news nobody knows whether it keeps moving, so it waits where it was seen.
    static Pose Still(Pose p) {
        p.vx = p.vy = p.vz = 0.0f;
        p.forward = 0.0f;
        return p;
    }

    void MoveVehicle(const Frame& f, Registry::Copy& c, Body& b) {
        b.inheritedMs = 0;
        const bool inside = b.handle == f.vehicle;
        if (inside && f.nativeSeat == -1) { b.watch.Reset(); b.pedals.Release(f.base, b.handle); return; }  // the server is about to hand it over, or to say no
        Pose p;
        if (!c.playback.At(f.now, p)) p = Still(c.pose);
        b.craft = Has(kCraft);
        ApplyVehicleState(f.base, b, c.stateFlags, p.steer, c.origin == Origin::Ambient, f.now, Has(kCabin));
        if (b.lightsAskedMs != 0 && f.now - b.lightsAskedMs >= 400ULL) {
            b.lightsAskedMs = 0;
            using namespace scarlett::peers;
            char t[112];
            std::snprintf(t, sizeof(t), "lights of 0x%08X: its driver has low=%d high=%d engine=%d, this game shows low=%d high=%d", c.netId,
                (c.stateFlags & kVehFlagHeadlights) != 0 ? 1 : 0, (c.stateFlags & kVehFlagHighbeams) != 0 ? 1 : 0, (c.stateFlags & kVehFlagEngineOn) != 0 ? 1 : 0,
                game::VehicleMark(f.base, b.handle, game::kMarkLow) ? 1 : 0, game::VehicleMark(f.base, b.handle, game::kMarkHighBeam) ? 1 : 0);
            Log(t);
        }
        if (b.attachedTo != 0 || f.now < b.handsOffUntilMs) { b.watch.Reset(); return; }
        if (!inside && !p.Moving() && abi::GetVehiclePedIsEntering(f.base, f.ped) == b.handle) return;
        float error = 0.0f;
        const bool wasCarried = b.carry.On(), watchful = Has(kContact);
        const double metersAway = std::hypot(p.x - f.pos.x, p.y - f.pos.y);
        const bool careful = watchful && !inside && metersAway < 60.0;
        if (!careful) b.yields = false;  // otherwise it would go with its brake on while this player travels in it
        if (careful && (Touches(f, c, b, p) || Yields(f, c, b, p))) { b.watch.Reset(); return; }
        const Moved result = DriveCopy(f.base, b, p, metersAway, f.now, error, watchful, [&] { return WhatIsAt(f, b, p); });
        if (result == Moved::Waits) ++waits_;
        if (result == Moved::Floor) {
            ++floors_;
            Trace("floor", c.netId, "");
        }
        if (b.carry.On() != wasCarried) {
            carried_ += wasCarried ? 0u : 1u;
            Trace(wasCarried ? "carry-end" : "carry", c.netId, "");
        }
        if ((result == Moved::Snapped || result == Moved::Ignores) && c.origin == Origin::Ambient && (b.appliedFlags & scarlett::peers::kVehFlagEngineOn) != 0) {
            if (b.jumpedMs != 0 && f.now - b.jumpedMs < 10000ULL) { b.engineRestMs = f.now + 20000ULL; b.jumpedMs = 0; Trace("engine-rest", c.netId, ""); }
            else b.jumpedMs = f.now;
        }
        if (result == Moved::Snapped) {
            ++snaps_;
            if (abi::ElapsedMs(f.now, b.lastSnapLogMs) >= 1000ULL) {
                b.lastSnapLogMs = f.now;
                char t[96];
                std::snprintf(t, sizeof(t), "err=%.1f speed=%.1f delay=%.0f", error, p.Speed(), c.playback.DelayMs());
                Trace("snap", c.netId, t);
            }
        } else if (result == Moved::Ignores && b.replaced < 2 && !b.replacing && !inside && f.now - b.createdMs >= MotionWatch::kSettleMs) {
            b.replacing = true;
            ++b.replaced;
            ++replaced_;
            Log("copy 0x" + Hex(c.netId) + " does not obey its speed: creating another one");
            Trace("ignores", c.netId, "");
        }
        // Pushing an empty parked vehicle: ask for it, or it would be a wall.
        if (!p.Moving() && error > 0.4f && c.seats.empty() && f.vehicle.IsValid() && !inside && f.nativeSeat == -1 &&
            abi::ElapsedMs(f.now, b.lastPushMs) >= 2000ULL && std::hypot(F(p.x) - f.pos.x, F(p.y) - f.pos.y) < 8.0f) {
            b.lastPushMs = f.now;
            b.handsOffUntilMs = f.now + 700ULL;
            rules_.Claim(c.netId, ClaimReason::Interaction);
        }
    }

    /// The crash between the car of this player and a copy. @returns whether nobody has to pull the copy now.
    bool Touches(const Frame& f, const Registry::Copy& c, Body& b, const Pose& p) {
        if (!f.vehicle.IsValid() || f.nativeSeat != -1 || b.attachedTo != 0) { b.bump = Bump{}; return false; }
        const abi::Vec3 at = abi::GetEntityCoords(f.base, b.handle, true), v = abi::GetEntityVelocity(f.base, f.vehicle);
        const Bump::Seen s{at.x - f.pos.x, at.y - f.pos.y, at.z - f.pos.z, v.x, v.y, p.vx, p.vy};
        const Bump::Told t = b.bump.Step(s, c.playback.DelayMs(), f.now, [&] { return game::IsEntityTouchingEntity(f.base, f.vehicle, b.handle); });
        if (t.hit || t.solved) {
            // The other game writes the same crash, seen from the other car: the two lines tell whether both saw it alike.
            char line[120];
            const double push = std::hypot(t.pushX, t.pushY);
            if (t.hit) std::snprintf(line, sizeof(line), "closing=%.1f mine=%.1f its=%.1f", t.closing, std::hypot(v.x, v.y), p.Speed());
            else std::snprintf(line, sizeof(line), "closing=%.1f lost=%.1f push=%.1f", t.closing, t.lost, push);
            Trace(t.hit ? "bump" : "bump-end", c.netId, line);
            bumps_ += t.hit ? 1u : 0u;
            // One push for everything that it hits at once.
            if (push > 0.0 && abi::ElapsedMs(f.now, pushedMs_) >= 400ULL) {
                pushedMs_ = f.now;
                ++pushes_;
                abi::SetEntityVelocity(f.base, f.vehicle, v.x + F(t.pushX), v.y + F(t.pushY), v.z);
            }
        }
        return t.loose;
    }

    /// A copy stops for this player when its driver would: the traffic always does, and somebody else when that one is stopping or has
    /// not been heard of for a moment. Whoever really runs over somebody still does.
    bool Yields(const Frame& f, const Registry::Copy& c, Body& b, const Pose& p) {
        const bool was = std::exchange(b.yields, false);
        if (f.vehicle.IsValid() || !f.ped.IsValid() || p.Speed() < 0.5) return false;
        const bool stops = c.origin == Origin::Ambient || (c.stateFlags & (scarlett::peers::kVehFlagBrake | scarlett::peers::kVehFlagHandbrake)) != 0 || abi::ElapsedMs(f.now, c.lastPoseMs) > 250ULL;
        if (!stops) return false;
        const abi::Vec3 at = abi::GetEntityCoords(f.base, b.handle, true);
        // Its own game has it far ahead: there nobody is in front of it, and it cannot wait for ever.
        if (std::hypot(p.x - at.x, p.y - at.y) > 20.0) return false;
        const double room = RoomAhead(f.pos.x - at.x, f.pos.y - at.y, f.pos.z - at.z, p.vx, p.vy), speed = std::hypot(p.vx, p.vy);
        if (room < 0.0 || SpeedToStop(room) >= speed) return false;
        const double part = SpeedToStop(room) / speed;
        abi::SetEntityVelocity(f.base, b.handle, F(p.vx * part), F(p.vy * part), abi::GetEntityVelocity(f.base, b.handle).z);
        abi::SetVehicleBrakeLights(f.base, b.handle, true);
        b.yields = true;
        if (!was) { ++yields_; Trace("yield", c.netId, ""); }
        return true;
    }

    static Taken WhatIsAt(const Frame& f, const Body& b, const Pose& p) {
        const bool rides = f.vehicle.IsValid();
        if (std::hypot(p.x - f.pos.x, p.y - f.pos.y) < (rides ? 3.5 : 2.2) && std::fabs(p.z - f.pos.z) < 2.5) return Taken::Mine;
        return game::IsPositionOccupied(f.base, abi::Vec3{F(p.x), F(p.y), F(p.z) + 0.5f}, 2.0f, true, false, false, b.handle) ? Taken::Other : Taken::No;
    }

    void MovePed(const Frame& f, Registry::Copy& c, Body& b) {
        BackToCopy(f, b);
        // It changed hands while it was sitting there. Taking it for somebody on foot would pull it out of a car that is moving.
        if (b.seatedIn == 0) {
            const uint32_t in = IdOf(abi::GetVehiclePedIsIn(f.base, b.handle));
            const Registry::Copy* car = in != 0 ? rules_.Find(in) : nullptr;
            // Both messages say the same, and either of them may get lost.
            if (car != nullptr && (c.linked == in || std::any_of(car->seats.begin(), car->seats.end(), [&](const Seat& s) { return s.netId == c.netId; }))) b.seatedIn = in;
        }
        if (b.seatedIn != 0) {
            const auto veh = bodies_.find(b.seatedIn);
            if (veh != bodies_.end() && veh->second.handle.IsValid() && abi::IsPedInAnyVehicle(f.base, b.handle)) {
                if (((c.stateFlags & kFlagDead) != 0 || c.health <= 0) && !b.dead) { abi::SetEntityHealth(f.base, b.handle, 0); b.dead = true; }
                return;
            }
            b.seatedIn = 0;
        }
        // Its vehicle does not exist here yet, or its seat has not been given: it goes where the vehicle goes.
        const auto ride = rides_.find(c.netId);
        const Registry::Copy* own = ride == rides_.end() ? nullptr : rules_.Find(ride->second);
        const Registry::Copy& moved = own != nullptr ? *own : c;
        Pose p;
        if (!moved.playback.At(f.now, p)) p = Still(moved.pose);
        if (own != nullptr && b.placed) {
            abi::SetEntityCoordsNoOffset(f.base, b.handle, F(p.x), F(p.y), F(p.z));
            return;
        }
        WalkCopy(f.base, b, c, p, f.ped, f.now);
    }

    /// The poses of a pedestrian say all the time in which vehicle it goes. In which seat, only now and then, and that may get lost.
    /// Of the traffic, whoever goes alone drives: better at the wheel than standing on the roof. The list of seats corrects it.
    void SeatLoneDrivers(const Frame& f, std::set<uint32_t>& seated) {
        std::map<uint32_t, std::vector<uint32_t>> alone;
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& c = kv.second;
            if (c.kind != Kind::Ped || rules_.Mine(c)) continue;
            const Registry::Copy* car = c.linked != 0 ? rules_.Find(c.linked) : nullptr;
            if (car != nullptr && car->kind == Kind::Vehicle && !rules_.Mine(*car) && car->seats.empty() && car->origin == Origin::Ambient) alone[c.linked].push_back(kv.first);
            else if (const auto b = bodies_.find(kv.first); b != bodies_.end()) b->second.standingMs = 0;
        }
        for (const auto& kv : alone) {
            const auto vb = bodies_.find(kv.first), pb = bodies_.find(kv.second.front());
            if (kv.second.size() != 1 || vb == bodies_.end() || pb == bodies_.end() || !vb->second.handle.IsValid() || !pb->second.handle.IsValid()) continue;
            Body& p = pb->second;
            if (p.standingMs == 0) p.standingMs = f.now;
            const bool drives = abi::GetPedInVehicleSeat(f.base, vb->second.handle, -1) == p.handle;
            if (!drives && (f.now - p.standingMs < kSeatNewsMs || f.now < p.seatMs || !abi::IsVehicleSeatFree(f.base, vb->second.handle, -1))) continue;
            seated.insert(pb->first);
            if (!drives) {
                p.seatMs = f.now + 1000ULL;
                abi::SetPedIntoVehicle(f.base, p.handle, vb->second.handle, -1);
            }
            p.seatedIn = kv.first;
        }
    }

    void SeatPeds(const Frame& f) {
        std::set<uint32_t> seated;
        rides_.clear();
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& v = kv.second;
            if (rules_.Mine(v)) continue;
            // Both messages say the same, and either of them may get lost.
            if (v.kind == Kind::Ped && v.linked != 0) rides_.emplace(kv.first, v.linked);
            if (v.kind == Kind::Vehicle) for (const Seat& s : v.seats) rides_[s.netId] = kv.first;
            const auto vb = bodies_.find(kv.first);
            if (v.kind != Kind::Vehicle || rules_.Mine(v) || vb == bodies_.end() || !vb->second.handle.IsValid()) continue;
            for (const Seat& s : v.seats) {
                const auto pb = bodies_.find(s.netId);
                if (pb == bodies_.end() || !pb->second.handle.IsValid() || s.seat < 0 || s.seat > 7) continue;
                seated.insert(s.netId);
                Body& p = pb->second;
                const int32_t seat = s.seat - 1;
                if (abi::GetPedInVehicleSeat(f.base, vb->second.handle, seat) == p.handle) { p.seatedIn = kv.first; continue; }
                if (f.now < p.seatMs || !abi::IsVehicleSeatFree(f.base, vb->second.handle, seat)) continue;
                p.seatMs = f.now + 1000ULL;
                abi::SetPedIntoVehicle(f.base, p.handle, vb->second.handle, seat);
                p.seatedIn = kv.first;
            }
        }
        SeatLoneDrivers(f, seated);
        for (auto& kv : bodies_) {
            Body& b = kv.second;
            if (b.seatedIn == 0 || seated.count(kv.first) != 0) continue;
            // Given to this player with its vehicle: it stays where it sits, and from here on this game moves it.
            const Registry::Copy *who = rules_.Find(kv.first), *ride = rules_.Find(b.seatedIn);
            b.seatedIn = 0;
            if ((who != nullptr && rules_.Mine(*who)) || (ride != nullptr && rules_.Mine(*ride))) continue;
            b.placed = false;
            if (abi::DoesEntityExist(f.base, b.handle)) abi::ClearPedTasksImmediately(f.base, b.handle);
        }
    }

    /// A copy that was painted after it was made. What it came with is not enough: the server tells it again as it was at first.
    void Paint(const Frame& f) {
        std::vector<std::pair<uint32_t, Bytes>> news;
        {
            std::lock_guard<std::mutex> lock(netMu_);
            for (auto it = looks_.begin(); it != looks_.end();) {
                const Registry::Copy* c = rules_.Find(it->first);
                if (c == nullptr && abi::ElapsedMs(f.now, it->second.at) > 30000ULL) { it = looks_.erase(it); continue; }
                const auto body = bodies_.find(it->first);
                if (c != nullptr && c->kind == Kind::Vehicle && (it->second.server || !rules_.Mine(*c)) && body != bodies_.end() && body->second.handle.IsValid() && body->second.look != it->second.bytes)
                    news.emplace_back(it->first, it->second.bytes);
                ++it;
            }
            for (auto it = given_.begin(); it != given_.end();) it = rules_.Find(it->first) == nullptr ? given_.erase(it) : std::next(it);
        }
        for (auto& n : news) {
            if (!share::TheShare().May(share::Work::Painting)) break;  // it is still news the next time
            Body& b = bodies_[n.first];
            WearVehicleLook(f.base, b.handle, n.second);
            b.look = std::move(n.second);
            StartDressing(f, n.first, b);
            {
                std::lock_guard<std::mutex> lock(netMu_);
                if (const auto told = looks_.find(n.first); told != looks_.end()) told->second.server = false;
            }
            Log("vehicle 0x" + Hex(n.first) + " has new paint or parts: " + std::to_string(b.look.size() / 4 - 1));
        }
    }

    static constexpr int kWears = 8;
    static constexpr ULONGLONG kWearMs = 400;  // and each time a bit more: some fifteen seconds in all

    void StartDressing(const Frame& f, uint32_t netId, Body& b) {
        b.wears = b.look.size() > 4 ? 1 : 0;
        b.wearMs = f.now;
        if (b.wears == 0) return;
        std::lock_guard<std::mutex> lock(netMu_);
        given_[netId].clear();
    }

    /// The game takes a moment to make the parts of a vehicle, and until then what it is given is lost. So it is looked at again until it has them.
    void Dress(const Frame& f) {
        for (auto& kv : bodies_) {
            Body& b = kv.second;
            if (b.wears == 0 || !b.handle.IsValid() || abi::ElapsedMs(f.now, b.wearMs) < kWearMs * static_cast<ULONGLONG>(b.wears)) continue;
            if (!share::TheShare().May(share::Work::Painting)) break;
            Bytes has = VehicleLook(f.base, b.handle);
            const size_t apart = LooksApart(has, b.look);
            if (apart != 0 && b.wears < kWears) {
                WearVehicleLook(f.base, b.handle, b.look);
                ++b.wears;
                b.wearMs = f.now;
                continue;
            }
            Log("vehicle 0x" + Hex(kv.first) + (apart == 0 ? " has its " + std::to_string(b.look.size() / 4 - 1) + " parts, at the look number " + std::to_string(b.wears)
                                                           : " does not take " + std::to_string(apart) + " of its parts"));
            b.wears = 0;
            std::lock_guard<std::mutex> lock(netMu_);
            if (const auto it = given_.find(kv.first); it != given_.end()) it->second = std::move(has);
        }
    }

    void AttachTrailers(const Frame& f) {
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& c = kv.second;
            const auto own = bodies_.find(kv.first);
            if (c.kind != Kind::Vehicle || rules_.Mine(c) || own == bodies_.end() || !own->second.handle.IsValid()) continue;
            if (c.linked == 0) { own->second.attachedTo = 0; continue; }
            const auto truck = bodies_.find(c.linked);
            if (truck == bodies_.end() || !truck->second.handle.IsValid()) { own->second.attachedTo = 0; continue; }
            NativeHandle pulled{};
            if (abi::GetVehicleTrailerVehicle(f.base, truck->second.handle, pulled) && pulled == own->second.handle) {
                own->second.attachedTo = c.linked;
                continue;
            }
            own->second.attachedTo = 0;
            const abi::Vec3 a = abi::GetEntityCoords(f.base, truck->second.handle, true), t = abi::GetEntityCoords(f.base, own->second.handle, true);
            if (f.now < own->second.seatMs || std::hypot(a.x - t.x, a.y - t.y) > 20.0f) continue;
            own->second.seatMs = f.now + 1500ULL;
            abi::AttachVehicleToTrailer(f.base, truck->second.handle, own->second.handle, 0.0f);
        }
    }

    // ---- Damage

    void ApplyDamage(const Frame& f) {
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& c = kv.second;
            const auto it = bodies_.find(kv.first);
            if (c.kind != Kind::Vehicle || rules_.Mine(c) || it == bodies_.end()) continue;
            Hurt(f, c, it->second, true);
        }
    }

    void Hurt(const Frame& f, const Registry::Copy& c, Body& b, bool mayWait = false) {
        if (!c.hasDamage || backend_ == nullptr || !b.handle.IsValid() || b.tough || f.now < b.holdDamageUntilMs) return;
        const auto target = ToGame(c.damage);
        if (std::abs(target.engHp - b.damage.engHp) <= 25 && std::abs(target.bodyHp - b.damage.bodyHp) <= 25 &&
            target.tyreMask == b.damage.tyreMask && target.doorMask == b.damage.doorMask && target.winMask == b.damage.winMask) return;
        if (mayWait && !share::TheShare().May(share::Work::Denting)) return;
        backend_->ApplyVehicleVisualDamageIncremental(b.handle, target, b.damage);
        b.probeEngine = scarlett::carhealth::Engine(f.base, b.handle);
        b.probeBody = scarlett::carhealth::Body(f.base, b.handle);
        b.probeTyres = ReadBurstTyres(f.base, b.handle);
    }

    /// What we do to a copy is a request. Its owner applies it and the result comes back in the next poses.
    void SendHits(const Frame& f) {
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& c = kv.second;
            const auto it = bodies_.find(kv.first);
            if (it == bodies_.end() || !it->second.handle.IsValid() || it->second.replacing) continue;
            Body& b = it->second;
            if (rules_.Mine(c)) { b.wasMine = true; continue; }
            if (b.wasMine) { b.wasMine = false; CountFromHere(f, c, b); }
            if (std::hypot(F(c.pose.x) - f.pos.x, F(c.pose.y) - f.pos.y) > 200.0f) continue;
            const bool broken = c.health > 0 && (c.stateFlags & kFlagDead) == 0 && b.handle != f.vehicle && abi::IsEntityDead(f.base, b.handle);
            bool ours = abi::HasEntityBeenDamagedByEntity(f.base, b.handle, f.ped, true, true) ||
                (f.vehicle.IsValid() && abi::HasEntityBeenDamagedByEntity(f.base, b.handle, f.vehicle, true, true));
            // The mark stays until somebody removes it: left there, one shot would be a shot in every frame from then on.
            if (c.kind == Kind::Vehicle && ours) abi::ClearEntityLastDamageEntity(f.base, b.handle);
            const bool hitNow = ours;
            if (ours) b.oursMs = f.now;
            else if (c.kind == Kind::Vehicle) ours = b.oursMs != 0 && f.now - b.oursMs < 500ULL;
            const bool justBroke = broken && b.brokenSinceMs == 0;
            if (!broken) b.brokenSinceMs = 0;
            else if (justBroke) {
                b.brokenSinceMs = f.now;
                if (f.now - b.createdMs > 60000ULL) b.rebuilt = 0;
                // What it had lit goes on burning for a while, and the fire has no name.
                ours = ours || (b.oursMs != 0 && f.now - b.oursMs < 8000ULL);
                char why[224];
                std::snprintf(why, sizeof(why), "ours=%d age=%llums times=%d here engine=%.0f body=%.0f tank=%.2f fire=%d owner health=%d damage=%d engine=%d body=%d flags=%X tough=%d", ours ? 1 : 0,
                    static_cast<unsigned long long>(f.now - b.createdMs), b.rebuilt, scarlett::carhealth::Engine(f.base, b.handle), scarlett::carhealth::Body(f.base, b.handle),
                    c.kind == Kind::Vehicle ? game::GetPetrolTankHealth(f.base, b.handle) : 0.0f, game::IsEntityOnFire(f.base, b.handle) ? 1 : 0, c.health, c.hasDamage ? 1 : 0,
                    c.hasDamage ? ToGame(c.damage).engHp : 0, c.hasDamage ? ToGame(c.damage).bodyHp : 0, c.stateFlags, b.tough ? 1 : 0);
                b.unexplained = !ours && c.kind == Kind::Vehicle;
                Trace("broke", c.netId, why);
                if (!ours) Log("copy 0x" + Hex(c.netId) + " broke here and not for its owner: " + why);
            } else if (f.now - b.brokenSinceMs > (std::min)(60000ULL, 3000ULL << (std::min)(b.rebuilt, 5))) {
                // Its owner still has it in one piece, so the hits did not count. When it happens again and again, each time takes
                // twice as long: whatever breaks it here would break the next one too.
                b.replacing = true;
                ++b.rebuilt;
                ++replaced_;
                Trace("rebuild", c.netId, "");
                continue;
            }
            if (c.kind == Kind::Ped) {
                const int32_t health = abi::GetEntityHealth(f.base, b.handle);
                if (ours && !b.dead) {
                    abi::ClearEntityLastDamageEntity(f.base, b.handle);
                    Hit(f, c, DamageKind::Health, (std::max)(10, b.probeHealth - (std::max)(0, health)), 0);
                }
                b.probeHealth = (std::max)(0, health);
                continue;
            }
            // Nothing is left of a vehicle that blew up.
            const float engine = broken ? 0.0f : scarlett::carhealth::Engine(f.base, b.handle), body = broken ? 0.0f : scarlett::carhealth::Body(f.base, b.handle);
            const uint8_t tyres = ReadBurstTyres(f.base, b.handle);
            const uint8_t burst = static_cast<uint8_t>(tyres & ~b.probeTyres);
            b.probeEngine = (std::max)(b.probeEngine, engine);
            b.probeBody = (std::max)(b.probeBody, body);
            const float engineLost = b.probeEngine - engine, bodyLost = b.probeBody - body;
            if (!ours && !broken && (engineLost > 20.0f || bodyLost > 20.0f)) {
                // It bumped into something that only exists here. For its owner nothing happened, so it does not add up until it burns.
                if (engineLost > 20.0f) scarlett::carhealth::SetEngine(f.base, b.handle, b.probeEngine);
                if (bodyLost > 20.0f) scarlett::carhealth::SetBody(f.base, b.handle, b.probeBody);
                b.probeTyres = tyres;
                continue;
            }
            if (ours && (engineLost > 20.0f || bodyLost > 20.0f || burst != 0 || justBroke)) {
                // What is left to it here is not what is left to it there, so a sum of hits would not always destroy it.
                if (justBroke) Hit(f, c, DamageKind::Wreck, 1000, 0);
                // What is not told yet, because it is little, is told together with the next hit.
                else {
                    if (engineLost > 20.0f) { Hit(f, c, DamageKind::Engine, static_cast<int32_t>(engineLost), 0); b.probeEngine -= std::floor(engineLost); }
                    if (bodyLost > 20.0f) { Hit(f, c, DamageKind::Body, static_cast<int32_t>(bodyLost), 0); b.probeBody -= std::floor(bodyLost); }
                }
                for (uint8_t w = 0; w < 8; ++w) if ((burst & (1u << w)) != 0) Hit(f, c, DamageKind::Tyre, 100, w);
                // If the server or the owner refuses it, the next details put the copy back as it was.
                if (backend_ != nullptr) backend_->SampleVehicleVisualDamage(b.handle, b.damage);
                b.holdDamageUntilMs = f.now + 1200ULL;
                // A real crash with somebody of the game at the wheel: from here on it is of whoever crashed into it.
                if (!broken && f.nativeSeat == -1 && Has(kCrashes) && !c.seats.empty() && abi::ElapsedMs(f.now, b.impactMs) >= 1000ULL &&
                    std::hypot(F(c.pose.x) - f.pos.x, F(c.pose.y) - f.pos.y) < 12.0f) {
                    b.impactMs = f.now;
                    rules_.Claim(c.netId, ClaimReason::Impact);
                }
            }
            if (broken) b.probeEngine = b.probeBody = 0.0f;
            b.probeTyres = tyres;
            if (!broken && Has(kGlass)) SendGlass(f, c, b);
            // What this player does to an empty vehicle beside them is seen first here: its body is told from here.
            if (hitNow && !broken && Has(kDents) && c.seats.empty() && !HasOccupant(f.base, b.handle) && !c.pose.Moving() &&
                abi::ElapsedMs(f.now, b.lastPushMs) >= 2000ULL && std::hypot(F(c.pose.x) - f.pos.x, F(c.pose.y) - f.pos.y) < 7.0f) {
                b.lastPushMs = f.now;
                rules_.Claim(c.netId, ClaimReason::Interaction);
            }
        }
    }

    /// It was ours until now. What happened to it while it was is known by everybody: telling it again would take it off twice.
    void CountFromHere(const Frame& f, const Registry::Copy& c, Body& b) {
        abi::ClearEntityLastDamageEntity(f.base, b.handle);
        b.oursMs = 0;
        if (c.kind == Kind::Ped) { b.probeHealth = (std::max)(0, abi::GetEntityHealth(f.base, b.handle)); return; }
        b.probeEngine = scarlett::carhealth::Engine(f.base, b.handle);
        b.probeBody = scarlett::carhealth::Body(f.base, b.handle);
        b.probeTyres = ReadBurstTyres(f.base, b.handle);
        b.probeGlass = 0;
        for (int w = 0; w < 8; ++w) if (!abi::IsVehicleWindowIntact(f.base, b.handle, w)) b.probeGlass = static_cast<uint8_t>(b.probeGlass | 1u << w);
    }

    /// A shot through a window may leave the rest as it was. They are looked at more often while this player is hitting it.
    void SendGlass(const Frame& f, const Registry::Copy& c, Body& b) {
        const bool hitting = b.oursMs != 0 && f.now - b.oursMs < 500ULL;
        if (abi::ElapsedMs(f.now, b.glassMs) < (hitting ? 60ULL : 1000ULL)) return;
        b.glassMs = f.now;
        uint8_t gone = 0;
        for (int w = 0; w < 8; ++w) if (!abi::IsVehicleWindowIntact(f.base, b.handle, w)) gone = static_cast<uint8_t>(gone | 1u << w);
        const uint8_t news = static_cast<uint8_t>(gone & ~b.probeGlass);
        b.probeGlass = gone;
        if (!hitting || news == 0) return;
        for (uint8_t w = 0; w < 8; ++w) if ((news & (1u << w)) != 0) Hit(f, c, DamageKind::Window, 100, w);
        b.holdDamageUntilMs = f.now + 1200ULL;
    }

    /// A copy does not give way like a real car: its owner knows of the crash too late, and it is a wall until then. Whoever
    /// drives towards an empty vehicle takes it a moment before, so the whole crash happens in one game. Not the traffic: a driver
    /// that changes hands does not go on driving, so those are only taken when the crash is a fact (SendHits).
    void TakeBeforeCrash(const Frame& f) {
        if (!f.vehicle.IsValid() || f.nativeSeat != -1) return;
        const abi::Vec3 v = abi::GetEntityVelocity(f.base, f.vehicle);
        if (std::hypot(v.x, v.y) < 4.0f) return;
        for (const auto& kv : rules_.Copies()) {
            const Registry::Copy& c = kv.second;
            if (c.kind != Kind::Vehicle || rules_.Mine(c) || c.health <= 0 || (c.stateFlags & kFlagDead) != 0) continue;
            const auto it = bodies_.find(kv.first);
            if (it == bodies_.end() || !it->second.handle.IsValid() || it->second.handle == f.vehicle || it->second.attachedTo != 0) continue;
            Body& b = it->second;
            if (abi::ElapsedMs(f.now, b.impactMs) < 1000ULL) continue;
            if (!c.seats.empty() || HasOccupant(f.base, b.handle)) continue;
            const abi::Vec3 at = abi::GetEntityCoords(f.base, b.handle, true);
            if (!OnTheWay(at.x - f.pos.x, at.y - f.pos.y, at.z - f.pos.z, F(c.pose.vx) - v.x, F(c.pose.vy) - v.y)) continue;
            b.impactMs = f.now;
            rules_.Claim(c.netId, ClaimReason::Impact);
            Trace("before-crash", c.netId, "");
        }
    }

    /// Where the other one is and how it moves, seen from this one: do they meet before the claim comes back twice?
    static bool OnTheWay(float x, float y, float z, float vx, float vy) {
        constexpr float kAheadSeconds = 0.8f, kWide = 3.2f, kHigh = 4.0f;
        const float closing = vx * vx + vy * vy;
        if (std::fabs(z) > kHigh || closing < 9.0f) return false;
        const float when = -(x * vx + y * vy) / closing;
        if (when < 0.0f || when > kAheadSeconds + 2.5f / std::sqrt(closing)) return false;
        return std::hypot(x + vx * when, y + vy * when) < kWide;
    }

    void Hit(const Frame& f, const Registry::Copy& c, DamageKind kind, int32_t amount, uint8_t component) {
        // The server does not let more than this through in one go.
        const int32_t most = kind == DamageKind::Health ? 200 : kind == DamageKind::Wreck ? 1000 : 500;
        for (int32_t left = (std::min)(kind == DamageKind::Health ? most : 1000, amount); left > 0; left -= most) {
            Damage d;
            d.netId = c.netId;
            d.weapon = f.weapon;
            d.kind = kind;
            d.amount = static_cast<uint16_t>((std::min)(most, left));
            d.component = component;
            rules_.SendDamage(d);
            ++hitsSent_;
        }
    }

    void TakeHits(const Frame& f) {
        for (const Damage& d : rules_.TakeHits()) {
            const auto it = bodies_.find(d.netId);
            const Registry::Copy* c = rules_.Find(d.netId);
            if (it == bodies_.end() || c == nullptr || !it->second.handle.IsValid()) continue;
            const NativeHandle h = it->second.handle;
            ++hitsTaken_;
            if (attackers_) hurt_.insert(d.netId);
            switch (d.kind) {
                case DamageKind::Health:
                    if (c->kind == Kind::Ped) abi::ApplyDamageToPed(f.base, h, d.amount, attackers_ ? attackers_(d.attacker) : NativeHandle{}, d.weapon);
                    else abi::SetEntityHealth(f.base, h, (std::max)(0, abi::GetEntityHealth(f.base, h) - d.amount));
                    break;
                case DamageKind::Body: scarlett::carhealth::SetBody(f.base, h, scarlett::carhealth::Body(f.base, h) - d.amount); break;
                case DamageKind::Engine: scarlett::carhealth::SetEngine(f.base, h, scarlett::carhealth::Engine(f.base, h) - d.amount); break;
                case DamageKind::Tyre: if (d.component < 8) abi::SetVehicleTyreBurst(f.base, h, d.component, true, 1000.0f); break;
                case DamageKind::Wreck: scarlett::carhealth::TakeAll(f.base, h); break;
                case DamageKind::Window: if (d.component < 8) abi::SmashVehicleWindow(f.base, h, d.component); break;
            }
            it->second.detailsMs = 0;
        }
    }

    // ---- Traffic that this game generates

    struct Seen_ { NativeHandle h{}; float meters = 0.0f, soon = 0.0f; };

    void ScanTraffic(const Frame& f, const std::vector<NativeHandle>& foreign) {
        std::set<Key> skip;
        for (const NativeHandle& h : foreign) skip.insert(KeyOf(h));
        for (const Leaving& l : leaving_) skip.insert(KeyOf(l.handle));
        for (const auto& kv : asked_) skip.insert(KeyOf(kv.second.handle));
        for (const Task& t : tasks_) if (t.made.IsValid()) skip.insert(KeyOf(t.made));
        for (auto it = waitUntil_.begin(); it != waitUntil_.end();) it = f.now >= it->second.until ? waitUntil_.erase(it) : std::next(it);
        for (auto it = refusals_.begin(); it != refusals_.end();) it = !abi::DoesEntityExist(f.base, NativeHandle{it->first.first, it->first.second}) || byHandle_.count(it->first) != 0 ? refusals_.erase(it) : std::next(it);
        ChooseBrisk();

        const double reach = ReachMeters();
        const std::vector<Seen_> around = Nearby(f, Kind::Vehicle, reach);
        std::set<Key> pulled;
        for (const Seen_& s : around) {
            NativeHandle trailer{};
            if (abi::GetVehicleTrailerVehicle(f.base, s.h, trailer)) pulled.insert(KeyOf(trailer));
        }
        size_t vehicles = 0, peds = 0;
        const std::vector<streets::Area> areas = [&] { std::lock_guard<std::mutex> lock(areasMu_); return areas_; }();
        trains_ = animals_ = 0;
        for (const auto& kv : rules_.Copies()) {
            if (kv.second.origin != Origin::Ambient || !rules_.Mine(kv.second)) continue;
            ++(kv.second.kind == Kind::Vehicle ? vehicles : peds);
        }
        std::set<Key> stillThere;
        // Those inside have their own: on a highway the cars used up all of it, and most of them went without a driver for the others.
        int asks = kAsksPerScan, seated = kAsksPerScan, carsWaiting = 0, pedsWaiting = 0;
        for (const Seen_& s : around) {
            if (s.h == f.vehicle || skip.count(KeyOf(s.h)) != 0) continue;
            const uint32_t id = IdOf(s.h);
            if (id != 0) {
                const Registry::Copy* c = rules_.Find(id);
                if (c != nullptr && rules_.Mine(*c) && c->origin == Origin::Ambient) seated -= RegisterOccupants(f, s.h, skip, peds, seated);
                continue;
            }
            const abi::Vec3 at = abi::GetEntityCoords(f.base, s.h, true);
            LocalSeen seen;
            journal_.Seen(KeyOf(s.h), Kind::Vehicle, abi::GetEntityModel(f.base, s.h), at, rules_.OwnsCellAt(at.x, at.y), f.now);
            const bool trailer = pulled.count(KeyOf(s.h)) != 0;
            seen.busy = PlayerInside(f, s.h, skip) || abi::IsEntityAMissionEntity(f.base, s.h) || (trailer && !HandlesPeds());
            seen.ownCell = rules_.OwnsCellAt(at.x, at.y);
            // What is being left behind would arrive at the others when nobody is there any more.
            seen.meters = seen.ownCell ? (std::max)(s.meters, s.soon) : s.meters;
            seen.apart = game::IsTrain(f.base, abi::GetEntityModel(f.base, s.h));
            seen.empty = !seen.apart && (noTraffic_.load(std::memory_order_relaxed) || streets::Bare(areas, at.x, at.y, at.z, true));
            trains_ += seen.apart ? 1 : 0;
            const bool chase = !seen.busy && !seen.apart && !trailer && rules_.ShareAmbient() && ChasesIn(f, s.h);
            const LocalUse use = chase ? LocalUse::Register : DecideLocal(rules_.ShareAmbient(), seen, reach, (std::max)(kRemoveMeters, reach));
            // There was no room for it several times: nobody else sees it, and a street that is not the same for everybody is worse
            // than one car less. Not one that is near or that somebody uses.
            const auto refused = refusals_.find(KeyOf(s.h));
            if (use == LocalUse::Register && !chase && refused != refusals_.end()) ++carsWaiting;
            if (use == LocalUse::Register && !chase && rules_.ShareAmbient() && refused != refusals_.end() && refused->second.times >= kRefusedMost &&
                f.now - refused->second.since >= kRefusedMs && s.meters > kRefusedMeters) {
                stillThere.insert(KeyOf(s.h));
                MakeRoom(f, s, Kind::Vehicle, at, "no room for it");
                continue;
            }
            if (use == LocalUse::Register && asks > 0 && (chase || vehicles < kMaxOwnTraffic) && !abi::IsEntityDead(f.base, s.h)) {
                if (Ask(f, s.h, Kind::Vehicle, Origin::Ambient, chase ? kSpawnPursuit : trailer ? kSpawnTrailer : static_cast<uint16_t>(0))) { vehicles += chase ? 0u : 1u; --asks; }
            } else if (use == LocalUse::Remove) {
                stillThere.insert(KeyOf(s.h));
                MakeRoom(f, s, Kind::Vehicle, at, seen.empty ? "none wanted here" : "cell of another");
            }
        }
        if (HandlesPeds()) {
            for (const Seen_& s : Nearby(f, Kind::Ped, kRegisterPedMeters)) {
                if (s.h == f.ped || IdOf(s.h) != 0 || skip.count(KeyOf(s.h)) != 0 || abi::IsPedAPlayer(f.base, s.h) ||
                    abi::IsPedInAnyVehicle(f.base, s.h)) continue;
                const abi::Vec3 at = abi::GetEntityCoords(f.base, s.h, false);
                LocalSeen seen;
                journal_.Seen(KeyOf(s.h), Kind::Ped, abi::GetEntityModel(f.base, s.h), at, rules_.OwnsCellAt(at.x, at.y), f.now);
                seen.busy = abi::IsEntityAMissionEntity(f.base, s.h) || !SharedPedModel(f, s.h);
                seen.ownCell = rules_.OwnsCellAt(at.x, at.y);
                seen.empty = noPeople_.load(std::memory_order_relaxed) || streets::Bare(areas, at.x, at.y, at.z, false);
                seen.meters = s.meters;
                seen.apart = game::IsAnimal(f.base, s.h);
                animals_ += seen.apart ? 1 : 0;
                const bool chase = !seen.busy && !seen.apart && rules_.ShareAmbient() && Chases(f, s.h);
                const LocalUse use = chase ? LocalUse::Register : DecideLocal(rules_.ShareAmbient(), seen, kRegisterPedMeters, kRegisterPedMeters);
                if (use == LocalUse::Register && !chase && refusals_.count(KeyOf(s.h)) != 0) ++pedsWaiting;
                if (use == LocalUse::Register && asks > 0 && (chase || peds < kMaxOwnPeds) && !abi::IsPedDeadOrDying(f.base, s.h)) {
                    if (Ask(f, s.h, Kind::Ped, Origin::Ambient, chase ? kSpawnPursuit : static_cast<uint16_t>(0))) { peds += chase ? 0u : 1u; --asks; }
                } else if (use == LocalUse::Remove) {
                    stillThere.insert(KeyOf(s.h));
                    MakeRoom(f, s, Kind::Ped, at, seen.empty ? "none wanted here" : "cell of another");
                }
            }
        }
        journal_.Sweep(f.now, [&](const Key& k, const Journal::Local& l) {
            const NativeHandle h{k.first, k.second};
            return byHandle_.count(k) == 0 && abi::DoesEntityExist(f.base, h) && abi::GetEntityModel(f.base, h) == l.model;
        });
        for (auto it = toClear_.begin(); it != toClear_.end();) it = stillThere.count(it->first) == 0 ? toClear_.erase(it) : std::next(it);
        carCrowd_.Step(carsWaiting, f.now);
        pedCrowd_.Step(pedsWaiting, f.now);
        carShare_.store(static_cast<float>(carCrowd_.Share()), std::memory_order_relaxed);
        pedShare_.store(static_cast<float>(pedCrowd_.Share()), std::memory_order_relaxed);
    }

    /// Of ours, the fast ones nearest to this player. With ten poses per second a car at 200 km/h goes six meters between two of them.
    void ChooseBrisk() {
        std::vector<std::pair<double, Registry::Copy*>> fast;
        for (auto& kv : rules_.Copies()) {
            Registry::Copy& c = kv.second;
            c.brisk = false;
            if (c.kind == Kind::Vehicle && c.origin == Origin::Ambient && rules_.Mine(c) && rules_.ShareAmbient() && c.pose.Speed() > kBriskSpeed) fast.emplace_back(Soon(c.pose), &c);
        }
        std::sort(fast.begin(), fast.end());
        for (size_t i = 0; i < fast.size() && i < kMostBrisk; ++i) fast[i].second->brisk = true;
    }

    std::vector<Seen_> Nearby(const Frame& f, Kind kind, double meters) const {
        // In the order of the game, not by distance: with a short list, the car beside this player may not be in it.
        NativeHandle raw[256]{};
        const int n = kind == Kind::Vehicle ? abi::EnumNearbyVehicles(f.base, f.pos, F(meters), raw, 256)
                                            : abi::EnumNearbyPeds(f.base, f.pos, F(meters), raw, 256);
        std::vector<Seen_> out;
        for (int i = 0; i < n; ++i) {
            if (!raw[i].IsValid() || !abi::DoesEntityExist(f.base, raw[i])) continue;
            const abi::Vec3 at = abi::GetEntityCoords(f.base, raw[i], true);
            const float away = std::hypot(at.x - f.pos.x, at.y - f.pos.y);
            Seen_ s{raw[i], away, away};
            if (Fast()) {
                const abi::Vec3 v = abi::GetEntityVelocity(f.base, raw[i]);
                s.soon = F(NearSoon(at.x - f.pos.x, at.y - f.pos.y, v.x - lastSpeed_.x, v.y - lastSpeed_.y));
            }
            out.push_back(s);
        }
        std::sort(out.begin(), out.end(), [](const Seen_& a, const Seen_& b) { return a.soon < b.soon; });
        return out;
    }

    bool SharedPedModel(const Frame& f, NativeHandle ped) const {
        const uint64_t m = abi::GetEntityModel(f.base, ped);
        // The protagonists are never part of the population.
        return m != 0 && m != 0xFBF1DAE41545B75DULL && m != 0xCBBE9E407F67D2CCULL && abi::IsModelAPed64(f.base, m);
    }

    bool PlayerInside(const Frame& f, NativeHandle veh, const std::set<Key>& skip) const {
        for (int32_t s = -1; s <= 3; ++s) {
            const NativeHandle who = abi::GetPedInVehicleSeat(f.base, veh, s);
            if (who.IsValid() && (who == f.ped || skip.count(KeyOf(who)) != 0 || abi::IsPedAPlayer(f.base, who))) return true;
        }
        return false;
    }

    bool Chases(const Frame& f, NativeHandle ped) const {
        return pursuit_.load(std::memory_order_relaxed) && !abi::IsPedDeadOrDying(f.base, ped) &&
            (abi::GetPedRelationshipGroupHash(f.base, ped) == abi::JoaatLower("COP") || game::IsPedInCombat(f.base, ped, f.ped));
    }
    bool ChasesIn(const Frame& f, NativeHandle veh) const {
        for (int32_t s = -1; s <= 3; ++s) {
            const NativeHandle who = abi::GetPedInVehicleSeat(f.base, veh, s);
            if (who.IsValid() && who != f.ped && Chases(f, who)) return true;
        }
        return false;
    }

    int RegisterOccupants(const Frame& f, NativeHandle veh, const std::set<Key>& skip, size_t& peds, int left) {
        int used = 0;
        for (int32_t s = -1; s <= 3 && used < left; ++s) {
            const NativeHandle who = abi::GetPedInVehicleSeat(f.base, veh, s);
            if (!who.IsValid() || who == f.ped || IdOf(who) != 0 || skip.count(KeyOf(who)) != 0 || abi::IsPedAPlayer(f.base, who) ||
                !SharedPedModel(f, who)) continue;
            const bool chase = Chases(f, who);
            if (!chase && peds >= kMaxOwnPeds) continue;
            if (Ask(f, who, Kind::Ped, Origin::Ambient, chase ? kSpawnSeated | kSpawnPursuit : kSpawnSeated)) { ++used; peds += chase ? 0u : 1u; }
        }
        return used;
    }

    /// Removes something local from a cell that belongs to another player. In view, it waits a moment for the player to look away.
    void MakeRoom(const Frame& f, const Seen_& s, Kind kind, const abi::Vec3& at, const char* why) {
        const ULONGLONG since = toClear_.emplace(KeyOf(s.h), f.now).first->second;
        Pose p;
        p.x = at.x; p.y = at.y; p.z = at.z;
        // At speed it would be gone before the usual wait is over, and until then it is one more to bump into.
        if (leaving_.size() >= 16 || (Seen(f, p, 90.0f) && f.now - since < (Fast() ? 1000ULL : 4000ULL)) || (kind == Kind::Vehicle && Uses(f, s.h))) return;
        if (kind == Kind::Vehicle) {
            for (int32_t seat = -1; seat <= 3; ++seat) {
                NativeHandle who = abi::GetPedInVehicleSeat(f.base, s.h, seat);
                if (who.IsValid()) abi::SafeDeletePed(f.base, who);
            }
        }
        leaving_.push_back(Leaving{s.h, kind, f.now, why});
        ++cleared_;
    }

    void Summary(ULONGLONG now) {
        if (abi::ElapsedMs(now, lastSummaryMs_) < 10000ULL) return;
        const double seconds = lastSummaryMs_ == 0 ? 10.0 : static_cast<double>(now - lastSummaryMs_) / 1000.0;
        lastSummaryMs_ = now;
        int mineV = 0, mineP = 0, copyV = 0, copyP = 0, waiting = 0, carried = 0;
        for (const auto& kv : rules_.Copies()) {
            const bool mine = rules_.Mine(kv.second), veh = kv.second.kind == Kind::Vehicle;
            ++(mine ? (veh ? mineV : mineP) : (veh ? copyV : copyP));
            const auto it = bodies_.find(kv.first);
            if (it == bodies_.end() || !it->second.handle.IsValid()) ++waiting;
            else if (!mine && it->second.carry.On()) ++carried;
        }
        const auto mended = scarlett::carhealth::TheWrites().Count();  // written, and left alone for having been written too often
        char t[560];
        std::snprintf(t, sizeof(t),
            "mode=%d gen=%u mine=%dv/%dp copies=%dv/%dp waiting=%d created=%u failed=%u replaced=%u snaps=%u refused=%u hits=%u/%u cleared=%u late=%u carried=%d/%u cells=%zu company=%d alike=%u/%u hz=%d/%d/%d poses=%.0f/s apart=%d/%d mended=%u/%u bumps=%u/%u yields=%u floors=%u waits=%u",
            static_cast<int>(rules_.CurrentMode()), rules_.Generation(), mineV, mineP, copyV, copyP, waiting, created_, failed_, replaced_, snaps_,
            refused_, hitsSent_, hitsTaken_, cleared_, late_, carried, carried_, rules_.OwnCells().size(), rules_.ShareAmbient() ? 1 : 0, alike_, alike_ + unlike_,
            pace_.foot, pace_.cars, pace_.traffic, poses_ / seconds, trains_, animals_, mended.first, mended.second,
            bumps_, pushes_, yields_, floors_, waits_);
        poses_ = 0;
        Log(t);
    }

    mutable std::mutex mu_;
    std::mutex netMu_;
    std::vector<In> inbox_;
    std::map<uint32_t, Look> looks_;
    std::map<uint32_t, Bytes> given_;  // what each vehicle had when it was done being given its parts. Empty until then
    std::vector<Registry::Out> outbox_;
    std::atomic<Mode> mode_{Mode::Off};
    std::atomic<uint64_t> liveParts_{0};
    std::atomic<int> footMs_{1000 / Registry::kUsualRates.foot};
    Rates pace_ = Registry::kUsualRates;
    uint32_t poses_ = 0;  // sent since the last summary
    std::atomic<bool> noTraffic_{false}, noPeople_{false};
    std::mutex areasMu_;
    std::vector<streets::Area> areas_;
    std::atomic<bool> othersCell_{false}, busy_{false}, wants_{false}, pursuit_{false};
    std::function<NativeHandle(const std::string&)> attackers_;
    std::set<uint32_t> hurt_;

    Registry rules_;
    std::map<uint32_t, Body> bodies_;
    std::map<Key, uint32_t> byHandle_;
    std::map<uint32_t, Asked> asked_;
    std::map<uint32_t, uint32_t> rides_;  // pedestrian copy -> vehicle copy
    static constexpr ULONGLONG kSeatNewsMs = 500;  // what the list of seats may take to arrive
    std::map<Key, Wait> waitUntil_;
    std::map<Key, Refusals> refusals_;
    Crowd carCrowd_, pedCrowd_;
    std::atomic<float> carShare_{1.0f}, pedShare_{1.0f};
    std::map<Key, ULONGLONG> toClear_;
    std::vector<Leaving> leaving_;
    std::vector<Sharing> sharing_;
    std::set<uint32_t> taskedIds_;
    std::set<Key> made_;     // what we created and still exists
    std::vector<Task> orphans_;
    std::vector<Lost> lost_;
    std::set<Key> foreign_;  // what other parts of the plugin take care of
    std::vector<Task> tasks_;
    Driving driving_;
    bool moveOver_ = false;
    uint32_t wantedId_ = 0;
    int wheelAnswer_ = 0;
    std::string robber_;
    uint32_t deniedId_ = 0;
    ULONGLONG deniedSinceMs_ = 0, lastDeniedMs_ = 0;
    NativeHandle refusedCar_{};
    std::vector<NativeHandle> kept_;
    abi::Vec3 lastPos_{}, lastSpeed_{};
    Journal journal_;
    int64_t viewed_ = 0;
    int frames_ = 0;
    scarlett::backend::IGameBackend* backend_ = nullptr;
    EvictFn evict_;
    ForgetFn forget_;
    std::vector<std::string> logs_;
    ULONGLONG lastSeatsMs_ = 0, lastScanMs_ = 0, lastRetireMs_ = 0, lastSummaryMs_ = 0;
    int trains_ = 0, animals_ = 0;  // near in the last look, and left to this game
    uint32_t created_ = 0, failed_ = 0, replaced_ = 0, snaps_ = 0, refused_ = 0, hitsSent_ = 0, hitsTaken_ = 0, cleared_ = 0, late_ = 0, carried_ = 0, alike_ = 0, unlike_ = 0;
    uint32_t bumps_ = 0, pushes_ = 0, yields_ = 0, floors_ = 0, waits_ = 0;  // waits: frames
    ULONGLONG pushedMs_ = 0;
};

}  // namespace scarlett::ent
