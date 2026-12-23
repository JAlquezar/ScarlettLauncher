// SPDX-License-Identifier: Apache-2.0
// Development tool: EntitySync over the invented world of fake_game.h, one situation at a time and without a network.
// Build and run: selfcheck.ps1
#define SCARLETT_FAKE_GAME
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "EntitySync.h"

#include <cstdio>
#include <memory>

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
    void Drive(uint32_t id, double& x, double seconds) {
        for (double t = 0; t < seconds; t += 0.05) {
            Snapshot s;
            x += 10 * 0.05;
            s.netId = id; s.epoch = 1; s.sequence = ++sequence; s.pose.x = x; s.pose.vx = 10; s.health = 1000;
            s.sentMs = static_cast<uint16_t>(now);
            sync.OnMessage(static_cast<uint8_t>(Msg::Snapshot), Encode(s));
            Step(0.05);
        }
    }
    void Tell(Msg tag, detail::Writer& w) { sync.OnMessage(static_cast<uint8_t>(tag), w.b); }
    void Rules() {
        detail::Writer w;
        const uint8_t vehiclesOnly[] = {0x01, 0x00, 0xA0, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};
        for (const uint8_t b : vehiclesOnly) w.U8(b);
        Tell(Msg::Rules, w);
    }
    void Car(uint32_t id, double x, double y) {
        detail::Writer w;
        w.U32(id); w.I32(0); w.U8(1); w.U8(1); w.U8(2); w.U8(0);
        w.U64(kCar);
        w.Peer("other");
        w.U32(1);
        Pose p;
        p.x = x;
        p.y = y;
        w.PoseBlock(p);
        w.I32(1000); w.U32(1); w.U32(0); w.I16(0); w.I16(0); w.U32(0); w.U8(0); w.U16(0);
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
    for (int i = 0; i < 12; ++i) { car->engine -= 150; car->body -= 150; g->Step(0.4); }
    Check(car->engine > 800 && car->body > 800 && g->Copy(kId) == first, "bumps that only happen here do not wreck a copy");
    car->hurtBy = g->world.player;
    car->engine -= 150;
    g->Step(0.4);
    Check(car->engine < 900, "our own hits still count");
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

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    TestLateCar();
    TestParkedTwinStays();
    TestSlotUsedAgain();
    TestOwnBumps();
    TestGrace();
    TestGetInWhileReplaced();
    TestFarCopyIsCarried();
    std::printf(g_failed == 0 ? "selfcheck_world: OK\n" : "selfcheck_world: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
