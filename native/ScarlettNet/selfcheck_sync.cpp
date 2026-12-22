// SPDX-License-Identifier: Apache-2.0
// Checks of SessionRules.h without the game. Each case comes from something seen in a playtest.
#include "SessionRules.h"

#include <cstdio>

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

int main() {
    TestPeerLeft();
    TestWanted();
    TestMotion();
    TestStale();
    std::printf(g_failed == 0 ? "selfcheck_sync: OK\n" : "selfcheck_sync: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
