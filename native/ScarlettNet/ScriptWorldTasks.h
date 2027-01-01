// SPDX-License-Identifier: Apache-2.0
// What the characters of the server do. The server keeps the list of each one and in which step it is (ScriptWorld.Tasks.cs of ScarlettServer); the
// game that moves the character looks at the world and gives it the order that is missing, so the one that takes it over goes on without being told
// anything else. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
constexpr uint64_t kTasksMs = 250, kTaskAgainMs = 1500, kTaskHoldsMs = 4000, kTaskSaidMs = 1000, kTaskClipMs = 5000, kFoeLookMs = 1000, kGunAgainMs = 1000;
/// Without moving for so long it does not know how to go on. In a vehicle there are traffic lights and queues.
constexpr uint64_t kFootStillMs = 12000, kWheelsStillMs = 30000;
constexpr size_t kTaskSteps = 32;
/// In the marks of a list: it is somebody of the street (TaskStreet in ScriptWorld.StreetPeople.cs of ScarlettServer).
constexpr int64_t kOfTheStreet = 4;
constexpr int kTaskTries = 3, kGunTries = 3, kNoTask = 7;
constexpr double kFoeReach = 40, kFoeLost = 60, kDoorNear = 8, kSlowCar = 2, kFarRun = 10, kFarWalk = 5;
/// How the game itself drives its traffic.
constexpr int64_t kDriveAsTraffic = 0x00104083;
/// The number of each task in this game, as GetScriptTaskStatus compares it (0x1F7CC40). They are not the ones of GTA V.
enum TaskIs : int64_t {
    kIsCombat = 0x15, kIsCower = 0x1C, kIsEnter = 0x30, kIsLeave = 0x35, kIsFlee = 0x37, kIsFollow = 0x44, kIsGo = 0x51, kIsHands = 0x61, kIsClip = 0x97, kIsStand = 0xB4, kIsScenario = 0xB6,
    kIsFaceCoord = 0xBB, kIsFaceEntity = 0xBC, kIsDrive = 0xCC, kIsWander = 0xFC
};
inline double Gap(const mp::Vec& a, const mp::Vec& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}  // namespace detail

// ---------------------------------------------------------------- what is asked

inline int64_t World::Which(const char* name, const Bytes& args) {
    const Bytes got = Ask(server_side_, name, args);
    mp::Reader a(got);
    return a.Array() == 0 || a.NextIsNil() ? 0 : a.Int();
}

inline double World::Much(const char* name, const Bytes& args) {
    const Bytes got = Ask(server_side_, name, args);
    mp::Reader a(got);
    return a.Array() == 0 || a.NextIsNil() ? 0 : a.Number();
}

/// Below zero a player by their number, above it an entity of the network.
inline abi::NativeHandle World::BodyOf(int64_t who) {
    if (who > 0) return who <= UINT32_MAX ? game_.EntityOf(uint32_t(who)) : abi::NativeHandle{};
    if (-who == int64_t(self_)) return game_.LocalPed();
    const auto p = players_.find(uint32_t(-who));
    return who < 0 && p != players_.end() ? game_.PedOf(p->second.id) : abi::NativeHandle{};
}

inline bool World::ReadTasks(const Bytes& said, Tasking& t) {
    try {
        mp::Reader a(said);
        if (a.NextIsNil() || a.Array() != 3) return false;
        t.series = a.Int();
        t.marks = a.Int();
        const size_t n = a.Array();
        if (n == 0 || n > detail::kTaskSteps) return false;
        for (size_t i = 0; i < n; ++i) {
            if (a.Array() != 12) return false;
            TaskStep s;
            s.does = PedDoes(a.Int());
            s.who = a.Int();
            s.car = uint32_t(a.Int());
            s.at.x = a.Number(); s.at.y = a.Number(); s.at.z = a.Number();
            s.speed = a.Number();
            s.reach = a.Number();
            s.number = a.Int();
            s.ms = a.Int();
            s.name = a.Text();
            s.clip = a.Text();
            if (!std::isfinite(s.at.x + s.at.y + s.at.z + s.speed + s.reach)) return false;
            t.steps.push_back(std::move(s));
        }
        return true;
    } catch (const mp::Error&) { return false; }
}

// ---------------------------------------------------------------- to give an order

/// Gives it when it is another one, when the place moved, or when the game let it go. False: again and again, and it does not do it.
/// @param is the number of the task, or zero when the game cannot be asked about it
/// @param stillMs without moving for so long, it is given again. Zero: it does not have to move
inline bool World::Keep(Tasking& t, const std::string& order, int64_t is, const mp::Vec& to, double drift, uint64_t stillMs, const std::function<void(int64_t)>& give) {
    const int64_t h = HandleOf(t.body);
    const bool same = t.order == order;
    if (same && now_ < t.givenAt + detail::kTaskAgainMs) return true;
    bool stuck = false;
    if (same) {
        const bool moved = detail::Gap(t.to, to) > drift;
        stuck = stillMs != 0 && now_ - t.movedAt > stillMs;
        const bool dropped = is != 0 && Which("GetScriptTaskStatus", mp::Writer().Array(2).Int(h).Int(is).Take()) == detail::kNoTask;
        if (!dropped && !stuck && now_ - t.givenAt > detail::kTaskHoldsMs) t.tries = 0;
        if (!moved && !stuck && !dropped) return true;
        if ((stuck || dropped) && ++t.tries > detail::kTaskTries) return false;
    } else t.tries = 0;
    t.order = order;
    t.to = to;
    t.givenAt = now_;
    if (!same || stuck) t.movedAt = now_;
    Ask(server_side_, "SetBlockingOfNonTemporaryEvents", mp::Writer().Array(2).Int(h).Bool((t.marks & 2) == 0).Take());
    give(h);
    return true;
}

/// Said again until the server changes the step: it may not have seen yet what this game sees.
inline void World::TellTask(uint32_t id, Tasking& t) {
    if (t.ended == Tasking::Not || (t.toldAt != 0 && now_ < t.toldAt + detail::kTaskSaidMs)) return;
    t.toldAt = now_;
    Message m;
    m.kind = MessageKind::ClientEvent;
    m.name = "scarlett:taskSaid";
    m.data = mp::Writer().Array(5).Int(id).Int(t.series).Int(t.done).Bool(t.ended == Tasking::Well).Text(t.why).Take();
    Send(m);
}

inline void World::FailTask(Tasking& t, const char* why) { t.ended = Tasking::Badly; t.why = why; }

/// True when it is out. Nobody gets out of a vehicle that is moving.
inline bool World::StepOut(Tasking& t, abi::NativeHandle ride) {
    if (!ride.IsValid()) return true;
    if (Much("GetEntitySpeed", mp::Writer().Array(1).Int(HandleOf(ride)).Take()) > detail::kSlowCar && Which("GetPedInVehicleSeat", mp::Writer().Array(2).Int(HandleOf(ride)).Int(-1).Take()) != HandleOf(t.body)) return false;
    if (!Keep(t, "leave", detail::kIsLeave, {}, 0, 0, [&](int64_t h) { Ask(server_side_, "TaskLeaveAnyVehicle", mp::Writer().Array(1).Int(h).Take()); })) FailTask(t, "blocked");
    return false;
}

/// True when it is sitting there.
/// @param seat -2: the first one that is free beside the driver or behind
/// @param pace zero: it is put there without walking
/// @param mine it is what the step asks for: not being able to is the end of it
inline bool World::GetIn(Tasking& t, abi::NativeHandle ride, abi::NativeHandle car, int64_t seat, double pace, bool mine) {
    const int64_t c = HandleOf(car), h = HandleOf(t.body);
    const auto at = [c](int64_t s) { return mp::Writer().Array(2).Int(c).Int(s).Take(); };
    const bool here = ride == car;
    if (here && (seat == -2 || Which("GetPedInVehicleSeat", at(seat)) == h)) return true;
    if (!here && ride.IsValid()) { StepOut(t, ride); return false; }
    if (seat == -2) {
        // The one where it was going, while nobody else takes it.
        const int64_t n = (std::min)(Which("GetVehicleMaxNumberOfPassengers", mp::Writer().Array(1).Int(c).Take()), int64_t(16));
        if (t.seat >= 0 && t.seat < n && Yes("IsVehicleSeatFree", at(t.seat))) seat = t.seat;
        for (int64_t s = 0; s < n && seat == -2; ++s) if (Yes("IsVehicleSeatFree", at(s))) seat = s;
        if (seat == -2 && mine && Yes("IsVehicleSeatFree", at(-1))) seat = -1;
        if (seat == -2) { if (mine) FailTask(t, "seat"); return false; }
        t.seat = seat;
    } else if (!Yes("IsVehicleSeatFree", at(seat))) {
        // While it sits down the seat is already taken, and it is not inside yet.
        if (t.givenAt == 0 || now_ > t.givenAt + detail::kTaskHoldsMs) FailTask(t, "seat");
        return false;
    }
    mp::Vec me, there;
    if (!WhereIs(t.body, me) || !WhereIs(car, there)) return false;
    const auto put = [&](int64_t who) { Ask(server_side_, "TaskWarpPedIntoVehicle", mp::Writer().Array(3).Int(who).Int(c).Int(seat).Take()); };
    const std::string place = std::to_string(seat);
    if (pace > 0 && !here && t.order != "sit" + place) {
        const auto walk = [&](int64_t who) { Ask(server_side_, "TaskEnterVehicle", mp::Writer().Array(6).Int(who).Int(c).Int(-1).Int(seat).Number(pace).Int(1).Take()); };
        if (Keep(t, "enter" + place, detail::kIsEnter, there, 5, detail::kFootStillMs, walk)) return false;
        // It is beside the door and does not find how to open it.
        if (detail::Gap(me, there) > detail::kDoorNear) { if (mine) FailTask(t, "blocked"); else t.tries = 0; return false; }
    }
    if (!Keep(t, "sit" + place, detail::kIsEnter, there, 1e9, 0, put)) { if (mine) FailTask(t, "blocked"); else t.order.clear(); }
    return false;
}

// ---------------------------------------------------------------- the ones that go on

/// Who it has to fight: the one that the server says, or somebody of the street who attacks whoever it protects, or it.
inline abi::NativeHandle World::FoeOf(uint32_t id, Tasking& t, abi::NativeHandle guarded, const mp::Vec& me) {
    int64_t said = 0;
    try { const Bytes bag = BagGet(kEntityBag + std::to_string(id), "scarlett:foe"); if (mp::Reader a(bag); !a.NextIsNil()) said = a.Int(); } catch (const mp::Error&) {}
    const auto fights = [&](abi::NativeHandle h) {
        mp::Vec at;
        return h.IsValid() && !(h == t.body) && !(h == guarded) && WhereIs(h, at) && detail::Gap(at, me) <= detail::kFoeLost && !Yes("IsEntityDead", mp::Writer().Array(1).Int(HandleOf(h)).Take());
    };
    if (const abi::NativeHandle h = said != 0 ? BodyOf(said) : abi::NativeHandle{}; fights(h)) return h;
    if (now_ < t.foeAt) return fights(t.foe) ? t.foe : abi::NativeHandle{};
    t.foeAt = now_ + detail::kFoeLookMs;
    t.foe = {};
    std::vector<std::pair<double, abi::NativeHandle>> close;
    for (const Seen& s : game_.Around(false)) {
        const double away = std::hypot(s.x - me.x, s.y - me.y);
        if (s.type == 6 && away <= detail::kFoeReach && !(s.entity == t.body) && !(s.entity == guarded)) close.emplace_back(away, s.entity);
    }
    std::sort(close.begin(), close.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (close.size() > 16) close.resize(16);
    for (const auto& [away, h] : close)
        for (const abi::NativeHandle to : {guarded, t.body})
            if (Yes("IsPedInCombat", mp::Writer().Array(2).Int(HandleOf(h)).Int(HandleOf(to)).Take()) && fights(h)) { t.foe = h; return h; }
    return {};
}

/// Behind somebody, and if it was asked for, in their vehicle too.
inline void World::GoBehind(Tasking& t, const TaskStep& s, abi::NativeHandle who, abi::NativeHandle ride, const mp::Vec& me, const mp::Vec& at) {
    const abi::NativeHandle theirs = EntityAt(Which("GetVehiclePedIsIn", mp::Writer().Array(1).Int(HandleOf(who)).Take()));
    if (s.number == 1 && theirs.IsValid()) {
        if (ride == theirs) { t.order = "rides"; return; }
        if (!ride.IsValid() && Much("GetEntitySpeed", mp::Writer().Array(1).Int(HandleOf(theirs)).Take()) < detail::kSlowCar) {
            if (GetIn(t, ride, theirs, -2, 2, false) || t.order.rfind("enter", 0) == 0 || t.order.rfind("sit", 0) == 0) return;
        }
    }
    if (ride.IsValid()) { StepOut(t, ride); return; }
    const double away = detail::Gap(me, at);
    if (away <= s.reach + 0.5) return;  // the order that it had ends there by itself
    // Faster at once, and slower only when it is close: otherwise it would change all the time.
    int pace = away > detail::kFarRun + s.reach ? 3 : away > detail::kFarWalk + s.reach ? 2 : 1;
    if (t.order.rfind("behind", 0) == 0 && away > s.reach + 1) pace = (std::max)(pace, t.order.back() - '0');
    // It gives up after many tries only in the steps that have an end: this one goes on for as long as they want.
    if (!Keep(t, "behind" + std::to_string(pace), detail::kIsFollow, {}, 0, detail::kFootStillMs, [&](int64_t h) {
            Ask(server_side_, "TaskFollowToOffsetOfEntity", mp::Writer().Array(6).Int(h).Int(HandleOf(who)).Vector({0, 0, 0}).Number(pace).Int(-1).Number(s.reach).Take());
        })) t.tries = 0;
}

// ---------------------------------------------------------------- one step

inline void World::DoTask(uint32_t id, Tasking& t) {
    const TaskStep& s = t.steps[size_t(t.done) % t.steps.size()];
    const auto with = [](int64_t h) { return mp::Writer().Array(1).Int(h).Take(); };
    const int64_t self = HandleOf(t.body);
    mp::Vec me, at = s.at;
    if (!WhereIs(t.body, me) || Yes("IsEntityDead", with(self))) return;  // the server sees that it died
    if (detail::Gap(me, t.was) > 1.5) { t.was = me; t.movedAt = now_; }
    const abi::NativeHandle who = s.who != 0 ? BodyOf(s.who) : abi::NativeHandle{};
    // They are in the world, and not in this part of it: the server gives the character to the game that has them.
    if (s.who != 0 && !WhereIs(who, at)) return;
    const abi::NativeHandle ride = EntityAt(Which("GetVehiclePedIsIn", with(self)));
    const double away = detail::Gap(me, at), up = std::abs(me.z - at.z);
    const auto there = [&](double more) { return away <= s.reach + more && up < (std::min)(s.reach, 3.0) + 3; };
    const auto stopped = [&](int64_t is) { return t.givenAt != 0 && now_ > t.givenAt + detail::kTaskAgainMs && Which("GetScriptTaskStatus", mp::Writer().Array(2).Int(self).Int(is).Take()) == detail::kNoTask; };
    const auto well = [&] { t.ended = Tasking::Well; };
    const auto keep = [&](const char* order, int64_t is, const mp::Vec& to, double drift, uint64_t stillMs, const std::function<void(int64_t)>& give) { if (!Keep(t, order, is, to, drift, stillMs, give)) FailTask(t, "blocked"); };
    const auto last = [&](const char* order, int64_t is, const char* name) { if (StepOut(t, ride)) keep(order, is, {}, 0, 0, [&](int64_t h) { Ask(server_side_, name, mp::Writer().Array(2).Int(h).Int(-1).Take()); }); };

    switch (s.does) {
        case PedDoes::Go:
            if (!StepOut(t, ride)) return;
            if (there(0) || (t.order == "go" && there(1.5) && stopped(detail::kIsGo))) { well(); return; }
            keep("go", detail::kIsGo, at, 3, detail::kFootStillMs, [&](int64_t h) { Ask(server_side_, "TaskGoToCoordAnyMeans", mp::Writer().Array(7).Int(h).Vector(at).Number(s.speed).Int(0).Int(0).Int(0).Number(-1).Take()); });
            return;
        case PedDoes::Drive:
        case PedDoes::Cruise: {
            const abi::NativeHandle car = game_.EntityOf(s.car);
            if (!game_.Exists(car) || !GetIn(t, ride, car, -1, 2, true)) return;
            if (!game_.Simulates(s.car)) return;  // the server gives both to the same game
            const int64_t how = s.number != 0 ? s.number : detail::kDriveAsTraffic;
            const auto start = [&] { Ask(server_side_, "SetVehicleEngineOn", mp::Writer().Array(4).Int(HandleOf(car)).Bool(true).Bool(true).Bool(false).Take()); };
            if (s.does == PedDoes::Cruise) {
                keep("cruise", 0, {}, 0, detail::kWheelsStillMs, [&](int64_t h) { start(); Ask(server_side_, "TaskVehicleDriveWander", mp::Writer().Array(5).Int(h).Int(HandleOf(car)).Number(s.speed).Int(how).Bool(false).Take()); });
                return;
            }
            if (there(0) || (t.order == "drive" && there(6) && stopped(detail::kIsDrive))) { well(); return; }
            keep("drive", detail::kIsDrive, at, 10, detail::kWheelsStillMs, [&](int64_t h) {
                start();
                Ask(server_side_, "TaskVehicleDriveToCoord", mp::Writer().Array(9).Int(h).Int(HandleOf(car)).Vector(at).Number(s.speed).Int(0).Int(0).Int(how).Number(s.reach).Number(-1).Take());
            });
            return;
        }
        case PedDoes::Protect: {
            const abi::NativeHandle foe = FoeOf(id, t, who, me);
            // Nobody jumps out of a vehicle that is moving to fight.
            if (foe.IsValid() && (!ride.IsValid() || Much("GetEntitySpeed", with(HandleOf(ride))) < detail::kSlowCar)) {
                if (StepOut(t, ride) && !Keep(t, "fight" + std::to_string(HandleOf(foe)), detail::kIsCombat, {}, 0, 0, [&](int64_t h) { Ask(server_side_, "TaskCombatPed", mp::Writer().Array(2).Int(h).Int(HandleOf(foe)).Take()); })) t.tries = 0;
                return;
            }
            if (t.order.rfind("fight", 0) == 0) { t.order.clear(); Ask(server_side_, "ClearPedTasks", with(self)); }
            GoBehind(t, s, who, ride, me, at);
            return;
        }
        case PedDoes::Follow: GoBehind(t, s, who, ride, me, at); return;
        case PedDoes::Enter: {
            const abi::NativeHandle car = game_.EntityOf(s.car);
            if (game_.Exists(car) && GetIn(t, ride, car, s.number, s.speed, true)) well();
            return;
        }
        case PedDoes::Leave: if (StepOut(t, ride)) well(); return;
        case PedDoes::Pull: {
            const abi::NativeHandle car = game_.EntityOf(s.car);
            if (!game_.Exists(car)) return;
            if (!(ride == car)) { FailTask(t, "out"); return; }
            if (game_.Simulates(s.car)) PullOver(t, car);
            return;
        }
        case PedDoes::Stay:
            // At the wheel it only stops driving. The traffic goes on by itself if nobody holds it.
            if (!ride.IsValid()) last("stay", detail::kIsStand, "TaskStandStill");
            else if ((t.marks & detail::kOfTheStreet) != 0) { if (Which("GetPedInVehicleSeat", mp::Writer().Array(2).Int(HandleOf(ride)).Int(-1).Take()) == self) HoldCar(t, ride); }
            else if (t.order != "stay") { t.order = "stay"; Ask(server_side_, "ClearPedTasks", with(self)); }
            return;
        case PedDoes::Look: {
            if (ride.IsValid()) return;
            const int64_t ms = s.ms > 0 ? s.ms : -1;
            if (s.who != 0) keep("look", 0, {}, 0, 0, [&](int64_t h) { Ask(server_side_, "TaskTurnPedToFaceEntity", mp::Writer().Array(3).Int(h).Int(HandleOf(who)).Int(ms).Take()); });
            else keep("look", 0, {}, 0, 0, [&](int64_t h) { Ask(server_side_, "TaskTurnPedToFaceCoord", mp::Writer().Array(3).Int(h).Vector(at).Int(ms).Take()); });
            return;
        }
        case PedDoes::Attack:
            if (Yes("IsEntityDead", with(HandleOf(who)))) { well(); return; }
            keep("attack", detail::kIsCombat, {}, 0, 0, [&](int64_t h) { Ask(server_side_, "TaskCombatPed", mp::Writer().Array(2).Int(h).Int(HandleOf(who)).Take()); });
            return;
        case PedDoes::Flee:
            if (away >= s.reach) { well(); return; }
            if (!StepOut(t, ride)) return;
            if (s.who != 0) keep("flee", detail::kIsFlee, {}, 0, detail::kFootStillMs, [&](int64_t h) { Ask(server_side_, "TaskFleePed", mp::Writer().Array(2).Int(h).Int(HandleOf(who)).Take()); });
            else keep("flee", detail::kIsFlee, {}, 0, detail::kFootStillMs, [&](int64_t h) { Ask(server_side_, "TaskFleeCoord", mp::Writer().Array(2).Int(h).Vector(at).Take()); });
            return;
        case PedDoes::Scenario:
            if (!StepOut(t, ride)) return;
            if (!Keep(t, "scenario", detail::kIsScenario, {}, 0, 0, [&](int64_t h) {
                    // The scenes of this game are known by their number: '0x087CD49C'.
                    mp::Writer w;
                    w.Array(4).Int(h);
                    if (s.name.size() == 10 && s.name.compare(0, 2, "0x") == 0 && s.name.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos) w.Int(int64_t(std::stoul(s.name.substr(2), nullptr, 16)));
                    else w.Text(s.name);
                    Ask(server_side_, "TaskStartScenarioInPlaceHash", w.Int(0).Bool(true).Take());
                })) FailTask(t, "scenario");
            return;
        case PedDoes::Clip: {
            if (!StepOut(t, ride)) return;
            if (t.order == "clip") { if (stopped(detail::kIsClip)) { if (s.number == 1) t.order.clear(); else well(); } return; }
            clips::Clip c;
            c.set = detail::Joaat(s.name);
            c.name = detail::Joaat(s.clip);
            c.again = s.number == 1;
            if (t.order != "loads") { t.order = "loads"; t.givenAt = now_; Ask(server_side_, "RequestAnimDict", mp::Writer().Array(1).Text(s.name).Take()); }
            if (game_.PlayClip(t.body, c)) { t.order = "clip"; t.givenAt = now_; } else if (now_ > t.givenAt + detail::kTaskClipMs) FailTask(t, "clip");
            return;
        }
        case PedDoes::Hands: last("hands", detail::kIsHands, "TaskHandsUp"); return;
        case PedDoes::Cower: last("cower", detail::kIsCower, "TaskCower"); return;
        case PedDoes::Wander:
            if (StepOut(t, ride)) keep("wander", detail::kIsWander, {}, 0, 0, [&](int64_t h) { Ask(server_side_, "TaskWanderStandard", mp::Writer().Array(3).Int(h).Number(10).Int(10).Take()); });
            return;
        default: FailTask(t, "unknown"); return;  // of a server that is newer than this game
    }
}

/// The weapon that the server gave it goes with it from one game to the next.
inline void World::KeepArmed(uint32_t id, const Bytes& said) {
    Gun& g = guns_[id];
    const abi::NativeHandle body = game_.EntityOf(id);
    if (!(g.body == body) || g.said != said) { g = {}; g.body = body; g.said = said; }
    if (g.tries >= detail::kGunTries || now_ < g.again || !game_.Exists(body)) return;
    g.again = now_ + detail::kGunAgainMs;
    try {
        mp::Reader a(said);
        if (a.Array() != 2) return;
        const uint32_t weapon = a.NextIsText() ? weapons::Named(a.Text()) : weapons::Real(uint32_t(a.Int()));
        const int32_t rounds = int32_t(std::clamp(a.Int(), int64_t(0), int64_t(9999)));
        const std::vector<uint32_t> has = game_.WeaponsOf(body);
        if (weapon == 0 || std::find(has.begin(), has.end(), weapon) != has.end()) { g.tries = detail::kGunTries; return; }
        ++g.tries;
        game_.Arm(body, weapon, rounds, true);
    } catch (const mp::Error&) { g.tries = detail::kGunTries; }
}

/// It is somebody else's, or it has nothing to do any more.
inline void World::DropTask(uint32_t id, Tasking& t) {
    if (!game_.Exists(t.body)) { street_.erase(id); return; }
    const int64_t h = HandleOf(t.body);
    // The one that has just sat down, or got out, is still closing the door.
    const PedDoes last = t.steps.empty() ? PedDoes::None : t.steps[size_t(t.done) % t.steps.size()].does;
    if (t.ended != Tasking::Well || (last != PedDoes::Enter && last != PedDoes::Leave)) Ask(server_side_, "ClearPedTasks", mp::Writer().Array(1).Int(h).Take());
    Ask(server_side_, "SetPedKeepTask", mp::Writer().Array(2).Int(h).Bool(false).Take());
    if (game_.Simulates(id)) Ask(server_side_, "SetBlockingOfNonTemporaryEvents", mp::Writer().Array(2).Int(h).Bool(false).Take());
    DropStreet(id, t);
}

inline void World::StepTasks() {
    if (now_ < tasksAt_) return;
    tasksAt_ = now_ + detail::kTasksMs;
    std::map<uint32_t, std::pair<Bytes, Bytes>> all;  // its list, and its weapon
    if (open_ && game_.Part(live::kPartTasks)) for (const auto& [bag, values] : bags_) {
        uint32_t id = 0;
        if (values.empty() || !NumberAfter(bag, kEntityBag, id)) continue;
        const auto get = [&](const char* key) { const auto v = values.find(key); return v == values.end() || v->second.empty() || v->second[0] == mp::kNil ? Bytes{} : v->second; };
        std::pair<Bytes, Bytes> has{get("scarlett:tasks"), get("scarlett:armed")};
        if ((!has.first.empty() || !has.second.empty()) && game_.Simulates(id)) all.emplace(id, std::move(has));
    }
    for (auto it = guns_.begin(); it != guns_.end();) if (const auto a = all.find(it->first); a == all.end() || a->second.second.empty()) it = guns_.erase(it); else ++it;
    for (auto it = tasking_.begin(); it != tasking_.end();) {
        if (const auto a = all.find(it->first); a != all.end() && !a->second.first.empty()) { ++it; continue; }
        DropTask(it->first, it->second);
        it = tasking_.erase(it);
    }
    for (const auto& [id, has] : all) {
        if (!has.second.empty()) KeepArmed(id, has.second);
        if (has.first.empty()) continue;
        const abi::NativeHandle body = game_.EntityOf(id);
        if (!game_.Exists(body)) continue;
        int64_t series = 0, done = 0;
        try { const Bytes bag = BagGet(kEntityBag + std::to_string(id), "scarlett:step"); if (mp::Reader a(bag); !a.NextIsNil() && a.Array() == 2) { series = a.Int(); done = a.Int(); } } catch (const mp::Error&) { series = 0; }
        Tasking& t = tasking_[id];
        const bool fresh = !(t.body == body), other = t.said != has.first;
        if (fresh || other) {
            t = {};
            t.body = body;
            t.said = has.first;
            if (!ReadTasks(t.said, t)) t.steps.clear();
            if (fresh) Ask(server_side_, "SetPedKeepTask", mp::Writer().Array(2).Int(HandleOf(body)).Bool(true).Take());
        }
        if (t.steps.empty()) continue;
        if (series != t.series || done < 0) done = 0;
        if ((t.marks & detail::kOfTheStreet) != 0) KeepStreet(id, t);
        if (fresh || other || t.done != done) {
            // What it has to do now may need the car that was being held.
            const PedDoes next = t.steps[size_t(done) % t.steps.size()].does;
            if (const auto held = street_.find(id); held != street_.end() && next != PedDoes::Pull && next != PedDoes::Stay && game_.Exists(held->second.ride))
                Ask(server_side_, "StopBringingVehicleToHalt", mp::Writer().Array(1).Int(HandleOf(held->second.ride)).Take());
            t.Begin(done, now_);
        }
        if (t.ended == Tasking::Not) DoTask(id, t);
        TellTask(id, t);
    }
    std::vector<uint32_t> ids;
    for (const auto& [id, t] : tasking_) ids.push_back(id);
    if (ids == taskedIds_) return;
    taskedIds_ = ids;
    game_.Tasked(ids);
}

inline void World::ClearTasks() {
    for (auto& [id, t] : tasking_) DropTask(id, t);
    tasking_.clear();
    street_.clear();
    guns_.clear();
    if (!taskedIds_.empty()) { taskedIds_.clear(); game_.Tasked({}); }
    tasksAt_ = 0;
}

inline void World::DefineTasks() {
    // The names of GTA V for two that this game calls in another way. Their distance and their time are of GTA V: here it goes on until it is told another thing.
    for (const auto& [theirs, ours] : {std::pair{"TaskSmartFleePed", "TaskFleePed"}, std::pair{"TaskSmartFleeCoord", "TaskFleeCoord"}})
        DefineFiveM(theirs, [this, ours = std::string(ours)](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            const size_t needs = ours == "TaskFleePed" ? 2 : 4;
            if (g.size() < needs) throw mp::Error("who flees and from where is missing");
            mp::Writer w;
            w.Array(needs).Int(g[0].AsInt());
            if (needs == 2) w.Int(g[1].AsInt()); else for (size_t i = 1; i < 4; ++i) w.Number(detail::NumberAt(g, i));
            Ask(r, ours.c_str(), w.Take());
            out.Array(0);
        });
    // The scripts of GTA V ask how a task goes by the hash of its name, and this game compares it with a number of its own: without this, it would always be over.
    static const std::map<uint32_t, int64_t> kTheirs = [] {
        std::map<uint32_t, int64_t> m;
        for (const auto& [name, is] : std::initializer_list<std::pair<const char*, int64_t>>{
                 {"GO_TO_COORD_ANY_MEANS", detail::kIsGo}, {"GO_TO_ENTITY", 0x57}, {"FOLLOW_TO_OFFSET_OF_ENTITY", detail::kIsFollow}, {"VEHICLE_DRIVE_TO_COORD", detail::kIsDrive}, {"ENTER_VEHICLE", detail::kIsEnter},
                 {"LEAVE_ANY_VEHICLE", detail::kIsLeave}, {"LEAVE_VEHICLE", detail::kIsLeave}, {"STAND_STILL", detail::kIsStand}, {"WANDER_STANDARD", detail::kIsWander}, {"TURN_PED_TO_FACE_ENTITY", detail::kIsFaceEntity},
                 {"TURN_PED_TO_FACE_COORD", detail::kIsFaceCoord}, {"START_SCENARIO_IN_PLACE", detail::kIsScenario}, {"SMART_FLEE_PED", detail::kIsFlee}, {"SMART_FLEE_POINT", detail::kIsFlee}, {"HANDS_UP", detail::kIsHands},
                 {"COWER", detail::kIsCower}, {"COMBAT", detail::kIsCombat}, {"PLAY_ANIM", detail::kIsClip}})
            m[detail::Joaat(std::string("SCRIPT_TASK_") + name)] = is;
        return m;
    }();
    DefineFiveM("GetScriptTaskStatus", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const int64_t who = a.Int();
        const uint32_t asked = a.NextIsText() ? detail::Joaat(a.Text()) : uint32_t(a.Int());
        const auto is = kTheirs.find(asked);
        const Bytes got = Ask(r, "GetScriptTaskStatus", mp::Writer().Array(2).Int(who).Int(is != kTheirs.end() ? is->second : int64_t(asked)).Take());
        out.Raw(got);
    });
}

}  // namespace scarlett::script
