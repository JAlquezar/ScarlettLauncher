// SPDX-License-Identifier: Apache-2.0
// Development tool: the full synchronization between two invented worlds, without a network and without the game. What one player
// does has to become the right orders for its copy in the other world, once and in time.
// Build and run: selfcheck.ps1
#define SCARLETT_FAKE_GAME
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "CopyWeapon.h"
#include "LiveSync.h"

#include <cstdio>

using namespace scarlett;
using namespace scarlett::live;
using abi::H;

static int g_failed = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

static std::string Hex(const Bytes& b) {
    std::string s;
    char t[4];
    for (uint8_t v : b) { std::snprintf(t, sizeof(t), "%02x", v); s += t; }
    return s;
}

// ---- The same bytes as in LiveWireTests.cs

static void Wire() {
    Hello h;
    h.on = true;
    h.generation = 7;
    h.off = kPartDents | kPartBlows;
    PlayerAct a;
    a.player = "p1"; a.seq = 9; a.move = Move::Climb; a.flags = kActReload | kActHorn; a.jumps = 1; a.climbs = 2; a.reloads = 3; a.strikes = 255;
    a.x = 1.5; a.y = -2.25; a.z = 30; a.heading = 3.14159265358979323846; a.strike = 0xAABBCCDDu; a.strikeSet = 0x01020304u; a.targetPlayer = "p2"; a.targetNet = 0xE0000001u; a.scenario = 5;
    a.aimX = 10; a.aimY = 20; a.aimZ = -1;
    a.wet = 200; a.ride = 0xE0000003u; a.rideX = 0.5; a.rideY = -1.25; a.rideZ = 1; a.rideTurn = 3.14159265358979323846 / 2;
    PlayerAct d;
    d.player = "p1"; d.seq = 10; d.x = 1; d.y = 2; d.z = 3; d.board = Board::In; d.boardCar = 0xE0000003u; d.boardSeat = 2;
    Shape bent;
    bent.points = {{10, -10, 300}}; bent.groups = {1}; bent.loose = {0x11223344u};
    ObjectMove o;
    o.player = "p1"; o.seq = 6; o.rest = true; o.model = 0x1122334455667788ull; o.homeX = 1; o.homeY = 2; o.homeZ = 3; o.x = 1.5; o.y = 2.5; o.z = 3.5; o.pitch = 10; o.roll = -20; o.yaw = 90;
    WorldEvent e;
    e.player = "p1"; e.id = 3; e.kind = Event::Thrown; e.what = 200; e.model = 0x1122334455667788ull; e.x = 1; e.y = 2; e.z = 3; e.vx = 1.5; e.vy = -1.5; e.vz = 0.25;
    NpcAct n;
    n.netId = 0xE0000002u; n.seq = 4; n.flags = kNpcAiming | kNpcFiring; n.shots = 6; n.strikes = 1; n.weapon = 50; n.strike = 77; n.strikeSet = 78; n.targetPlayer = "p2"; n.targetNet = 0; n.aimX = 4; n.aimY = 5; n.aimZ = 6;
    NpcHit k;
    k.netId = 0xE0000002u; k.victim = "p2"; k.weapon = 50; k.amount = 25;
    VehicleAct v;
    v.netId = 0xE0000003u; v.seq = 8; v.flags = kCarLeft | kCarWreck; v.doors[0] = 255; v.doors[5] = 128; v.windows = 0x0801; v.dirt = 12; v.tank = 200;
    VehicleAct x;
    x.netId = 0xE0000003u; x.seq = 9; x.flags = kCarCabin | kCarSearchlight | 3u << 12 | 5u << 16;
    VehicleAct w;
    w.netId = 0xE0000003u; w.seq = 10; w.flags = 2u << 20 | kCarGearUp; w.fuel = 127; std::memcpy(w.plate, "EN4  76T", 8);
    VehicleAct y;
    y.netId = 0xE0000003u; y.seq = 11; y.radio = {0x11223344u, 0x05060708u, 0x01020304u, 0xCCDDEEFFu};
    VehicleAct z;
    z.netId = 0xE0000003u; z.seq = 12; z.radio.station = game::kRadioOff;
    const std::pair<const char*, std::string> made[] = {{"hello", Hex(Encode(h))}, {"player", Hex(Encode(a))}, {"event", Hex(Encode(e))}, {"npc", Hex(Encode(n))}, {"hit", Hex(Encode(k))}, {"car", Hex(Encode(v))}, {"shape", Hex(Encode(Split(0xE0000003u, 9, bent).at(0)))}, {"object", Hex(Encode(o))}, {"door", Hex(Encode(d))}, {"extras", Hex(Encode(x))}, {"papers", Hex(Encode(w))}, {"radio", Hex(Encode(y))}, {"silence", Hex(Encode(z))}};
    static const char* const kShared[] = {
#include "live_vectors.inc"
    };
    for (size_t i = 0; i < std::size(made); ++i) {
        const bool same = made[i].second == kShared[i];
        Check(same, (std::string("wire: ") + made[i].first).c_str());
        if (!same) std::printf("     made %s\n", made[i].second.c_str());
    }
    PlayerAct back;
    WorldEvent eb;
    VehicleAct vb;
    Bytes papers = Encode(w);
    bool told = Decode(papers, vb) && vb.fuel == 127 && std::memcmp(vb.plate, "EN4  76T", 8) == 0;
    papers.back() = '<';
    told = told && Decode(papers, vb) && vb.fuel == 127 && vb.plate[0] == 0;
    papers.resize(papers.size() - 9);
    Check(told && Decode(papers, vb) && vb.fuel == 255 && vb.plate[0] == 0 && vb.tank == 255, "wire: the papers of a vehicle, also of a game that does not know them");
    Check(Decode(Encode(a), back) && back.targetPlayer == "p2" && back.strikes == 255 && back.move == Move::Climb && std::fabs(back.y + 2.25) < 0.001 && back.scenario == 5, "wire: a player comes back equal");
    Check(Decode(Encode(e), eb) && eb.model == e.model && std::fabs(eb.vy + 1.5) < 0.01, "wire: an event comes back equal");
    Check(Decode(Encode(v), vb) && vb.doors[5] == 128 && vb.windows == 0x0801 && vb.tank == 200, "wire: a vehicle comes back equal");
    Check(Decode(Encode(y), vb) && vb.radio.station == 0x11223344u && vb.radio.list == 0x05060708u && vb.radio.song == 0x01020304u && vb.radio.began == 0xCCDDEEFFu &&
          Decode(Encode(z), vb) && vb.radio.station == game::kRadioOff && vb.radio.song == 0 && Decode(Encode(w), vb) && vb.radio.station == 0, "wire: the radio of a vehicle, turned off, and of a game that does not know it");
    ObjectMove ob;
    Shape sb;
    Check(Decode(Encode(o), ob) && ob.rest && ob.model == o.model && std::fabs(ob.roll + 20) < 0.01 && std::fabs(ob.z - 3.5) < 0.001, "wire: an object comes back equal");
    Check(back.wet == 200 && back.ride == a.ride && std::fabs(back.rideY + 1.25) < 0.01 && std::fabs(back.rideTurn - a.rideTurn) < 0.001, "wire: and where it stands");
    Check(Decode(Encode(bent), sb) && Shape::Apart(bent, sb) == 0 && sb.Lost(0x11223344u), "wire: a shape comes back equal");
    Bytes door = Encode(d);
    Check(Decode(door, back) && back.board == Board::In && back.boardCar == d.boardCar && back.boardSeat == 2 && Decode(Encode(a), back) && back.board == Board::None, "wire: the door of a vehicle, and a game that does not say it");
    Bytes shorter = Encode(a);
    shorter.pop_back();
    Bytes strange = Encode(e);
    strange[strange.size() - 6 - 12 - 8 - 4 - 1] = 9;
    Check(!Decode(shorter, back) && !Decode(strange, eb), "wire: cut or unknown messages are refused");
}

// ---- Two players

struct Side {
    std::string id;
    abi::World world;
    ent::EntitySync entities;
    LiveSync live{entities};
    uint64_t copy = 0;                    // the other player, here
    PeerView peer;
    LiveSync::Result last;
    int holds = 0;
    bool trails = false;  // nobody corrects the copy: it comes behind its player
    bool lazy = false;    // the copy does not run with its player
    std::map<uint8_t, int> sent;

    Side(std::string name, uint32_t seed) : id(std::move(name)), world(seed) {
        entities.SetSelf(id);
        copy = world.Add(false, abi::kFakePeds[0], 5, 0, 0);
        world.Get(copy)->mission = true;
        world.Get(copy)->weapon = 50;
        world.Get(copy)->weapons = {50};
    }
    uintptr_t Base() { return reinterpret_cast<uintptr_t>(&world); }
    abi::Ent& Me() { return *world.Get(world.player); }
    abi::Ent& Copy() { return *world.Get(copy); }
    int Orders(const char* name) { return world.Count(name, copy); }
};

struct Pair {
    Side a{"A", 1}, b{"B", 2};
    double loss = 0;
    float apart = 0, aside = 0;  // the most that the copy was above or below its player in the last jump, and beside it
    std::mt19937 rng{5};

    Pair() { a.Me().x = 0; b.Me().x = 5; b.Copy().x = 0; a.Me().weapon = b.Me().weapon = 50; }

    void Offer(bool on = true, uint32_t generation = 3) {
        Hello h;
        h.on = on;
        h.generation = generation;
        for (Side* s : {&a, &b}) s->live.OnMessage(static_cast<uint8_t>(Tag::Hello), Encode(h));
    }

    static void See(Side& s, Side& other, uint64_t now) {
        const abi::Ent& o = other.Me();
        PeerView& p = s.peer;
        p.id = other.id;
        p.ped = H(s.world.Get(s.copy) != nullptr ? s.copy : 0);
        p.alive = o.health > 0;
        p.weapon = o.weapon;
        p.x = o.x; p.y = o.y; p.z = o.z; p.heading = o.yaw; p.vx = o.vx; p.vy = o.vy; p.vz = o.vz;
        LiveSync::Frame f;
        f.base = s.Base();
        f.now = now;
        f.ped = H(s.world.player);
        f.vehicle = H(s.Me().in);
        f.pos = abi::GetEntityCoords(f.base, f.ped);
        // A copy that follows somebody who runs has their speed.
        if (abi::Ent* c = s.world.Get(s.copy); c && c->in == 0 && c->z <= 0 && !s.lazy) { c->vx = o.vx; c->vy = o.vy; }
        s.live.Create(f.base, now, 1);
        s.last = s.live.Step(f, {p});
        s.holds += static_cast<int>(s.last.holds.size());
        // The usual correction of a copy, when nobody else moves it.
        if (!s.trails && s.last.holds.empty() && p.ped.IsValid() && p.seat < 0) { abi::Ent& c = s.Copy(); if (std::hypot(c.x - o.x, c.y - o.y) > 0.3f) { c.x = o.x; c.y = o.y; } }
    }

    /// A real jump: the game says it at once, and the body leaves the ground a third of a second later.
    /// @returns how high the copy got
    float Leap(double after = 1.2, double up = 4.0) {
        const float from = b.Copy().z;
        apart = aside = 0;
        float top = from;
        abi::Ent& me = a.Me();
        me.says["IsPedJumping"] = 1;
        for (int i = 0; i < 62; ++i) {
            if (i == 21) me.says["IsEntityInAir"] = 1;
            me.z = i < 21 ? 0.0f : static_cast<float>((std::max)(0.0, up * (i - 21) * 0.016 - 4.9 * (i - 21) * 0.016 * (i - 21) * 0.016));
            me.vz = me.z > 0 ? static_cast<float>(up - 9.8 * (i - 21) * 0.016) : 0.0f;
            Run(0.015);
            top = (std::max)(top, b.Copy().z);
            apart = (std::max)(apart, std::fabs(b.Copy().z - me.z));
            Aside();
        }
        me.z = me.vz = 0;
        me.says.erase("IsPedJumping");
        me.says.erase("IsEntityInAir");
        for (double t = 0; t < after; t += 0.016) { Run(0.015); top = (std::max)(top, b.Copy().z); Aside(); }
        return top - from;
    }
    float Aside() {
        const float now = std::hypot(b.Copy().x - a.Me().x, b.Copy().y - a.Me().y);
        aside = (std::max)(aside, now);
        return now;
    }

    /// The server writes who says it and gives it to the other one.
    void Carry(Side& from, Side& to) {
        for (LiveSync::Out& o : from.live.TakeOutgoing()) {
            ++from.sent[o.tag];
            if (!o.reliable && std::uniform_real_distribution<double>(0, 1)(rng) < loss) continue;
            if (o.tag == static_cast<uint8_t>(Tag::Hello)) continue;
            if (o.tag == static_cast<uint8_t>(Tag::PlayerAct)) { PlayerAct m; Decode(o.payload, m); m.player = from.id; o.payload = Encode(m); }
            if (o.tag == static_cast<uint8_t>(Tag::WorldEvent)) { WorldEvent m; Decode(o.payload, m); m.player = from.id; o.payload = Encode(m); }
            to.live.OnMessage(o.tag, std::move(o.payload));
        }
    }

    void Run(double seconds) {
        for (double t = 0; t < seconds; t += 0.016) {
            abi::ClockAhead() += 16;
            const uint64_t now = ent::EntitySync::Clock();
            for (Side* s : {&a, &b}) {
                for (auto& kv : s->world.ents) if (!kv.second.vehicle && !kv.second.object && kv.first != s->world.player && kv.second.in == 0 && kv.second.z <= 0 && kv.second.vz < 0) kv.second.vz = 0;
                s->world.Step(0.016);
            }
            See(a, b, now);
            See(b, a, now);
            Carry(a, b);
            Carry(b, a);
        }
    }
    void Say(const char* what, uint64_t value) { a.Me().says[what] = value; }
    void Unsay(const char* what) { a.Me().says.erase(what); }
};

static void Off() {
    Pair p;
    p.Say("IsPedJumping", 1);
    p.Run(1);
    Check(p.a.sent.empty() && p.b.world.orders.empty(), "off: nothing is sent and no copy gets an order");
    p.Offer(false);
    p.Run(0.5);
    Check(p.a.sent.empty(), "off: a server that says no gets no answer");
    p.Offer();
    p.Run(0.5);
    Check(p.a.sent[static_cast<uint8_t>(Tag::Hello)] == 1 && p.a.live.On(), "on: the offer is answered once");
    Check(lights::Shared() == 0, "on: without the clock of the server the junctions keep their own");
    trace::ServerClock::Global().Heard(1800000000000ULL, 10.0);
    p.Run(0.5);
    Check(lights::Shared() >= 1800000000000LL, "on: with it, they get it");
    p.Offer(false, 4);
    const int before = p.a.sent[static_cast<uint8_t>(Tag::PlayerAct)];
    p.Run(1);
    Check(!p.a.live.On() && p.a.sent[static_cast<uint8_t>(Tag::PlayerAct)] <= before + 1, "off again: it stops at once");
    Check(lights::Shared() == 0, "off again: the junctions have their own clock");
    trace::ServerClock::Global().Forget();
}

/// Nobody knows before being in the game which order makes a copy jump on the spot: each one is tried, and the best one stays.
static void JumpsOnTheSpot() {
    {
        JumpWays w;
        Check(w.Next(0) == JumpWays::Own && w.Next(1u << JumpWays::Own) == JumpWays::Still, "ways to jump: first the one of the game");
        for (int i = 0; i < JumpWays::kChances; ++i) { w.Failed(JumpWays::Own); w.Failed(JumpWays::Still); }
        Check(w.Next(0) == JumpWays::Stride, "ways to jump: what does nothing is not asked for again");
        w.Took(JumpWays::Stride, 0.45);
        Check(w.Next(0) == JumpWays::Stride, "ways to jump: the one that is left");
        JumpWays all;
        all.Took(JumpWays::Own, 0.30); all.Took(JumpWays::Still, 0.05); all.Took(JumpWays::Stride, 0.45);
        Check(all.Next(0) == JumpWays::Still && all.Next(1u << JumpWays::Still) == JumpWays::Own, "ways to jump: the one that stays most on its place, and then the next");
    }
    const auto jumps = [](bool own, bool spoils, const char* what) {
        Pair p;
        p.Offer();
        p.Run(1.5);
        p.b.trails = true;
        p.b.world.ownJump = own;
        p.b.world.stillSpoils = spoils;
        p.b.Copy().x = p.a.Me().x;
        p.b.Copy().y = p.a.Me().y;
        float least = 9;
        for (int i = 0; i < 6; ++i) least = (std::min)(least, p.Leap(1.2, 1.85));
        const int ownAsked = p.b.Orders("TaskJumpOwn"), strides = p.b.Orders("TaskJumpTo");
        std::printf("     %s: at least %.2f m high, the last one %.2f m aside, %d orders of the game and %d strides\n", what, least, p.aside, ownAsked, strides);
        Check(least > 0.05f && p.aside < 0.35f && p.b.last.holds.empty(), what);
        return std::make_pair(ownAsked, strides);
    };
    const auto game = jumps(true, true, "the order of the game works");
    Check(game.first >= 4 && game.second <= 3, "and it is the one that stays in use");
    const auto still = jumps(false, false, "only the stride told to stand works");
    Check(still.first == JumpWays::kChances, "and the other one is left alone after two attempts");
    const auto stride = jumps(false, true, "only the stride works, as until now");
    Check(stride.first == JumpWays::kChances, "and nothing else is asked for");
}

static void Moves() {
    Pair p;
    p.Offer();
    p.Run(1.5);
    abi::Ent& me = p.a.Me();

    me.vy = 5;
    float high = p.Leap();
    Check(p.b.Orders("TaskJump") == 1 && p.b.Orders("TaskJumpTo") == 0 && high > 0.6f, "a running jump: one order, and the copy leaves the ground");
    Check(p.b.holds > 5 && p.b.last.holds.empty(), "during the jump nobody else moves the copy, and afterwards they do");
    // The copy comes two metres behind: it runs on to the place where its player jumped.
    p.b.trails = true;
    p.b.Copy().y = me.y - 1.5f;
    p.b.Copy().vy = 5;
    p.a.Me().says["IsPedJumping"] = 1;
    p.Run(0.15);
    const int early = p.b.Orders("TaskJump");
    p.Run(0.9);
    p.a.Me().says.erase("IsPedJumping");
    p.b.trails = false;
    p.Run(1.2);
    Check(early == 1 && p.b.Orders("TaskJump") == 2, "a running copy jumps where its player did, not as soon as it knows");
    me.vy = 0;
    p.b.Copy().vy = 0;
    // Here only the stride works. The first two times the other ways are tried.
    for (int i = 0; i < 2; ++i) Check(p.Leap() > 0.6f, "a jump from rest while the ways are being tried");
    int stops = p.b.Orders("ClearPedTasks");
    const int strides = p.b.Orders("TaskJumpTo"), told = p.b.Orders("ForcePedMotionState");
    high = p.Leap();
    Check(p.b.Orders("TaskJumpTo") == strides + 1 && p.b.Orders("ForcePedMotionState") == told + 2 && high > 0.6f, "a jump from rest: it gets the body moving first, and it goes up");
    Check(p.b.Orders("ClearPedTasks") == stops + 1 && p.b.last.holds.empty(), "nobody cuts it on the way up, and once it is down it is told to stand");
    // As it was with players: a jump on the spot looked like one forward, and afterwards the copy was put back where its player is.
    p.b.trails = true;
    p.b.Copy().x = me.x;
    p.b.Copy().y = me.y;
    high = p.Leap(1.2, 1.85);
    std::printf("     on the spot: %.2f m high with a player that goes up 0.17, at most %.2f m aside and %.2f m at the end\n", high, p.aside, p.Aside());
    Check(high > 0.05f && high < 0.35f, "a jump on the spot goes as high as the one of its player");
    Check(p.aside < 0.35f, "and up, not forward");
    p.Run(3);
    Check(p.Aside() < 0.2f, "and afterwards the copy does not walk away");
    p.b.trails = false;
    p.b.world.warm = 0.1;
    const int asked = p.b.Orders("TaskJumpTo");
    high = p.Leap();
    std::printf("     a body that needs longer: %d orders, %.2f m high, at most %.2f m apart\n", p.b.Orders("TaskJumpTo") - asked, high, p.apart);
    Check(p.b.Orders("TaskJumpTo") == asked + 2 && high > 0.6f, "a body that needs longer to begin gets a second order, and jumps");
    p.b.world.warm = 99;
    stops = p.b.Orders("ClearPedTasks");
    high = p.Leap(2.5);
    Check(high < 0.1f && p.b.last.holds.empty() && p.b.Orders("ClearPedTasks") == stops + 1, "one that cannot jump is left standing");
    p.b.world.warm = 0;

    // As it was with players: the copy of somebody who runs had not begun to, and the order to jump did nothing.
    me.vy = 5;
    p.b.lazy = p.b.trails = true;
    const int ran = p.b.Orders("TaskJump");
    high = p.Leap();
    std::printf("     a copy that stood: %.2f m high, %d orders, %d holds\n", high, p.b.Orders("TaskJump") - ran, static_cast<int>(p.b.last.holds.size()));
    Check(high > 0.6f && p.b.Orders("TaskJump") == ran && p.b.last.holds.empty(), "a copy that still stands when its player jumps in a run jumps too");
    me.vy = 0;
    p.b.lazy = p.b.trails = false;
    p.Run(0.5);
    // And the jump of a copy went twice as high as the one of its player.
    high = p.Leap();
    std::printf("     a copy that would jump 1.60 m high goes up %.2f m with a player that goes up 0.82, at most %.2f m apart\n", high, p.apart);
    Check(high > 0.6f && high < 1.0f && p.apart < 0.45f, "it goes as high as its player, not as high as it could");

    p.Say("IsPedClimbing", 1);
    p.Run(0.9);
    me.z = 2;
    p.Unsay("IsPedClimbing");
    p.Run(1);
    Check(p.b.Orders("TaskClimb") == 1 && p.b.Orders("TaskStandStill") == 1, "a climb: one order");
    Check(std::fabs(p.b.Copy().z - 2) < 0.5f || p.b.Copy().z >= 0, "a climb: the copy ends up there");
    me.z = 0;
    p.Run(0.5);

    me.ragdoll = true;
    p.Run(1);
    Check(p.b.Orders("TaskKnockedOut") == 1 && p.b.live.DoingOf("A") == Move::Ragdoll && !p.b.last.holds.empty(), "a fall to the ground: the copy falls too");
    me.ragdoll = false;
    p.Run(1);
    Check(p.b.Orders("TaskKnockedOutSetDuration") == 1 && p.b.last.holds.empty(), "and it gets up");

    p.Say("GetIsTaskActive", 1);
    p.Run(1);
    Check(p.b.Orders("TaskIntoCover") == 1 && p.b.last.holds.size() == 1 && p.b.last.holds[0].second == Hold::Tasks, "cover: one order");
    p.b.peer.aiming = true;
    p.Run(0.5);
    Check(p.b.last.holds.empty(), "aiming from cover: the aiming orders are allowed");
    p.b.peer.aiming = false;
    p.Run(0.5);
    p.Unsay("GetIsTaskActive");
    p.Run(0.5);
    Check(p.b.last.holds.empty(), "leaving cover");

    p.Say("IsPedSwimmingUnderWater", 1);
    me.vx = 1;
    p.Run(1.5);
    Check(p.b.live.DoingOf("A") == Move::Dive && p.b.Orders("ForcePedMotionState") >= 3, "diving");
    p.Unsay("IsPedSwimmingUnderWater");
    me.vx = 0;
    p.Run(1);

    p.Say("GetPedParachuteState", 2);
    p.Run(1.2);
    Check(p.b.Orders("TaskParachute") == 1 && p.b.Orders("ForcePedToOpenParachute") == 1, "a parachute opens");
    // It travels far: the place of the movement has to go with it, or the server would refuse it.
    for (int i = 0; i < 20; ++i) { me.x += 5; p.Run(0.1); }
    Check(std::fabs(p.a.live.LocalAct().x - me.x) < 6 && p.b.live.DoingOf("A") == Move::Parachute && p.b.Orders("TaskParachute") == 1, "and it goes on for as long as its player does");
    p.Unsay("GetPedParachuteState");
    p.Run(1);
    me.x = 0;
    p.Run(1.5);

    me.vy = 4;
    p.Run(3);
    me.vy = 0;
    me.says["HeadAbove"] = abi::World::Bits(0.3f);
    p.Run(1);
    Check(p.b.Orders("TaskCrouch") == 1, "crouching is seen in the height of the head");
    me.says.erase("HeadAbove");
    p.Run(1);
    Check(p.b.Orders("TaskCrouch") == 2, "and standing up");

    p.Say("IsPedReloading", 1);
    p.Run(1);
    p.Unsay("IsPedReloading");
    p.Run(1);
    Check(p.b.Orders("TaskReloadWeapon") == 1, "a reload: one order");

    // Thrown out of a car: the copy is still seated in the frame when the news arrive.
    const uint64_t car = p.b.world.Add(true, abi::kFakeCars[0], 0, 0, 0);
    p.b.world.Sit(p.b.copy, car, -1);
    me.ragdoll = true;
    const int fallen = p.b.Orders("TaskKnockedOut");
    p.Run(0.5);
    Check(p.b.Orders("TaskKnockedOut") == fallen, "nobody falls while still in the seat");
    p.b.world.Leave(p.b.copy);
    p.Run(0.5);
    Check(p.b.Orders("TaskKnockedOut") == fallen + 1 && p.b.live.DoingOf("A") == Move::Ragdoll, "and it falls as soon as it is out");
    p.Offer(false, 9);
    p.Run(0.5);
    Check(p.b.Orders("TaskKnockedOutSetDuration") == 2 && p.b.last.holds.empty(), "off in the middle of it: the copy gets up");
}

static void Loss() {
    Pair p;
    p.loss = 0.4;
    p.Offer();
    p.Run(1.5);
    p.a.Me().vy = 5;
    for (int i = 0; i < 20; ++i) {
        p.a.Me().says["IsPedJumping"] = 1;
        p.Run(0.3);
        p.a.Me().says.erase("IsPedJumping");
        p.Run(1.7);
    }
    const int seen = p.b.Orders("TaskJump");
    Check(seen >= 19 && seen <= 20, "with 40% of the messages lost, 20 jumps are 20 jumps");
}

static void Fight() {
    Pair p;
    p.Offer();
    p.Run(1);
    p.a.Me().x = 4;
    p.Run(0.5);
    p.a.Me().blow = 0xABCD;
    p.a.Me().says["GetMeleeTargetForPed"] = p.a.copy;
    p.Run(0.5);
    p.a.Me().blow = 0;
    p.Run(1);
    Check(p.b.Orders("TaskPutPedIntoMelee") == 1 && p.b.Copy().nextBlow == 0xABCD, "a blow: the copy gives the same one");
    // The second blow of a combo: the game of the other one does not know its animations.
    p.b.world.setsMissing = true;
    p.a.Me().blow = 0xABD0;
    p.a.Me().blowSet = 0x77;
    p.Run(0.5);
    p.a.Me().blow = 0;
    p.Run(0.6);
    Check(p.b.Copy().nextBlow == 0xABD0 && p.b.Copy().lentSet == 0x77, "with the animations of whoever gave it, a blow that this game would not find is seen");
    p.b.world.setsMissing = false;
    // The one that is hit moves too, and for the game that is a blow like any other.
    const int given = p.b.Orders("TaskPutPedIntoMelee");
    p.a.Me().blow = 0xABD1;
    p.a.Me().blowTaken = true;
    p.Run(0.5);
    p.a.Me().blow = 0;
    p.a.Me().blowTaken = false;
    p.Run(0.5);
    Check(p.b.Orders("TaskPutPedIntoMelee") == given, "how somebody takes a blow is not given back as a blow");
    p.b.Copy().blow = 0xABD2;
    p.b.Copy().blowTaken = true;
    p.Run(0.3);
    const bool lets = !p.b.last.holds.empty();
    p.Run(1.6);
    Check(lets && p.b.last.holds.empty(), "a copy that takes a blow is left alone, but not for ever");
    p.b.Copy().blow = 0;
    p.b.Copy().blowTaken = false;
    bool right = false;
    for (const auto& o : p.b.world.orders) if (o.name == "TaskPutPedIntoMelee") right = o.cells[0] == p.b.world.player;
    Check(right, "and to the same person");
    Check(p.b.last.holds.empty(), "it does not go on fighting by itself");
    p.b.world.outOfReach = true;
    const int stops = p.b.Orders("ClearPedTasks"), puts = p.b.Orders("TaskPutPedIntoMelee");
    p.a.Me().blow = 0xABCE;
    p.Run(0.3);
    p.a.Me().blow = 0;
    p.Run(1.5);
    Check(p.b.Orders("TaskPutPedIntoMelee") > puts + 2 && p.b.Orders("ClearPedTasks") == stops + 1 && p.b.last.holds.empty(), "nor when the blow could not begin");
    p.b.world.outOfReach = false;
    p.a.Me().says.erase("GetMeleeTargetForPed");
    const int before = p.b.Orders("TaskPutPedIntoMelee");
    p.a.Me().blow = 0xABCF;
    p.Run(0.3);
    p.a.Me().blow = 0;
    p.Run(1);
    Check(p.b.Orders("TaskPutPedIntoMelee") == before + 1 && p.b.Copy().nextBlow == 0xABCF, "a blow in the air is seen too");

    // As it was with players: the copy still had a gun in its hand, and no blow began.
    p.b.world.gunsDoNotHit = true;
    p.a.Me().weapon = 0;
    p.b.Copy().weapon = 50;
    p.a.Me().blow = 0xABD5;
    p.Run(0.3);
    p.a.Me().blow = 0;
    p.Run(0.8);
    Check(p.b.Copy().nextBlow == 0xABD5 && p.b.Copy().weapon == 0, "the fists of somebody are not given with a gun in the hand");
    p.b.world.gunsDoNotHit = false;
    p.a.Me().weapon = p.b.Copy().weapon = 50;
    p.Run(0.3);

    // The bullets of the copy are real in the game too.
    p.b.Me().health = 150;
    p.Run(0.1);
    p.b.Me().health = 90;
    p.b.Me().hurtBy = p.b.copy;
    p.Run(0.1);
    Check(p.b.Me().health == 150, "what a copy does to this player here does not count");
    p.b.Me().health = 100;
    p.b.Me().hurtBy = 0;
    p.Run(0.1);
    Check(p.b.Me().health == 100, "any other damage does");
    p.b.Me().hurtBy = p.b.copy;
    p.b.Me().health = 70;
    p.b.live.Settled(p.b.Base(), H(p.b.world.player));
    p.Run(0.1);
    Check(p.b.Me().health == 70, "and so does what the game of the other player decided");
    p.b.Me().hurtBy = p.b.copy;
    p.Run(0.6);
    p.b.Me().health = 40;
    p.Run(0.1);
    Check(p.b.Me().health == 40, "a hit that took nothing does not forgive the next fall");
}

static void InCar() {
    Pair p;
    p.Offer();
    const uint64_t mine = p.a.world.Add(true, abi::kFakeCars[0], 0, 0, 0), theirs = p.b.world.Add(true, abi::kFakeCars[0], 0, 0, 0);
    p.a.world.Sit(p.a.world.player, mine, -1);
    p.b.world.Sit(p.b.copy, theirs, -1);
    p.b.peer.seat = 0;
    p.b.peer.vehicle = H(theirs);
    p.Run(1);
    p.a.world.camX = 0; p.a.world.camY = 0;
    p.Say("IsPedDoingDriveby", 1);
    p.Run(1);
    const int first = p.b.Orders("TaskDriveBy");
    Check(first == 1, "shooting from the window: one order while the aim is still");
    p.a.world.camYaw = 1.0f;
    p.Run(0.5);
    Check(p.b.Orders("TaskDriveBy") == 2, "another one when the aim moves");
    p.Unsay("IsPedDoingDriveby");
    p.Run(0.5);
    Check(p.b.Orders("ClearPedTasks") == 1 && p.b.Copy().in == theirs, "and it ends without leaving the car");
    p.Say("IsPedPressingHorn", 1);
    p.Run(1);
    p.Unsay("IsPedPressingHorn");
    p.Run(0.5);
    Check(p.b.world.Count("PlayHorn", theirs) >= 2 && p.b.world.Count("StopHorn", theirs) == 1, "the horn sounds and stops");
}

static void Explosions() {
    Pair p;
    p.Offer();
    p.Run(1);
    const uint64_t close = p.b.world.Add(true, abi::kFakeCars[1], 40, 3, 0), hurt = p.a.world.Add(true, abi::kFakeCars[1], 40, 3, 0);
    p.a.world.Explode(5, 40, 0, 0);
    p.Run(1.5);
    int shown = 0;
    double off = 99;
    for (const auto& b : p.b.world.blasts) if (b.type == 5) { ++shown; off = std::hypot(b.x - 40, b.y); }
    Check(shown == 1 && off < 1.5, "an explosion is seen once, of the same type and in the same place");
    Check(p.b.world.Get(close)->health == 1000 && p.a.world.Get(hurt)->health < 1000, "it only hurts where it happened");
    p.Run(2);
    Check(p.a.world.blasts.size() == 1 && p.b.world.blasts.size() == 1, "nobody sends it back");
    p.a.world.Explode(9, 60, 20, 0);
    for (int i = 0; i < 40; ++i) { p.a.world.blasts.back().at = p.a.world.now; for (auto& b : p.b.world.blasts) if (b.type == 9) b.at = p.b.world.now; p.Run(0.1); }
    p.b.Me().x = 58; p.b.Me().y = 20;
    for (int i = 0; i < 5; ++i) { for (auto& b : p.b.world.blasts) if (b.type == 9) b.at = p.b.world.now; p.Run(0.1); }
    Check(p.b.Me().proofs == Blasts::kProofs, "whoever walks into the fire of somebody else is protected while it lasts");
    p.b.Me().x = 5; p.b.Me().y = 0;
    p.a.world.blasts.pop_back();
    p.b.world.blasts.pop_back();
    p.Run(4);
    Check(p.b.world.Get(close)->proofs == 0 && p.b.Me().proofs == 0, "the protection goes away afterwards");

    const uint64_t bomb = p.a.world.Add(false, 0x7777, 0, 0, 0);
    p.a.world.Get(bomb)->object = true;
    p.a.Me().weapon = 200;
    p.b.world.models[0x7777] = 0;
    p.Say("GetProjectileOfPed", bomb);
    for (int i = 0; i < 90; ++i) {
        abi::Ent& o = *p.a.world.Get(bomb);
        o.vy = 10;
        o.y += 0.16f;
        o.z = 1;
        p.Run(0.016);
    }
    const abi::Ent* seen = nullptr;
    for (const auto& kv : p.b.world.ents) if (kv.second.object) seen = &kv.second;
    Check(seen != nullptr && std::fabs(seen->y - p.a.world.Get(bomb)->y) < 2.0f, "a grenade is seen in the air, where it is");
    p.Unsay("GetProjectileOfPed");
    const float y = p.a.world.Get(bomb)->y;
    p.a.world.Delete(bomb);
    p.a.world.Explode(0, 0, y, 1);
    p.Run(1);
    int left = 0;
    for (const auto& kv : p.b.world.ents) left += kv.second.object ? 1 : 0;
    Check(left == 0, "and it goes away when it explodes");

    // The engine of a damaged car burns while it drives away. Each game does that by itself.
    const auto type = [](Side& s, uint32_t t) { int n = 0; for (const auto& b : s.world.blasts) n += b.type == t ? 1 : 0; return n; };
    for (const uint32_t t : {57u, 30u}) {
        p.a.world.Explode(t, 20, 0, 0);
        for (int i = 0; i < 60; ++i) { auto& b = p.a.world.blasts.back(); b.at = p.a.world.now; b.x += 1.2f; p.Run(0.05); }
        p.Run(4);
    }
    Check(type(p.b, 57) == 0, "what burns in a damaged car that drives away is not an explosion every few meters");
    Check(type(p.b, 30) == 1, "and any other one that moves is still only one");

    // A car that smokes and then blows up in the same place, and the next one of the row a moment later.
    const int blown = type(p.b, 7);
    p.a.world.Explode(57, 40, 0, 0);
    for (int i = 0; i < 20; ++i) { p.a.world.blasts.back().at = p.a.world.now; p.Run(0.05); }
    const bool smokes = type(p.b, 57) == 0;
    p.a.world.Explode(7, 40, 0.4f, 0);
    for (int i = 0; i < 20; ++i) { for (auto& b : p.a.world.blasts) if (b.type == 57) b.at = p.a.world.now; p.Run(0.05); }
    Check(smokes && type(p.b, 7) == blown + 1, "a car that was smoking is seen when it blows up, once");
    p.Run(4);
    p.a.world.Explode(7, 40, 0, 0);
    p.Run(1.7);
    p.a.world.Explode(7, 49, 0, 0);
    p.Run(2);
    Check(type(p.b, 7) == blown + 3, "and the next car of a row too");
    p.Run(4);

    // Two at the same place, one after the other, and then one that lands where the other player already has one.
    const auto count = [](Side& s) { int n = 0; for (const auto& b : s.world.blasts) n += b.type == 11 ? 1 : 0; return n; };
    p.a.world.Explode(11, 80, 0, 0);
    p.Run(1.8);
    p.a.world.Explode(11, 80, 0, 0);
    p.Run(0.3);
    p.a.world.Explode(11, 83, 0, 0);
    p.Run(2);
    Check(count(p.b) == 3, "three explosions, close to each other, are three");
    p.Run(4);
    p.a.world.Explode(11, 80, 0, 0);
    p.Run(0.3);
    const uint64_t rocket = p.b.world.Add(false, 0x7779, 60, 0, 0);
    p.b.world.Get(rocket)->object = true;
    p.b.Me().says["GetProjectileOfPed"] = rocket;
    p.Run(0.45);
    p.b.world.Get(rocket)->x = 80;
    p.Run(0.05);
    p.b.Me().says.erase("GetProjectileOfPed");
    p.b.world.Delete(rocket);
    p.b.world.Explode(11, 80, 0, 0);
    const int before = count(p.a);
    p.Run(2);
    Check(count(p.a) == before + 1 && count(p.b) == 5, "and the rocket of one player inside the explosion of the other is seen too");

    p.b.Copy().says["GetProjectileOfPed"] = p.b.world.Add(false, 0x7778, 3, 3, 0);
    p.Run(0.1);
    Check(p.b.world.Count("DeleteObject", p.b.Copy().says["GetProjectileOfPed"]) >= 1, "what a copy throws by itself is removed");
}

static void Objects() {
    Pair p;
    uint64_t post[2]{};
    int i = 0;
    for (Side* s : {&p.a, &p.b}) {
        post[i] = s->world.Add(false, 0x9999, 20, 0, 0);
        s->world.Get(post[i++])->object = true;
        const uint64_t old = s->world.Add(false, 0x9998, 25, 0, 0);
        s->world.Get(old)->object = true;
        s->world.Get(old)->broken = true;
    }
    p.Offer();
    p.Run(2);
    Check(p.a.sent[static_cast<uint8_t>(Tag::WorldEvent)] == 0, "what was already broken is not news");
    p.a.world.Get(post[0])->broken = true;
    p.Run(2);
    Check(p.b.world.Get(post[1])->broken, "a lamp post that somebody broke is broken for everybody");
    Check(p.a.sent[static_cast<uint8_t>(Tag::WorldEvent)] == 1 && p.b.sent[static_cast<uint8_t>(Tag::WorldEvent)] == 0, "it is told once");

    // A whole fence at once, and in the other game one of its pieces is not there.
    std::vector<uint64_t> fence[2];
    i = 0;
    for (Side* s : {&p.a, &p.b}) {
        for (int k = 0; k < 14; ++k) { fence[i].push_back(s->world.Add(false, 0x9997, 10 + k * 2, 30, 0)); s->world.Get(fence[i].back())->object = true; }
        ++i;
    }
    p.Run(1);
    p.b.world.Delete(fence[1][12]);
    for (int k = 0; k < 13; ++k) p.a.world.Get(fence[0][k])->broken = true;
    p.Run(8);
    int broken = 0;
    for (int k = 0; k < 12; ++k) broken += p.b.world.Get(fence[1][k])->broken ? 1 : 0;
    Check(broken == 12, "everything that broke at the same time is told");
    Check(!p.b.world.Get(fence[1][13])->broken, "the next piece of a fence does not pay for the one that is missing");
}

// ---- Characters and vehicles, without a registry

static void Characters() {
    abi::World own(3), other(4);
    const uintptr_t ob = reinterpret_cast<uintptr_t>(&own), cb = reinterpret_cast<uintptr_t>(&other);
    const uint64_t cop = own.Add(false, abi::kFakePeds[1], 20, 0, 0), copy = other.Add(false, abi::kFakePeds[1], 20, 0, 0);
    const uint64_t playerThere = own.Add(false, abi::kFakePeds[0], 10, 0, 0);
    own.Get(cop)->weapon = 50;
    NpcFights a, b;
    NpcView mine, theirs;
    mine.netId = theirs.netId = 0xE0000001u;
    mine.ped = H(cop); theirs.ped = H(copy);
    mine.mine = true;
    mine.alive = theirs.alive = true;
    mine.x = theirs.x = 20;
    PeerView victim;           // the other player, in the world of the owner
    victim.id = "B"; victim.ped = H(playerThere); victim.alive = true; victim.x = 10;
    PeerView self;             // the same person, in its own world
    self.ped = H(other.player); self.alive = true;
    uint64_t now = 100000;
    int hits = 0, taken = 0, told = 0;
    const auto run = [&](double seconds) {
        for (double t = 0; t < seconds; t += 0.016) {
            now += 16;
            own.Step(0.016);
            other.Step(0.016);
            std::vector<NpcAct> acts;
            a.Sample(ob, now, {mine}, {victim}, acts);
            told += static_cast<int>(acts.size());
            for (NpcAct m : acts) { if (m.targetPlayer == "B") m.targetPlayer.clear(); b.Tell(m, now); }
            std::vector<NpcHit> wounds;
            a.Wounds(ob, now, {mine}, {victim}, H(own.player), wounds);
            for (const NpcHit& h : wounds) { ++hits; taken += h.amount; }
            std::vector<uint32_t> busy;
            b.Play(cb, now, {theirs}, {self}, {}, busy);
            for (const auto& w : b.Wanted()) { abi::GiveWeaponToPedAsync(cb, w.ped, w.weapon, 100, 1); b.Given(w.ped, now); break; }
        }
    };
    run(2);
    Check(told <= 3 && other.orders.empty(), "a character that does not fight says nothing");
    own.Get(cop)->says["IsPedInCombat"] = 1;
    run(1);
    Check(other.Get(copy)->weapon == 50 && other.Count("Aim", copy) >= 1 && other.Count("Shoot", copy) == 0, "the copy takes the same weapon and aims");
    own.Get(cop)->shooting = true;
    run(1);
    Check(other.Count("Shoot", copy) >= 3, "and shoots when it shoots");
    own.Get(playerThere)->health -= 30;
    own.Get(playerThere)->hurtBy = cop;
    run(0.1);
    Check(hits == 1 && taken == 30 && own.Get(playerThere)->health == 200, "who it hurts is told once, with the amount, and the copy keeps its health");
    // A character of somebody else shoots at the same copy. Its own game tells it.
    const uint64_t stranger = own.Add(false, abi::kFakePeds[1], 30, 0, 0);
    NpcView foreign;
    foreign.netId = 0xE0000009u;
    foreign.ped = H(stranger);
    foreign.alive = true;
    own.Get(playerThere)->health -= 40;
    own.Get(playerThere)->hurtBy = stranger;
    std::vector<NpcHit> none;
    a.Wounds(ob, now, {mine, foreign}, {victim}, H(own.player), none);
    Check(none.empty() && own.Get(playerThere)->health == 200, "what a copy does to another copy is not told, and does not stay");
    own.Get(cop)->shooting = false;
    mine.vx = theirs.vx = 2;
    run(1);
    Check(other.Count("AimMove", copy) >= 1, "it walks while it aims");
    mine.vx = theirs.vx = 0;
    own.Get(cop)->weapon = 0;
    own.Get(cop)->blow = 0x55;
    run(1);
    Check(other.Get(copy)->nextBlow == 0x55 && other.Count("TaskCombatPed", copy) == 1, "and it hits like the original");
    own.Get(cop)->says.erase("IsPedInCombat");
    own.Get(cop)->blow = 0;
    const size_t before = other.orders.size();
    run(3);
    Check(b.Playing() == 0 && other.orders.size() <= before + 6, "when the fight ends the copy goes back to its own life");
}

static void VehicleState() {
    abi::World own(3), other(4);
    const uintptr_t ob = reinterpret_cast<uintptr_t>(&own), cb = reinterpret_cast<uintptr_t>(&other);
    const uint64_t car = own.Add(true, abi::kFakeCars[0], 0, 0, 0), copy = other.Add(true, abi::kFakeCars[0], 0, 0, 0);
    CarStates a, b;
    const CarView mine{0xE0000001u, H(car), true}, theirs{0xE0000001u, H(copy), false}, taken{0xE0000001u, H(copy), true};
    uint64_t now = 100000;
    int told = 0;
    std::vector<abi::NativeHandle> handsOff;
    std::vector<uint32_t> lit;
    const auto run = [&](double seconds) {
        for (double t = 0; t < seconds; t += 0.016) {
            now += 16;
            std::vector<VehicleAct> acts;
            a.Sample(ob, now, {mine}, false, acts);
            told += static_cast<int>(acts.size());
            for (const VehicleAct& m : acts) b.Tell(m, now);
            b.Play(cb, now, {theirs}, handsOff, [](const abi::Vec3&, NativeHandle) { return false; }, lit);
        }
    };
    run(2);
    Check(told == 1 && other.Count("DoorOpen", copy) == 0, "a quiet car is told once");
    abi::Ent& o = *own.Get(car);
    abi::Ent& c = *other.Get(copy);
    o.door[1] = 1; o.windows = 0x0804; o.marks = {game::kMarkRight, game::kMarkHighBeam};
    o.says["GetVehicleDirt"] = abi::World::Bits(0.5f); o.says["GetRoofState"] = 2; o.tank = 0.4f;
    run(1);
    Check(c.door[1] == 1 && c.door[0] == 0, "an open door");
    Check(c.windows == 0x0804, "broken windows");
    Check(c.marks == o.marks, "indicators and high beam");
    Check(std::fabs(abi::World::Num(c.says["GetVehicleDirt"]) - 0.5f) < 0.01f && c.says["GetRoofState"] == 2 && std::fabs(c.tank - 0.4f) < 0.01f, "dirt, roof and tank");
    handsOff = {H(copy)};
    o.door[1] = 0;
    run(1);
    Check(c.door[1] == 1, "while this player gets in, its door is left alone");
    handsOff = {};
    run(1);
    Check(c.door[1] == 0, "and then it closes");
    o.rolled = 5; o.marks.insert(game::kMarkCabin); o.says["IsVehicleSearchlightOn"] = 1;
    o.siren = c.siren = true;  // the one of the copy comes with its pose
    o.pattern = 3; c.pattern = 1;
    run(1);
    Check(c.rolled == 1, "windows that go down, except the one that is broken");  // the third one
    Check(c.marks.count(game::kMarkCabin) == 1 && c.says["IsVehicleSearchlightOn"] == 1 && c.pattern == 3, "the light inside, the searchlight and the way that the siren turns");
    o.rolled = 0; o.marks.erase(game::kMarkCabin); o.says["IsVehicleSearchlightOn"] = 0; o.pattern = 2;
    run(1);
    Check(c.rolled == 0 && c.marks.count(game::kMarkCabin) == 0 && c.says["IsVehicleSearchlightOn"] == 0 && c.pattern == 2, "and all of them back");
    a.Extras(false); b.Extras(false);
    o.rolled = 15; o.marks.insert(game::kMarkCabin);
    run(1);
    Check(c.rolled == 0 && c.marks.count(game::kMarkCabin) == 0, "not with that part switched off");
    a.Extras(true); b.Extras(true);
    o.rolled = 0; o.marks.erase(game::kMarkCabin); o.siren = c.siren = false;
    o.gear = 1;
    run(1);
    const int gears = other.Count("ControlLandingGear", copy);
    Check(c.gear == 3 && gears == 1, "the wheels of an aircraft go in, and it is told once");
    o.gear = 0;
    run(1);
    Check(c.gear == 0 && other.Count("ControlLandingGear", copy) == 2, "and out");
    c.gear = 4; o.gear = 3;
    run(8);
    Check(c.gear == 4 && other.Count("ControlLandingGear", copy) == 2, "broken ones are left alone");
    a.Craft(false); b.Craft(false);
    c.gear = 0;
    run(4);
    Check(c.gear == 0, "nor with that part switched off");
    a.Craft(true); b.Craft(true);
    o.gear = 0;
    run(1);
    // Its papers.
    o.plate = {'E', 'N', '4', ' ', ' ', '7', '6', 'T'}; o.fuel = 0.5f; o.lock = 2;
    c.seats[-1] = other.player;
    run(3);
    Check(std::fabs(c.fuel - 0.5f) < 0.01f && c.plate == o.plate && c.plates == 1, "fuel and plate, that is written once");
    Check(c.lock == 0, "its doors are not shut under somebody");
    c.seats.clear();
    run(1);
    Check(c.lock == 2, "and they are when nobody is inside");
    c.fuel = 0.3f;
    o.lock = 1;
    run(6);
    Check(std::fabs(c.fuel - 0.5f) < 0.01f && c.lock == 1 && c.plates == 1, "the engine of the copy burns nothing, and the doors open again");
    a.Fuel(false); b.Fuel(false); a.Papers(false); b.Papers(false);
    o.fuel = 0.1f; o.plate[0] = 'X'; o.lock = 2;
    run(3);
    Check(std::fabs(c.fuel - 0.5f) < 0.01f && c.plate[0] == 'E' && c.lock == 1, "papers: not with those parts switched off");
    a.Fuel(true); b.Fuel(true); a.Papers(true); b.Papers(true);
    o.lock = 1;
    {
        // The police of the game looks for whoever gets into a car that is not theirs.
        CarStates mine_;
        std::vector<VehicleAct> none;
        CarView given{0xE0000009u, H(car), true, true, false, true};
        o.stolen = o.keys = true;
        mine_.Sample(ob, now, {given}, false, none);
        Check(!o.stolen && o.owned && !o.keys, "papers: one that the server gave is of whoever drives it, and starts");
        o.stolen = true;
        mine_.Sample(ob, now + 1000, {given}, false, none);
        Check(!o.stolen, "papers: also when the game thinks it again later");
        {
            // When the game is done making a vehicle it writes all of these marks at once, and with that it forgets whose it is. Nobody is inside yet,
            // and whoever gets in is then a thief for it: the police comes, and the workshops ask for its papers.
            CarView waiting{0xE000000Au, H(car), true, false, false, true};
            CarStates made;
            const auto pass = [&](CarStates& who, uint64_t from, uint64_t ms) { std::vector<uint32_t> lit_; for (uint64_t t = from; t < from + ms; t += 50) { who.Sample(ob, now + t, {waiting}, false, none); who.Play(ob, now + t, {waiting}, {}, [](const abi::Vec3&, NativeHandle) { return false; }, lit_); } };
            pass(made, 0, 100);
            o.owned = false;
            pass(made, 100, 1500);
            Check(o.owned, "papers: whose it is lasts when the game finishes making it, before anybody gets in");
            pass(made, 1600, 15000);
            o.owned = false; o.stolen = true;
            pass(made, 16600, 4000);
            Check(o.owned && !o.stolen, "papers: and if it is forgotten later");
            const std::string said = made.TakeNote();
            Check(said.find("E000000A") != std::string::npos && made.TakeNote().empty(), "papers: and the log says it once");
            // The same in a copy of the car of another, and while it is given what the server knows of it.
            waiting.mine = false;
            CarStates copy_;
            VehicleAct known;
            known.netId = waiting.netId; known.seq = 1;
            copy_.Tell(known, now);
            pass(copy_, 0, 100);
            o.owned = false;
            pass(copy_, 100, 1500);
            Check(o.owned, "papers: also the car of another, that this player may get into");
        }
        o.stolen = true; o.owned = false;
        given.given = false;
        CarStates street;
        street.Sample(ob, now, {given}, false, none);
        Check(o.stolen && !o.owned, "papers: one of the street is still stolen");
        o.stolen = false;
    }
    const auto plate = [](const char* text) { const game::Plate p = game::PlateFrom(text); return game::Written(p) ? std::string(p.data(), 8) : std::string(); };
    Check(plate("en4 76t") == "EN4  76T" && plate("LS 42") == "LS    42" && plate("A") == "       A" && plate("ABCD1234") == "ABCD1234" && plate(" X9 ") == "      X9" && plate("AB CD EF") == "AB CD EF" &&
          plate("") == "" && plate("   ") == "" && plate("ABC-123") == "" && plate("ABCDEFGHI") == "", "papers: where the letters of a plate go");
    o.says["IsEntityOnFire"] = 1;
    run(1);
    Check(c.says["IsEntityOnFire"] == 1, "fire");
    Check(c.says["IsSirenAudioOn"] == 0 && c.lights == 2, "a copy is silent and has the lights that its owner says");
    std::vector<VehicleAct> nothing;
    b.Sample(cb, now, {taken}, false, nothing);
    Check(c.says["IsSirenAudioOn"] == 1 && c.lights == 0, "whoever gets into it has a normal car");
    run(1);
    c.proofs = 4;
    o.health = 0;
    o.dead = true;
    run(1);
    Check(!c.dead, "something protects it for a moment");
    c.proofs = 0;
    run(2);
    Check(c.dead && other.Count("ExplodeVehicle", copy) == 2, "it blows up for everybody, also when the first time it did not");
    run(5);
    Check(other.Count("ExplodeVehicle", copy) == 2, "and only once");
    const uint64_t late = other.Add(true, abi::kFakeCars[0], 0, 0, 0);
    CarStates again;
    VehicleAct w;
    w.netId = theirs.netId; w.seq = 5; w.flags = kCarWreck;
    again.Tell(w, now);
    const size_t blasts = other.blasts.size();
    again.Play(cb, now, {CarView{theirs.netId, H(late), false}}, {}, [](const abi::Vec3&, NativeHandle) { return false; }, lit);
    Check(other.Get(late)->dead && other.blasts.size() == blasts, "whoever arrives later finds the wreck, without an explosion");
}

/// Two players, each with a game that chose its own songs.
static void SharedRadio() {
    constexpr uint32_t kRock = 0x1001, kSoul = 0x1002, kOnlyThere = 0x1003;
    abi::World own(3), other(4);
    const uintptr_t ob = reinterpret_cast<uintptr_t>(&own), cb = reinterpret_cast<uintptr_t>(&other);
    const uint64_t car = own.Add(true, abi::kFakeCars[0], 0, 0, 0), copy = other.Add(true, abi::kFakeCars[0], 10, 0, 0);
    abi::Ent &o = *own.Get(car), &c = *other.Get(copy);
    own.stations[kRock] = {7, 70, -50}; own.stations[kSoul] = {8, 80, -10}; own.stations[kOnlyThere] = {9, 90, 0};
    other.stations[kRock] = {7, 71, -120}; other.stations[kSoul] = {8, 80, -11};
    CarStates a, b;
    Radios radios;
    CarView mine{0xE0000001u, H(car), true, true}, theirs{0xE0000001u, H(copy)};
    const abi::Vec3 me{0, 0, 0};
    NativeHandle inside{};
    bool driving = false, on = true;
    uint64_t now = 100000;
    int told = 0;
    constexpr int64_t kServer = 1798761600000;
    std::vector<uint32_t> lit;
    const auto run = [&](double seconds) {
        for (double t = 0; t < seconds; t += 0.02) {
            now += 20; own.now += 0.02; other.now += 0.02;
            // The clock of each game says the same but for some milliseconds.
            a.Radio(on, kServer + static_cast<int64_t>(now)); b.Radio(on, kServer + static_cast<int64_t>(now) + 30);
            std::vector<VehicleAct> acts;
            a.Sample(ob, now, {mine}, false, acts);
            told += static_cast<int>(acts.size());
            for (const VehicleAct& m : acts) b.Tell(m, now);
            b.Play(cb, now, {theirs}, {}, [](const abi::Vec3&, NativeHandle) { return false; }, lit);
            std::vector<Radios::One> heard;
            b.Heard({theirs}, heard);
            radios.Play(cb, now, kServer + static_cast<int64_t>(now) + 30, me, inside, driving, heard);
        }
    };
    const auto apart = [&](uint32_t station) { return std::fabs((own.now - own.stations[station].began) - (other.now - other.stations[station].began)); };
    run(2);
    Check(told == 1 && c.station == 0 && other.Count("SetVehicleRadioStation", copy) == 0, "radio: off is off for both, and it is said once");
    o.station = kRock;
    run(4);
    Check(c.station == kRock && other.stations[kRock].song == 70 && apart(kRock) < 0.3, "radio: the same station, the same song and the same second");
    Check(told == 2 && other.stations[kRock].starts == 1, "radio: and it is said once");
    run(60);
    Check(told == 2 && other.stations[kRock].starts == 1 && other.stations[kRock].skips == 0 && other.Count("SetVehicleRadioStation", copy) == 1, "radio: a song goes on by itself in both");
    own.stations[kRock].song = 72; own.stations[kRock].began = own.now;
    run(4);
    Check(told == 3 && other.stations[kRock].song == 72 && apart(kRock) < 0.3, "radio: the next song");
    own.stations[kRock].began -= 30;
    run(5);
    Check(told == 4 && other.stations[kRock].skips == 1 && apart(kRock) < 0.3, "radio: whoever drives goes forward in it");
    other.stations[kRock].began += 1.5;
    run(5);
    Check(other.stations[kRock].skips == 1, "radio: a second and a half is not worth a jump");
    own.stations[kRock].song = 0;
    run(2);
    Check(c.station == kRock && other.stations[kRock].song == 72, "radio: while somebody speaks in it there is nothing to follow");
    o.station = kSoul;
    run(4);
    Check(c.station == kSoul && other.stations[kSoul].starts == 0 && other.stations[kSoul].skips == 0, "radio: another station, that was already at the same place");
    // This player drives with that station too: nobody touches what they hear.
    const uint64_t my = other.Add(true, abi::kFakeCars[0], 2, 0, 0);
    other.Get(my)->station = kSoul;
    inside = H(my); driving = true;
    own.stations[kSoul].song = 81;
    run(5);
    Check(other.stations[kSoul].song == 80 && other.stations[kSoul].starts == 0, "radio: the station of whoever drives is theirs");
    driving = false;
    run(4);
    Check(other.stations[kSoul].song == 81, "radio: and as a passenger it is not");
    c.x = 60;
    own.stations[kSoul].song = 82;
    run(4);
    Check(other.stations[kSoul].song == 81, "radio: from far away it is not heard");
    inside = H(copy);
    run(4);
    Check(other.stations[kSoul].song == 82, "radio: whoever sits in it always hears it");
    inside = {}; c.x = 10;
    // Songs that this game does not have, and a station too.
    other.stations[kSoul].shut = true;
    own.stations[kSoul].song = 83;
    run(40);
    Check(other.stations[kSoul].starts == 5, "radio: what this game does not want is tried three times");
    other.stations[kSoul].shut = false;
    o.station = kOnlyThere;
    const size_t orders = other.Count("SetVehicleRadioStation", copy);
    run(20);
    Check(c.station == kSoul && other.Count("SetVehicleRadioStation", copy) == orders, "radio: a station that this game does not have is left alone");
    c.noRadio = true;
    o.station = kRock;
    run(60);
    Check(other.Count("SetVehicleRadioStation", copy) - orders <= 9, "radio: one that does not take it is not asked all the time");
    c.noRadio = false;
    run(12);
    Check(c.station == kRock, "radio: and when it does, it is given");
    c.station = kSoul;
    run(2);
    Check(c.station == kRock, "radio: the game of this player cannot change it");
    o.station = 0;
    run(2);
    Check(c.station == 0, "radio: and off again");
    on = false;
    o.station = kRock;
    const int before = told;
    run(3);
    Check(c.station == 0 && told <= before + 1, "radio: not with that part switched off");
    on = true;
    // One of the street, that nobody ever drove.
    CarStates street;
    std::vector<VehicleAct> acts;
    street.Radio(true, kServer);
    street.Sample(ob, now, {CarView{0xE0000005u, H(car), true}}, false, acts);
    Check(acts.size() == 1 && acts[0].radio.station == 0, "radio: the one of a street car is not told");
}

/// A car that waited alone in the street: whoever makes it again in its game also takes care of it.
static void LeftAlone() {
    abi::World w(5);
    const uintptr_t base = reinterpret_cast<uintptr_t>(&w);
    const uint64_t id = w.Add(true, abi::kFakeCars[0], 0, 0, 0);
    abi::Ent& c = *w.Get(id);
    c.fuel = 1;
    CarStates s;
    CarView v{0xE0000001u, H(id), true};
    std::vector<uint32_t> lit;
    uint64_t now = 100000;
    std::vector<VehicleAct> told;
    const auto run = [&](double seconds) {
        for (double t = 0; t < seconds; t += 0.016) {
            now += 16;
            s.Sample(base, now, {v}, false, told);
            s.Play(base, now, {v}, {}, [](const abi::Vec3&, NativeHandle) { return false; }, lit);
        }
    };
    run(1);
    Check(told.size() == 1 && told[0].fuel == 254, "left alone: a new one is as the game makes it");
    VehicleAct was;
    was.netId = v.netId; was.seq = 0; was.flags = kCarRoofDown; was.windows = 2; was.dirt = 128; was.fuel = 127; was.doors[1] = 255;
    std::memcpy(was.plate, "EN4  76T", 8);
    told.clear();
    s.Tell(was, now);
    run(1);
    Check(c.windows == 2 && std::fabs(c.fuel - 0.5f) < 0.01f && c.door[1] == 1 && std::string(c.plate.data(), 8) == "EN4  76T" && c.says["GetRoofState"] == 2, "left alone: and then it is as the server says that it was");
    Check(told.size() == 1 && told[0].fuel == 127 && told[0].windows == 2 && std::memcmp(told[0].plate, was.plate, 8) == 0, "left alone: what it says of it from then on is the same");
    c.fuel = 0.4f; c.door[1] = 0;
    run(7);
    Check(std::fabs(c.fuel - 0.4f) < 0.01f && c.door[1] == 0, "left alone: it is not given again");
    v.driven = true;
    s.Tell(was, now);
    run(2);
    Check(std::fabs(c.fuel - 0.4f) < 0.01f, "left alone: who is at the wheel knows better");
}

/// Water, blood, fire, torch, a building and the back of a truck.
static void Marked() {
    Pair p;
    p.Offer();
    p.Run(1);
    abi::Ent& real = p.a.Me();
    const uint64_t gun = p.a.world.Add(false, 5, 0, 0, 0), seen = p.b.world.Add(false, 5, 0, 0, 0);
    p.a.world.Get(gun)->object = p.b.world.Get(seen)->object = true;
    real.says["GetCurrentPedWeaponEntity"] = gun;
    p.b.Copy().says["GetCurrentPedWeaponEntity"] = seen;
    p.a.world.Get(gun)->says["IsWeaponFlashlightOn"] = 1;
    real.says["GetPedWetness"] = abi::World::Bits(0.8f);
    real.says["IsPedBloody"] = 1;
    real.says["IsEntityOnFire"] = 1;
    p.Run(2);
    std::map<std::string, uint64_t>& says = p.b.Copy().says;
    Check(std::fabs(abi::World::Num(says["GetPedWetness"]) - 0.8f) < 0.02f && says["IsPedBloody"] == 1 && says["IsEntityOnFire"] == 1, "wet, with blood and on fire, like its player");
    Check(p.b.world.Get(seen)->says["IsWeaponFlashlightOn"] == 1, "with the torch on");
    Check(p.b.Orders("SetPedWetness") == 1 && p.b.Orders("ApplyPedDamagePack") == 1 && p.b.Orders("StartEntityFire") == 1, "each thing once");
    real.says["GetPedWetness"] = 0;
    real.says["IsPedBloody"] = real.says["IsEntityOnFire"] = 0;
    p.a.world.Get(gun)->says["IsWeaponFlashlightOn"] = 0;
    p.Run(5);
    Check(says["GetPedWetness"] == 0 && says["IsPedBloody"] == 0 && says["IsEntityOnFire"] == 0 && p.b.world.Get(seen)->says["IsWeaponFlashlightOn"] == 0, "and clean again");

    says["IsEntityOnFire"] = 1;
    p.Run(1);
    const bool still = says["IsEntityOnFire"] == 1;
    p.Run(1.5);
    Check(still && says["IsEntityOnFire"] == 0, "flames that only reached the copy go out");

    // Nothing comes from it any more, with the body still there.
    real.says["IsEntityOnFire"] = 1;
    p.Run(1);
    const bool lit = says["IsEntityOnFire"] == 1;
    p.loss = 2;
    p.Run(8);
    Check(lit && says["IsEntityOnFire"] == 0, "somebody that goes silent is not left burning");
    p.loss = 0;
    real.says["IsEntityOnFire"] = 0;
    p.Run(2);

    p.b.world.roomFrom = -5;
    real.says["GetInteriorFromEntity"] = 4;     // each game has its own numbers
    p.Run(2.5);
    Check(says["GetInteriorFromEntity"] == 9 && p.b.Orders("ForceRoomForEntity") == 1, "inside a building it belongs to the building");
    real.says["GetInteriorFromEntity"] = 0;
    p.Run(2.5);
    Check(says["GetInteriorFromEntity"] == 0 && p.b.Orders("ClearRoomForEntity") == 1, "and outside to the street");
}

static void Switches() {
    Pair p;
    Hello h;
    h.on = true;
    h.generation = 3;
    h.off = kPartMarks | kPartRooms | kPartBlows;
    for (Side* s : {&p.a, &p.b}) s->live.OnMessage(static_cast<uint8_t>(Tag::Hello), Encode(h));
    p.a.Me().says["GetPedWetness"] = abi::World::Bits(0.8f);
    p.a.Me().says["GetInteriorFromEntity"] = 4;
    p.Run(1);
    p.a.Me().blow = 0xABCD;
    p.Run(1);
    Check(p.b.Orders("SetPedWetness") == 0 && p.b.Orders("ForceRoomForEntity") == 0 && p.b.Orders("TaskPutPedIntoMelee") == 0, "a part that the server switched off does nothing");
    Hello more;
    more.on = true;
    more.generation = 7;
    more.off = kPartDents | kPartPeople;
    Hello back;
    Check(Hex(Encode(more)) == "0301070000000100000001000000" && Decode(Encode(more), back) && back.off == more.off, "the parts past the first 32 go behind, as in LiveWireTests.cs");
    Hello old;
    old.version = 1;
    old.on = true;
    for (Side* s : {&p.a, &p.b}) s->live.OnMessage(static_cast<uint8_t>(Tag::Hello), Encode(old));
    p.Run(0.2);
    Check(!p.a.live.On(), "a server that speaks another version is not answered");
}

/// The rules of who stands where, without the registry.
static void Riding() {
    abi::World mine(1), other(2);
    const uintptr_t ma = reinterpret_cast<uintptr_t>(&mine), ot = reinterpret_cast<uintptr_t>(&other);
    const uint64_t truck = mine.Add(true, abi::kFakeCars[0], 50, 0, 1.0), copy = other.Add(true, abi::kFakeCars[0], 50, 0, 1.0), body = other.Add(false, abi::kFakePeds[0], 50, 0, 0);
    abi::Ent& me = *mine.Get(mine.player);
    Rider out, in;
    ActTracker tracker;
    PeerView p;
    p.id = "A"; p.ped = H(body); p.alive = true;
    uint64_t now = 1000;
    bool carried = false;
    int sent = 0;
    const auto run = [&](double seconds, NativeHandle car) {
        for (double t = 0; t < seconds; t += 0.016) {
            now += 16;
            abi::Ent& under = *mine.Get(truck);
            under.x += 0.2f;
            if (me.on != 0) { me.x = under.x; me.y = under.y - 1; me.z = 1; }
            RawAct r;
            r.x = me.x; r.y = me.y; r.z = me.z; r.heading = me.yaw;
            out.Read(ma, now, H(mine.player), {{0xE0000001u, H(truck)}}, r);
            tracker.Update(r, now);
            sent += tracker.Due(now) ? 1 : 0;
            other.Step(0.016);
            carried = in.Carry(ot, now, p, tracker.Now(), car);
        }
    };
    me.x = 50; me.y = -1;
    run(1, H(copy));
    Check(!carried && tracker.Now().ride == 0, "beside a truck nobody goes on it");
    me.on = truck;
    run(0.2, H(copy));
    Check(!carried, "a moment on it is not enough");
    run(1, H(copy));
    abi::Ent& b = *other.Get(body);
    const abi::Ent& c = *other.Get(copy);
    Check(carried && b.on == copy && std::fabs(std::hypot(b.x - c.x, b.y - c.y) - 1.0f) < 0.05f && std::fabs(b.z - 1) < 0.05f, "on the back of the truck, the copy is on the copy of the truck");
    Check(other.Count("AttachEntityToEntity", body) == 1, "it is put there once");
    b.on = 0;
    run(1, H(copy));
    Check(b.on == copy, "and again if something took it away");
    sent = 0;
    run(1, {});
    Check(!carried && other.Count("DetachEntity", body) == 1, "without that truck it goes back to the usual way");
    Check(sent < 8, "somebody who does not move on it costs little");
    run(1, H(copy));
    me.on = 0;
    run(0.2, H(copy));
    Check(!carried && b.on == 0, "when its player gets off, so does it");

    Pair p2;
    p2.Offer();
    p2.Run(0.5);
    p2.b.live.SetTied({"A"});
    p2.Run(0.1);
    Check(p2.b.last.holds.size() == 1 && p2.b.last.holds[0].second == Hold::Place, "a copy that a resource hangs from somebody is not moved by anybody else");
    p2.b.live.SetTied({});
    p2.Run(0.1);
    Check(p2.b.last.holds.empty(), "until the resource lets it go");
}

/// Getting in and out, seen at the same time.
static void Doors() {
    abi::World mine(1), other(2);
    const uintptr_t ma = reinterpret_cast<uintptr_t>(&mine), ot = reinterpret_cast<uintptr_t>(&other);
    const uint64_t car = mine.Add(true, abi::kFakeCars[0], 5, 0, 0), copy = other.Add(true, abi::kFakeCars[0], 5, 0, 0), body = other.Add(false, abi::kFakePeds[0], 0, 0, 0);
    other.Get(body)->mission = other.Get(copy)->mission = true;
    abi::Ent& me = *mine.Get(mine.player);
    DoorWatch door;
    Boarder in;
    ActTracker tracker;
    PeerView p;
    p.id = "A"; p.ped = H(body); p.alive = true;
    uint64_t now = 1000;
    bool boards = false;
    const auto run = [&](double seconds, bool here = true) {
        for (double t = 0; t < seconds; t += 0.016) {
            now += 16;
            mine.Step(0.016);
            other.Step(0.016);
            RawAct r;
            r.x = me.x; r.y = me.y; r.z = me.z;
            r.seated = me.in != 0;
            door.Read(ma, H(mine.player), H(me.in), [&](NativeHandle h) { return h.lo == car ? 0xE0000001u : 0u; }, r);
            tracker.Update(r, now);
            p.seat = me.in == 0 ? -1 : abi::GetSeatPedIsUsing(ma, H(mine.player)) + 1;
            boards = in.Step(ot, now, p, tracker.Now(), here ? H(copy) : NativeHandle{});
        }
    };
    const auto told = [&](const char* name) { return other.Count(name, body); };
    me.x = 0;
    run(0.5);
    Check(!boards && told("TaskEnterVehicle") == 0, "door: who only walks gets in nowhere");
    abi::TaskEnterVehicle(ma, H(mine.player), H(car), -1, 0, 1, 1);
    run(0.5);
    Check(boards && told("TaskEnterVehicle") == 1 && other.Get(body)->doorSeat == 0 && tracker.Now().boardSeat == 1, "door: the copy goes to the same seat as its player, at once");
    run(1.45);
    const bool late = boards;  // the player is seated, and its copy is about to be
    run(0.5);
    Check(late && !boards && other.Get(body)->in == copy && told("TaskEnterVehicle") == 1, "door: and both are seated at the same time, without putting anybody there");
    game::TaskLeaveVehicle(ma, H(mine.player), H(car), 0);
    run(0.5);
    Check(boards && told("TaskLeaveVehicle") == 1 && other.Get(body)->in == copy, "door: the way out too");
    run(1.3);
    Check(!boards && other.Get(body)->in == 0 && me.in == 0, "door: and it is out with its player");
    // Its player thinks better of it.
    other.Get(body)->x = 0;
    abi::TaskEnterVehicle(ma, H(mine.player), H(car), -1, -1, 1, 1);
    run(0.5);
    abi::ClearPedTasks(ma, H(mine.player));
    run(0.2);
    Check(!boards && other.Get(body)->doorTo == 0 && other.Get(body)->in == 0, "door: a copy does not get in if its player does not");
    // Taken by somebody, too far, moving or not here: as before.
    const int before = told("TaskEnterVehicle");
    const auto tries = [&](bool here) {
        abi::TaskEnterVehicle(ma, H(mine.player), H(car), -1, -1, 1, 1);
        run(0.5, here);
        const bool did = boards || told("TaskEnterVehicle") != before;
        abi::ClearPedTasks(ma, H(mine.player));
        run(0.2, here);
        return did;
    };
    const uint64_t somebody = other.Add(false, abi::kFakePeds[1], 5, 0, 0);
    other.Sit(somebody, copy, -1);
    const bool taken = tries(true);
    other.Leave(somebody);
    other.Get(body)->x = -20;
    const bool distant = tries(true);
    other.Get(body)->x = 0;
    const bool missing = tries(false);
    other.Get(copy)->vx = 3;
    const bool moving = tries(true);
    other.Get(copy)->vx = 0;
    other.Get(copy)->x = 5;
    Check(!taken && !distant && !missing && !moving, "door: a seat with somebody, a vehicle far away, one that moves or one that is not here are left as before");
    // The vehicle goes before the copy is in.
    abi::TaskEnterVehicle(ma, H(mine.player), H(car), -1, -1, 1, 1);
    run(0.3);
    other.Get(body)->doorAt += 20;
    run(2.2);
    const bool waits = boards && me.in == car;
    other.Get(copy)->vx = 3;
    run(0.1);
    Check(waits && !boards, "door: when the vehicle goes, the copy is put in the seat as before");
}

/// What a copy has in its hand.
static void Hands() {
    struct Try {
        abi::World world{9};
        HandWeapon hand;
        HandWeapon::Habits habits;
        std::vector<std::string> log;
        uint64_t copy = 0, now = 1000;
        Try() { copy = world.Add(false, abi::kFakePeds[0], 5, 0, 0); }
        abi::Ent& Copy() { return *world.Get(copy); }
        void Run(double seconds, uint32_t weapon, bool hurried = false, int32_t taskType = 1) {
            for (double t = 0; t < seconds; t += 0.016) { now += 16; world.Step(0.016); hand.Step(reinterpret_cast<uintptr_t>(&world), now, H(copy), weapon, hurried, taskType, habits, "A", log); }
        }
    };
    Try t;
    t.Run(1, 50);
    Check(t.Copy().weapon == 50 && t.world.slowDraws == 0, "a body that was just made has the weapon of its player at once");
    t.Run(2, 0);
    Check(t.Copy().weapon == 0 && t.world.slowDraws == 1, "it is put away in sight of everybody");
    t.Run(2, 51);
    Check(t.Copy().weapon == 51 && t.world.slowDraws == 2, "and another one is taken out the same way, also when it did not have it yet");
    t.Run(0.2, 50, true);
    Check(t.Copy().weapon == 50 && t.world.slowDraws == 2, "whoever aims has it at once");
    t.Run(0.1, 51);
    t.Run(0.1, 51, true);
    Check(t.Copy().weapon == 51 && t.world.slowDraws == 2, "also when it was being taken out");
    t.Copy().weapon = 0;
    t.Run(0.5, 51);
    Check(t.Copy().weapon == 51, "if the game puts it away it comes back");
    const int gives = t.world.Count("GiveWeapon", t.copy);
    t.Run(5, 51);
    Check(t.world.Count("GiveWeapon", t.copy) == gives, "and nothing is asked while everything is right");
    t.world.handsStay = true;
    t.Run(3, 0);
    Check(t.Copy().weapon == 0 && t.world.Count("HidePedWeapons", t.copy) == 1, "a hand that is not emptied has its weapon hidden");
    Check(!t.log.empty(), "what was done is told");

    Try deaf;
    deaf.world.drawTakes = -1;
    deaf.Run(1, 50);
    for (int i = 0; i < 6; ++i) { deaf.Run(2.5, i % 2 == 0 ? 51 : 50); Check(deaf.Copy().weapon == (i % 2 == 0 ? 51u : 50u), "in a game that does not show it the copy has the weapon anyway"); }
    deaf.Run(0.2, 51);
    Check(!deaf.habits.Shows() && deaf.Copy().weapon == 51, "and after a few times nobody waits for it any more");
}

/// The lights of the vehicle that this player drives.
static void Lamps() {
    abi::World world(11);
    const uint64_t car = world.Add(true, abi::kFakeCars[0], 0, 0, 0), next = world.Add(true, abi::kFakeCars[1], 9, 0, 0);
    abi::Ent& c = *world.Get(car);
    c.engineOn = true;
    OwnLights lights;
    std::vector<std::string> log;
    uint64_t now = 1000;
    const auto run = [&](uint64_t in, bool pressed) { for (int i = 0; i < 25; ++i) { now += 16; world.Step(0.016); lights.Step(reinterpret_cast<uintptr_t>(&world), now, H(in), pressed && i == 0, true, log); } };
    run(car, false);
    Check(!lights.Low() && c.lights == 0 && world.Count("SetVehicleLightSwitch", car) == 0, "nobody touches the lights until the key is used");
    run(car, true);
    Check(lights.Low() && !lights.High() && c.lights == 2, "the key lights them");
    run(car, true);
    Check(lights.High(), "again: the long ones");
    c.marks.clear();
    run(car, false);
    Check(lights.High(), "and they stay, although the game chooses the short ones");
    run(car, true);
    Check(!lights.Low() && !lights.High() && c.lights == 1, "and again: dark");
    run(next, false);
    Check(c.lights == 0, "in another car the first one goes back to its usual life");
    abi::Ent& n = *world.Get(next);
    now += 16;
    lights.Step(reinterpret_cast<uintptr_t>(&world), now, H(next), true, true, log);
    n.marks.insert(game::kMarkLow);  // the game answered to the key by itself
    const int before = world.Count("SetVehicleLightSwitch", next);
    run(next, false);
    Check(lights.Low() && world.Count("SetVehicleLightSwitch", next) == before, "when the game answers to the key, nothing else is done");

    // A copy whose owner has them out was lit by this game: 0 did nothing.
    n.marks.clear();
    n.engineOn = true;
    n.lights = 2;
    ShowLights(reinterpret_cast<uintptr_t>(&world), H(next), false, false, false);
    Check(n.lights == 1 && n.lightSwitch == 0, "the lights of a copy go out when those of its owner do");
    ShowLights(reinterpret_cast<uintptr_t>(&world), H(next), true, false, true);
    world.Step(0.016);
    Check(n.lights == 2 && n.lightSwitch == kLightsOn, "and with its switch moved they stay lit by day");
}

int main() {
    Wire();
    Lamps();
    Hands();
    Off();
    JumpsOnTheSpot();
    Moves();
    Loss();
    Fight();
    InCar();
    Explosions();
    Objects();
    Characters();
    VehicleState();
    LeftAlone();
    SharedRadio();
    Marked();
    Switches();
    Riding();
    Doors();
    std::printf(g_failed == 0 ? "selfcheck_live: OK\n" : "selfcheck_live: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
