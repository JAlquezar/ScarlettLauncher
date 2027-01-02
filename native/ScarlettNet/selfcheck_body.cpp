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

    Side(std::string name, uint32_t seed, Stage& s, unsigned print = 0, const motion::Person* like = nullptr) : id(std::move(name)), world(seed), stage(s), me(0, like), other(print, like) {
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
    std::function<void()> after;  // once the game of B has the body of the copy in its place
    double clock = 0;
    size_t poses = 0;
    // The worst while it is measured: the place and the bones of the copy against the instant of its player that is nearest.
    double place = 0, bones = 0, mean = 0;
    int frames = 0;

    static Stage& StageOf(int i) { static Stage s[2]; s[i].Clear(); return s[i]; }
    explicit Pair(unsigned print = 0, const motion::Person* like = nullptr) : a("A", 1, StageOf(0), 0, like), b("B", 2, StageOf(1), print, like) { a.Me().x = 0; b.Me().x = 6; b.Copy().x = 0; a.Copy().x = 6; }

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
            if (after) after();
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

/// An arm that the game moves after the posture is seen in the log with its name.
static void Arms() {
    std::printf("the arms, as they come out\n");
    const motion::Person person;
    auto p = std::make_unique<Pair>(0, &person);
    for (size_t i = 0; i < person.names.size(); ++i) p->b.Copy().boneOf[bones::TagOf(person.names[i])] = static_cast<int32_t>(i);
    p->Offer();
    const auto told = [&] { std::string last; for (const std::string& l : p->b.logs) if (l.find("arms looked at") != std::string::npos) last = l; p->b.logs.clear(); return last; };
    p->Run(13, {}, 0.1f);
    const std::string good = told();
    Check(good.find("as they were put") != std::string::npos, "the arms of a copy come out as they were put: " + good);
    p->after = [&] { p->b.other.Pull(person.Bone("SKEL_L_UpperArm"), body::About(1, 0, 0, 0.6f)); };
    p->Run(21, {}, 0.1f);
    const std::string bad = told();
    Check(bad.find("L_UpperArm") != std::string::npos && bad.find("R_UpperArm") == std::string::npos && bad.find(" 34 deg") != std::string::npos, "and one that somebody pulls is told: " + bad);
}

/// A street with people: this game moves some of them, and the other one has their copies.
struct Street {
    struct Person { uint64_t here = 0, there = 0; std::unique_ptr<Doll> doll = std::make_unique<Doll>(), copy = std::make_unique<Doll>(); bool looked = true, legs = true; double since = 0; };
    abi::World one{11}, two{12};
    Stage& first;
    Stage& second;
    PeoplePoses tells, shows;
    std::vector<Person> people;
    std::string owner = "A";
    std::vector<PeerView> watcher;
    double clock = 0, ms = 5000;
    size_t told = 0, bytes = 0, most = 0, loose = 0;
    std::map<uint32_t, int> each, shown;
    double mean = 0, worst = 0, place = 0;
    int frames = 0;
    bool deaf = false;

    static Stage& StageOf(int i) { static Stage s[2]; s[i].Clear(); return s[i]; }
    Street() : first(StageOf(0)), second(StageOf(1)) { PeerView p; p.id = "B"; p.x = 10; watcher.push_back(p); }
    static uintptr_t Base(abi::World& w) { return reinterpret_cast<uintptr_t>(&w); }
    static NativeHandle Of(uint64_t ent) { return abi::H(ent); }

    uint32_t Add(float x, float y = 0) {
        Person p;
        p.here = one.Add(false, abi::kFakePeds[0], x, y, 0);
        p.there = two.Add(false, abi::kFakePeds[0], x, y, 0);
        one.Get(p.here)->skeleton = p.doll->Skeleton();
        two.Get(p.there)->skeleton = p.copy->Skeleton();
        p.since = static_cast<double>(people.size());
        people.push_back(std::move(p));
        return static_cast<uint32_t>(people.size());
    }
    std::vector<NpcView> Views(bool mine) {
        std::vector<NpcView> out;
        for (size_t i = 0; i < people.size(); ++i) {
            const abi::Ent& e = *one.Get(people[i].here);
            NpcView n;
            n.netId = static_cast<uint32_t>(i + 1);
            n.ped = Of(mine ? people[i].here : people[i].there);
            n.mine = mine;
            n.owner = owner;
            n.alive = e.health > 0;
            n.x = e.x; n.y = e.y; n.z = e.z; n.vx = e.vx; n.vy = e.vy;
            out.push_back(n);
        }
        return out;
    }
    void Run(double seconds) {
        for (double t = 0; t < seconds; t += 0.016) {
            clock += 0.016; ms += 16;
            share::TheShare().Frame(static_cast<uint64_t>(ms));
            for (Person& p : people) {
                abi::Ent& e = *one.Get(p.here);
                e.x += e.vx * 0.016f;
                if (p.looked) p.doll->Frame(clock + p.since, 1.0f, first);
            }
            first.Begin();
            std::vector<Bytes> out;
            tells.Tell(Base(one), ms, first, Views(true), watcher, out);
            first.End();
            loose = (std::max)(loose, out.size());
            for (Bytes& b : out) {
                ++told; bytes += b.size(); most = (std::max)(most, b.size());
                ++each[static_cast<uint32_t>(b[0])];
                if (!deaf) shows.Hear(b, ms);
            }
            second.Begin();
            shows.Begin(ms);
            for (const NpcView& n : Views(false)) {
                if (shows.Show(Base(two), ms, second, n) == nullptr) continue;
                ++shown[n.netId];
                abi::Ent& c = *two.Get(people[n.netId - 1].there);
                const body::Guide::Move m = shows.Lead(n.netId, ms, abi::Vec3{c.x, c.y, c.z});
                if (m.any) { c.x = static_cast<float>(m.x); c.y = static_cast<float>(m.y); c.z = static_cast<float>(m.z); }
            }
            second.End();
            for (size_t i = 0; i < people.size(); ++i) {
                Person& p = people[i];
                p.copy->Frame(clock * 1.3 + 2, 0.5f, second);
                if (shown.count(static_cast<uint32_t>(i + 1)) == 0) continue;
                // Against its character a little before: the time that it waits, whatever it is.
                double best = 9, limb = 9;
                for (double ago = 0; ago < 0.5; ago += 0.01) {
                    Doll then;
                    then.Animate(clock + p.since - ago);
                    then.Muscles();
                    then.Compose();
                    const auto off = p.copy->Off(then);
                    if (off.first < best) { best = off.first; limb = off.second; }
                }
                mean += best; worst = (std::max)(worst, limb); ++frames;
            }
        }
    }
    void Reset() { told = bytes = most = loose = 0; each.clear(); shown.clear(); mean = worst = 0; frames = 0; }
};

static void OnTheStreet() {
    std::printf("the people of the street\n");
    {
        auto s = std::make_unique<Street>();
        s->Add(4); s->Add(6);
        s->Run(1.5);   // first it learns who moves each bone
        s->Reset();
        s->Run(1.5);
        Check(s->shown.size() == 2 && s->mean / s->frames < 0.02 && s->worst < 0.12, "a copy has the body of its character: " + F(1000 * s->mean / (std::max)(1, s->frames), 1) + " mm on average, " + F(1000 * s->worst, 0) + " the worst");
        Check(s->each[1] >= 15 && s->each[1] <= 18, "about eleven times each second: " + std::to_string(s->each[1]) + " in a second and a half");
        Check(s->most <= 450, "and with few bytes: " + std::to_string(s->told != 0 ? s->bytes / s->told : 0) + " on average, " + std::to_string(s->most) + " at the most");
        s->one.Get(s->people[0].here)->vx = 2;
        s->Run(2);
        const float there = s->two.Get(s->people[0].there)->x, here = s->one.Get(s->people[0].here)->x;
        Check(here - there > 0 && here - there < 0.6f, "whoever walks is where its feet are: " + F(here - there) + " m behind, which is what its posture waits");
        s->one.Get(s->people[0].here)->health = 0;
        s->Reset();
        s->Run(1);
        Check(s->each[1] == 0 && s->shown[1] < 3, "whoever dies falls in each game with its own weight");
    }
    {
        auto s = std::make_unique<Street>();
        for (int i = 0; i < 30; ++i) s->Add(static_cast<float>(2 * i));
        s->Run(1.5);
        s->Reset();
        s->Run(1);
        size_t some = 0; bool nearest = true;
        for (const auto& kv : s->each) { some += kv.second > 0; nearest = nearest && std::fabs(s->one.Get(s->people[kv.first - 1].here)->x - 10) <= 11; }
        Check(some == PeoplePoses::kTold && nearest, "with thirty people, the ten that are nearest to the other player");
        Check(s->loose <= PeoplePoses::kEachFrame, "never more than two in the same frame");
        s->watcher[0].x = 200;
        s->Run(0.5);
        s->Reset();
        s->Run(1);
        Check(s->told == 0, "and nobody when nobody is near to see it");
    }
    {
        auto s = std::make_unique<Street>();
        s->Add(4);
        s->Run(1.5);
        s->people[0].looked = false;   // the game stops animating who is behind the camera
        s->Run(0.3);
        s->Reset();
        s->Run(2);
        Check(s->told == 0, "a body that this game does not animate is not told: it would be a statue");
        s->shown.clear();
        s->Run(0.5);
        Check(s->shown.empty() && s->second.Taken() == 0, "and its copy moves by itself meanwhile");
        s->people[0].looked = true;
        s->Run(0.8);
        s->Reset();
        s->Run(1);
        Check(s->each[1] > 8 && s->shown[1] > 40, "until it is seen again");
        s->owner = "C";
        s->shown.clear();
        s->deaf = true;
        s->Run(0.5);
        Check(s->shown.empty(), "what the one before told is forgotten when it changes hands");
        s->deaf = false;
        s->Run(0.5);
        Check(s->shown[1] > 10, "and the new one is heard");
    }
    {
        PeoplePoses p;
        Bytes noise(200);
        uint32_t seed = 7;
        for (int i = 0; i < 20000; ++i) {
            for (uint8_t& b : noise) { seed = seed * 1664525u + 1013904223u; b = static_cast<uint8_t>(seed >> 24); }
            p.Hear(Bytes(noise.begin(), noise.begin() + static_cast<std::ptrdiff_t>(seed % noise.size())), i);
        }
        Check(!p.Any(), "noise is nobody");
    }
}

/// A resource brings a movement of its own: it is put on the body of its player, and the others see it by the usual way.
static void Brings() {
    std::printf("movements of the resources\n");
    const motion::Person person;
    const auto made = [](double lift) {
        motion::Film film;
        film.step = 0.05;
        for (int i = 0; i <= 60; ++i) {
            film.Add({0, 0, 1.0f});
            const double t = (std::min)(1.0, i / 10.0);
            film.frames.back()[film.Of(motion::Part::UpperArm, 1)] = motion::Round({0, 1, 0}, -lift * t);  // the arms are open: this raises or lowers it
            film.frames.back()[film.Of(motion::Part::Forearm, 1)] = motion::Round({0, 0, 1}, 0.8 * t);
        }
        std::string why;
        auto m = motion::Motion::Read(film.Text(), why);
        Check(m != nullptr, "the movement is read " + why);
        return m;
    };
    const auto up = made(1.3), down = made(-1.3);
    auto p = std::make_unique<Pair>(0, &person);
    Check(!p->a.live.Play(H(p->a.world.player), up, person.where, {}), "without the postures there is no movement: nobody would see it");
    p->Offer();
    p->Run(3);
    std::vector<bool> taught;
    for (int i = 0; i < Doll::kCommon; ++i) taught.push_back(p->a.stage.Who().Animated(i));
    const auto arm = [&](const Doll& d) { return motion::Unit(d.Placed(person.Bone("SKEL_R_Forearm")) - d.Placed(person.Bone("SKEL_R_UpperArm"))); };
    const auto me = H(p->a.world.player);
    Check(p->a.live.Play(me, up, person.where, {}), "a movement begins");
    p->Run(0.6);
    p->Reset();
    p->Run(1.2);
    const body::Spot mine = arm(p->a.me), seen = arm(p->b.other);
    Check(mine.z > 0.93f && std::fabs(mine.x) < 0.35f, "the arm of its player goes up: " + F(mine.x) + " " + F(mine.z));
    Check(motion::Dot(mine, seen) > 0.999f, "and the one of the copy in the other game");
    Check(p->bones < 0.06, "the whole body is the same in both: " + F(p->bones * 1000, 0) + " mm the worst");
    motion::Moving now;
    Check(p->a.live.Plays(me, now) && now.at > 1.6 && now.at < 2.0 && std::fabs(now.length - 3) < 0.01 && !now.ends, "it is known where it goes: " + F(now.at));
    Check(p->a.live.Play(me, down, person.where, {}), "another one takes its place");
    body::Spot last = arm(p->a.me);
    float jump = 0;
    p->Run(0.8, [&](double) { const body::Spot is = arm(p->a.me); jump = (std::max)(jump, body::Apart(is, last)); last = is; });
    Check(arm(p->a.me).z < -0.9f && jump < 0.45f, "without a jump between both: " + F(jump));
    p->Run(2.6);
    Check(!p->a.live.Plays(me, now), "it ends by itself");
    bool same = true;
    for (int i = 0; i < Doll::kCommon; ++i) same = same && taught[i] == p->a.stage.Who().Animated(i);
    Check(same, "what was learnt of the body is still known");
    motion::How again;
    again.again = true;
    p->a.live.Play(me, up, person.where, again);
    p->Run(7);
    Check(p->a.live.Plays(me, now) && now.at < 3.01, "one that begins again goes on");
    p->a.live.StopPlay(me, 200);
    p->Run(0.4);
    Check(!p->a.live.Plays(me, now) && p->a.stage.Taken() == 1, "until it is told to stop");
    motion::Places none;
    none.fill(-1);
    p->a.live.Play(me, up, none, {});
    p->Run(0.1);
    Check(!p->a.live.Plays(me, now) && std::any_of(p->a.logs.begin(), p->a.logs.end(), [](const std::string& l) { return l.find("cannot be put on a body") != std::string::npos; }), "on a body without those bones it is not put, and the log says why");
}

int main() {
    Brings();
    Walks();
    Leaps();
    Fights();
    Backs();
    Details();
    Arms();
    OnTheStreet();
    std::printf("selfcheck_body: %d failed\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
