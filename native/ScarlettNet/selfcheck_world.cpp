// SPDX-License-Identifier: Apache-2.0
// Development tool: EntitySync over the invented world of fake_game.h, one situation at a time and without a network.
// Build and run: selfcheck.ps1
#define SCARLETT_FAKE_GAME
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "EntitySync.h"
#include "FrameShare.h"

#include <cstdio>
#include <memory>
#include <tuple>

using namespace scarlett;
using namespace scarlett::ent;
using abi::H;

static int g_failed = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

constexpr uint64_t kCar = abi::kFakeCars[0];
constexpr uint32_t kId = 0xE0000001u;

/// One player whose clock the test moves.
struct Game {
    abi::World world{5};
    backend::IGameBackend backend{Base()};
    EntitySync sync;
    ULONGLONG now = EntitySync::Clock();
    uint32_t sequence = 0;

    Game() {
        sync.Configure(&backend, {}, {});
        sync.SetSelf("me");
        world.models[kCar] = 0;
    }
    uintptr_t Base() { return reinterpret_cast<uintptr_t>(&world); }

    EntitySync::Frame Frame() {
        EntitySync::Frame f;
        f.base = Base();
        f.now = now;
        f.ped = H(world.player);
        f.vehicle = H(world.Get(world.player)->in);
        for (int seat = -1; seat < 3; ++seat) if (f.vehicle.IsValid() && abi::GetPedInVehicleSeat(f.base, f.vehicle, seat) == f.ped) f.nativeSeat = seat;
        f.pos = abi::GetEntityCoords(f.base, f.ped);
        return f;
    }
    void Step(double seconds, bool create = true) {
        std::vector<std::string> logs;
        for (double t = 0; t < seconds; t += 0.016) {
            abi::ClockAhead() += 16;
            now = EntitySync::Clock();
            world.Step(0.016);
            if (create) sync.Create(Base(), 1);
            sync.Fast(Frame());
            sync.Slow(Frame(), false, {}, logs);
        }
    }
    /// The owner drives along the x axis at 10 m/s.
    void Drive(uint32_t id, double& x, double seconds, double speed = 10) {
        for (double t = 0; t < seconds; t += 0.05) {
            Snapshot s;
            x += speed * 0.05;
            s.netId = id; s.epoch = 1; s.sequence = ++sequence; s.pose.x = x; s.pose.vx = static_cast<float>(speed); s.health = 1000; s.stateFlags = flags;
            s.sentMs = static_cast<uint16_t>(now);
            sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(s));
            Step(0.05);
        }
    }
    uint32_t flags = 0;  // of what Drive() moves
    Pose pose;           // of what Tell() says
    int Orders(const char* name) const { return static_cast<int>(std::count_if(world.orders.begin(), world.orders.end(), [&](const auto& o) { return std::string(o.name) == name; })); }
    /// Its owner has it where pose says.
    void Tell(double seconds) {
        for (double t = 0; t < seconds; t += 0.05) {
            Snapshot s;
            s.netId = kId; s.epoch = 1; s.sequence = ++sequence; s.pose = pose; s.health = 1000; s.stateFlags = flags;
            s.sentMs = static_cast<uint16_t>(now);
            sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(s));
            Step(0.05);
        }
    }
    void Tell(Msg tag, detail::Writer& w) { sync.OnMessage(static_cast<uint8_t>(tag), w.b); }
    void Rules(uint8_t mode = 1, uint8_t generation = 1) {
        detail::Writer w;
        const uint8_t rules[] = {mode, 0x00, 0xA0, 0x00, generation, 0x00, 0x00, 0x00, 0x00};
        for (const uint8_t b : rules) w.U8(b);
        Tell(Msg::Rules, w);
    }
    /// Says yes to what the client has just asked to register.
    bool Grant(uint32_t id) {
        for (const auto& out : sync.TakeOutgoing()) {
            if (out.tag != static_cast<uint8_t>(Msg::SpawnReq) || out.payload.size() < 4) continue;
            detail::Writer w;
            for (int i = 0; i < 4; ++i) w.U8(out.payload[static_cast<size_t>(i)]);
            w.U32(id); w.U32(1); w.U8(0); w.U8(1); w.U8(2); w.U8(0);
            Tell(Msg::SpawnPermit, w);
            return true;
        }
        return false;
    }
    /// The server says whose it is from now on.
    void Give(uint32_t id, uint32_t epoch, const char* owner, Origin origin = Origin::Ambient) {
        detail::Writer w;
        w.U32(id); w.U32(epoch); w.U8(static_cast<uint8_t>(origin)); w.U8(3); w.U16(0); w.Peer(owner);
        Tell(Msg::Transfer, w);
    }
    int States(uint32_t id, StateKind what) {
        int n = 0;
        for (const auto& out : sync.TakeOutgoing()) {
            if (out.tag != static_cast<uint8_t>(Msg::State)) continue;
            for (size_t i = 0; i + 9 <= out.payload.size(); ++i) {
                uint32_t at = 0;
                std::memcpy(&at, out.payload.data() + i, 4);
                n += at == id && out.payload[i + 8] == static_cast<uint8_t>(what) ? 1 : 0;
            }
        }
        return n;
    }
    void Despawn(uint32_t id) {
        detail::Writer w;
        w.U32(id); w.U8(1); w.U8(0); w.U8(0); w.U8(0);
        Tell(Msg::Despawn, w);
    }
    void Car(uint32_t id, double x, double y, Kind kind = Kind::Vehicle, uint32_t driver = 0, Origin origin = Origin::Player, const Bytes& look = {}, const VehicleDamage* damage = nullptr) {
        detail::Writer w;
        w.U32(id); w.I32(0); w.U8(1); w.U8(static_cast<uint8_t>(kind)); w.U8(static_cast<uint8_t>(origin)); w.U8(damage != nullptr ? 1 : 0);
        w.U64(kind == Kind::Vehicle ? kCar : abi::kFakePeds[0]);
        w.Peer("other");
        w.U32(1);
        Pose p;
        p.x = x;
        p.y = y;
        w.PoseBlock(p);
        w.I32(1000); w.U32(1); w.U32(0); w.I16(0); w.I16(0); w.U32(0);
        w.U8(driver != 0 ? 1 : 0);
        if (driver != 0) { w.U8(0); w.U8(1); w.U32(driver); }
        w.Meta(look);
        if (damage != nullptr) w.DamageBlock(*damage);
        Tell(Msg::Create, w);
    }
    int Cars() {
        int n = 0;
        for (const auto& kv : world.ents) n += kv.second.vehicle ? 1 : 0;
        return n;
    }
    NativeHandle Copy(uint32_t id) {
        for (const auto& k : sync.List()) if (k.netId == id) return k.handle;
        return {};
    }
};

static void TestLateCar() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->world.lateRate = 1.0;  // the first answer is missed
    g->Car(kId, 20, 0);
    g->Step(0.35);
    g->world.lateRate = 0.0;
    g->Step(4.0);
    Check(g->Copy(kId).IsValid() && g->Cars() == 1, "a car that the game delivers late does not stay as a duplicate");

    auto many = std::make_unique<Game>();
    many->Rules();
    many->world.lateRate = 0.5;
    for (uint32_t i = 0; i < 8; ++i) many->Car(kId + i, 20 + 5.0 * i, 0);  // equal and close together, like a convoy
    many->Step(25.0);
    many->world.lateRate = 0.0;
    many->Step(12.0);
    bool all = true;
    for (uint32_t i = 0; i < 8; ++i) all = all && many->Copy(kId + i).IsValid();
    std::printf("     eight equal cars, half of the answers missed: %d cars in the world, %d made\n", many->Cars(), many->world.created);
    Check(all && many->Cars() == 8, "with many equal cars, each one has exactly one copy");
}

static void TestParkedTwinStays() {
    auto g = std::make_unique<Game>();
    const uint64_t parked = g->world.Add(true, kCar, 24, 0, 0);  // a car of the game, equal and next to it
    g->Rules();
    g->world.lateRate = 1.0;
    g->Car(kId, 20, 0);
    g->Step(0.35);
    g->world.lateRate = 0.0;
    g->Step(4.0);
    Check(g->Copy(kId) != H(parked) && g->Copy(kId).IsValid(), "a car that was already there is never taken for ours");
}

static void TestSlotUsedAgain() {
    auto& slots = abi::TaskSlots::Global();
    const uint64_t p = slots.Taken(0xABCD00);
    const uint32_t mine = slots.Turn(p);
    Check(slots.Turn(p) == mine, "slots: a request keeps its turn");
    slots.Taken(p);
    Check(slots.Turn(p) != mine && slots.Taken(0) == 0, "slots: a newer request takes the turn away");
}

static void TestOwnBumps() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 20, 0);
    g->Step(2.0);
    const NativeHandle first = g->Copy(kId);
    abi::Ent* car = g->world.Get(first.lo);
    Check(car != nullptr, "the copy exists");
    if (car == nullptr) return;
    for (int i = 0; i < 12; ++i) { car->engine -= 0.15f; car->body -= 0.15f; g->Step(0.4); }
    Check(car->engine > 0.8f && car->body > 0.8f && g->Copy(kId) == first, "bumps that only happen here do not wreck a copy");
    car->hurtBy = g->world.player;
    car->engine -= 0.15f;
    g->Step(0.4);
    Check(car->engine < 0.9f, "our own hits still count");
}

static void TestBreaksAgain() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 20, 0);
    g->Step(2.0);
    int broke = 0;
    NativeHandle last{};
    // Whatever makes it, the next copy breaks too: with the wrong amount of petrol this went on for ever, every three seconds.
    for (int i = 0; i < 600; ++i) {
        const NativeHandle now = g->Copy(kId);
        abi::Ent* car = g->world.Get(now.lo);
        if (car != nullptr && now != last) { last = now; car->tank = 0; ++broke; }
        g->Step(0.1);
    }
    Check(broke >= 3 && broke <= 6 && g->world.burst == broke, "a copy that breaks again and again is made again less and less often");
}

static void TestGrace() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 20, 0);
    g->Step(0.3);
    const NativeHandle first = g->Copy(kId);
    Check(first.IsValid(), "the copy exists soon");
    if (!first.IsValid()) return;
    g->world.Get(first.lo)->stubborn = true;  // the ground under it is not ready yet
    double x = 20;
    g->Drive(kId, x, 0.8);
    g->world.Get(first.lo)->stubborn = false;
    g->Drive(kId, x, 3.0);
    Check(g->Copy(kId) == first, "a new copy has time to start obeying");
    g->world.Get(first.lo)->stubborn = true;
    g->world.Get(g->world.player)->x = F(x + 15);  // far from the player it would be carried instead
    g->Drive(kId, x, 3.0);
    Check(g->Copy(kId).IsValid() && g->Copy(kId) != first && g->Cars() == 1, "one that does not obey later on is still replaced");
}

/// The session ends with this player in the car of somebody else, and with something on its way.
static void TestLeavingTheServer() {
    auto g = std::make_unique<Game>();
    g->Rules(2);
    g->sync.SetLiveParts(~0u);
    g->Car(kId, 20, 0);
    g->Step(1);
    const NativeHandle car = g->Copy(kId);
    g->world.Sit(g->world.player, car.lo, 0);
    g->flags = scarlett::peers::kVehFlagEngineOn | game::PackPedals(game::Pedals{0, 0.8f, 0, false});
    double x = 20;
    g->Drive(kId, x, 1);
    const bool pressed = g->world.Get(car.lo)->gas > 0.7f;
    g->world.lateRate = 1.0;
    g->Car(kId + 1, 60, 0);
    for (int i = 0; i < 60 && g->world.tasks.empty(); ++i) g->Step(0.02);
    const bool pending = !g->world.tasks.empty();
    g->sync.CleanupAll(g->Base());
    Check(pressed && pending && g->world.Get(car.lo) != nullptr && g->world.Get(car.lo)->gas == 0, "leaving: the car where this player sits stays, and nobody presses its pedals");
    const auto alone = [&](double seconds) { for (double t = 0; t < seconds; t += 0.05) { abi::ClockAhead() += 50; g->world.Step(0.05); g->sync.StepAlone(g->Base()); } };
    alone(6);
    Check(g->Cars() == 1 && g->world.Get(car.lo) != nullptr, "leaving: what was being made does not stay");
    g->sync.CleanupAll(g->Base());  // the next session begins
    g->world.Leave(g->world.player);
    alone(1);
    Check(g->world.Get(car.lo) != nullptr, "leaving: it does not disappear in front of them");
    g->world.Get(g->world.player)->x += 400;
    alone(6);
    Check(g->Cars() == 0, "leaving: and it goes away once it is left behind, also after another session");
}

/// The car of a friend stops for this player, who gets in before it has stopped.
static void TestGetInWhileItYields() {
    Game g;
    g.Rules(2);
    g.sync.SetLiveParts(~0u);
    g.Car(kId, 20, 0);
    g.Step(1);
    g.world.Get(g.world.player)->x = 45;
    g.flags = scarlett::peers::kVehFlagEngineOn | scarlett::peers::kVehFlagBrake | game::PackPedals(game::Pedals{0, 0, 0.3f, false});  // all of it is only pressed by who yields
    const NativeHandle copy = g.Copy(kId);
    double x = 20;
    bool yields = false;
    for (int i = 0; i < 50 && !yields; ++i) { g.Drive(kId, x, 0.05, 10); yields = g.world.Get(copy.lo)->stop > 0.9f; }
    g.world.Sit(g.world.player, copy.lo, 0);
    g.flags = scarlett::peers::kVehFlagEngineOn | game::PackPedals(game::Pedals{0, 0.8f, 0, false});
    g.Drive(kId, x, 1, 10);
    Check(yields && g.world.Get(copy.lo)->stop == 0 && g.world.Get(copy.lo)->gas > 0.7f, "whoever gets into a car that was stopping for them does not travel with its brake on");
}

/// The driver of another game uses the key of the lights by day.
static void TestLampsOfAPlayersCar() {
    using namespace scarlett::peers;
    const auto high = [](const abi::Ent* e) { return e->marks.count(game::kMarkHighBeam) != 0; };
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 20, 0);
    g->Step(2.0);
    abi::Ent* car = g->world.Get(g->Copy(kId).lo);
    Check(car != nullptr, "the copy to light exists");
    if (car == nullptr) return;
    double x = 20;
    g->flags = kVehFlagEngineOn;
    g->Drive(kId, x, 1.0);
    Check(car->lights != 2, "a copy whose driver has them out is dark");
    g->flags = kVehFlagEngineOn | kVehFlagHeadlights;
    g->Drive(kId, x, 0.6);
    int lit = 0;
    for (int i = 0; i < 60; ++i) { g->Drive(kId, x, 0.05); lit += car->lights == 2 ? 1 : 0; }
    Check(lit == 60, "it is lit by day all the time that its driver has them on, although this game would put them out");
    g->flags |= kVehFlagHighbeams;
    g->Drive(kId, x, 0.6);
    const bool first = high(car);
    car->marks.erase(game::kMarkHighBeam);  // the game chooses the short ones
    g->Drive(kId, x, 0.3);
    Check(first && high(car), "the long ones too, and they stay");
    g->flags = kVehFlagEngineOn;
    g->Drive(kId, x, 0.6);
    Check(car->lights == 1 && !high(car), "and out again");
    g->Give(kId, 2, "me");
    g->Step(0.5);
    Check(car->lightSwitch == 0, "whoever gets it has a car whose lights are the game's");
}

static void TestGetInWhileReplaced() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 20, 0);
    g->Step(2.0);
    const NativeHandle first = g->Copy(kId);
    if (abi::Ent* car = g->world.Get(first.lo)) car->stubborn = true;
    double x = 20;
    const int made = g->world.created;
    int asked = 0;
    for (int i = 0; i < 100 && asked == 0; ++i) {  // until the new one is on its way
        g->Drive(kId, x, 0.05);
        for (const auto& t : g->world.tasks) asked += t.second.state == 2 ? 1 : 0;
    }
    Check(asked == 1 && g->world.created == made, "the new copy is on its way");
    g->world.Sit(g->world.player, first.lo, 0);
    g->Step(4.0);
    Check(g->Copy(kId) == first && g->world.Get(g->world.player)->in == first.lo && g->Cars() == 1, "getting in while a copy is changed keeps that one, without a second car");
}

static void TestFarCopyIsCarried() {
    auto g = std::make_unique<Game>();
    g->world.physicsMeters = 60;
    g->Rules();
    g->Car(kId, 200, 0);
    g->Step(2.0);
    const NativeHandle first = g->Copy(kId);
    double x = 200;
    double worst = 0;
    for (int i = 0; i < 100; ++i) {
        g->Drive(kId, x, 0.05);
        const abi::Ent* car = g->world.Get(first.lo);
        if (car != nullptr && i > 20) worst = (std::max)(worst, std::fabs(car->x - (x - 3.0)));
    }
    Check(first.IsValid() && g->Copy(kId) == first && g->world.created == 1 && worst < 3.0, "a far copy without physics follows its owner and is not made again");
}

/// Whoever flees in the game of its owner runs along the same street in the others, and stops where its owner stops.
static void TestFleeingPedestrian() {
    auto g = std::make_unique<Game>();
    g->world.models[abi::kFakePeds[0]] = 0;
    g->Rules(3);
    g->Car(kId, 5, 0, Kind::Ped);
    g->Step(2.0);
    const NativeHandle first = g->Copy(kId);
    g->flags = kFlagFleeing;
    double x = 5, worst = 0;
    for (int i = 0; i < 120; ++i) {
        g->Drive(kId, x, 0.05, 5.0);
        const abi::Ent* ped = g->world.Get(first.lo);
        if (ped != nullptr && i > 30) worst = (std::max)(worst, std::fabs(ped->x - x));
    }
    for (int i = 0; i < 40; ++i) g->Drive(kId, x, 0.05, 0.0);
    const abi::Ent* ped = g->world.Get(first.lo);
    std::printf("     a pedestrian that flees for 6 s: %.2f m behind at worst, %.2f m when it stops\n", worst, ped != nullptr ? std::fabs(ped->x - x) : -1.0);
    Check(first.IsValid() && g->Copy(kId) == first && worst < 3.5, "a pedestrian that flees goes where its owner sees it");
    Check(ped != nullptr && std::fabs(ped->x - x) < 0.8, "and stops where it stops");
}

/// Found with interop.ps1 too: far away the game does not move a pedestrian either, whatever its task says.
static void TestFarPedestrian() {
    auto g = std::make_unique<Game>();
    g->world.physicsMeters = 60;
    g->world.models[abi::kFakePeds[0]] = 0;
    g->Rules(3);
    g->Car(kId, 100, 0, Kind::Ped);
    g->Step(2.0);
    const NativeHandle first = g->Copy(kId);
    double x = 100, worst = 0;
    for (int i = 0; i < 200; ++i) {
        g->Drive(kId, x, 0.05, 1.4);
        const abi::Ent* ped = g->world.Get(first.lo);
        if (ped != nullptr && i > 30) worst = (std::max)(worst, std::fabs(ped->x - x));
    }
    std::printf("     a pedestrian at 100 m, 10 s walking: %.2f m behind at worst\n", worst);
    Check(first.IsValid() && g->Copy(kId) == first && worst < 2.0, "a far pedestrian keeps up with its owner");
}

/// Found with interop.ps1: a copy that the player went on driving was taken for one of the game's own cars.
static void TestAdoptedCopyGoesAway() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 20, 0);
    g->Step(2.0);
    const NativeHandle car = g->Copy(kId);
    g->world.Sit(g->world.player, car.lo, -1);
    g->sync.TakeOutgoing();
    g->Despawn(kId);
    g->Step(0.3);
    const bool granted = g->Grant(kId + 1);
    g->Step(0.3);
    Check(granted && g->Copy(kId + 1) == car && g->Cars() == 1, "the copy that we drive is registered again as ours");
    g->world.Leave(g->world.player);
    g->Rules(0, 2);
    g->Step(4.0);
    Check(g->Cars() == 0, "and it leaves with the registry: this game did not generate it");

    auto own = std::make_unique<Game>();
    const uint64_t parked = own->world.Add(true, kCar, 5, 0, 0);
    own->Rules();
    own->world.Sit(own->world.player, parked, -1);
    own->Step(0.3);
    const bool ours = own->Grant(kId);
    own->Step(0.3);
    own->world.Leave(own->world.player);
    own->Rules(0, 2);
    own->Step(4.0);
    Check(ours && own->Cars() == 1, "a car of the game stays when the registry is switched off");
}

/// Also found with interop.ps1: the server takes the car away while the game is still making it, and the answer is missed.
static void TestLateCarThatNobodyWants() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->world.lateRate = 1.0;
    g->Car(kId, 20, 0);
    for (int i = 0; i < 40 && g->world.tasks.empty(); ++i) g->Step(0.02);
    g->Despawn(kId);
    g->Step(0.05);
    const bool pending = g->world.created == 0 && !g->world.tasks.empty();
    g->Step(6.0);
    Check(pending && g->world.created == 1 && g->Cars() == 0, "a car that arrives late, when it is no longer wanted, goes away");
}

/// How many times it asked for a vehicle for that reason, and what it said that it broke, since the last question.
static int Claims(Game& g, ClaimReason why, std::vector<Damage>* hits = nullptr) {
    int n = 0;
    for (const auto& out : g.sync.TakeOutgoing()) {
        if (out.tag == static_cast<uint8_t>(Msg::ClaimReq) && out.payload.size() > 8 && out.payload[8] == static_cast<uint8_t>(why)) ++n;
        Damage d;
        if (hits != nullptr && out.tag == static_cast<uint8_t>(Msg::Damage) && Decode(out.payload.data(), out.payload.size(), d)) hits->push_back(d);
    }
    return n;
}

/// A player takes the car of another one, seen from the two games.
static void TestTakenByForce() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 3, 0);
    g->Step(2);
    const auto give = [&](uint32_t epoch, const char* owner, TransferReason why) {
        detail::Writer w;
        w.U32(kId); w.U32(epoch); w.U8(1); w.U8(static_cast<uint8_t>(why)); w.U16(0); w.Peer(owner);
        g->Tell(Msg::Transfer, w);
        g->Step(0.1);
    };
    const auto out = [&] { int n = 0; for (const auto& o : g->world.orders) n += o.name == "TaskLeaveAnyVehicle" ? 1 : 0; return n; };
    g->sync.TakeOutgoing();
    g->sync.AskForWheel(kId);
    g->Step(0.1);
    int asked = 0;
    for (const auto& o : g->sync.TakeOutgoing()) if (o.tag == static_cast<uint8_t>(Msg::ClaimReq) && o.payload.size() > 8 && o.payload[8] == 5) ++asked;
    Check(asked == 1 && g->sync.WheelAnswer() == 0, "taken by force: it is asked for once, and it waits");
    give(1, "other", TransferReason::Denied);
    Check(g->sync.WheelAnswer() == -1, "taken by force: the server says no");
    g->sync.AskForWheel(kId);
    give(2, "me", TransferReason::Stolen);
    Check(g->sync.WheelAnswer() == 1 && out() == 0, "taken by force: the server says yes, and whoever takes it does not get out of anywhere");
    // And now the other way round.
    g->world.Sit(g->world.player, g->Copy(kId).lo, -1);
    g->Step(0.5);
    give(3, "other", TransferReason::Stolen);
    Check(out() == 1 && g->sync.TakeRobber() == "other" && g->sync.TakeRobber().empty(), "taken by force: whoever drove gets out, once, and knows who it was");
    g->world.Leave(g->world.player);
    give(4, "third", TransferReason::Stolen);
    Check(out() == 1 && g->sync.TakeRobber().empty(), "taken by force: what happens to others is not for this player");
}

/// Somebody else has the wheel. The server says so once a second, and one of the answers arrives late.
static void TestWheelOfAnother() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 3, 0);
    g->Step(2);
    const uint64_t copy = g->Copy(kId).lo;
    const auto seat = [&] { const NativeHandle me = H(g->world.player); for (int s = -1; s < 3; ++s) if (abi::GetPedInVehicleSeat(g->Base(), H(copy), s) == me) return s; return -9; };
    const auto no = [&] {
        detail::Writer w;
        w.U32(kId); w.U32(1); w.U8(2); w.U8(static_cast<uint8_t>(TransferReason::Denied)); w.U16(0);
        w.Peer("other");
        g->Tell(Msg::Transfer, w);
    };
    g->world.Sit(g->world.player, copy, -1);
    no();
    g->Step(1.0);
    Check(seat() == -1, "one refusal may be old news: it stays at the wheel");
    g->Step(0.9);
    no();
    g->Step(0.2);
    Check(seat() >= 0, "a second one, although it comes late, moves this player to another seat");
    g->world.Leave(g->world.player);
    g->Step(1);
    g->world.Sit(g->world.player, copy, -1);
    no();
    g->Step(0.5);
    Check(seat() == -1, "and the next time it starts again");
}

static void TestCrash() {
    const auto drive = [](Game& g, double y, uint32_t parts) {
        g.Rules();
        g.sync.SetLiveParts(parts);
        g.Car(kId, 40, y);
        g.Step(1);
        const uint64_t own = g.world.Add(true, kCar, 0, 0, 0);
        g.world.Sit(g.world.player, own, -1);
        Claims(g, ClaimReason::Impact);
        double asked = -1;
        int n = 0;
        for (int i = 0; i < 260 && g.world.Get(own)->x < 60; ++i) {
            g.world.Get(own)->vx = 15;
            g.Step(0.016);
            const int now = Claims(g, ClaimReason::Impact);
            if (now > 0 && asked < 0) asked = g.world.Get(own)->x;
            n += now;
        }
        return std::pair<int, double>(n, asked);
    };
    auto g = std::make_unique<Game>();
    const auto hit = drive(*g, 0, ~0u);
    Check(hit.first == 1 && hit.second > 22 && hit.second < 34, "a car that this player is about to hit is asked for just before, and once");
    auto side = std::make_unique<Game>();
    Check(drive(*side, 8, ~0u).first == 0, "not the ones that it drives past");
    auto off = std::make_unique<Game>();
    Check(drive(*off, 0, 0).first == 0, "nor with that part switched off");
}

/// The car of this player and the copy of the one of somebody else, in this game.
static void TestBumpWithAPlayer() {
    const auto crash = [](uint32_t parts, bool felt) {
        Game g;
        g.Rules();
        g.sync.SetLiveParts(parts);
        g.Car(kId, 30, 0);
        g.Step(1);
        const uint64_t own = g.world.Add(true, kCar, 0, 0, 0);
        g.world.Sit(g.world.player, own, -1);
        abi::Ent* mine = g.world.Get(own);
        const NativeHandle copy = g.Copy(kId);
        double x = 30;
        bool touched = false;
        int pulled = 0;
        float least = 1e9f;
        for (int i = 0; i < 90; ++i) {
            if (!touched) mine->vx = 15;
            g.Drive(kId, x, 0.05, 1);  // somebody is in it: it hardly moves
            abi::Ent* other = g.world.Get(copy.lo);
            if (other == nullptr) return std::tuple<int, float, double>(-1, 0.f, 0.0);
            const bool meets = std::hypot(other->x - mine->x, other->y - mine->y) < 4.3f;
            if (meets && !touched) {
                touched = true;
                if (felt) mine->vx = 6;
                other->vx = 9;  // what the crash gave it in this game
                for (int k = 0; k < 5; ++k) { g.Step(0.016); pulled += std::fabs(g.world.Get(copy.lo)->vx - 9) > 1.5f ? 1 : 0; }
            }
            if (touched) least = (std::min)(least, mine->vx);
        }
        return std::tuple<int, float, double>(touched ? pulled : -1, least, x);
    };
    const auto on = crash(~0u & ~64u, true), off = crash(~0u & ~64u & ~4096u, true);
    Check(std::get<0>(on) == 0 && std::get<0>(off) > 0, "crash with a player: nobody pulls the other car while the game works it out");
}

/// The wheel and the pedals of its driver reach the copy, and it is left alone when nobody drives it here.
static void TestPedals() {
    using game::Pedals;
    for (const float v : {-1.0f, -0.4f, 0.0f, 0.6f, 1.0f}) {
        const uint32_t bits = game::PackPedals(Pedals{0, v, std::fabs(v), false});
        const Pedals p = game::UnpackPedals(bits | 127u | kFlagDead, 0.25f, true, false, false);
        Check(std::fabs(p.throttle - v) < 0.04f && std::fabs(p.brake - std::fabs(v)) < 0.04f && p.steer == 0.25f && p.handbrake && (bits & (127u | kFlagDead | kFlagCop | kFlagFleeing)) == 0,
            "pedals: they come back almost equal and use bits of nobody");
    }
    const Pedals before = game::UnpackPedals(scarlett::peers::kVehFlagThrottle, 0, false, true, false);
    Check(before.throttle == 1 && before.brake == 0, "pedals: of a game that only says yes or no");

    const auto drive = [](uint32_t parts, Origin origin, bool deaf, uint8_t ride) {
        auto g = std::make_unique<Game>();
        g->Rules(2);
        g->sync.SetLiveParts(parts);
        g->Car(kId, 20, 0, Kind::Vehicle, 0, origin);
        g->Step(1);
        abi::Ent* c = g->world.Get(g->Copy(kId).lo);
        if (c == nullptr) return g;
        c->noPedals = deaf;
        c->ride = ride;
        for (auto& kv : g->world.ents) kv.second.ride = ride;
        g->flags = scarlett::peers::kVehFlagEngineOn | game::PackPedals(Pedals{0, 0.8f, 0, false});
        double x = 20;
        g->Drive(kId, x, 2);
        return g;
    };
    const auto gas = [](Game& g) { const abi::Ent* c = g.world.Get(g.Copy(kId).lo); return c != nullptr ? c->gas : -9.0f; };
    auto on = drive(~0u, Origin::Player, false, 0);
    Check(std::fabs(gas(*on) - 0.8f) < 0.04f, "pedals: a copy has the ones of its driver");
    double x = 40;
    on->flags = 0;
    on->Drive(kId, x, 0.5, 0);
    Check(gas(*on) == 0, "pedals: and none when the engine stops");
    on->flags = scarlett::peers::kVehFlagEngineOn | game::PackPedals(Pedals{0, 1, 0, false});
    on->Drive(kId, x, 0.5);
    on->Give(kId, 2, "me");
    on->Step(0.5);
    Check(gas(*on) == 0, "pedals: whoever receives the car receives it without anybody pressing them");
    auto off = drive(~0u & ~8192u, Origin::Player, false, 0);
    auto traffic = drive(~0u, Origin::Ambient, false, 0);
    auto boat = drive(~0u, Origin::Player, false, 9);
    Check(gas(*off) == 0 && gas(*traffic) == 0 && gas(*boat) == 0, "pedals: not in the traffic, nor in a boat, nor with that part off");
    auto deaf = drive(~0u, Origin::Player, true, 0);
    Check(gas(*deaf) == 0 && deaf->Copy(kId).IsValid(), "pedals: a car that does not listen goes the older way");
}

static void TestTurns() {
    using turns::Angles;
    using turns::Frame;
    const auto apart = [](const Angles& a, const Angles& b) { return turns::Between(turns::FrameOf(a), turns::FrameOf(b)).Size(); };
    double worst = 0, off = 0;
    for (double pitch = -1.5; pitch <= 1.5; pitch += 0.3) for (double roll = -3.1; roll < 3.1; roll += 0.7) for (double yaw = -3.1; yaw < 3.1; yaw += 0.7) {
        const Angles a{pitch, roll, yaw}, b{-pitch * 0.5, roll + 1.9, yaw - 2.2};
        worst = (std::max)(worst, apart(a, turns::AnglesOf(turns::FrameOf(a))));
        const Frame f = turns::FrameOf(a);
        off = (std::max)(off, apart(b, turns::AnglesOf(turns::Turned(f, turns::Between(f, turns::FrameOf(b))))));
    }
    Check(worst < 1e-6 && off < 1e-6, "turns: each one comes back from its frame, and the way between two arrives");
    const turns::Spin half = turns::Between(turns::FrameOf({}), turns::FrameOf({0, 3.14159265358979, 0}));
    Check(std::fabs(std::fabs(half.y) - 3.14159) < 0.001 && std::fabs(half.x) + std::fabs(half.z) < 0.001, "turns: half a turn too");
    const turns::Spin left = turns::Between(turns::FrameOf({}), turns::FrameOf({0, 0, 0.3})), nose = turns::Between(turns::FrameOf({}), turns::FrameOf({0.2, 0, 0}));
    Check(std::fabs(left.z - 0.3) < 1e-9 && std::fabs(nose.x - 0.2) < 1e-9, "turns: to the left around the height, and the nose up around the wings");

    // At the top of a loop: 80 degrees up, and a moment later 80 degrees up on the other side.
    ent::PosePlayback play;
    ent::Pose p;
    p.pitch = 80;
    play.Add(p, 1000, 1000);
    p.roll = 180; p.yaw = 3.14159265358979;
    play.Add(p, 1100, 1100);
    double highest = 0, step = 0;
    Angles last{80 * 3.14159265358979 / 180, 0, 0};
    for (uint64_t now = 1100; now <= 1400; now += 5) {
        ent::Pose at;
        if (!play.At(now, at)) continue;
        const Angles a{at.pitch * 3.14159265358979 / 180, at.roll * 3.14159265358979 / 180, at.yaw};
        step = (std::max)(step, apart(last, a));
        highest = (std::max)(highest, at.pitch);
        last = a;
    }
    Check(highest > 89 && step < 0.05, "a loop goes over the top, and not around it");
}

/// Aircraft and boats: no ground holds them.
static void TestCraft() {
    const auto make = [](uint32_t parts, uint8_t ride, double z, Origin origin = Origin::Player) {
        auto g = std::make_unique<Game>();
        g->Rules(2);
        g->sync.SetLiveParts(parts);
        g->world.rideOfNew = ride;
        g->Car(kId, 20, 0, Kind::Vehicle, 0, origin);
        g->pose.x = 20; g->pose.z = z;
        g->flags = scarlett::peers::kVehFlagEngineOn;
        return g;
    };
    const uint32_t old = ~0u & ~65536u;

    const auto hover = [&](uint32_t parts) {
        auto g = make(parts, 5, 30);
        double low = 0;
        for (int i = 0; i < 100; ++i) {
            g->Tell(0.05);
            const abi::Ent* c = g->world.Get(g->Copy(kId).lo);
            if (i > 20 && c != nullptr) low = (std::max)(low, std::fabs(c->z - 30.0));
        }
        std::printf("     a helicopter that hovers: its copy is at most %.2f m from its height, %d times its blades\n", low, g->Orders("SetHeliBladesFullSpeed"));
        return std::make_pair(low, g->Orders("SetHeliBladesFullSpeed"));
    };
    const auto now = hover(~0u), before = hover(old);
    Check(now.first < 0.12 && before.first > 0.3, "whoever hovers is held, and not left to rest as a parked car");
    Check(now.second >= 4 && now.second <= 7 && before.second == 0, "and its blades turn from the start, once a second");

    auto landed = make(~0u, 5, 0);
    landed->Tell(3);
    Check(landed->Orders("SetHeliBladesFullSpeed") == 0, "on the ground its engine does it by itself");

    const auto police = [&](uint32_t parts) { auto g = make(parts, 5, 30, Origin::Ambient); g->Tell(2); const abi::Ent* c = g->world.Get(g->Copy(kId).lo); return c != nullptr && c->engineOn; };
    Check(police(~0u) && !police(old), "a helicopter of the game keeps its engine on, unlike the cars of the traffic");

    const auto sail = [&](uint32_t parts) {
        auto g = make(parts, 9, 1.2);
        g->Tell(1);
        const NativeHandle first = g->Copy(kId);
        abi::Ent* c = g->world.Get(first.lo);
        if (c == nullptr) return std::make_tuple(99.0, 99.0, 0);
        c->water = 0.6f;
        c->anchored = true;
        double apart = 0;
        g->pose.vx = 8;
        for (int i = 0; i < 120; ++i) {
            g->pose.x += 8 * 0.05;
            g->Tell(0.05);
            c = g->world.Get(g->Copy(kId).lo);
            if (c == nullptr) continue;
            if (c->water < -1e5f) { c->water = 0.6f; c->anchored = true; }  // another one is at anchor too
            if (i > 60) apart = (std::max)(apart, static_cast<double>(std::fabs(c->z - 0.6f)));
        }
        return std::make_tuple(c != nullptr ? std::fabs(c->x - g->pose.x) : 99.0, apart, g->world.created);
    };
    const auto [behind, high, made] = sail(~0u);
    const auto [oldBehind, oldHigh, oldMade] = sail(old);
    std::printf("     a boat at anchor: %.1f m behind, %.2f m from its water, %d made. As before: %.1f m, %.2f m, %d\n", behind, high, made, oldBehind, oldHigh, oldMade);
    Check(behind < 2.5 && made == 1 && (oldBehind > 2.5 || oldMade > 1), "a boat at anchor is let go when its owner leaves, and nobody makes another one");
    Check(high < 0.35 && oldHigh > high, "and it goes over the water of this game");

    auto quay = make(~0u, 9, 0.9);
    quay->Tell(1);
    abi::Ent* c = quay->world.Get(quay->Copy(kId).lo);
    Check(c != nullptr, "a boat at the quay");
    if (c == nullptr) return;
    c->water = 0.6f; c->anchored = true;
    quay->pose.vz = 0.25;  // the waves of its owner
    quay->Tell(2);
    Check(c->anchored, "a boat that stays is left at anchor");
    quay->pose.yaw = 1.2;
    quay->Tell(1);
    Check(std::fabs(c->yaw - 1.2f) < 0.05f && c->anchored, "one that turned on the spot is put as its owner has it: at anchor it does not listen to how fast it turns");
}

/// The traffic of others stops for whoever is in front of it, a copy does not appear on top of anybody, and it comes down from another floor.
static void TestCopyMindsWhatIsThere() {
    const auto run = [](uint32_t parts) {
        Game g;
        g.Rules(2);
        g.sync.SetLiveParts(parts);
        g.Car(kId, 20, 0, Kind::Vehicle, 0, Origin::Ambient);
        g.Step(1);
        g.world.Get(g.world.player)->x = 45;
        double x = 20, nearest = 1e9;
        const NativeHandle copy = g.Copy(kId);
        for (int i = 0; i < 50; ++i) {
            g.Drive(kId, x, 0.05, 10);
            const abi::Ent* c = g.world.Get(copy.lo);
            if (c != nullptr && c->x < 45) nearest = (std::min)(nearest, 45.0 - c->x);
            if (c != nullptr && c->x >= 45) nearest = 0;
        }
        return nearest;
    };
    Check(run(~0u) > 2.5 && run(~0u & ~4096u) < 1.5, "traffic of another player stops in front of this one, unless that part is off");

    const auto jump = [](uint32_t parts) {
        Game g;
        g.Rules();
        g.sync.SetLiveParts(parts);
        g.Car(kId, 20, 0);
        g.Step(1);
        g.world.Get(g.world.player)->x = 60;
        double x = 60, worst = 1e9;
        const NativeHandle copy = g.Copy(kId);
        for (int i = 0; i < 30; ++i) { g.Drive(kId, x, 0.05, 0); const abi::Ent* c = g.world.Get(copy.lo); if (c != nullptr) worst = (std::min)(worst, static_cast<double>(std::fabs(c->x - 60))); }
        g.world.Get(g.world.player)->x = 90;
        for (int i = 0; i < 20; ++i) g.Drive(kId, x, 0.05, 0);
        const abi::Ent* c = g.world.Get(copy.lo);
        return std::pair<double, double>(worst, c != nullptr ? std::fabs(c->x - 60) : 99);
    };
    const auto safe = jump(~0u), old = jump(~0u & ~4096u);
    Check(safe.first > 3.0 && safe.second < 1.0 && old.first < 1.0, "a copy does not jump on top of this player: it waits until there is room");

    Game g;
    g.Rules();
    g.sync.SetLiveParts(~0u);
    g.Car(kId, 20, 0);
    g.Step(1);
    const NativeHandle copy = g.Copy(kId);
    abi::Ent* c = g.world.Get(copy.lo);
    double x = 20, height = 0;
    if (c != nullptr) c->z = c->deck = 2.6f;  // less than what makes a copy jump at once
    for (int i = 0; i < 60 && c != nullptr; ++i) { g.Drive(kId, x, 0.05, 0); if (c->z < 1 && height == 0) height = i; }
    Check(height > 15 && height < 50 && g.Copy(kId) == copy && g.world.created == 1, "a copy that stays on another floor is put on its own after a moment");
}

/// A driver of the game that changes hands does not go on driving, so the traffic is only taken when there is a crash.
static void TestTrafficIsNotTakenForNothing() {
    auto g = std::make_unique<Game>();
    g->Rules(3);
    g->sync.SetLiveParts(~0u);
    g->Car(kId, 40, 0, Kind::Vehicle, 0xE0000009u);
    g->Step(1);
    const uint64_t own = g->world.Add(true, kCar, 0, 0, 0);
    g->world.Sit(g->world.player, own, -1);
    Claims(*g, ClaimReason::Impact);
    int n = 0;
    for (int i = 0; i < 260 && g->world.Get(own)->x < 34; ++i) { g->world.Get(own)->vx = 15; g->Step(0.016); n += Claims(*g, ClaimReason::Impact); }
    Check(n == 0, "driving up behind the traffic does not take it");
    abi::Ent& hit = *g->world.Get(g->Copy(kId).lo);
    hit.engine -= 0.1f;
    hit.hurtBy = own;
    g->Step(0.1);
    Check(Claims(*g, ClaimReason::Impact) == 1, "crashing into it does");
    // A friend is in the other one.
    auto friends = std::make_unique<Game>();
    friends->Rules();
    friends->sync.SetLiveParts(~0u);
    friends->Car(kId, 40, 0);
    friends->Step(1);
    friends->world.Sit(friends->world.Add(false, abi::kFakePeds[0], 40, 0, 0), friends->Copy(kId).lo, -1);
    const uint64_t mine = friends->world.Add(true, kCar, 0, 0, 0);
    friends->world.Sit(friends->world.player, mine, -1);
    n = 0;
    for (int i = 0; i < 260 && friends->world.Get(mine)->x < 60; ++i) { friends->world.Get(mine)->vx = 15; friends->Step(0.016); n += Claims(*friends, ClaimReason::Impact); }
    Check(n == 0, "and the car of another player is never asked for");
}

/// What happened to a car while it was ours was told as its state. When it goes to somebody else it is not told again as hits.
static void TestOldDamageIsNotAHit() {
    auto g = std::make_unique<Game>();
    g->Rules();
    const uint64_t own = g->world.Add(true, kCar, 2, 0, 0);
    g->world.Sit(g->world.player, own, -1);
    g->Step(0.5);
    Check(g->Grant(kId), "a car of ours is registered");
    g->Step(1);
    abi::Ent& car = *g->world.Get(own);
    car.engine = car.body = 0.6f;
    car.windows = 5;
    car.hurtBy = own;                       // against a wall
    g->Step(1);
    g->world.Leave(g->world.player);
    g->Step(1);
    std::vector<Damage> hits;
    Claims(*g, ClaimReason::Impact, &hits);
    detail::Writer w;
    w.U32(kId); w.U32(2); w.U8(2); w.U8(static_cast<uint8_t>(TransferReason::Claim)); w.U16(0); w.Peer("other");
    g->Tell(Msg::Transfer, w);
    g->Step(3);
    Claims(*g, ClaimReason::Impact, &hits);
    Check(hits.empty() && std::fabs(car.engine - 0.6f) < 0.03f, "a car that changes hands does not take its old damage twice");
    car.engine -= 0.1f;
    car.hurtBy = g->world.player;
    g->Step(0.5);
    Claims(*g, ClaimReason::Impact, &hits);
    Check(hits.size() == 1 && hits[0].kind == DamageKind::Engine && std::abs(static_cast<int>(hits[0].amount) - 100) <= 2, "a new hit is told, and only that one");
}

/// Two people hit the same car at the same time. What the owner tells of its state does not wipe the hit of this player.
static void TestHitWhileTheOwnerTellsDamage() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 3, 0);
    g->Step(2);
    std::vector<Damage> hits;
    Claims(*g, ClaimReason::Impact, &hits);
    hits.clear();
    Snapshot s;
    s.netId = kId; s.epoch = 1; s.sequence = ++g->sequence; s.pose.x = 3; s.health = 1000;
    s.sentMs = static_cast<uint16_t>(g->now);
    s.hasDamage = true; s.damage.engine = 800; s.damage.body = 1000;
    g->sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(s));
    abi::Ent& car = *g->world.Get(g->Copy(kId).lo);
    car.engine -= 0.3f;
    car.tyres |= 2;
    car.hurtBy = g->world.player;
    g->Step(0.5);
    Claims(*g, ClaimReason::Impact, &hits);
    int engine = 0, tyres = 0;
    for (const Damage& d : hits) { if (d.kind == DamageKind::Engine) engine += d.amount; if (d.kind == DamageKind::Tyre) ++tyres; }
    Check(std::abs(engine - 300) <= 2 && tyres == 1, "a hit that crosses with the news of the owner still counts");
    g->Step(2);
    Claims(*g, ClaimReason::Impact, &hits);
    Check(std::fabs(car.engine - 0.8f) < 0.03f && hits.size() == 2, "and afterwards the copy is again as its owner says, without a second hit");
}

/// Two people that beat the same parked car do not take it from each other for ever.
static void TestOneHitOneClaim() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->sync.SetLiveParts(~0u);
    g->Car(kId, 3, 0);
    g->Step(2);
    Claims(*g, ClaimReason::Interaction);
    g->world.Get(g->Copy(kId).lo)->hurtBy = g->world.player;   // a kick that takes nothing
    g->Step(10);
    Check(Claims(*g, ClaimReason::Interaction) == 1, "one kick asks for the car once");
}

static void TestGlass() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->sync.SetLiveParts(~0u);
    g->Car(kId, 4, 0);
    g->Step(2);
    Claims(*g, ClaimReason::Interaction);
    abi::Ent& e = *g->world.Get(g->Copy(kId).lo);
    e.windows = 1;                          // it was its owner
    g->Step(2);
    std::vector<Damage> hits;
    Claims(*g, ClaimReason::Interaction, &hits);
    Check(hits.empty(), "a window that somebody else broke is not told");
    e.windows |= 4;
    e.hurtBy = g->world.player;
    g->Step(0.5);
    const int asks = Claims(*g, ClaimReason::Interaction, &hits);
    Check(hits.size() == 1 && hits[0].kind == DamageKind::Window && hits[0].component == 2, "the one that this player breaks is told to the owner of the car");
    Check(asks == 1, "and an empty car beside this player is asked for, so its dents are told from here");
}

/// The traffic of somebody else, with its driver, and a pedestrian. Then the server gives them to this player.
static std::unique_ptr<Game> Inherits(bool deaf) {
    constexpr uint32_t kDriver = 0xE0000009u, kWalker = 0xE000000Au;
    auto g = std::make_unique<Game>();
    g->Rules(3);
    g->sync.SetLiveParts(~0u);
    g->sync.SetAttackers([](const std::string&) { return NativeHandle{}; });
    g->world.deafDrivers = deaf;
    g->Car(kDriver, 40, 0, Kind::Ped);
    g->Car(kWalker, 30, 10, Kind::Ped);
    g->Car(kId, 40, 0, Kind::Vehicle, kDriver);
    g->Step(2.5);
    for (const uint32_t id : {kId, kDriver, kWalker}) g->Give(id, 2, "me");
    g->sync.TakeOutgoing();
    return g;
}

/// Before, whoever inherited traffic had a driver that did nothing: it was removed and handed back, once and again.
static void TestInheritedTrafficGoesOn() {
    auto g = Inherits(false);
    const NativeHandle car = g->Copy(kId), driver = g->Copy(0xE0000009u), walker = g->Copy(0xE000000Au);
    Check(car.IsValid() && g->world.Get(driver.lo)->in == car.lo && walker.IsValid(), "the traffic of somebody else is there, with its driver");
    const float from = g->world.Get(car.lo)->x, fromY = g->world.Get(car.lo)->y, walked = g->world.Get(walker.lo)->y;
    g->Step(20);
    const abi::Ent* now = g->world.Get(car.lo);
    Check(now != nullptr && std::hypot(now->x - from, now->y - fromY) > 100 && g->world.Get(walker.lo) != nullptr && std::fabs(g->world.Get(walker.lo)->y - walked) > 15,
        "when it is given to this player, its driver drives on and whoever walked goes on walking");
    Check(g->world.Count("TaskVehicleDriveWander", driver.lo) == 1 && g->world.Count("TaskWanderStandard", walker.lo) == 1 && g->States(kId, StateKind::Gone) == 0,
        "with one order each, and nobody gives it up");
    g->Give(kId, 3, "other");
    g->Give(0xE0000009u, 3, "other");
    g->Step(0.5);
    Check(g->world.Get(driver.lo)->in == car.lo, "and it stays in its seat when it changes hands");
    Check(g->world.Count("ClearPedTasks", driver.lo) == 1 && g->world.Get(car.lo)->cruise == 0 && !g->world.Get(car.lo)->engineOn, "somebody else's again: the driver stops driving here");

    // The news of the car comes first, and the one of its driver a moment later.
    auto late = Inherits(false);
    const NativeHandle wheel = late->Copy(kId), whose = late->Copy(0xE0000009u);
    late->Step(6);
    late->Give(0xE0000009u, 3, "other");
    late->Step(0.5);
    const bool sits = late->world.Get(whose.lo)->in == wheel.lo;
    late->Give(kId, 3, "other");
    late->Step(0.5);
    Check(sits && late->world.Get(whose.lo)->in == wheel.lo, "also when the driver and the car do not change hands at the same time");

    auto stuck = Inherits(true);
    const NativeHandle parked = stuck->Copy(kId);
    stuck->Step(6);
    const bool waits = stuck->world.Get(parked.lo) != nullptr;
    stuck->Step(8);
    Check(waits && stuck->world.Get(parked.lo) == nullptr && stuck->States(kId, StateKind::Gone) >= 1, "one that does not go on is given up after a while, when nobody looks");
}

/// The server had no room for one of the traffic. A player gets into it.
static void TestGettingIntoRefusedTraffic() {
    auto g = std::make_unique<Game>();
    g->Rules(3);
    const uint64_t car = g->world.Add(true, kCar, 5, 0, 0);
    detail::Writer rules;
    const uint8_t head[] = {3, 1, 0xA0, 0x00, 1, 0, 0, 0, 1, 0, 0, 0, 0};
    for (const uint8_t b : head) rules.U8(b);
    g->Tell(Msg::Rules, rules);
    g->Step(0.6);
    int asked = 0;
    const auto answer = [&](Permit what) {
        for (const auto& out : g->sync.TakeOutgoing()) {
            if (out.tag != static_cast<uint8_t>(Msg::SpawnReq) || out.payload.size() < 4) continue;
            ++asked;
            detail::Writer w;
            for (int i = 0; i < 4; ++i) w.U8(out.payload[static_cast<size_t>(i)]);
            w.U32(what == Permit::Granted ? kId : 0u); w.U32(1); w.U8(static_cast<uint8_t>(what)); w.U8(1); w.U8(what == Permit::Granted ? 2 : 1); w.U8(0);
            g->Tell(Msg::SpawnPermit, w);
        }
    };
    answer(Permit::Quota);
    const int first = asked;
    g->Step(0.1);
    g->world.Sit(g->world.player, car, -1);
    g->Step(0.1);
    answer(Permit::Granted);
    g->Step(0.1);
    Check(first == 1 && asked == 2 && g->Copy(kId) == H(car), "a car that had no room as traffic is asked for at once when a player gets into it");
}

/// The server takes a car away, or asks for the place of one, just when this player is getting into it.
static void TestGettingIntoOneThatLeaves() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 5, 0);
    g->Step(2.0);
    const NativeHandle car = g->Copy(kId);
    g->world.entering = car.lo;
    g->Despawn(kId);
    g->Step(1.0);
    const bool waits = car.IsValid() && g->world.Get(car.lo) != nullptr;
    g->world.entering = 0;
    g->Step(1.0);
    Check(waits && g->world.Get(car.lo) == nullptr, "a copy that leaves waits while this player is getting into it");

    auto local = std::make_unique<Game>();
    const uint64_t mine = local->world.Add(true, kCar, 5, 0, 0), other = local->world.Add(true, kCar, 5, 12, 0);
    detail::Writer rules;
    const uint8_t head[] = {3, 1, 0xA0, 0x00, 1, 0, 0, 0, 0};  // no cell of the map is ours
    for (const uint8_t b : head) rules.U8(b);
    local->world.entering = mine;
    local->Tell(Msg::Rules, rules);
    local->Step(8.0);
    Check(local->world.Get(mine) != nullptr && local->world.Get(other) == nullptr, "and so does one of this game that was in the place of the traffic of another");
}

/// It sat in a car as a copy. On foot, and given to this player, it has to go on like the others.
static void TestInheritedOnFootAfterACar() {
    auto g = std::make_unique<Game>();
    g->Rules(3);
    g->sync.SetLiveParts(~0u);
    g->sync.SetAttackers([](const std::string&) { return NativeHandle{}; });
    g->Car(kId, 30, 10, Kind::Ped);
    g->Step(1.0);
    Snapshot s;
    s.netId = kId; s.epoch = 1; s.sequence = 1; s.pose.x = 30; s.pose.y = 10; s.health = 200; s.linked = 0xE0000077u;
    s.sentMs = static_cast<uint16_t>(g->now);
    g->sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(s));
    g->Step(1.0);
    const NativeHandle ped = g->Copy(kId);
    g->Give(kId, 2, "me");
    g->Step(2.0);
    Check(ped.IsValid() && g->world.Count("TaskWanderStandard", ped.lo) == 1, "whoever got out of a car and is given to this player walks on");
}

/// The one of a resource is not somebody of the street: it stays where it was put, and what it does is told by the server.
static void TestACharacterOfAResourceStays() {
    const auto walks = [](Origin origin, uint64_t parts, bool tasked) {
        auto g = std::make_unique<Game>();
        g->Rules(3);
        g->sync.SetLiveParts(parts);
        g->sync.SetAttackers([](const std::string&) { return NativeHandle{}; });
        g->Car(kId, 30, 10, Kind::Ped, 0, origin);
        g->Step(1.0);
        const NativeHandle ped = g->Copy(kId);
        if (tasked) g->sync.Tasked({kId});
        g->Give(kId, 2, "me", origin);
        g->Step(2.0);
        return ped.IsValid() ? int(g->world.Count("TaskWanderStandard", ped.lo)) : -1;
    };
    Check(walks(Origin::Script, ~0u, false) == 0, "the character of a resource stays where it was put");
    Check(walks(Origin::Script, ~1073741824u, false) == 1, "and with that part off it goes for a walk, as before");
    Check(walks(Origin::Ambient, ~0u, false) == 1 && walks(Origin::Ambient, ~0u, true) == 0, "somebody of the street goes on, unless the server told them something");

    const auto stays = [](bool tasked) {
        auto g = std::make_unique<Game>();
        g->Rules(3);
        g->sync.SetLiveParts(~0u);
        g->sync.SetAttackers([](const std::string&) { return NativeHandle{}; });
        g->Car(kId, 90, 10, Kind::Ped);
        g->Step(1.0);
        if (tasked) g->sync.Tasked({kId});
        g->Give(kId, 2, "me");
        const uint64_t ped = g->Copy(kId).lo;
        for (int i = 0; i < 200; ++i) {
            if (auto* body = g->world.Get(ped)) body->walkSpeed = 0;  // it does not find the way
            g->Step(0.1);
        }
        return g->States(kId, StateKind::Gone) == 0;
    };
    Check(!stays(false) && stays(true), "somebody of the street who stands still far away is taken away, unless they were told to wait");
}

/// The message that says who sits where was lost. The poses still say in which vehicle it goes.
static void TestDriverWhoseSeatWasLost() {
    auto g = std::make_unique<Game>();
    const uint32_t one = kId + 1, two = kId + 2;
    uint32_t sequence = 0;
    const auto rides = [&](uint32_t ped, uint32_t car) {
        Snapshot s;
        s.netId = ped; s.epoch = 1; s.sequence = ++sequence; s.pose.x = 20; s.health = 200; s.linked = car;
        s.sentMs = static_cast<uint16_t>(g->now);
        g->sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(s));
    };
    const auto seat = [&](uint32_t ped) {  // -1 is the driver, and -9 on foot
        for (int i = -1; i < 3; ++i) if (abi::GetPedInVehicleSeat(g->Base(), g->Copy(kId), i) == g->Copy(ped)) return i;
        return -9;
    };
    g->Rules(3);
    g->Car(kId, 20, 0, Kind::Vehicle, 0, Origin::Ambient);
    g->Car(one, 20, 0, Kind::Ped);
    g->Step(2.0);
    Check(g->Copy(kId).IsValid() && g->Copy(one).IsValid() && seat(one) == -9, "seat: whoever is beside a car is not put inside");
    rides(one, kId);
    g->Step(0.3);
    const int soon = seat(one);
    g->Step(0.8);
    Check(soon == -9 && seat(one) == -1, "seat: without the list of seats, whoever goes alone in a car of the traffic drives it");

    Snapshot list;
    Seat behind;
    behind.netId = one;
    behind.seat = 2;
    list.netId = kId; list.epoch = 1; list.sequence = ++sequence; list.pose.x = 20; list.health = 1000; list.hasSeats = true; list.seats = {behind};
    list.sentMs = static_cast<uint16_t>(g->now);
    g->sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(list));
    g->Step(1.5);
    Check(seat(one) == 1, "seat: the list corrects it when it arrives");

    list.sequence = ++sequence;
    list.seats.clear();
    rides(one, 0);
    g->sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(list));
    g->Step(1.0);
    Check(seat(one) == -9, "seat: and whoever gets out is on foot");

    g->Car(two, 20, 0, Kind::Ped);
    g->Step(1.0);
    rides(one, kId);
    rides(two, kId);
    g->Step(2.0);
    Check(seat(one) == -9 && seat(two) == -9, "seat: of two, nobody guesses who drives");

    const uint32_t owned = kId + 3, guest = kId + 4;
    g->Car(owned, 30, 0);
    g->Car(guest, 30, 0, Kind::Ped);
    g->Step(1.0);
    rides(guest, owned);
    g->Step(2.0);
    Check(abi::IsVehicleSeatFree(g->Base(), g->Copy(owned), -1), "seat: nor in the car of a player, that has its own driver");
}

/// The game was loading for a long time, with the session open.
static void TestLongLoad() {
    auto g = std::make_unique<Game>();
    g->Rules();
    Snapshot s;
    s.netId = 0xE0000500u; s.epoch = 1;
    const auto pose = Encode(s);
    for (int i = 0; i < 21000; ++i) g->sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), pose);
    g->Car(kId, 20, 0);
    g->Step(2.0);
    Check(g->Copy(kId).IsValid(), "what appears while the game loads is not lost among the poses");
}

/// On a highway everything is left behind in seconds: what counts is what comes, and it has to be there before this player is.
/// A train and a dog stay in each game: they are not asked for in a cell of ours, nor taken away in one of somebody else.
static void TestTrainsAndAnimals() {
    for (const bool ours : {true, false}) {
        auto g = std::make_unique<Game>();
        detail::Writer rules;
        const uint8_t cells[] = {3, 1, 0xA0, 0x00, 1, 0, 0, 0, static_cast<uint8_t>(ours ? 2 : 0), 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
        for (size_t i = 0; i < (ours ? sizeof(cells) : 9); ++i) rules.U8(cells[i]);
        g->Tell(Msg::Rules, rules);
        const uint64_t train = g->world.Add(true, abi::kFakeTrain, 30, 30, 0), dog = g->world.Add(false, abi::kFakeDog, 12, 12, 0);
        const uint64_t car = g->world.Add(true, kCar, 30, 20, 0), man = g->world.Add(false, abi::kFakePeds[1], 12, 20, 0);
        std::map<uint64_t, int> asked;
        for (int i = 0; i < 1500; ++i) {
            g->Step(0.016);
            for (const auto& out : g->sync.TakeOutgoing()) {
                if (out.tag != static_cast<uint8_t>(Msg::SpawnReq)) continue;
                for (const uint64_t m : {abi::kFakeTrain, abi::kFakeDog, kCar, abi::kFakePeds[1]})
                    for (size_t at = 0; at + 8 <= out.payload.size(); ++at) if (std::memcmp(out.payload.data() + at, &m, 8) == 0) { ++asked[m]; break; }
            }
        }
        if (ours) Check(asked[kCar] > 0 && asked[abi::kFakePeds[1]] > 0 && asked[abi::kFakeTrain] == 0 && asked[abi::kFakeDog] == 0, "a car and a person are shared, a train and a dog are not");
        else Check(g->world.Get(car) == nullptr && g->world.Get(man) == nullptr && g->world.Get(train) != nullptr && g->world.Get(dog) != nullptr, "in the cell of another the car and the person make room, and the train and the dog stay");
    }
}

/// With the tables of the game almost full, the traffic of the others waits and the car of a player does not.
static void TestRoom() {
    room::Room& tables = room::TheRoom();
    tables.Tell(0, {175, 200});
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 20, 0, Kind::Vehicle, 0, Origin::Ambient);
    g->Car(kId + 1, 40, 0, Kind::Vehicle, 0, Origin::Player);
    g->Step(3);
    Check(!g->Copy(kId).IsValid() && g->Copy(kId + 1).IsValid(), "room: a car of the traffic waits, and the one of a player does not");
    tables.Tell(0, {100, 200});
    g->Step(3);
    Check(g->Copy(kId).IsValid(), "room: and it comes when there is room");
    tables.Tell(0, {10, 200});
}

/// A damaged car that nobody moves is of whoever makes it first, before there is time to look at it again.
static void TestTakesItDamaged() {
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Step(0.1);
    VehicleDamage d;
    d.engine = 400; d.body = 600; d.tyres = 2;
    g->Car(kId, 20, 0, Kind::Vehicle, 0, Origin::Player, {}, &d);
    for (int i = 0; i < 300 && !g->Copy(kId).IsValid(); ++i) g->Step(0.016);
    g->Give(kId, 2, "me");
    g->Step(1);
    const abi::Ent* car = g->world.Get(g->Copy(kId).lo);
    Check(car != nullptr && std::fabs(car->engine - 0.4f) < 0.03f && std::fabs(car->body - 0.6f) < 0.03f && car->tyres == 2, "a damaged car that waited alone is damaged for whoever takes it");
}

/// A car that is painted once it is already there, also when nobody drives it and when it has to be made again.
static void TestPaintedLater() {
    using Items = std::vector<uint32_t>;
    const Items red{1, 2, 3}, blue{1, 2, 4, 5};
    detail::Writer w;
    w.U32(0);
    for (const uint32_t v : red) w.U32(v);
    auto g = std::make_unique<Game>();
    g->Rules();
    g->Car(kId, 20, 0, Kind::Vehicle, 0, Origin::Player, w.b);
    g->Step(1);
    const auto car = [&] { return g->world.Get(g->Copy(kId).lo); };
    Check(car() != nullptr && car()->look == red && car()->painted == 1, "paint: the one it came with, once");
    const auto around = g->sync.CrowdAround(g->Base(), g->Frame().pos);
    Check(around.cars == 1 && around.carCopies == 1 && around.peopleCopies == 0, "the car of another counts as a copy, for the log of a fall");
    g->sync.LookOf(kId, blue, 0);
    g->Step(0.5);
    Check(car()->look == blue && car()->painted == 2, "paint: the new one, with the car already there");
    for (int i = 0; i < 20; ++i) { g->sync.LookOf(kId, blue, 0); g->Step(0.2); }
    Check(car()->painted == 2, "paint: told again and again, it is given once");
    g->world.Delete(g->Copy(kId).lo);
    g->Step(3);
    Check(car() != nullptr && car()->look == blue, "paint: and the one that is made again has the last one");
    g->sync.LookOf(kId + 1, blue, 0);
    g->Step(0.5);
    g->Car(kId + 1, 40, 0, Kind::Vehicle, 0, Origin::Player, w.b);
    g->Step(1);
    Check(g->world.Get(g->Copy(kId + 1).lo)->look == blue, "paint: what was told before the car appeared is not lost");
}

/// A vehicle has no parts until the game has made them, a moment after the vehicle. What it is given before is lost, and nobody tells the server
/// that it has the ones of the factory: that is how a car came out of the garage as it was bought, and how the server would forget the others.
static void TestDressedLate() {
    using Items = std::vector<uint32_t>;
    const Items factory{1, 2, 3}, mine{1, 7, 3, 9}, later{1, 7, 3, 9, 11};
    auto g = std::make_unique<Game>();
    g->Rules();
    g->world.kitTakes = 1.4;
    g->world.factory = factory;
    g->sync.LookOf(kId, mine, 0, true);
    g->Car(kId, 20, 0, Kind::Vehicle, 0, Origin::Script);
    const auto car = [&](uint32_t id = kId) { return g->world.Get(g->Copy(id).lo); };
    const auto reads = [&](uint32_t id) { uint32_t out[200]{}; size_t n = 0; abi::ReadVehicleCustomItemsSeh(g->Base(), g->Copy(id), out, 200, n); return Items(out, out + n); };
    for (int i = 0; i < 300 && !g->Copy(kId).IsValid(); ++i) g->Step(0.016);
    g->Give(kId, 2, "me");
    Check(car() != nullptr && g->sync.AsGiven(kId, reads(kId), 0), "parts: a car that is still being made is not told to anybody as it is");
    g->Step(1.6);
    Check(g->sync.AsGiven(kId, factory, 0) || reads(kId) == mine, "parts: and neither is the one of the factory");
    g->Step(4);
    Check(reads(kId) == mine, "parts: it ends up with its own, although it could not take them at first");
    const int times = car()->painted;
    g->Step(20);
    Check(car()->painted == times, "parts: and then it is left alone");
    Check(g->sync.AsGiven(kId, mine, 0), "parts: as it was given there is nothing to tell");
    Check(!g->sync.AsGiven(kId, later, 0) && !g->sync.AsGiven(kId, mine, 0), "parts: what the player changes is told, and from then on everything");

    // One that does not take a part is not asked for ever, and the server does not lose that part because of it.
    g->world.refused = 9;
    g->sync.LookOf(kId + 1, mine, 0, true);
    g->Car(kId + 1, 30, 0, Kind::Vehicle, 0, Origin::Script);
    g->Step(30);
    const int tried = car(kId + 1)->painted;
    g->Step(30);
    Check(reads(kId + 1) == Items({1, 7, 3}) && tried > 1 && tried < 12 && car(kId + 1)->painted == tried, ("parts: one that does not go on is tried some times: " + std::to_string(tried)).c_str());
    Check(g->sync.AsGiven(kId + 1, {1, 7, 3}, 0), "parts: and the server keeps what it had");

    // A script paints a car that this player is driving.
    g->world.refused = 0;
    g->sync.LookOf(kId, factory, 0);
    g->Step(1);
    Check(reads(kId) == mine, "parts: the one that this player moves is as they say");
    g->sync.LookOf(kId, later, 0, true);
    g->Step(3);
    Check(reads(kId) == later, "parts: unless the server says it");
}

/// What is written as the body of a vehicle is read back as 0.2 and 0.8 of it, and every write costs memory.
static void TestHealthOfCars() {
    abi::World world{9};
    const uintptr_t base = reinterpret_cast<uintptr_t>(&world);
    const uint64_t id = world.Add(true, kCar, 0, 0, 0);
    abi::Ent& car = *world.Get(id);
    bool same = true;
    for (const float v : {900.0f, 500.0f, 310.0f, 1000.0f}) { carhealth::SetBody(base, H(id), v); same = same && std::fabs(carhealth::Body(base, H(id)) - v) < 1; }
    Check(same && car.records == 4, "health: the body reads what was asked for");
    carhealth::SetBody(base, H(id), 1000);
    carhealth::SetEngine(base, H(id), 1000);
    Check(car.records == 4, "health: what is already there is not written");
    carhealth::SetBody(base, H(id), 0);
    const int before = car.records;
    for (int i = 0; i < 10; ++i) { abi::ClockAhead() += 3000; carhealth::SetBody(base, H(id), 0); }
    Check(std::fabs(carhealth::Body(base, H(id)) - 200) < 1 && car.records == before, "health: a body with nothing left reads 200, and is left alone");
    car.deaf = true;
    for (int i = 0; i < 60 * 60 * 30; ++i) { abi::ClockAhead() += 33; carhealth::SetBody(base, H(id), i % 2 ? 1000.0f : 700.0f); }
    Check(car.records > before && car.records <= carhealth::Writes::kMost, "health: a vehicle that does not mend, asked for an hour, stops being written");
    const uint64_t other = world.Add(true, kCar, 9, 0, 0);
    carhealth::SetEngine(base, H(other), 400);
    Check(std::fabs(carhealth::Engine(base, H(other)) - 400) < 1, "health: and the others go on");
    Check(!carhealth::NothingLeft(base, H(other)), "health: a vehicle that runs badly is not one that blows up");
    carhealth::SetEngine(base, H(other), 3);
    carhealth::TakeAll(base, H(other));
    Check(carhealth::NothingLeft(base, H(other)), "health: with nothing left its owner knows that it has to blow up, although the body reads 200");
    car.deaf = false;
    carhealth::TakeAll(base, H(id));
    Check(carhealth::NothingLeft(base, H(id)), "health: also the one that was being left alone");
}

static void TestTrafficAtSpeed() {
    constexpr float kFast = 55;  // 200 km/h
    // This player at the wheel, going along the x axis. Straight on: the game of the test has no road.
    const auto race = [&](Game& g, float speed) {
        g.Rules(3);
        const uint64_t own = g.world.Add(true, abi::kFakeCars[1], 0, 0, 0);
        g.world.Sit(g.world.player, own, -1);
        g.world.Get(own)->vx = speed;
        g.Step(0.1);
        return own;
    };
    const auto hold = [&](Game& g, uint64_t own, float speed, double seconds) {
        for (double t = 0; t < seconds; t += 0.016) { g.world.Get(own)->vx = speed; g.Step(0.016); }
    };

    Check(NearSoon(100, 0, -55, 0) < 1 && NearSoon(-60, 0, -55, 0) > 165 && std::fabs(NearSoon(100, 0, 1, 1) - 100) < 0.01 && std::fabs(NearSoon(200, 10, -55, 0) - 90.5) < 1,
        "at speed: what comes is near, what was left behind is far");

    auto order = std::make_unique<Game>();
    const uint64_t mine = race(*order, kFast);
    const float x = order->world.Get(mine)->x;
    order->Car(kId, x - 40, 3, Kind::Vehicle, 0, Origin::Ambient);
    order->Car(kId + 1, x + 150, 3, Kind::Vehicle, 0, Origin::Ambient);
    bool ahead = false, behind = false;
    for (int i = 0; i < 100 && !ahead && !behind; ++i) { hold(*order, mine, kFast, 0.016); ahead = order->Copy(kId + 1).IsValid(); behind = order->Copy(kId).IsValid(); }
    Check(ahead && !behind, "at speed: a copy 150 m ahead is made before one 40 m behind");

    auto many = std::make_unique<Game>();
    many->Rules(3);
    many->Step(0.1);
    for (uint32_t i = 0; i < 24; ++i) many->Car(kId + i, 20.0 + 15.0 * i, 0, Kind::Vehicle, 0, Origin::Ambient);
    double took = 0;
    const auto missing = [&] { int n = 0; for (uint32_t i = 0; i < 24; ++i) n += many->Copy(kId + i).IsValid() ? 0 : 1; return n; };
    while (took < 10 && missing() > 0) { many->Step(0.05); took += 0.05; }
    std::printf("     24 copies in %.2f s\n", took);
    Check(took < 1.3 && many->Cars() == 24, "at speed: several copies are made at the same time, and none twice");

    // The server has no room. What comes is asked for again at once: in three seconds it would be behind.
    const auto again = [&](float speed) {
        auto g = std::make_unique<Game>();
        const uint64_t own = race(*g, speed);
        detail::Writer rules;
        const uint8_t head[] = {3, 1, 0xA0, 0x00, 1, 0, 0, 0, 4, 0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0};
        for (const uint8_t b : head) rules.U8(b);
        g->Tell(Msg::Rules, rules);
        g->world.Add(true, kCar, g->world.Get(own)->x + 170, 3, 0);
        double asked[2] = {-1, -1}, t = 0;
        for (int n = 0; t < 5 && n < 2; t += 0.016) {
            hold(*g, own, speed, 0.016);
            for (const auto& out : g->sync.TakeOutgoing()) {
                // The car of this player is asked for too, as one of a player.
                if (n >= 2 || out.tag != static_cast<uint8_t>(Msg::SpawnReq) || out.payload.size() < 6 || out.payload[5] != static_cast<uint8_t>(Origin::Ambient)) continue;
                asked[n++] = t;
                detail::Writer w;
                for (int i = 0; i < 4; ++i) w.U8(out.payload[static_cast<size_t>(i)]);
                w.U32(0u); w.U32(1); w.U8(static_cast<uint8_t>(Permit::Quota)); w.U8(1); w.U8(1); w.U8(0);
                g->Tell(Msg::SpawnPermit, w);
            }
        }
        return asked[1] < 0 ? 99.0 : asked[1] - asked[0];
    };
    const double fast = again(kFast), slow = again(3);
    std::printf("     refused, asked again after %.2f s at 200 km/h and %.2f s at 10 km/h\n", fast, slow);
    Check(fast < 1.3 && slow > 2.9, "at speed: what had no room and comes this way is asked for again at once");

    // A car is not much without somebody at the wheel. With a lot of traffic at once both are asked for at the same pace.
    auto full = std::make_unique<Game>();
    full->Rules(3);
    detail::Writer mineToo;
    const uint8_t cells[] = {3, 1, 0xA0, 0x00, 1, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, 0};
    for (const uint8_t b : cells) mineToo.U8(b);
    full->Tell(Msg::Rules, mineToo);
    for (int i = 0; i < 36; ++i) {
        const float at = 6.0f + 4.0f * static_cast<float>(i);
        full->world.Sit(full->world.Add(false, abi::kFakePeds[0], at, 20, 0), full->world.Add(true, kCar, at, 20, 0), -1);
    }
    int cars = 0, drivers = 0;
    double all = 0;
    for (uint32_t given = 0; all < 6 && drivers < 36; all += 0.016) {
        full->Step(0.016);
        for (const auto& out : full->sync.TakeOutgoing()) {
            if (out.tag != static_cast<uint8_t>(Msg::SpawnReq) || out.payload.size() < 6) continue;
            ++(out.payload[4] == static_cast<uint8_t>(Kind::Vehicle) ? cars : drivers);
            detail::Writer w;
            for (int i = 0; i < 4; ++i) w.U8(out.payload[static_cast<size_t>(i)]);
            w.U32(kId + 100 + given++); w.U32(1); w.U8(static_cast<uint8_t>(Permit::Granted)); w.U8(1); w.U8(2); w.U8(0);
            full->Tell(Msg::SpawnPermit, w);
        }
    }
    std::printf("     %d cars and %d drivers in %.2f s\n", cars, drivers, all);
    Check(cars == 36 && drivers == 36 && all < 1.7, "a street full of cars: each one with its driver, soon");
}

/// In the sixth game the plugin stopped at 72 cars by itself: /trafficlimit did nothing, and 35 cars nearby were seen by one player only.
static void TestTheServerDecidesHowMany() {
    constexpr int kThere = 100, kRoom = 90;
    auto g = std::make_unique<Game>();
    g->Rules(3);
    detail::Writer rules;
    const uint8_t cells[] = {3, 1, 0xA0, 0x00, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    for (const uint8_t b : cells) rules.U8(b);
    g->Tell(Msg::Rules, rules);
    std::vector<uint64_t> cars;
    for (int i = 0; i < kThere; ++i) cars.push_back(g->world.Add(true, kCar, 8.0f + 14.0f * static_cast<float>(i % 10), 70.0f - 14.0f * static_cast<float>(i / 10), 0));
    int given = 0, refused = 0, room = kRoom;
    const auto run = [&](double seconds) {
        for (double t = 0; t < seconds; t += 0.016) {
            g->Step(0.016);
            for (const auto& out : g->sync.TakeOutgoing()) {
                if (out.tag != static_cast<uint8_t>(Msg::SpawnReq) || out.payload.size() < 6) continue;
                const bool yes = given < room;
                ++(yes ? given : refused);
                detail::Writer w;
                for (int i = 0; i < 4; ++i) w.U8(out.payload[static_cast<size_t>(i)]);
                w.U32(yes ? kId + 200 + static_cast<uint32_t>(given) : 0u); w.U32(1); w.U8(static_cast<uint8_t>(yes ? Permit::Granted : Permit::Quota)); w.U8(1); w.U8(yes ? 2 : 1); w.U8(0);
                g->Tell(Msg::SpawnPermit, w);
            }
        }
    };
    run(5);
    Check(given == kRoom && refused >= kThere - kRoom, "the server decides how many cars are shared, and is asked for all of them");
    const float less = g->sync.ShareOfCars();
    Check(less < 0.95f && less >= 0.35f && g->sync.ShareOfPeds() == 1.0f, "while some have no room, the game is asked for fewer cars, and for as many people as always");
    room = kThere;
    run(60);
    Check(given == kThere - static_cast<int>(std::count_if(cars.begin(), cars.end(), [&](uint64_t c) { return g->world.Get(c) == nullptr; })) && g->sync.ShareOfCars() == 1.0f,
        "and for all of them again when there is room");

    Crowd c;
    uint64_t now = 1000;
    for (int i = 0; i < 100; ++i) c.Step(50, now += 1000);
    const double least = c.Share();
    for (int i = 0; i < 10; ++i) c.Step(2, now += 1000);
    Check(std::fabs(least - Crowd::kLeast) < 1e-9 && c.Share() == least, "never fewer than a third, and one or two without room change nothing");
}

/// Of the traffic that somebody else sees, what goes fast is told twice as often.
static void TestPaceOfPoses() {
    const auto poses = [](float speed, bool company) {
        auto g = std::make_unique<Game>();
        detail::Writer rules;
        const uint8_t head[] = {3, static_cast<uint8_t>(company ? 1 : 0), 0xA0, 0x00, 1, 0, 0, 0, 1, 0, 0, 0, 0};
        for (const uint8_t b : head) rules.U8(b);
        g->Tell(Msg::Rules, rules);
        g->Car(kId, 30, 20, Kind::Vehicle, 0, Origin::Ambient);
        g->Step(1);
        g->Give(kId, 2, "me");
        g->Step(0.5);
        const uint64_t own = g->Copy(kId).lo;
        g->sync.TakeOutgoing();
        int n = 0;
        for (int i = 0; i < 125; ++i) {
            g->world.Get(own)->vx = i % 40 < 20 ? speed : -speed;
            g->Step(0.016);
            for (const auto& out : g->sync.TakeOutgoing()) n += out.tag == static_cast<uint8_t>(Msg::Snapshot) ? 1 : 0;
        }
        return n / 2;
    };
    const int fast = poses(20, true), slow = poses(4, true), alone = poses(20, false);
    std::printf("     poses per second: %d fast, %d slow, %d with nobody around\n", fast, slow, alone);
    Check(fast >= 14 && slow <= 11 && alone <= 11, "poses: fast traffic is told twice as often, if there is somebody to see it");
}

/// Two pedestrians of the same model are told apart by their clothes, and each game chooses them on its own.
static void TestSameClothes() {
    PedLook wears;
    wears.assets.push_back(abi::OutfitAsset{{4242u, 7u, 0xFF000004u}});
    for (uint64_t p = 1; p <= 4; ++p) wears.pieces.push_back(42420 + p);
    const Bytes look = Encode(wears);
    PedLook back;
    Check(look.size() % 8 != 0 && Decode(look, back) && back.pieces == wears.pieces && back.assets.size() == 1 && back.assets[0] == wears.assets[0], "clothes: they go and come back whole");
    Check(!Decode(Bytes{1, 2, 3}, back) && !Decode(Bytes{0, 0, 9, kLookMark}, back) && Decode({}, back) && back.Empty(), "clothes: what is not understood is left alone");

    constexpr uint32_t kDriver = kId + 1, kWalker = kId + 2;
    const auto wornBy = [](Game& g, uint32_t id) { const auto h = g.Copy(id); const abi::Ent* e = h.IsValid() ? g.world.Get(h.lo) : nullptr; return e == nullptr ? 0u : e->pieces != 0 ? 1u : e->outfit; };
    Game g;
    g.Rules(3);
    g.Car(kId, 30, 0, Kind::Vehicle, kDriver, Origin::Ambient);
    g.Car(kDriver, 30, 0, Kind::Ped, 0, Origin::Ambient, look);
    g.Car(kWalker, 20, 5, Kind::Ped, 0, Origin::Ambient, look);
    g.Step(4);
    Check(g.world.Get(g.Copy(kDriver).lo)->in == g.Copy(kId).lo && wornBy(g, kDriver) == 4242u, "clothes: a driver wears those of its original");
    Check(wornBy(g, kWalker) == 4242u, "clothes: and somebody on foot too, whole and not by pieces");

    Game old;
    old.world.noOutfits = true;
    old.Rules(3);
    old.Car(kWalker, 20, 5, Kind::Ped, 0, Origin::Ambient, look);
    old.Step(4);
    Check(wornBy(old, kWalker) == 1u, "clothes: if the game does not take the whole outfit, by pieces");

    // The game was still dressing it when it was registered.
    Snapshot s;
    s.netId = kWalker; s.epoch = 1; s.sequence = 50; s.pose.x = 20; s.pose.y = 5; s.health = 200;
    s.hasMetadata = true;
    wears.assets[0].w[0] = 777u;
    s.metadata = Encode(wears);
    g.sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(s));
    g.Step(4);
    Check(wornBy(g, kWalker) == 777u, "clothes: its owner tells later that it wears something else");
}

/// Everything that appears or goes away leaves a line with when, how far and why: without that, two games cannot be compared.
static void TestLogOfTheWorld() {
    trace::WorldLog log;
    std::vector<std::string> lines;
    log.Keep(&lines);
    const auto has = [&](std::initializer_list<const char*> parts) {
        return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) {
            return std::all_of(parts.begin(), parts.end(), [&](const char* p) { return l.find(p) != std::string::npos; });
        });
    };
    trace::ServerClock::Global().Forget();
    trace::ServerClock::Global().Heard(1800000000000ULL, 10.0);

    Game g;
    g.sync.SetLog(&log);
    g.Rules(3);
    const uint64_t made = g.world.Add(true, kCar, 30, 0, 0);
    g.Step(1);
    Check(has({"\"t\":18000000", "\"tag\":\"car\"", "\"ev\":\"game+\"", "\"d\":30.0"}), "log: what the game makes, with the time of the server and the distance");
    g.world.ents.erase(made);
    g.Step(1);
    Check(has({"\"ev\":\"game-\"", "\"d\":30.0", "\"age\":"}), "log: what the game removes on its own");

    g.Car(kId, 80, 0, Kind::Vehicle, 0, Origin::Ambient);
    g.Step(2.2);
    Check(has({"\"ev\":\"heard\"", "\"net\":\"0xE0000001\"", "\"d\":80.0", "\"own\":\"other\""}) && has({"\"ev\":\"made\"", "\"net\":\"0xE0000001\"", "\"ms\":", "\"task\":"}),
        "log: the copy, when the server asked for it and when it was made");
    trace::ServerClock::Global().Heard(1800000005000ULL, 5.0);  // the clock of this test does not move the one of the server
    g.Step(0.05);
    Check(has({"\"ev\":\"view\"", "\"cars\":[[1,0,80.0,0.0,"}), "log: once per second, all there is");
    g.Give(kId, 2, "third");
    g.Step(0.1);
    Check(has({"\"ev\":\"owner\"", "\"before\":\"other\"", "\"own\":\"third\"", "\"why\":\"owner silent\""}) || has({"\"ev\":\"owner\"", "\"before\":\"other\"", "\"own\":\"third\""}), "log: who has it now, and why");
    g.Despawn(kId);
    g.Step(0.5);
    Check(has({"\"ev\":\"despawn\"", "\"why\":\"out of scope\"", "\"here\":1"}) && has({"\"ev\":\"deleted\"", "\"why\":\"out of scope\"", "\"net\":\"0xE0000001\""}),
        "log: why the server took it away, and when it really went");
    trace::ServerClock::Global().Forget();
}

/// Somebody arrives where there are many cars. They are made all the same, and no frame is the one that pays for several.
static abi::World* g_busy = nullptr;
static void TestManyAtOnce() {
    share::FrameShare& share = share::TheShare();
    double worst[2]{}, last[2]{};
    detail::Writer look;
    for (const uint32_t v : {0u, 1u, 2u, 3u}) look.U32(v);
    for (const bool on : {false, true}) {
        auto g = std::make_unique<Game>();
        g_busy = &g->world;
        share.On(on);
        share.SetClock([] { return g_busy->workMs; });
        g->world.models[kCar] = 0;
        g->Rules(2);
        for (uint32_t i = 0; i < 40; ++i) g->Car(kId + i, 20.0 + 6 * (i % 8), 6.0 * (i / 8), Kind::Vehicle, 0, Origin::Player, look.b);
        int there = 0;
        for (int frame = 0; frame < 900; ++frame) {
            abi::ClockAhead() += 16;
            g->now = EntitySync::Clock();
            g->world.Step(0.016);
            const double before = g->world.workMs;
            share.Frame(g->now);
            share.In();
            std::vector<std::string> logs;
            g->sync.Create(g->Base(), 1);
            g->sync.Fast(g->Frame());
            if (frame % 2 == 0) g->sync.Slow(g->Frame(), false, {}, logs);
            // In the same moment all of them get another colour.
            if (frame == 600) { for (uint32_t i = 0; i < 40; ++i) g->sync.LookOf(kId + i, {7, 8}, 0); }
            share.Out();
            worst[on] = (std::max)(worst[on], g->world.workMs - before);
            int now = 0;
            for (uint32_t i = 0; i < 40; ++i) now += g->Copy(kId + i).IsValid() ? 1 : 0;
            if (now > there) { there = now; last[on] = frame * 0.016; }
        }
        int right = 0;
        for (uint32_t i = 0; i < 40; ++i) if (const abi::Ent* e = g->world.Get(g->Copy(kId + i).lo)) right += e->look == std::vector<uint32_t>{7, 8} ? 1 : 0;
        Check(there == 40 && right == 40, on ? "share: all of them are there, with their last paint" : "share: off, all of them are there too");
    }
    share.On(true);
    share.SetClock([] { return 0.0; });
    std::printf("     the longest frame: %.1f ms without it and %.1f ms with it; the last car at %.1f s and %.1f s\n", worst[0], worst[1], last[0], last[1]);
    Check(worst[1] < share::FrameShare::kOursMs + 3.5 && worst[1] < worst[0] / 2, "share: no frame pays for more than one of them");
    Check(last[1] < last[0] + 1.5, "share: and they do not take much longer to be there");
}

static void TestProgramsWithoutTasks() {
    share::WithoutTasks memo;
    Check(!memo.Known(0x1000, 5, 1000), "tasks: a program that was never looked at is looked at");
    memo.Remember(0x1000, 5, 1000);
    for (uintptr_t i = 1; i < 10; ++i) memo.Remember(0x1000 + i, 5, 1000 + i);
    Check(memo.Known(0x1000, 5, 20000) && memo.Known(0x1009, 5, 20000), "tasks: the ones without them are not read again and again");
    Check(!memo.Known(0x1000, 6, 20000), "tasks: one that has loaded more types is");
    Check(!memo.Known(0x1000, 5, 1000 + share::WithoutTasks::kForgetMs), "tasks: and all of them from time to time");
    for (uintptr_t i = 0; i < 40; ++i) memo.Remember(0x2000 + i, 5, 30000 + i);
    Check(memo.Known(0x2000 + 39, 5, 31000) && !memo.Known(0x2000, 5, 31000), "tasks: with more than fit, the oldest is forgotten");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    TestLateCar();
    TestParkedTwinStays();
    TestSlotUsedAgain();
    TestOwnBumps();
    TestBreaksAgain();
    TestGrace();
    TestLampsOfAPlayersCar();
    TestGetInWhileReplaced();
    TestLeavingTheServer();
    TestGetInWhileItYields();
    TestFarCopyIsCarried();
    TestFarPedestrian();
    TestFleeingPedestrian();
    TestAdoptedCopyGoesAway();
    TestLateCarThatNobodyWants();
    TestWheelOfAnother();
    TestTakenByForce();
    TestCrash();
    TestBumpWithAPlayer();
    TestPedals();
    TestTurns();
    TestCraft();
    TestCopyMindsWhatIsThere();
    TestTrafficIsNotTakenForNothing();
    TestOldDamageIsNotAHit();
    TestHitWhileTheOwnerTellsDamage();
    TestOneHitOneClaim();
    TestGlass();
    TestTakesItDamaged();
    TestInheritedTrafficGoesOn();
    TestGettingIntoRefusedTraffic();
    TestTheServerDecidesHowMany();
    TestGettingIntoOneThatLeaves();
    TestInheritedOnFootAfterACar();
    TestACharacterOfAResourceStays();
    TestDriverWhoseSeatWasLost();
    TestLongLoad();
    TestTrafficAtSpeed();
    TestTrainsAndAnimals();
    TestRoom();
    TestPaintedLater();
    TestDressedLate();
    TestManyAtOnce();
    TestProgramsWithoutTasks();
    TestHealthOfCars();
    TestPaceOfPoses();
    TestSameClothes();
    TestLogOfTheWorld();
    std::printf(g_failed == 0 ? "selfcheck_world: OK\n" : "selfcheck_world: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
