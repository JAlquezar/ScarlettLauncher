// SPDX-License-Identifier: Apache-2.0
// Development tool: two invented games whose players have a skeleton. What one does with the body has to be seen on its copy in the
// other, without any order to jump, to hit or to fall. Build and run: selfcheck.ps1. It never becomes part of the plugin.
#define SCARLETT_FAKE_GAME
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "LiveSync.h"
#include "fake_doll.h"

#include <cstdio>

using namespace scarlett;
using namespace scarlett::live;
using abi::H;
using body::Doll;
using body::Stage;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }
static std::string F(double v, int digits = 2) { char t[40]; std::snprintf(t, sizeof(t), "%.*f", digits, v); return t; }

struct Side {
    std::string id;
    abi::World world;
    ent::EntitySync entities;
    LiveSync live{entities};
    Stage& stage;
    Doll me, other;       // the skeleton of this player, and the one of the copy
    uint64_t copy = 0;
    LiveSync::Result last;
    std::vector<std::string> logs, talking;

    Side(std::string name, uint32_t seed, Stage& s, unsigned print = 0) : id(std::move(name)), world(seed), stage(s), other(print) {
        entities.SetSelf(id);
        live.Bodies().SetStage(s);
        copy = world.Add(false, abi::kFakePeds[0], 5, 0, 0);
        world.Get(copy)->mission = true;
        Me().skeleton = me.Skeleton();
        Copy().skeleton = other.Skeleton();
    }
    uintptr_t Base() { return reinterpret_cast<uintptr_t>(&world); }
    abi::Ent& Me() { return *world.Get(world.player); }
    abi::Ent& Copy() { return *world.Get(copy); }
    int Orders(const char* name) { return world.Count(name, copy); }
};

/// How a player was at a moment, to compare with what is shown later.
struct Instant { uint64_t ms = 0; float x = 0, y = 0, z = 0; std::vector<body::Spot> bones; };

struct Pair {
    Side a, b;
    bool agreed = true;
    std::vector<Instant> film;
    double clock = 0;
    size_t poses = 0;
    // The worst while it is measured: the place and the bones of the copy against the instant of its player that is nearest.
    double place = 0, bones = 0, mean = 0;
    int frames = 0;

    static Stage& StageOf(int i) { static Stage s[2]; s[i].Clear(); return s[i]; }
    explicit Pair(unsigned print = 0) : a("A", 1, StageOf(0)), b("B", 2, StageOf(1), print) { a.Me().x = 0; b.Me().x = 6; b.Copy().x = 0; a.Copy().x = 6; }

    void Offer(uint32_t off = 0) {
        Hello h;
        h.on = true;
        h.generation = 3;
        h.off = off;
        for (Side* s : {&a, &b}) {
            s->live.OnMessage(static_cast<uint8_t>(Tag::Hello), Encode(h));
            s->live.OnMessage(static_cast<uint8_t>(Tag::PlayerCard), Encode(PlayerCard{7, "A"}));
            s->live.OnMessage(static_cast<uint8_t>(Tag::PlayerCard), Encode(PlayerCard{9, "B"}));
        }
    }
    void See(Side& s, Side& from, uint64_t now) {
        const abi::Ent& o = from.Me();
        PeerView p;
        p.id = from.id;
        p.ped = H(s.copy);
        p.alive = o.health > 0;
        p.x = o.x; p.y = o.y; p.z = o.z; p.heading = o.yaw; p.vx = o.vx; p.vy = o.vy; p.vz = o.vz;
        LiveSync::Frame f;
        f.base = s.Base();
        f.now = now;
        f.ped = H(s.world.player);
        f.pos = abi::GetEntityCoords(f.base, f.ped);
        f.postures = agreed;
        f.talking = s.talking;
        s.last = s.live.Step(f, {p});
        for (std::string& line : s.live.TakeLogs()) s.logs.push_back(std::move(line));
    }
    void Carry(Side& from, Side& to, uint16_t slot) {
        for (LiveSync::Out& o : from.live.TakeOutgoing()) {
            if (o.tag == static_cast<uint8_t>(Tag::Hello)) continue;
            if (o.tag == static_cast<uint8_t>(Tag::PlayerAct)) { PlayerAct m; Decode(o.payload, m); m.player = from.id; o.payload = Encode(m); }
            if (o.tag == static_cast<uint8_t>(Tag::Posture)) { o.payload[0] = static_cast<uint8_t>(slot); o.payload[1] = 0; ++poses; }
            to.live.OnMessage(o.tag, std::move(o.payload));
        }
    }
    void Run(double seconds, const std::function<void(double)>& act = {}, float size = 1.0f) {
        for (double t = 0; t < seconds; t += 0.016) {
            abi::ClockAhead() += 16;
            clock += 0.016;
            if (act) act(t);
            const uint64_t now = ent::EntitySync::Clock();
            for (Side* s : {&a, &b}) { s->world.Step(0.016); s->Me().x += s->Me().vx * 0.016f; }  // it only moves the others
            a.me.Frame(clock, size, a.stage);
            b.me.Frame(clock * 0.7, 0.2f, b.stage);
            Instant i;
            i.ms = now; i.x = a.Me().x; i.y = a.Me().y; i.z = a.Me().z;
            for (int k = 0; k < Doll::kTotal; ++k) i.bones.push_back(a.me.slotOf[k] >= 0 ? a.me.Placed(k) : body::Spot{});
            film.push_back(std::move(i));
            if (film.size() > 60) film.erase(film.begin());
            See(a, b, now);
            See(b, a, now);
            a.other.Frame(clock, 0.5f, a.stage);
            b.other.Frame(clock * 1.3 + 2, 0.5f, b.stage);
            Carry(a, b, 7);
            Carry(b, a, 9);
            Measure();
        }
    }
    void Measure() {
        const abi::Ent& c = b.Copy();
        double best = 1e9, bones_ = 0, mean_ = 0;
        for (const Instant& i : film) {
            double sum = 0, most = 0; int n = 0;
            for (int k = 0; k < Doll::kTotal; ++k) {
                if (b.other.slotOf[k] < 0) continue;
                const double d = body::Apart(b.other.Placed(k), i.bones[k]);
                sum += d; most = (std::max)(most, d); ++n;
            }
            const double at = std::sqrt((c.x - i.x) * (c.x - i.x) + (c.y - i.y) * (c.y - i.y) + (c.z - i.z) * (c.z - i.z));
            if (sum / n + 0.1 * at < best) { best = sum / n + 0.1 * at; bones_ = most; mean_ = sum / n; place_ = at; }
        }
        place = (std::max)(place, place_);
        bones = (std::max)(bones, bones_);
        mean += mean_;
        ++frames;
    }
    void Reset() { place = bones = mean = 0; frames = 0; }
    double Mean() const { return frames > 0 ? mean / frames : 9; }

private:
    double place_ = 0;
};

static void Walks() {
    std::printf("walking\n");
    auto p = std::make_unique<Pair>();
    p->Offer();
    p->Run(3);
    Check(p->poses > 20, "both tell how their bodies are: " + std::to_string(p->poses));
    p->Reset();
    p->Run(4, [&](double) { p->a.Me().vx = 3; p->a.Me().yaw = 1.2f; });
    Check(p->Mean() < 0.01 && p->bones < 0.06, "the copy has the posture of its player: " + F(p->Mean() * 1000, 1) + " mm on average, " + F(p->bones * 1000, 0) + " the worst");
    Check(p->place < 0.25, "and goes where its player went: " + F(p->place) + " m at the most");
    Check(p->b.last.posed.size() == 1 && p->b.last.holds.empty(), "it is told to walk by the usual orders, in its own place");
    Check(std::fabs(p->b.Copy().yaw - 1.2f) < 0.01f, "and looks where its player looks");
}

static void Leaps() {
    std::printf("jumping\n");
    auto p = std::make_unique<Pair>();
    p->Offer();
    p->Run(3);
    for (const double speed : {0.0, 5.0}) {
        p->Run(1, [&](double) { p->a.Me().vx = static_cast<float>(speed); });
        p->Reset();
        float top = 0;
        bool held = false;
        p->Run(1.4, [&](double t) {
            abi::Ent& me = p->a.Me();
            const double z = t < 0.2 ? 0 : 4.0 * (t - 0.2) - 4.9 * (t - 0.2) * (t - 0.2);
            if (z >= 0 && t < 1.05) { me.says["IsPedJumping"] = 1; if (z > 0) me.says["IsEntityInAir"] = 1; } else { me.says.erase("IsPedJumping"); me.says.erase("IsEntityInAir"); }
            me.z = static_cast<float>((std::max)(0.0, z));
            me.vz = z > 0 ? static_cast<float>(4.0 - 9.8 * (t - 0.2)) : 0.0f;
            top = (std::max)(top, p->b.Copy().z);
            held = held || (!p->b.last.holds.empty() && p->b.last.holds[0].second == Hold::Posed);
        });
        p->a.Me().z = p->a.Me().vz = 0;
        p->Run(0.5);
        Check(top > 0.70 && top < 0.95, "a jump at " + F(speed, 0) + " m/s goes as high as the one of its player, who went up 0.82 m: " + F(top) + " m");
        Check(p->place < 0.30 && p->Mean() < 0.012, "at the same time and in the same place: " + F(p->place) + " m at the most, " + F(p->Mean() * 1000, 1) + " mm each bone");
        Check(held, "nobody else moves it meanwhile");
        Check(std::fabs(p->b.Copy().z) < 0.1, "and it is on the ground afterwards: " + F(p->b.Copy().z) + " m");
    }
    Check(p->b.Orders("TaskJump") + p->b.Orders("TaskJumpTo") + p->b.Orders("TaskJumpOwn") == 0, "without any order to jump");
}

static void Fights() {
    std::printf("hitting and falling\n");
    auto p = std::make_unique<Pair>();
    p->Offer();
    p->Run(3);
    p->Reset();
    p->a.Me().blow = 0x1234;
    p->a.Me().blowSet = 0x55;
    p->Run(0.8);
    p->a.Me().blow = 0;
    Check(p->Mean() < 0.01, "a punch is seen in the posture: " + F(p->Mean() * 1000, 1) + " mm each bone");
    p->Run(0.5);
    p->Reset();
    p->a.Me().ragdoll = true;
    p->Run(1.5, [&](double) { p->a.Me().vx = 1; });
    p->a.Me().ragdoll = false;
    p->a.Me().vx = 0;
    p->Run(1);
    Check(p->place < 0.3 && p->Mean() < 0.01, "whoever rolls on the ground is seen rolling: " + F(p->place) + " m, " + F(p->Mean() * 1000, 1) + " mm each bone");
    int orders = 0;
    for (const abi::World::Order& o : p->b.world.orders) if (o.ent == p->b.copy && (o.name.find("Knocked") != std::string::npos || o.name.find("Combat") != std::string::npos || o.name.find("Melee") != std::string::npos)) ++orders;
    Check(orders == 0, "without orders to fight or to fall");
}

static void Backs() {
    std::printf("when it cannot be\n");
    const auto jumps = [](Pair& p) {
        p.Run(2, [&](double t) { abi::Ent& me = p.a.Me(); if (t > 0.1 && t < 0.9) { me.says["IsPedJumping"] = 1; me.z = 0.4f; } else { me.says.erase("IsPedJumping"); me.z = 0; } });
        return p.b.Orders("TaskJump") + p.b.Orders("TaskJumpTo") + p.b.Orders("TaskJumpOwn");
    };
    {
        auto p = std::make_unique<Pair>();
        p->Offer(kPartPosture);
        p->Run(3);
        Check(p->poses == 0 && jumps(*p) > 0, "switched off in the server, the copy jumps with an order, as before");
    }
    {
        auto p = std::make_unique<Pair>();
        p->agreed = false;
        p->Offer();
        p->Run(3);
        Check(p->poses == 0 && jumps(*p) > 0, "with an older server too");
    }
    {
        auto p = std::make_unique<Pair>(1);
        p->Offer();
        p->Run(3);
        const bool told = std::any_of(p->b.logs.begin(), p->b.logs.end(), [](const std::string& l) { return l.find("not the one of its player") != std::string::npos; });
        Check(told && p->b.last.posed.empty() && jumps(*p) > 0, "a copy with another skeleton does not take it, and the log says so");
    }
    {
        auto p = std::make_unique<Pair>();
        p->Offer();
        p->Run(3);
        Check(p->b.last.posed.size() == 1, "it has the posture");
        p->a.Me().health = 0;
        p->Run(0.3);
        Check(p->b.last.posed.empty() && p->b.stage.Taken() == 0, "who dies falls in each game with its own weight");
        p->a.Me().health = 200;
        p->Run(1);
        Check(p->b.last.posed.size() == 1, "and has it again when back");
        p->b.live.CleanupAll(p->b.Base());
        Check(p->b.stage.Idle(), "and nothing is left when the session ends");
    }
}

static void Details() {
    std::printf("the details\n");
    {
        FallenWatch w;
        Check(w.Step(true, true, 1000) == FallenWatch::Do::Nothing && w.Step(true, true, 2900) == FallenWatch::Do::Nothing && w.Step(true, true, 3000) == FallenWatch::Do::Free &&
            w.Step(true, true, 3100) == FallenWatch::Do::Nothing && w.Step(true, true, 4500) == FallenWatch::Do::Again && w.Step(true, true, 8000) == FallenWatch::Do::Nothing, "a copy on the ground: two seconds, freed, and then made again");
        FallenWatch both;
        both.Step(true, true, 1000);
        both.Step(true, false, 2500);
        Check(both.Step(true, true, 3200) == FallenWatch::Do::Nothing, "while its player is down too, it stays there");
    }
    {
        auto p = std::make_unique<Pair>();
        p->Offer();
        p->Run(2);
        int again = 0;
        p->Run(5, [&](double) { p->b.Copy().ragdoll = true; again += static_cast<int>(p->b.last.again.size()); });
        Check(again == 1 && p->b.Orders("PlayFacialAnim") == 0, "the copy that does not get up is asked for again, once: " + std::to_string(again));
    }
    {
        auto p = std::make_unique<Pair>();
        p->Offer();
        p->Run(2);
        p->b.talking = {"A"};
        p->Run(6);
        const int first = p->b.Orders("PlayFacialAnim");
        Check(first >= 2 && first <= 6 && p->b.world.Count("RequestAnimDict", 0) >= 1, "the mouth of whoever talks moves: " + std::to_string(first) + " clips in six seconds");
        p->b.talking.clear();
        p->Run(3);
        Check(p->b.Orders("PlayFacialAnim") == first, "and stops with the voice");
        p->Offer(kPartFaces);
        p->b.talking = {"A"};
        p->Run(3);
        Check(p->b.Orders("PlayFacialAnim") == first, "switched off in the server, it does not move");
    }
}

int main() {
    Walks();
    Leaps();
    Fights();
    Backs();
    Details();
    std::printf("selfcheck_body: %d failed\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
