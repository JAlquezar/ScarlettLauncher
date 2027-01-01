// SPDX-License-Identifier: Apache-2.0
// Development tool, without the game: the dents of the vehicles and the objects that somebody pushes, between two invented
// worlds with a server in between that keeps what it hears. It never becomes part of the plugin.
#define SCARLETT_FAKE_GAME
#include "fake_game.h"

#include "LiveDents.h"
#include "LivePushed.h"
#include "FrameWatch.h"
#include "PadPoll.h"
#include "NetWatch.h"

#include <cstdio>

using namespace scarlett;
using namespace scarlett::live;
using abi::H;

static int g_failed = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

static uintptr_t Base(abi::World& w) { return reinterpret_cast<uintptr_t>(&w); }

static void Shapes() {
    Shape s;
    for (int i = 0; i < 400; ++i) s.points.push_back(Shape::Point{static_cast<int16_t>(i), static_cast<int16_t>(-i), 7});
    s.groups = {0, 3, 9};
    s.loose = {5};
    std::vector<ShapePart> parts = Split(1, 4, s);
    ShapeJoin join;
    Shape got;
    Check(parts.size() == 3 && !join.Add(parts[2], got) && !join.Add(parts[0], got) && !join.Add(parts[0], got) && join.Add(parts[1], got) && Shape::Apart(s, got) == 0, "a shape in three pieces, in any order");
    std::vector<ShapePart> next = Split(1, 5, s);
    Check(!join.Add(next[0], got) && !join.Add(next[1], got) && !join.Add(parts[2], got), "pieces of two versions do not mix");
    Bytes b = Encode(s);
    b.pop_back();
    Shape bad = s;
    bad.groups = {3, 3, 9};
    Shape lost;
    lost.points = {{1, 1, 1}};
    Check(!Decode(b, got) && !Decode(Encode(bad), got) && !Decode(Encode(lost), got) && Decode(Encode(Shape{}), got) && got.Whole(), "what is not a shape is refused");
    Shape moved = s;
    moved.points[9].z = 27;
    Check(Shape::Apart(s, moved) == 20 && std::isinf(Shape::Apart(s, Shape{})) && Shape::MoreLost(s, moved) == false, "how far apart two of them are");
}

struct Car2 {
    abi::World a{1}, b{2};
    Dents da, db;
    uint64_t real = 0, copy = 0, now = 5000;
    abi::Vec3 me{};
    int parts = 0;
    std::vector<uint32_t> repaired;
    bool deliver = true, taken = false;

    Car2() { real = a.Add(true, abi::kFakeCars[0], 10, 0, 0); copy = b.Add(true, abi::kFakeCars[0], 10, 0, 0); }
    abi::Ent& Real() { return *a.Get(real); }
    abi::Ent& Copy() { return *b.Get(copy); }
    static bool Same(const abi::Ent& x, const abi::Ent& y) {
        if (x.bent.size() != y.bent.size() || x.loose != y.loose) return false;
        for (size_t i = 0; i < x.bent.size(); ++i) for (int k = 0; k < 3; ++k) if (std::fabs(x.bent[i][k] - y.bent[i][k]) > 0.006f) return false;
        return true;
    }
    void Run(double seconds) {
        for (double t = 0; t < seconds; t += 0.016) {
            now += 16;
            const CarView va{7, H(real), !taken, false}, vb{7, H(copy), taken, false};
            Turn(a, da, va, db);
            Turn(b, db, vb, da);
        }
    }
    void Turn(abi::World& w, Dents& d, const CarView& v, Dents& other) {
        std::vector<ShapePart> out;
        d.Sample(Base(w), now, me, {v}, out);
        d.Play(Base(w), now, me, {v}, repaired);
        parts += static_cast<int>(out.size());
        if (deliver) for (const ShapePart& p : out) { ShapePart back; if (Decode(Encode(p), back)) other.Tell(back, now); }
    }
};

static void Bent() {
    Car2 c;
    c.Run(5);
    Check(c.parts == 0 && c.b.orders.empty(), "a car that nobody touched costs nothing");
    for (int i = 0; i < 156; ++i) c.Real().bent.push_back({0.01f * i, 1.0f, 0.5f});
    c.Run(3);
    Check(Car2::Same(c.Real(), c.Copy()) && c.parts == 2, "a dent is the same in the other game");
    const int after = c.parts;
    c.Real().bent[3][0] += 0.002f;
    c.Run(4);
    Check(c.parts == after, "two millimetres are not news");
    c.Real().bent[3][0] += 0.05f;
    c.Real().loose = {0x111, 0x222};
    c.Run(3);
    Check(Car2::Same(c.Real(), c.Copy()) && c.Copy().loose.size() == 2, "another blow, and two parts less");

    // Something that only the other game saw.
    const size_t fixes = c.repaired.size();
    c.Copy().bent[10][1] += 0.2f;
    c.Run(3);
    Check(!Car2::Same(c.Real(), c.Copy()), "a bump on the copy waits for its owner");
    c.Run(6);
    Check(Car2::Same(c.Real(), c.Copy()), "and goes away when the owner says nothing");
    c.Copy().vx = 12;
    c.Copy().loose.push_back(0x333);
    for (int i = 0; i < 60; ++i) { c.Copy().vx = 12; c.Run(0.15); }
    Check(c.repaired.size() == fixes, "a part that only came off there does not make a car whole again while it drives");
    c.Copy().vx = 0;
    c.Run(9);
    Check(Car2::Same(c.Real(), c.Copy()) && c.repaired.size() == fixes + 1, "a part that only came off there is put back with a repair");

    abi::SetVehicleFixed(Base(c.a), H(c.real));
    c.Run(3);
    Check(c.Copy().bent.empty() && c.Copy().loose.empty() && c.repaired.size() == fixes + 2, "repaired: the copy too");
    c.Run(10);
    Check(c.repaired.size() == fixes + 2, "once");

    // The copy loses a part, and before it can get it back there is news of a dent.
    Car2 d;
    d.Run(5);
    d.Real().bent.assign(156, {0.1f, 1.0f, 0.5f});
    d.Run(3);
    d.Copy().loose.push_back(0x333);
    d.Real().bent[3][0] += 0.05f;
    for (int i = 0; i < 40; ++i) { d.Copy().vx = 12; d.Run(0.15); }
    const bool waits = d.repaired.empty() && !d.Copy().loose.empty();
    d.Copy().vx = 0;
    d.Run(4);
    Check(waits && Car2::Same(d.Real(), d.Copy()) && d.repaired.size() == 1, "a part that it could not get back while it was moving is put back when it stops");
    d.Run(20);
    Check(d.repaired.size() == 1, "and only once");

    // The other one gets into it.
    c.Real().bent.assign(20, {0.1f, 0.2f, 0.3f});
    c.Run(3);
    const int told = c.parts;
    c.taken = true;
    c.Run(4);
    Check(c.parts == told, "a new owner does not repeat what everybody knows");
    c.Copy().bent[1][2] = 0.6f;
    c.Run(3);
    Check(Car2::Same(c.Real(), c.Copy()) && c.parts == told + 1, "and tells what happens from then on");

    // It went out of sight and was made again.
    c.b.Delete(c.copy);
    c.taken = false;
    c.copy = c.b.Add(true, abi::kFakeCars[0], 10, 0, 0);
    c.Run(3);
    Check(Car2::Same(c.Real(), c.Copy()), "a copy that is made again is bent again");
    c.Copy().dead = true;
    c.Real().bent[0][0] += 0.3f;
    c.Run(3);
    Check(!Car2::Same(c.Real(), c.Copy()), "a wreck is left alone");
}

/// A bent car that waited alone: whoever makes it again in its game takes care of it at once.
static void LeftAlone() {
    abi::World w(3);
    const uint64_t id = w.Add(true, abi::kFakeCars[0], 0, 0, 0);
    Dents d;
    CarView v{7, H(id), true};
    uint64_t now = 5000;
    std::vector<ShapePart> out;
    std::vector<uint32_t> repaired;
    const auto run = [&](double seconds) {
        for (double t = 0; t < seconds; t += 0.016) { now += 16; d.Sample(Base(w), now, {}, {v}, out); d.Play(Base(w), now, {}, {v}, repaired); }
    };
    Shape was;
    was.points.assign(156, Shape::Point{100, 200, 300});
    was.groups = {3};  // the only one that the game of the test has
    was.loose = {5};
    const auto tell = [&](uint32_t version) { for (const ShapePart& p : Split(7, version, was)) d.Tell(p, now); };
    run(0.1);
    tell(3);
    run(3);
    Check(w.Get(id)->bent.size() == 156 && w.Get(id)->loose.size() == 1 && repaired.empty(), "left alone: it is bent as it was");
    Check(out.empty(), "left alone: and nobody is told that it is like new");
    w.Get(id)->bent[3][0] += 0.05f;
    w.Get(id)->loose.push_back(9);
    run(3);
    Check(!out.empty(), "left alone: what happens to it later is told");
    was.points.assign(156, Shape::Point{0, 0, 0});
    was.loose.clear();
    tell(4);
    run(3);
    Check(w.Get(id)->loose.size() == 2 && repaired.empty(), "left alone: news from before do not repair it");
}

/// Many cars: one look each time, and all of them get their turn.
static void Many() {
    abi::World w(3);
    Dents d;
    std::vector<CarView> cars;
    for (uint32_t i = 0; i < 40; ++i) {
        const uint64_t id = w.Add(true, abi::kFakeCars[0], i * 4.0, 0, 0);
        w.Get(id)->bent.assign(150, {0.1f, 0.2f, 0.3f});
        cars.push_back(CarView{i + 1, H(id), true, i == 0});
    }
    std::set<uint32_t> told;
    size_t most = 0;
    uint64_t now = 1000;
    for (double t = 0; t < 6; t += 0.016) {
        now += 16;
        std::vector<ShapePart> out;
        d.Sample(Base(w), now, {}, cars, out);
        most = (std::max)(most, out.size());
        for (const ShapePart& p : out) told.insert(p.netId);
    }
    Check(told.size() == cars.size() && most <= 2, "forty cars are looked at one by one, and none is forgotten");

    // Large ones, all at once: the server takes so many pieces a second.
    Dents all;
    for (const CarView& c : cars) w.Get(c.vehicle.lo)->bent.assign(1500, {0.1f, 0.2f, 0.3f});
    std::vector<uint64_t> at;
    told.clear();
    for (double t = 0; t < 14; t += 0.016) {
        now += 16;
        std::vector<ShapePart> out;
        all.Sample(Base(w), now, {}, cars, out);
        for (const ShapePart& p : out) { at.push_back(now); told.insert(p.netId); }
    }
    size_t busiest = 0;
    for (size_t i = 0, j = 0; i < at.size(); ++i) { while (at[i] - at[j] >= 1000) ++j; busiest = (std::max)(busiest, i - j + 1); }
    Check(told.size() == cars.size() && busiest <= 60, "and their news never go over what the server takes");
}

struct Street {
    abi::World a{1}, b{2};
    PushedThings pa, pb;
    uint64_t now = 5000, bin = 0, same = 0;
    int moving = 0, rests = 0, back = 0;

    Street() {
        for (int i = 0; i < 3; ++i) { Put(a, 20 + i * 1.5f, 77); Put(b, 20 + i * 1.5f, 77); }
        bin = Put(a, 5, 55);
        same = Put(b, 5, 55);
        a.Get(a.player)->x = 4;
        b.Get(b.player)->x = 30;
    }
    static uint64_t Put(abi::World& w, float x, uint64_t model) { const uint64_t id = w.Add(false, model, x, 0, 0); w.Get(id)->object = true; return id; }
    void Turn(abi::World& w, PushedThings& p, PushedThings& other, const char* name, int& news) {
        std::vector<ObjectMove> out;
        const abi::Ent& me = *w.Get(w.player);
        p.Sample(Base(w), now, abi::Vec3{me.x, me.y, me.z, 0}, me.in != 0, out);
        p.Play(Base(w), now, abi::Vec3{me.x, me.y, me.z, 0});
        for (ObjectMove& m : out) {
            ++news;
            rests += m.rest ? 1 : 0;
            m.player = name;
            ObjectMove read;
            if (Decode(Encode(m), read)) other.Tell(read, now);
        }
        for (auto& kv : w.ents) if (kv.second.object) { kv.second.x += kv.second.vx * 0.016f; kv.second.y += kv.second.vy * 0.016f; }
    }
    void Run(double seconds) {
        for (double t = 0; t < seconds; t += 0.016) { now += 16; Turn(a, pa, pb, "A", moving); Turn(b, pb, pa, "B", back); }
    }
};

static void Pushed() {
    Street s;
    s.Run(2);
    Check(s.moving == 0 && s.back == 0, "a street where nothing moves is silent");
    abi::Ent& real = *s.a.Get(s.bin);
    abi::Ent& there = *s.b.Get(s.same);
    float worst = 0;
    for (int i = 0; i < 125; ++i) {       // two seconds, pushing it with the body
        real.x += 0.024f;
        real.yaw += 0.01f;
        s.a.Get(s.a.player)->x += 0.024f;
        s.Run(0.016);
        if (i > 40) worst = (std::max)(worst, std::fabs(real.x - there.x));
    }
    Check(worst < 0.8f && s.moving > 10 && s.moving < 26, "a pushed bin moves in the other game, with few messages");
    s.Run(2);
    Check(std::fabs(real.x - there.x) < 0.01f && std::fabs(real.yaw - there.yaw) < 0.01f && s.rests == 1, "and stays in the same place, turned the same way");
    Check(s.back == 0, "the other game does not say it back");
    const int told = s.moving;

    // The other player comes and pushes it on.
    s.b.Get(s.b.player)->x = there.x - 1;
    s.Run(2);
    there.x += 1.0f;
    s.Run(2);
    Check(s.back == 2 && std::fabs(real.x - there.x) < 0.01f && s.moving == told, "then the other one pushes it");

    // It goes out of sight, and the game makes it again in its first place.
    s.b.Delete(s.same);
    s.same = Street::Put(s.b, 5, 55);
    s.Run(3);
    Check(std::fabs(s.b.Get(s.same)->x - real.x) < 0.01f, "made again, it goes back to where it was left");

    // Hit by a car: it stops far from whoever hit it.
    abi::Ent& cone = *s.a.Get(s.a.player);
    cone.x = 19;
    s.Run(1);
    const uint64_t first = std::next(s.a.ents.begin())->first;
    const int restsBefore = s.rests;
    for (int i = 0; i < 100; ++i) { s.a.Get(first)->x += 0.4f; s.Run(0.016); }
    s.Run(3);
    Check(s.a.Get(first)->x > 55 && std::fabs(std::next(s.b.ents.begin())->second.x - s.a.Get(first)->x) < 0.01f && s.rests == restsBefore + 1, "one that flies away is followed until it stops");
    cone.x = 4;
    s.Run(1);

    // A pile: two boxes of the same kind, one on the other.
    const uint64_t low = Street::Put(s.a, 6, 88), high = Street::Put(s.a, 6, 88), low2 = Street::Put(s.b, 6, 88), high2 = Street::Put(s.b, 6, 88);
    s.a.Get(high)->z = s.b.Get(high2)->z = 0.5f;
    s.Run(1.5);
    for (int i = 0; i < 60; ++i) { s.a.Get(low)->x += 0.02f; s.a.Get(high)->x += 0.03f; s.Run(0.016); }
    s.Run(2);
    const auto same = [&](uint64_t x, uint64_t y) { return std::fabs(s.a.Get(x)->x - s.b.Get(y)->x) < 0.01f && std::fabs(s.a.Get(x)->z - s.b.Get(y)->z) < 0.01f; };
    Check(same(low, low2) && same(high, high2), "of a pile of boxes, each one is itself");

    // Things that are not of the map.
    const uint64_t held = Street::Put(s.a, 3, 66);
    s.a.Get(held)->says["IsEntityAttached"] = 1;
    const uint64_t script = Street::Put(s.a, 3, 67);
    s.a.Get(script)->mission = true;
    s.Run(1);
    const int so = s.moving;
    for (int i = 0; i < 30; ++i) { s.a.Get(held)->x += 0.1f; s.a.Get(script)->x += 0.1f; s.Run(0.016); }
    Check(s.moving == so, "a weapon in a hand and what a script made are not told");
    std::next(s.a.ents.begin(), 2)->second.x += 1;
    s.Run(1);
    Check(s.moving == so, "nor what moves far from this player");
}

static void Network() {
    net::NetWatch w;
    std::vector<std::string> said;
    uint64_t now = 1000;
    const auto run = [&](int turns, bool hears, uint64_t step = 8) {
        for (int i = 0; i < turns; ++i) { now += step; if (hears) w.Heard(now); const std::string s = w.Turn(now, 21, 3); if (!s.empty()) said.push_back(s); }
    };
    run(1000, true);
    run(100, false);
    run(10, true);
    Check(said.empty(), "a good connection says nothing for a while");
    run(400, false);
    run(2, true);
    Check(said.size() == 1 && said[0].find("nothing arrived for 3208 ms") != std::string::npos && said[0].find("meanwhile: 8 ms") != std::string::npos, "a cut is written when it ends, and that this program did not stop");
    run(1, true, 2600);
    run(2, true);
    Check(said.size() == 2 && said[1].find("meanwhile: 2600 ms") != std::string::npos, "when it is this program that stopped, it says so");
    run(2500, true);
    Check(said.size() == 3 && said[2].find("ping=21 ms jitter=3 ms") != std::string::npos && said[2].find("cuts=2") != std::string::npos, "and every thirty seconds, how it goes");
}

/// Two in one second and then nothing, like alone in a server.
static void Alone() {
    net::NetWatch w;
    uint64_t now = 1000;
    int said = 0;
    for (int i = 0; i < 3000; ++i) { now += 8; if (i % 250 < 3) w.Heard(now); const std::string s = w.Turn(now, 21, 3); said += s.find("nothing arrived") != std::string::npos ? 1 : 0; }
    Check(said == 0, "alone in the server the silence is not a cut");
}

static void Frames() {
    trace::FrameWatch w;
    double now = 1000;
    std::vector<std::string> said;
    const auto frame = [&](double ms, double copies, double dents) {
        if (copies > 0) w.Spent("copies", copies);
        if (dents > 0) w.Spent("dents", dents);
        now += ms;
        w.Frame(now);
        for (auto& l : w.TakeLines()) said.push_back(l);
    };
    for (int i = 0; i < 200; ++i) frame(16, 1, 0.5);
    Check(said.empty(), "a smooth game says nothing");
    frame(140, 1, 0.5);
    Check(said.size() == 1 && said[0].find("140 ms between two frames, ours 1.5 ms: copies 1.0, dents 0.5") != std::string::npos, "a pause of the game says how much of it was ours");
    for (int i = 0; i < 100; ++i) frame(16, 1, 0.5);
    frame(30, 1, 12);
    Check(said.size() == 2 && said[1].find("dents 12.0") != std::string::npos, "and one that we cause, in what");
    for (int i = 0; i < 1700; ++i) frame(16, 1, 0.5);
    Check(said.size() == 3 && said[2].find("longest 140 ms, 1 of 80 ms or more") != std::string::npos && said[2].find("longest 13.0 ms (dents)") != std::string::npos, "every thirty seconds, how it goes");
    const double before = w.Told();
    frame(16, 2, 1);
    Check(w.Told() - before == 3, "what was told is added up, so the rest can be known");
}

static void Pads() {
    input::PadPoll pads;
    int asked = 0, plugged = -1;
    const auto ask = [&](uint64_t now) { return pads.First(now, [&](int slot) { ++asked; return slot == plugged; }); };
    bool any = false;
    for (uint64_t t = 1000; t < 11000; t += 33) any = ask(t) || any;
    Check(!any && asked == 16, "without a gamepad the empty slots are asked every three seconds, not every time");
    plugged = 2;
    asked = 0;
    uint64_t found = 0;
    for (uint64_t t = 11000; t < 21000; t += 33) if (ask(t) && found == 0) found = t;
    Check(found != 0 && found < 14100 && asked < 320, "one that is plugged in is found soon, and then only it is asked");
    plugged = 0;
    Check(ask(21000), "and if it changes slot it is found at once");
}

int main() {
    Pads();
    Network();
    Alone();
    Frames();
    Shapes();
    Bent();
    LeftAlone();
    Many();
    Pushed();
    std::printf(g_failed == 0 ? "selfcheck_bodies: OK\n" : "selfcheck_bodies: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
