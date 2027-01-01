// SPDX-License-Identifier: Apache-2.0
// Checks of EntityWire.h and EntityRules.h without the game. The hexadecimal vectors are the same as in
// Snet2EntityProtocolTests.cs and UdpSessionSecurityTests.cs of ScarlettServer.
#include "EntityRules.h"
#include "EntityTouch.h"

#include <cstdio>
#include <random>

using namespace scarlett::ent;

static int g_failed = 0;

static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

static std::string Hex(const Bytes& b) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (uint8_t v : b) { s.push_back(d[v >> 4]); s.push_back(d[v & 15]); }
    return s;
}

static Bytes Raw(const std::string& hex) {
    Bytes b;
    auto n = [](char c) { return static_cast<uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10); };
    for (size_t i = 0; i + 1 < hex.size(); i += 2) b.push_back(static_cast<uint8_t>(n(hex[i]) << 4 | n(hex[i + 1])));
    return b;
}

static bool Near(double a, double b, double tolerance = 0.006) { return std::fabs(a - b) <= tolerance; }

static void TestVectors() {
    Bytes b = Raw("0201a0000403020102f9fff2ff03002c01");
    Rules rules;
    Check(Decode(b.data(), b.size(), rules) && rules.mode == Mode::Traffic && rules.flags == kRulesShareAmbient &&
              rules.cellSize == 160 && rules.generation == 0x01020304u && rules.cells.size() == 2 &&
              rules.cells[0] == Cell{-7, -14} && rules.cells[1] == Cell{3, 300},
          "wire: rules");
    Check(rules.rates == Rates{}, "wire: rules of an older server, without rates");
    Check(!Decode(b.data(), b.size() - 1, rules), "wire: rules cut short");
    b = Raw("0201a0000403020102f9fff2ff03002c013c1e0f");
    Check(Decode(b.data(), b.size(), rules) && rules.rates == Rates{60, 30, 15} && rules.cells.size() == 2, "wire: rules with rates");
    Check(!Decode(b.data(), b.size() - 1, rules), "wire: rates cut short");

    Check(Hex(Encode(std::vector<StateItem>{{0xE0000001u, 2, StateKind::Ready}, {0xE0000002u, 1, StateKind::Gone}})) ==
              "02010000e00200000001020000e00100000003",
          "wire: state");

    Damage hit;
    hit.netId = 0xE0000010u; hit.weapon = 0xA2719263u; hit.amount = 45; hit.kind = DamageKind::Tyre; hit.component = 3; hit.attacker = "pA";
    b = Raw("100000e0639271a22d000403027041");
    Damage back;
    Check(Encode(hit) == b && Decode(b.data(), b.size(), back) && back.attacker == "pA" && back.amount == 45, "wire: damage");

    b = Raw("04030201d0c0b0a00700000000020100");
    SpawnPermit permit;
    Check(Decode(b.data(), b.size(), permit) && permit.requestId == 0x01020304u && permit.netId == 0xA0B0C0D0u && permit.epoch == 7 &&
              permit.result == Permit::Granted && permit.kind == Kind::Ped && permit.origin == Origin::Ambient,
          "wire: permit");
    Check(Hex(EncodeClaim(0x11223344u, 0x55667788u, ClaimReason::DriverSeat, 0)) == "443322118877665501000000", "wire: claim");
    b = Raw("4433221102000000");
    uint32_t id = 0;
    uint8_t reason = 0;
    Check(DecodeDespawn(b.data(), b.size(), id, reason) && id == 0x11223344u && reason == 2, "wire: despawn");

    b = Raw("785634120700000001010203887766554433221102704109000000d2040000d2e9ffff10270000"
            "e4305e011fffc2016aff1900ad000000050000000000000000e0e204040302010200020270410101"
            "ddccbbaa0300aabbcc8403b6031234560102030405060708");
    Create c;
    Check(Decode(b.data(), b.size(), c) && c.netId == 0x12345678u && c.bucket == 7 && c.model == 0x1122334455667788ULL && c.owner == "pA" &&
              c.epoch == 9 && Near(c.pose.x, 1.234) && Near(c.pose.y, -5.678) && Near(c.pose.yaw, 1.2) && Near(c.pose.pitch, 3.5) &&
              Near(c.pose.vx, 4.5) && c.health == 173 && Near(c.pose.steer, -0.25) && Near(c.pose.forward, 12.5) &&
              c.linked == 0x01020304u && c.seats.size() == 2 && c.seats[1].netId == 0xAABBCCDDu && c.metadata.size() == 3 &&
              c.hasDamage && c.damage.engine == 900 && c.damage.zones[7] == 8 && c.trailer && !c.serverOwned,
          "wire: create");

    Snapshot s;
    s.netId = 0x10203040u; s.epoch = 5; s.sequence = 9;
    s.pose.x = 10; s.pose.y = 20; s.pose.z = 30; s.pose.yaw = 0.5; s.pose.pitch = 1.5; s.pose.roll = -1.5;
    s.pose.vx = 3; s.pose.vy = -4; s.pose.vz = 0.5; s.pose.steer = 0.5f; s.pose.forward = 8;
    s.health = 80; s.stateFlags = 0x10; s.scenario = 77; s.linked = 0x55667788u;
    s.hasSeats = s.hasMetadata = s.hasDamage = true;
    Seat seat;
    seat.occupant = 2;
    seat.peer = "pB";
    s.seats.push_back(seat);
    s.metadata = {1, 2, 3, 4};
    s.damage.engine = 700; s.damage.body = 800; s.damage.tyres = 1; s.damage.doors = 2; s.damage.windows = 3;
    const std::string golden =
        "4030201005000000090000000700000010270000204e0000307500005f1496006aff2c0170fe"
        "320050000000100000004d0000000040200388776655010002027042040001020304bc022003"
        "0102030000000000000000";
    Check(Hex(Encode(s)) == golden, "wire: snapshot is written like the server does");
    b = Raw(golden);
    Snapshot r;
    Check(Decode(b.data(), b.size(), r) && r.sequence == 9 && Near(r.pose.vy, -4) && r.damage.body == 800, "wire: snapshot is read");
    bool refused = true;
    for (size_t n = 0; n < b.size(); ++n) refused = refused && !Decode(b.data(), n, r);
    Check(refused, "wire: a snapshot cut short is refused");

    SpawnReq q;
    q.requestId = 7; q.kind = Kind::Ped; q.origin = Origin::Ambient; q.flags = 1; q.model = 0xABCDEF1234567890ULL;
    q.x = -100.5; q.y = 200.25; q.z = 3.5; q.heading = 1.25; q.health = 200; q.metadata = {9, 8, 7};
    Check(Hex(Encode(q)) == "07000000020101009078563412efcdab6c77feff3a0e0300ac0d0000ee320000c80000000300090807", "wire: spawn request");
}

static Bytes Hexed(const char* text) { return Raw(text); }

/// Writes a create or a transfer as the server would.
static Bytes MakeCreate(uint32_t id, const std::string& owner, uint32_t epoch, double x = 0) {
    detail::Writer w;
    w.U32(id); w.I32(0); w.U8(1); w.U8(1); w.U8(2); w.U8(0);
    w.U64(0xE35F4C932B2E9C3FULL);
    w.Peer(owner);
    w.U32(epoch);
    Pose p;
    p.x = x;
    w.PoseBlock(p);
    w.I32(1000); w.U32(1); w.U32(0); w.I16(0); w.I16(0); w.U32(0); w.U8(0); w.U16(0);
    return w.b;
}

static Bytes MakeTransfer(uint32_t id, const std::string& owner, uint32_t epoch, TransferReason why) {
    detail::Writer w;
    w.U32(id); w.U32(epoch); w.U8(2); w.U8(static_cast<uint8_t>(why)); w.U16(0); w.Peer(owner);
    return w.b;
}

static Bytes MakePose(uint32_t id, uint32_t epoch, uint32_t sequence, double x) {
    Snapshot s;
    s.netId = id; s.epoch = epoch; s.sequence = sequence; s.pose.x = x; s.health = 1000;
    s.sentMs = static_cast<uint16_t>(sequence * 50);
    return Encode(s);
}

static void Give(Registry& r, Msg tag, const Bytes& b, uint64_t now) { r.OnMessage(static_cast<uint8_t>(tag), b.data(), b.size(), now); }

static int Count(const std::vector<Registry::Out>& out, Msg tag) {
    int n = 0;
    for (const auto& o : out) n += o.tag == static_cast<uint8_t>(tag) ? 1 : 0;
    return n;
}

static void TestRegistry() {
    Registry r(100);
    r.SetSelf("me");
    std::vector<Registry::Out> out;
    r.Step(1000, out);
    Check(out.empty() && r.CurrentMode() == Mode::Off, "registry: silent until the server turns it on");

    Give(r, Msg::Rules, Hexed("0100a0000100000000"), 1000);
    Check(r.CurrentMode() == Mode::Vehicles && r.Generation() == 1, "registry: rules turn it on");
    r.Step(1000, out);
    Check(out.size() == 1 && out[0].tag == uint8_t(Msg::State) && out[0].reliable && out[0].payload == Hexed("01000000000100000001"),
          "registry: accepts the offer");
    out.clear();
    SpawnReq q;
    q.model = 5;
    const uint32_t req = r.RequestSpawn(q);
    r.Step(1000, out);
    Check(Count(out, Msg::SpawnReq) == 1, "registry: asks for its car");
    out.clear();
    r.OnNewSession(1100);
    r.Step(1100, out);
    Check(Count(out, Msg::SpawnReq) == 1 && r.PendingRequests() == 1, "registry: repeats the request with the same number after a cut");
    out.clear();
    Give(r, Msg::Rules, Hexed("0100a0000100000000"), 1100);
    detail::Writer w;
    w.U32(req); w.U32(0xE0000001u); w.U32(1); w.U8(0); w.U8(1); w.U8(2); w.U8(0);
    Give(r, Msg::SpawnPermit, w.b, 1200);
    Check(r.Find(0xE0000001u) != nullptr && r.Mine(*r.Find(0xE0000001u)) && r.TakeAnswers().size() == 1, "registry: gets its car");
    r.Step(1200, out);
    Check(Count(out, Msg::Snapshot) == 1, "registry: the owner sends poses");
    out.clear();

    r.Find(0xE0000001u)->pose.vx = 10;
    int poses = 0;
    for (uint64_t t = 1200; t < 2200; t += 10) { out.clear(); r.Step(t, out); poses += Count(out, Msg::Snapshot); }
    Check(poses >= 18 && poses <= 21, "registry: 20 poses per second when moving");
    r.Find(0xE0000001u)->pose.vx = 0;
    poses = 0;
    for (uint64_t t = 2200; t < 2400; t += 10) { out.clear(); r.Step(t, out); poses += Count(out, Msg::Snapshot); }
    Check(poses == 3, "registry: tells three times that it has stopped");
    poses = 0;
    for (uint64_t t = 2400; t < 6400; t += 10) { out.clear(); r.Step(t, out); poses += Count(out, Msg::Snapshot); }
    Check(poses >= 4 && poses <= 5, "registry: one per second when parked");

    Give(r, Msg::Transfer, MakeTransfer(0xE0000001u, "other", 2, TransferReason::Claim), 6300);
    out.clear();
    r.Step(9000, out);
    Check(!r.Mine(*r.Find(0xE0000001u)) && Count(out, Msg::Snapshot) == 0, "registry: stops sending when it is no longer the owner");
    Give(r, Msg::Snapshot, MakePose(0xE0000001u, 1, 50, 99), 9000);
    Check(r.Find(0xE0000001u)->pose.x != 99, "registry: a pose of the previous owner is discarded");
    Give(r, Msg::Snapshot, MakePose(0xE0000001u, 3, 4, 7), 9000);
    Give(r, Msg::Snapshot, MakePose(0xE0000001u, 3, 3, 6), 9001);
    Check(r.Find(0xE0000001u)->pose.x == 7 && r.Find(0xE0000001u)->epoch == 3, "registry: a newer owner is accepted before its notice, in order");

    Give(r, Msg::Create, MakeCreate(0xE0000001u, "other", 2), 9100);
    Check(r.Find(0xE0000001u)->epoch == 3, "registry: a late create does not go back in time");
    Give(r, Msg::Create, MakeCreate(0xE0000002u, "other", 1), 9100);
    out.clear();
    r.Step(9100, out);
    const int first = Count(out, Msg::State);
    r.Ready(0xE0000002u);
    out.clear();
    r.Step(9110, out);
    Check(first == 1 && Count(out, Msg::State) == 1, "registry: says when the copy exists");
    Give(r, Msg::Create, MakeCreate(0xE0000002u, "other", 1), 9200);
    out.clear();
    r.Step(9200, out);
    Check(Count(out, Msg::State) == 1, "registry: says it again if the server asks again");

    Give(r, Msg::Transfer, MakeTransfer(0xE0000077u, "me", 4, TransferReason::OutOfRange), 9300);
    out.clear();
    r.Step(9300, out);
    Check(out.size() == 1 && Hex(out[0].payload) == "01770000e00400000003", "registry: refuses to own what it does not have");
    Give(r, Msg::Transfer, MakeTransfer(0xE0000002u, "other", 1, TransferReason::Denied), 9300);
    Check(r.TakeDenied().size() == 1, "registry: a denial reaches the player");

    r.OnNewSession(10000);
    Give(r, Msg::Rules, Hexed("0100a0000100000000"), 10010);
    Give(r, Msg::Create, MakeCreate(0xE0000002u, "other", 1), 10020);
    out.clear();
    r.Step(14900, out);
    Check(r.Copies().size() == 2, "registry: copies wait for confirmation after a cut");
    r.Step(15001, out);
    const std::vector<Registry::Removed> gone = r.TakeRemoved();
    Check(r.Copies().size() == 1 && gone.size() == 1 && gone[0].copy.netId == 0xE0000001u, "registry: what the server no longer has is removed");

    Give(r, Msg::Rules, Hexed("0000a0000200000000"), 16000);
    Check(r.Copies().empty() && r.CurrentMode() == Mode::Off && r.TakeRemoved().size() == 1, "registry: turning it off removes everything");

    Give(r, Msg::Rules, Hexed("0100a0000300000000"), 17000);
    r.OnNewSession(18000);
    r.Step(23001, out);
    Check(r.CurrentMode() == Mode::Off, "registry: a server without the registry leaves it off");
}

/// A car on a curve sends 20 poses per second through a network with delay, jitter, loss and disorder.
static void TestPlayback(double loss, int delay, int jitter, double maxError, const char* what) {
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    auto truth = [](double ms) {
        const double a = ms / 1000.0 * 0.3;  // 25 m/s, radius 83 m
        Pose p;
        p.x = std::cos(a) * 83.3; p.y = std::sin(a) * 83.3; p.yaw = a;
        p.vx = -std::sin(a) * 25; p.vy = std::cos(a) * 25;
        return p;
    };
    std::multimap<uint64_t, uint32_t> wire;
    for (uint32_t t = 60000; t < 90000; t += 50) {  // the 16 bits of the clock turn over in between
        if (unit(rng) >= loss) wire.emplace(t + 500000 + static_cast<uint64_t>(delay + unit(rng) * jitter), t);
    }
    PosePlayback play;
    double worst = 0.0, worstStep = 0.0, px = 0.0, py = 0.0;
    bool has = false;
    uint32_t newest = 0;
    auto it = wire.begin();
    for (uint64_t now = 560000; now < 590000; now += 16) {
        for (; it != wire.end() && it->first <= now; ++it) {
            if (it->second <= newest) continue;  // the registry already discards what arrives out of order
            newest = it->second;
            play.Add(truth(it->second), static_cast<uint16_t>(it->second), it->first);
        }
        Pose p;
        if (now < 562000 || !play.At(now, p)) continue;
        // The nearest point of the real path: being late is expected, leaving the road is not.
        worst = (std::max)(worst, std::fabs(std::sqrt(p.x * p.x + p.y * p.y) - 83.3));
        if (has) worstStep = (std::max)(worstStep, std::hypot(p.x - px, p.y - py));
        px = p.x;
        py = p.y;
        has = true;
    }
    std::printf("     %s: off the road %.2f m, longest step %.2f m (normal 0.40), delay %.0f ms\n", what, worst, worstStep, play.DelayMs());
    Check(has && worst <= maxError && worstStep <= 0.4 + maxError * 3.0, what);
}

static void TestMotionRules() {
    PosePlayback parked;
    Pose p;
    p.x = 5;
    parked.Add(p, 1000, 10000);
    parked.Add(p, 2000, 11000);
    p.x = 5.4;
    p.vx = 8;
    parked.Add(p, 2900, 11900);
    Pose at;
    parked.At(11820, at);
    Check(at.x == 5, "playback: a parked car does not creep before it starts");
    parked.At(20000, at);
    Check(at.vx == 0 && at.x < 5.4 + 8 * 0.26, "playback: without news it stops soon");

    PosePlayback silent;
    Pose q;
    q.x = 1;
    silent.Add(q, 1000, 10000);
    silent.Add(q, 1050, 10050);
    for (uint64_t late = 45000; late < 46000; late += 50) {  // more than half a turn of its clock
        q.x = 90;
        silent.Add(q, static_cast<uint16_t>(late - 9000), late);
    }
    silent.At(46000, at);
    Check(at.x == 90, "playback: after a long silence it goes on where it is, not where it was");

    Check(SnapMeters(10) == 6 && Near(SnapMeters(34), 13.6) && PullLimit(10) == 12 && PullLimit(50) == 25, "copy: limits grow with speed");

    MotionWatch w;
    uint64_t t = 1000;
    bool ignored = false;
    for (int i = 0; i < 100; ++i, t += 16) ignored = ignored || w.Ignores(i * 0.24, 0, 0, 15, 0, 0, t);
    Check(!ignored, "copy: one that obeys is left alone");
    for (int i = 0; i < 40 && !ignored; ++i, t += 16) ignored = w.Ignores(24, 0, 0, 15, 0, 0, t);
    Check(ignored && t < 1000 + 100 * 16 + 1000, "copy: one that ignores its speed is noticed in under a second");
    w.Reset();
    ignored = false;
    for (int i = 0; i < 100; ++i, t += 16) ignored = ignored || w.Ignores(0, 0, 0, 0.5, 0, 0, t);
    Check(!ignored, "copy: a car that barely moves is not judged");

    // A copy 200 m away, at 30 frames per second, that takes the speed and does not move until "frozen" ends.
    FarCarry carry;
    double x = 0, pose = 0;
    int carriedFrames = 0, firstCarried = -1;
    const auto frames = [&](int count, bool frozen, double meters, double speed) {
        for (int i = 0; i < count; ++i, t += 33) {
            pose += speed * 0.033;
            if (carry.Update(x, 0, 0, speed, 0, 0, meters, t)) {
                if (firstCarried < 0) firstCarried = i;
                ++carriedFrames;
                x = pose;
                carry.Placed(x, 0, 0, speed, 0, 0);
            }
            if (!frozen) x += speed * 0.033;
        }
    };
    frames(60, false, 200, 12);
    Check(carriedFrames == 0, "far copy: one that moves is not carried");
    frames(60, true, 200, 12);
    Check(firstCarried >= 0 && firstCarried <= 10 && std::fabs(x - pose) < 0.01, "far copy: one that stays still is carried in a third of a second");
    frames(30, false, 200, 12);
    Check(!carry.On(), "far copy: it is let go when it moves by itself");
    frames(30, true, 200, 12);
    const bool again = carry.On();
    carriedFrames = 0;
    frames(30, true, 20, 12);
    Check(again && !carry.On() && carriedFrames == 0, "far copy: nothing is carried close to the player");
    frames(30, true, 200, 0.3);
    Check(carriedFrames == 0, "far copy: one that barely moves is not judged");

    CreateRetry retry;
    uint64_t now = 0;
    int tries = 0;
    do { ++tries; while (!retry.Due(now)) now += 100; } while (retry.Failed(now) && tries < 50);
    Check(tries == 6 && now == 15500, "copy: gives up after six attempts, 15.5 s");
}

/// Two cars on the same line, each frame of 16 ms. "after": what the game left of the speed of this one.
static void TestBump() {
    struct End { int hits = 0, pushes = 0; double push = 0; uint64_t looseMs = 0; };
    const auto crash = [](double mine, double its, double after, bool fromTouching, int frames = 90) {
        End e;
        Bump b;
        double x = fromTouching ? 4 : 10, v = mine;
        for (int i = 0; i < frames; ++i) {
            const uint64_t now = 100000u + static_cast<uint64_t>(i) * 16u;
            const bool touch = x <= 4.3;
            if (touch && e.hits == 0 && !fromTouching) v = after;  // the game has already worked it out when it says that they touch
            const Bump::Told t = b.Step(Bump::Seen{x, 0, 0, v, 0, its, 0}, 60, now, [&] { return touch; });
            e.hits += t.hit ? 1 : 0;
            if (t.pushX != 0) { ++e.pushes; e.push += -t.pushX; v += t.pushX; }
            e.looseMs += t.loose ? 16u : 0u;
            x -= (touch ? 0.0 : v - its) * 0.016;
        }
        return e;
    };
    const End felt = crash(20, 5, 13, false), wall = crash(20, 5, 20, false), soft = crash(6, 4, 6, false), stuck = crash(20, 5, 20, true), head = crash(15, -15, 15, false);
    Check(felt.hits == 1 && felt.pushes == 0 && felt.looseMs >= 112 && felt.looseMs <= 272, "bump: a crash that the game worked out is left to the game, and nobody pulls the copy for a moment");
    Check(wall.hits == 1 && wall.pushes == 1 && wall.push > 4.0 && wall.push <= Bump::kMostPush, "bump: one that took nothing from this car is felt, once and with a limit");
    Check(head.push <= Bump::kMostPush, "bump: also head on");
    Check(soft.hits == 0 && stuck.hits == 0, "bump: a touch while parking is not a crash, nor is a copy that appeared against this car");
    Bump far;
    bool asked = false;
    for (int i = 0; i < 20; ++i) far.Step(Bump::Seen{14, 0, 0, 30, 0, 0, 0}, 60, 1000u + static_cast<uint64_t>(i) * 16u, [&] { asked = true; return true; });
    Bump above;
    for (int i = 0; i < 20; ++i) above.Step(Bump::Seen{1, 0, 5, 30, 0, 0, 0}, 60, 1000u + static_cast<uint64_t>(i) * 16u, [&] { asked = true; return true; });
    Check(!asked, "bump: what is far or on a bridge is not even asked about");

    Check(RoomAhead(0, 10, 0, 0, 8) > 7.0 && RoomAhead(0, 10, 0, 0, 8) < 7.4 && RoomAhead(0, -3, 0, 0, 8) < 0 && RoomAhead(3, 10, 0, 0, 8) < 0 && RoomAhead(0, 10, 4, 0, 8) < 0 && RoomAhead(0, 1, 0, 0, 8) == 0,
        "yield: only for whoever is in front, at the same height");
    // At each moment it goes as fast as it can still stop.
    double gap = 30, speed = 14;
    for (int i = 0; i < 400; ++i) { speed = (std::min)(14.0, SpeedToStop(gap)); gap -= speed * 0.016; }
    Check(gap > 0.3 && speed < 0.3, "yield: it stops before, and not at once");

    FloorWatch floor;
    int lost = 0, jump = 0, ramp = 0;
    for (int i = 0; i < 100; ++i) lost += floor.Lost(4, 0, 0, 5000u + static_cast<uint64_t>(i) * 16u) ? 1 : 0;
    FloorWatch flies, climbs;
    for (int i = 0; i < 200; ++i) { jump += flies.Lost(3, 4, 0, 5000u + static_cast<uint64_t>(i) * 16u) ? 1 : 0; ramp += climbs.Lost(1.2, 0, 0, 5000u + static_cast<uint64_t>(i) * 16u) ? 1 : 0; }
    Check(lost == 1 && jump == 0 && ramp == 0, "floor: a copy on another floor is noticed, and not one that jumps or comes behind on a slope");

    PlaceWait place;
    Check(place.May(false, false, 100) && !place.May(true, false, 116) && !place.May(true, false, 1000) && place.May(true, false, 1700), "place: it waits for a free one, and not for ever");
    PlaceWait mine;
    bool ever = false;
    for (uint64_t t = 100; t < 20000; t += 16) ever = ever || mine.May(true, true, t);
    Check(!ever && mine.May(false, false, 20016), "place: on top of this player it waits for as long as it takes");
}

static void TestLocalUse() {
    LocalSeen s;
    s.meters = 60;
    s.ownCell = true;
    Check(DecideLocal(true, s, 150, 120) == LocalUse::Register, "traffic: registered in its own cell");
    Check(DecideLocal(false, s, 150, 120) == LocalUse::Leave, "traffic: nothing is done without company");
    s.ownCell = false;
    Check(DecideLocal(true, s, 150, 120) == LocalUse::Remove, "traffic: makes room in somebody else's cell");
    Check(DecideLocal(false, s, 150, 120) == LocalUse::Leave, "traffic: alone, the game keeps its cars");
    s.meters = 180;
    Check(DecideLocal(true, s, 150, 120) == LocalUse::Leave, "traffic: far away nothing is touched");
    s.meters = 10;
    s.busy = true;
    Check(DecideLocal(true, s, 150, 120) == LocalUse::Leave, "traffic: a car with a player is never touched");
    s.empty = true;
    Check(DecideLocal(true, s, 150, 120) == LocalUse::Leave, "traffic: not even where there has to be none");
    s.busy = false;
    s.ownCell = true;
    Check(DecideLocal(true, s, 150, 120) == LocalUse::Remove && DecideLocal(false, s, 150, 120) == LocalUse::Remove, "traffic: what there was in an empty dimension goes away, also alone");

    Registry r;
    Give(r, Msg::Rules, Hexed("0201a0000403020102f9fff2ff03002c01"), 1);
    Check(r.OwnsCellAt(-1000, -2100) && !r.OwnsCellAt(-1000, 2100) && !r.OwnsCellAt(0, 0) && r.ShareAmbient(), "traffic: cells of the map");
}

/// Who sits in a car is not confirmed by anybody. Six in a row lost, with 19 of each 100 lost on the way, is one of each twenty thousand.
static void TestNews() {
    Registry r;
    r.SetSelf("me");
    std::vector<Registry::Out> out;
    Give(r, Msg::Rules, Hexed("0100a0000100000000"), 1000);
    SpawnReq q;
    q.model = 5;
    const uint32_t req = r.RequestSpawn(q);
    r.Step(1000, out);
    detail::Writer w;
    w.U32(req); w.U32(0xE0000001u); w.U32(1); w.U8(0); w.U8(1); w.U8(2); w.U8(0);
    Give(r, Msg::SpawnPermit, w.b, 1000);
    r.Step(1000, out);  // the first details, still without a driver
    Seat driver;
    driver.netId = 0xE0000002u;
    Registry::Copy& car = *r.Find(0xE0000001u);
    car.seats = {driver};
    car.detailsChanged = true;
    std::vector<uint64_t> told;
    for (uint64_t now = 1010; now < 6500; now += 10) {
        out.clear();
        r.Step(now, out);
        for (const auto& o : out) {
            Snapshot s;
            if (o.tag == static_cast<uint8_t>(Msg::Snapshot) && Decode(o.payload.data(), o.payload.size(), s) && s.hasSeats && s.seats.size() == 1) told.push_back(now - 1000);
        }
    }
    Check(told == std::vector<uint64_t>{200, 400, 600, 1100, 1600, 2100, 4100}, "news: who drives a car is told six times in two seconds, and then as always");
}

static void TestRevive() {
    ReviveWindow w;
    w.See(200, 1000);
    Check(!w.Offer(1000), "revive: nobody offers it to the living");
    w.See(0, 2000);
    Check(w.Offer(2000) && w.Offer(5400) && !w.Offer(5600), "revive: offered only while it works");
    w.Asked(3000);
    Check(!w.Offer(3100), "revive: asked once");
    w.See(200, 3400);
    Check(w.Take() == ReviveWindow::Outcome::Revived && w.Take() == ReviveWindow::Outcome::None, "revive: said when the health is back");
    w.See(0, 10000);
    w.Asked(11000);
    w.See(0, 13600);
    Check(w.Take() == ReviveWindow::Outcome::TooLate, "revive: says when it did not work");
}

static void TestPoseTiming() {
    Registry r(1);
    r.SetSelf("me");
    Give(r, Msg::Rules, Hexed("0100a0000100000000"), 1000);
    Give(r, Msg::Create, MakeCreate(0xE0000001u, "me", 1), 1000);
    r.Ready(0xE0000001u);
    Registry::Copy& c = *r.Find(0xE0000001u);
    c.pose.vx = 20;
    std::vector<Registry::Out> out;
    Check(r.PoseDue(c, 1000), "timing: the first pose is due at once");
    r.Step(1000, out, false);
    Check(Count(out, Msg::Snapshot) == 0 && Count(out, Msg::State) == 1, "timing: a pose that was not just read is not sent");
    r.Step(1010, out);
    Check(Count(out, Msg::Snapshot) == 1 && !r.PoseDue(c, 1059) && r.PoseDue(c, 1060), "timing: 50 ms while it moves");
    c.pose.vx = 0;
    out.clear();
    for (uint64_t t = 1020; t <= 1500; t += 10) r.Step(t, out);
    Check(Count(out, Msg::Snapshot) == 3, "timing: a stop is told three times without waiting");
    Check(!r.PoseDue(c, 2159) && r.PoseDue(c, 2160), "timing: one second while it is parked");
}

/// Poses that leave in ten seconds, with a game that draws so many times each second.
static void TestPaceByFrames() {
    const auto count = [](double fps, const char* rates) {
        Registry r(1);
        r.SetSelf("me");
        Give(r, Msg::Rules, Hexed((std::string("0100a0000100000000") + rates).c_str()), 1000);
        Give(r, Msg::Create, MakeCreate(0xE0000001u, "me", 1), 1000);
        r.Ready(0xE0000001u);
        std::vector<Registry::Out> out;
        for (double t = 2000; t < 12000; t += 1000.0 / fps) {
            r.Find(0xE0000001u)->pose.vx = 20;
            r.Step(static_cast<uint64_t>(t), out);
        }
        return Count(out, Msg::Snapshot) / 10.0;
    };
    const double slow = count(21, ""), usual = count(60, ""), more = count(60, "282d0a"), wild = count(60, "ffffff");
    std::printf("     poses each second: %.1f at 21 FPS, %.1f at 60; asked for 45: %.1f; asked for 255: %.1f\n", slow, usual, more, wild);
    Check(slow > 18, "pace: at 21 FPS a car is told in almost every frame, not in every second one");
    Check(usual > 18 && usual < 22, "pace: at 60 FPS, 20 times each second");
    Check(more > 42 && more < 48 && wild <= 61, "pace: what the server asks for, within limits");
}

int main() {
    TestVectors();
    TestRegistry();
    TestPoseTiming();
    TestPaceByFrames();
    TestPlayback(0.0, 40, 10, 0.05, "playback: good network");
    TestPlayback(0.05, 80, 40, 0.10, "playback: 5% loss");
    TestPlayback(0.15, 120, 80, 0.40, "playback: 15% loss and 80 ms of jitter");
    TestMotionRules();
    TestBump();
    TestLocalUse();
    TestNews();
    TestRevive();
    std::printf(g_failed == 0 ? "selfcheck_entities: OK\n" : "selfcheck_entities: %d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
