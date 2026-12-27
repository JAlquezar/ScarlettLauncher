// SPDX-License-Identifier: Apache-2.0
// Checks of SessionRules.h without the game. Each case comes from something seen in a playtest.
#include "LiveMenus.h"
#include "SessionRules.h"
#include "WheelWish.h"

#include <cstdio>
#include <vector>

using namespace scarlett::rules;

static int g_failed = 0;

static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

// Same literal as PeerLeft_TextIsTheOneTheClientParses in the server tests.
static void TestPeerLeft() {
    std::string id;
    Check(ParsePeerLeft("PEERLEFT:cbf7c950d8ce4c18872e43f7d5ea8e5f", id) && id == "cbf7c950d8ce4c18872e43f7d5ea8e5f",
        "peer-left: shared vector");
    Check(!ParsePeerLeft("PEERLEFT:", id) && !ParsePeerLeft("PEERLEFT:a|b", id) && !ParsePeerLeft("SYNC:a", id) &&
            !ParsePeerLeft("PEERLEFT:" + std::string(65, 'a'), id),
        "peer-left: malformed text is refused");
}

struct Player {
    int32_t level = 0;
    WantedShare share;
    void See(int32_t other, bool inRange = true, bool farAway = false) {
        int32_t offer = share.Offer(other, inRange, farAway, level);
        if (offer > 0) {
            level = offer;
            share.Settle(offer);
        }
    }
};

static void TestWanted() {
    Player a, b;
    a.level = 1;
    b.See(a.level);
    a.See(b.level);
    Check(b.level == 1, "wanted: the accomplice gets the stars");

    a.level = 0;
    for (int i = 0; i < 100; ++i) { a.See(b.level); b.See(a.level); }
    Check(a.level == 0 && b.level == 1, "wanted: stars that were lost do not come back from the accomplice");
    b.level = 0;
    for (int i = 0; i < 100; ++i) { a.See(b.level); b.See(a.level); }
    Check(a.level == 0 && b.level == 0, "wanted: both can lose the police");

    a.level = 2;
    b.See(a.level);
    b.level = 3;
    a.See(b.level);
    Check(a.level == 3, "wanted: a rise is shared again");

    Player c;
    c.See(2, false);
    Check(c.level == 0, "wanted: nothing is shared out of range");
    c.See(2);
    Check(c.level == 2, "wanted: getting close to a wanted player shares it");
    c.level = 0;
    c.See(2, false);
    c.See(2);
    Check(c.level == 0, "wanted: crossing the edge of the range does not repeat it");
    c.See(2, false, true);
    c.See(2);
    Check(c.level == 2, "wanted: coming back from far away does");
}

static void TestMotion() {
    MotionTruth m;
    float f = 1.0f, x = 0.0f;
    uint64_t t = 1000;
    for (int i = 0; i < 40; ++i, t += 16) f = m.Factor(x += 28.0f * 0.016f, 0, 0, 28.0f, t);
    Check(f == 1.0f, "motion: normal driving is not touched");
    for (int i = 0; i < 40; ++i, t += 16) f = m.Factor(x += 28.0f * 0.15f * 0.016f, 0, 0, 28.0f, t);
    Check(f > 0.12f && f < 0.18f, "motion: slow motion reports the real speed");

    m.Reset();
    float v = 0.0f;
    bool untouched = true;
    for (int i = 0; i < 200; ++i, t += 16) {
        v += 12.0f * 0.016f;
        untouched = untouched && m.Factor(x += v * 0.016f, 0, 0, v, t) == 1.0f;
    }
    for (int i = 0; i < 100 && v > 0.0f; ++i, t += 33) {
        v = (std::max)(0.0f, v - 15.0f * 0.033f);
        untouched = untouched && m.Factor(x += v * 0.033f, 0, 0, v, t) == 1.0f;
    }
    Check(untouched, "motion: hard acceleration and braking are not touched");
    Check(m.Factor(x + 900.0f, 0, 0, 20.0f, t) == 1.0f, "motion: a teleport is not touched");
    Check(m.Factor(x + 900.0f, 0, 0, 20.0f, t + 5000) == 1.0f, "motion: history before a pause is dropped");
}

struct FakeSnapshot {
    uint64_t sampleMs = 0;
    float velX = 0, velY = 0, velZ = 0, vehFwdSpeed = 0;
    bool isShooting = false, isSprinting = false;
};

static void TestStale() {
    FakeSnapshot s{1000, 8.6f, 27.4f, 0.5f, 28.7f, true, true};
    Check(!StopIfStale(s, 1140) && s.velY == 27.4f, "stale: a slow frame is not a pause");
    Check(StopIfStale(s, 1300) && s.velX == 0 && s.velY == 0 && s.velZ == 0 && s.vehFwdSpeed == 0 && !s.isShooting,
        "stale: with the map open the car is reported as stopped");
    FakeSnapshot never{};
    Check(!StopIfStale(never, 99999), "stale: no sample yet");
}

/// The clock of the game, as it was read in its code: it only tells that a pause begins or ends once.
struct FakeClock {
    char pauses = 0;
    int32_t asked = 0, fastest = 0;
    float scales[scarlett::live::kScales] = {1, 1, 1, 1, 1, 1, 1};
    bool wasOpen = false;
    int stood = 0;
    float speed = 1.0f;

    scarlett::live::Cells Cells() { return {&pauses, &asked, &fastest, scales}; }
    void Frame(bool menuOpen) {
        asked = menuOpen ? 1 : 0;
        if (menuOpen && !wasOpen) pauses = static_cast<char>(pauses | 1);
        if (!menuOpen && wasOpen) pauses = static_cast<char>(pauses & ~1);
        wasOpen = menuOpen;
        stood = pauses != 0 ? stood + 1 : 0;
        speed = scales[0];
        for (float s : scales) speed = fastest != 0 ? (std::max)(speed, s) : (std::min)(speed, s);
    }
};

static void TestLiveMenus() {
    using namespace scarlett::live;
    FakeClock clock;
    WorldKeeper keeper;
    std::vector<std::string> said;
    keeper.Step(true, 0);
    Check(!keeper.Ready() && clock.fastest == 0, "menus: nothing is touched in a build that is not known");
    keeper.Use(clock.Cells());

    uint64_t t = 1000;
    int longest = 0;
    bool open = false;
    const auto run = [&](bool keep, bool menuOpen, int frames) {
        longest = 0;
        for (int i = 0; i < frames; ++i, t += 16) {
            clock.Frame(menuOpen);
            longest = (std::max)(longest, clock.stood);
            if (clock.pauses == 0) open = keeper.ScriptsRan(t);
            keeper.Step(keep, t);
        }
    };
    run(false, true, 50);
    Check(longest == 50 && clock.fastest == 0, "menus: with the option off, the menu stops the world as always");
    run(false, false, 5);
    run(true, true, 300);
    Check(longest == 1 && open, "menus: with it on, the world goes on under the menu");
    run(true, false, 5);
    Check(!open && clock.pauses == 0, "menus: the menu is closed again");

    clock.scales[2] = 0.1f;
    run(true, false, 60);
    Check(clock.speed == 1.0f, "menus: the weapon wheel does not slow the world down");
    clock.scales[2] = 1.0f;
    run(true, false, 5);
    clock.pauses = 2;
    run(true, false, 5);
    Check(clock.pauses == 2, "menus: the other kinds of pause are not ours");
    clock.pauses = 0;
    run(true, false, 1);
    keeper.TakeLines(said);
    Check(said.size() == 3 && said[0].find("pause #1") != std::string::npos && said[1].find("speed 0.10 (scale 2)") != std::string::npos,
        "menus: the log tells what was held off");

    clock.scales[2] = 0.1f;
    run(false, true, 5);
    Check(clock.fastest == 0 && longest == 5 && clock.speed == 0.1f, "menus: when the session ends, the game is as it was");

    const Mark mark{0x1000, 2, {0x8B, 0x05}, 0x2000};
    uint8_t code[6] = {0x8B, 0x05, 0xFA, 0x0F, 0x00, 0x00};
    Check(Holds(code, mark), "menus: an instruction that points to the data is accepted");
    code[2] = 0xFB;
    const bool elsewhere = Holds(code, mark);
    code[2] = 0xFA; code[0] = 0x89;
    Check(!elsewhere && !Holds(code, mark), "menus: another address or another instruction is refused");
}

/// Going for the wheel of a car that another player drives. Until the fifth game it was always a passenger seat.
static void TestWheelWish() {
    using scarlett::WheelWish;
    using Do = WheelWish::Do;
    struct Run {
        WheelWish wish;
        WheelWish::Seen s;
        std::vector<Do> did;
        Run() { s.now = 1000; s.car = 7; s.shared = s.busy = s.key = true; }
        void For(int ms) { for (int t = 0; t < ms; t += 16) { s.now += 16; const Do d = wish.Step(s); if (d != Do::Nothing) did.push_back(d); } }
        bool Is(std::initializer_list<Do> what) const { return did == std::vector<Do>(what); }
    };
    { Run r; r.For(100); r.s.key = false; r.For(16); r.s.car = 0; r.For(3000); Check(r.Is({Do::Passenger}), "wheel: a short press is a seat beside the driver"); }
    { Run r; r.s.key = false; r.For(32); Check(!r.did.empty() && r.did[0] == Do::Passenger, "wheel: without knowing the key it is as before"); }
    { Run r; r.s.shared = false; r.For(16); Check(r.Is({Do::Passenger}), "wheel: a car that the server does not know cannot be taken"); }
    {
        Run r;
        r.For(600);
        Check(r.did.empty(), "wheel: it is not asked for on the way");
        r.s.key = false; r.s.beside = true;
        r.For(200);
        Check(r.Is({Do::Ask}), "wheel: beside the car it is, although the key is not held any more");
        r.s.answer = 1;
        r.For(1000);
        Check(r.Is({Do::Ask, Do::Allowed}) && r.wish.Taking(), "wheel: the server says yes, and the game pulls the driver out");
        r.s.busy = false;
        r.For(1000);
        Check(r.did.size() == 2, "wheel: nobody is told to get in while the driver is still there");
        r.s.wheelFree = true;
        r.For(1000);
        Check(r.Is({Do::Ask, Do::Allowed, Do::GetIn}), "wheel: if the game left it half way, it is told once the seat is empty");
        r.s.atWheel = true;
        r.For(100);
        Check(!r.wish.Taking(), "wheel: and that is all");
    }
    { Run r; r.s.beside = true; r.For(500); r.s.answer = -1; r.For(16); Check(r.Is({Do::Ask, Do::Refused}), "wheel: refused, so it is a passenger seat"); }
    { Run r; r.s.beside = true; r.For(2200); Check(r.did.size() >= 2 && r.did[1] == Do::Refused, "wheel: a server that does not answer is a no"); }
    { Run r; r.For(600); r.s.busy = false; r.s.car = 0; r.s.key = false; r.For(200); Check(r.did.empty() && !r.wish.Deciding(), "wheel: whoever stops on the way gave it up"); }
    { Run r; r.s.beside = true; r.For(500); r.s.answer = 1; r.s.busy = false; r.s.wheelFree = true; r.s.car = 0; r.For(12000); Check(!r.wish.Taking() && r.did.size() < 9, "wheel: it does not go on for ever"); }
}

int main() {
    TestWheelWish();
    TestLiveMenus();
    TestPeerLeft();
    TestWanted();
    TestMotion();
    TestStale();
    std::printf(g_failed == 0 ? "selfcheck_sync: OK\n" : "selfcheck_sync: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
