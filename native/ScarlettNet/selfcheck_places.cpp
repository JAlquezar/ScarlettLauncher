// SPDX-License-Identifier: Apache-2.0
// Development tool: the maps of objects, how they are read and which things exist, with an invented game. Build and run: selfcheck.ps1.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "MapPlacer.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <set>

using namespace scarlett;
using namespace scarlett::places;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

/// The same lines and the same words are in MapFileTests.cs of ScarlettServer.
static const std::pair<const char*, const char*> kLines[] = {
    {"object prop_am_bench_01a 10.5 -20 30.25", ""},
    {"object prop_am_bench_01a 10 20 30 heading 90 solid no distance 80  # a bench", ""},
    {"object 0xE35F4C932B2E9C3F 10 20 30 turn 0 10 -90", ""},
    {"light 1 2 3", ""},
    {"light 1 2 3 color 255 0 10 range 12.5 power 4 distance 90", ""},
    {"   # only words", ""},
    {"objet a 1 2 3", "'objet' is not known: a line begins with object or light"},
    {"object", "the name of the model is missing"},
    {"object ../x 1 2 3", "'../x' is not the name of a model: it has letters, numbers and _, or it is 0x and 16 digits"},
    {"object 0x12 1 2 3", "'0x12' is not the name of a model: it has letters, numbers and _, or it is 0x and 16 digits"},
    {"object a 1 2", "'z' needs a number from -50000 to 50000"},
    {"object a 1,5 2 3", "'x' needs a number from -50000 to 50000, and it has '1,5'"},
    {"object a 1 2 1e9", "'z' needs a number from -50000 to 50000, and it has '1e9'"},
    {"object a nan 2 3", "'x' needs a number from -50000 to 50000, and it has 'nan'"},
    {"object a 1 2 60000", "'z' needs a number from -50000 to 50000, and it has '60000'"},
    {"object a 1 2 3 heading", "'heading' needs a number from -360 to 360"},
    {"object a 1 2 3 heading 400", "'heading' needs a number from -360 to 360, and it has '400'"},
    {"object a 1 2 3 solid maybe", "'solid' is yes or no, and it has 'maybe'"},
    {"object a 1 2 3 colour red", "an object does not have 'colour': it has heading, turn, solid and distance"},
    {"light 1 2 3 range 0", "'range' needs a number from 0.5 to 50, and it has '0'"},
    {"light 1 2 3 color 256 0 0", "'color' needs a number from 0 to 255, and it has '256'"},
    {"light 1 2 3 solid yes", "a light does not have 'solid': it has color, range, power and distance"},
};

static void Reading() {
    bool same = true;
    for (const auto& l : kLines) {
        Map map;
        std::vector<Wrong> wrong;
        const bool is = Read(std::string("scarlett-map 1\n") + l.first + "\n", map, wrong);
        const bool ok = is && (*l.second == 0 ? wrong.empty() : wrong.size() == 1 && wrong[0].line == 2 && wrong[0].why == l.second && map.Empty());
        if (!ok) std::printf("     | %s -> %s\n", l.first, wrong.empty() ? "nothing" : wrong[0].why.c_str());
        same = same && ok;
    }
    Check(same, "reading: each line, and in words what is wrong in it");

    Map map;
    std::vector<Wrong> wrong;
    Check(Read("\xEF\xBB\xBF\r\nscarlett-map 1\r\nobject Prop_Am_Bench_01a 1 2 3 heading -90 solid no\r\nobject a 1 2\r\nlight 4 5 6 color 1 2 3 power 7", map, wrong), "reading: with the ends of line of Windows");
    Check(map.objects.size() == 1 && map.lights.size() == 1 && wrong.size() == 1 && wrong[0].line == 4, "reading: the wrong line is left out and the others stay");
    Check(map.objects[0].model == abi::ModelFromText("prop_am_bench_01a") && map.objects[0].turn.z == -90 && !map.objects[0].solid && !map.objects[0].chosen && map.objects[0].line == 3
          && map.lights[0].blue == 3 && map.lights[0].power == 7 && map.lights[0].range == 10, "reading: what it said is there");
    wrong.clear();
    Check(!Read("object a 1 2 3\n", map, wrong) && map.Empty() && wrong.size() == 1 && !Read("", map, wrong) && !Read(std::string("RSC8\0\1\2", 7), map, wrong), "reading: what is not a map is refused");
    wrong.clear();
    Check(!Read(std::string(kMostBytes + 1, 'a'), map, wrong) && wrong.size() == 1, "reading: one that is too big is not even looked at");

    std::string many = "scarlett-map 1\n";
    for (size_t i = 0; i < kMostObjects + 50; ++i) many += "object a 1 2 3\n";
    for (int i = 0; i < 100; ++i) many += "nothing\n";
    wrong.clear();
    Check(Read(many, map, wrong) && map.objects.size() == kMostObjects && wrong.size() == kMostWrong && wrong[0].why.find("up to 4096 objects") != std::string::npos && wrong[1].why.find("nothing") != std::string::npos,
          "reading: with a limit of objects, told once, and of complaints");

    // Whatever comes, what goes out is made of numbers that can be.
    std::mt19937 random(11);
    const std::string good = "scarlett-map 1\nobject prop_am_bench_01a 10.5 -20 30.25 turn 1 2 3 solid no distance 80\nlight 1 2 3 color 255 0 10 range 12.5 power 4\n# x\n";
    bool sane = true;
    size_t read = 0;
    for (int i = 0; i < 60000; ++i) {
        std::string bad = good;
        for (unsigned k = 1 + random() % 6; k > 0; --k) {
            const size_t at = random() % bad.size();
            switch (random() % 4) {
                case 0: bad[at] = char(random()); break;
                case 1: bad.erase(at, 1 + random() % 9); break;
                case 2: bad.insert(at, std::string(1 + random() % 40, "0123456789-.# \n"[random() % 15])); break;
                default: bad.insert(at, bad.substr(random() % bad.size(), random() % 60)); break;
            }
            if (bad.empty()) bad = "s";
        }
        wrong.clear();
        if (!Read(bad, map, wrong)) continue;
        ++read;
        for (const Object& o : map.objects) for (const float v : {o.at.x, o.at.y, o.at.z, o.turn.x, o.turn.y, o.turn.z, o.sight}) sane = sane && std::fabs(v) <= kFarthest;
        for (const Light& l : map.lights) sane = sane && std::fabs(l.at.x) <= kFarthest && l.range >= 0.5f && l.range <= 50 && l.power <= 20 && l.sight <= 200;
    }
    Check(sane && read > 5000, "reading: files broken at random never break it, nor give a number that cannot be (" + std::to_string(read) + " were still maps)");
}

/// A game that takes some frames for each thing.
struct FakeGame : Hands {
    struct Thing { Object what; bool dressed = false; };
    std::map<uint64_t, std::pair<Object, int>> coming;
    std::map<uint64_t, Thing> there;
    std::set<uint64_t> unknown, refused;
    std::vector<int> missing;
    uint64_t last = 0;
    size_t shone = 0, mostComing = 0, taken = 0, takenNow = 0, mostTaken = 0, asked = 0, begun = 0;
    int takes = 3;
    bool room = true, busy = false;

    bool IsThing(uint64_t m) override { ++asked; return unknown.count(m) == 0; }
    bool Room() override { return room; }
    uint64_t Begin(const Object& o) override { if (busy) return 0; ++begun; coming[++last] = {o, takes}; mostComing = (std::max)(mostComing, coming.size()); return last; }
    int Made(uint64_t t, abi::NativeHandle& out) override {
        auto& c = coming.at(t);
        if (--c.second > 0) return 0;
        const Object o = c.first;
        coming.erase(t);
        if (refused.count(o.model) != 0) return -1;
        out = {1000 + t, 1};
        there[out.lo] = {o};
        return 1;
    }
    void Dress(abi::NativeHandle h, const Object& o) override { there.at(h.lo).dressed = there.at(h.lo).what.Same(o); }
    bool There(abi::NativeHandle h) override { return there.count(h.lo) != 0; }
    void Take(abi::NativeHandle h) override { there.erase(h.lo); ++taken; mostTaken = (std::max)(mostTaken, ++takenNow); }
    void Drop(uint64_t t) override { coming.erase(t); }
    void Shine(const Light&) override { ++shone; }
    void NotHere(uint32_t, const std::string&, const std::vector<int>& l) override { missing.insert(missing.end(), l.begin(), l.end()); }
};

static Map Row(int count, float step, const char* model = "prop_am_bench_01a") {
    Map m;
    for (int i = 0; i < count; ++i) { Object o; o.model = abi::ModelFromText(model); o.at = {i * step, 0, 0}; o.line = i + 2; m.objects.push_back(o); }
    return m;
}

static void Placing() {
    FakeGame g;
    Placer p;
    uint64_t now = 1000;
    Spot eye;
    const auto run = [&](int frames) { for (int i = 0; i < frames; ++i) { g.takenNow = 0; p.Step(g, now += 16, true, eye); } };

    Check(p.Put(1, "a", Row(2000, 1)).empty(), "placing: a map of two thousand");
    for (int i = 0; i < 5; ++i) p.Step(g, now += 16, false, eye);
    Check(g.begun == 0, "placing: nothing until it is known where the player is");
    run(600);
    float farthest = 0;
    bool dressed = true;
    for (const auto& t : g.there) { farthest = (std::max)(farthest, t.second.what.at.x); dressed = dressed && t.second.dressed; }
    Check(g.there.size() == 151 && farthest == 150 && dressed && g.mostComing == kMostComing, "placing: only what is near, a few at a time, each one in its place");
    eye = {100, 0, 0};
    run(600);
    Check(g.there.size() == kMostThere - 49 && g.there.begin()->second.what.at.x == 0, "placing: on foot they come in front and the ones behind stay a little more");
    eye = {1000, 0, 0};
    run(900);
    farthest = 0;
    for (const auto& t : g.there) farthest = (std::max)(farthest, std::fabs(t.second.what.at.x - 1000));
    Check(g.there.size() == kMostThere && farthest <= 150.5f && g.mostTaken <= kLeavesPerFrame, "placing: far from there, the limit of them and the nearest ones; the others go a few in each frame");

    g.room = false;
    eye = {100, 0, 0};
    run(600);
    Check(g.there.empty() && g.coming.empty(), "placing: without room in the game nothing new is made");
    g.room = true;
    g.busy = true;
    run(50);
    g.busy = false;
    run(900);
    Check(g.there.size() > 200, "placing: and they come when there is");

    // Another map in the place of the first one.
    const size_t taken = g.taken, begun = g.begun;
    Map other = Row(2000, 1);
    other.objects[100].at.z = 5;
    other.objects.pop_back();
    Check(p.Put(1, "a", std::move(other)).empty(), "placing: the same map with one thing changed");
    run(60);
    Check(g.taken == taken + 1 && g.begun == begun + 1, "placing: only that one moves");

    p.Turn(false);
    run(100);
    Check(g.there.empty() && p.Now().objects == 1999, "placing: off, nothing is there");
    p.Turn(true);
    run(900);
    Check(g.there.size() > 200, "placing: on again");

    const uint64_t lost = g.there.begin()->first;
    g.there.erase(lost);
    const size_t had = g.there.size();
    run(900);
    Check(g.there.size() == had + 1, "placing: what the game took away comes back");

    p.Forget(2);
    Check(p.Now().maps == 1 && p.Remove(1, "a") && !p.Remove(1, "a"), "placing: each one takes its own away");
    run(100);
    Check(g.there.empty() && g.coming.empty(), "placing: and nothing stays");

    Map mixed = Row(3, 1, "nobody");
    for (Object& o : Row(3, 1, "stubborn").objects) mixed.objects.push_back(o);
    for (Object& o : Row(3, 1).objects) mixed.objects.push_back(o);
    for (int i = 0; i < 100; ++i) { Light l; l.at = {float(i), 0, 0}; mixed.lights.push_back(l); }
    g.unknown.insert(abi::ModelFromText("nobody"));
    g.refused.insert(abi::ModelFromText("stubborn"));
    g.begun = g.asked = 0;
    eye = {};
    p.Put(7, "b", std::move(mixed));
    run(900);
    Check(g.missing == std::vector<int>({2, 3, 4}) && g.there.size() == 3 && g.asked == 2, "placing: a model that does not exist is told once, with its lines, and never asked for");
    Check(g.begun < 30, "placing: one that the game refuses is tried less and less (" + std::to_string(g.begun) + ")");
    g.unknown.clear();
    run(4000);
    Check(g.there.size() == 6 && g.asked <= 6, "placing: unless the game knows it later, when that part of the city has come (" + std::to_string(g.asked) + ")");
    g.shone = 0;
    run(1);
    Check(g.shone == kMostShining && p.Now().shining == kMostShining, "placing: a limit of lights in each frame");

    std::string why;
    for (uint32_t i = 0; i < 8 && why.empty(); ++i) why = p.Put(20 + i, "c", Row(4000, 10));
    Check(!why.empty() && p.Now().objects <= kMostKept, "placing: and of everything together: " + why);
    p.Clear(g);
    Check(g.there.empty() && g.coming.empty() && p.Now().maps == 0, "placing: at the end everything goes at once");

    LARGE_INTEGER f{}, a{}, b{};
    for (uint32_t i = 0; i < 4; ++i) p.Put(i, "d", Row(4000, 0.5f));
    run(1200);
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    run(1000);
    QueryPerformanceCounter(&b);
    const double us = double(b.QuadPart - a.QuadPart) * 1e6 / double(f.QuadPart) / 1000;
    Check(us < 400, "placing: sixteen thousand things cost " + std::to_string(int(us)) + " us in each frame");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    Reading();
    Placing();
    std::printf("%s\n", g_failed == 0 ? "ALL OK" : "FAILED");
    return g_failed == 0 ? 0 : 1;
}
