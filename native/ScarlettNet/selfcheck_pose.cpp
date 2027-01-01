// SPDX-License-Identifier: Apache-2.0
// Development tool: the posture of a body without the game. A skeleton is invented with the same shape in memory, somebody moves
// it, it travels through a bad network and it is put on another one. Build and run: selfcheck.ps1. It never becomes part of the plugin.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "BodyRig.h"

#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <thread>

using namespace scarlett::body;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }
static std::string F(double v, int digits = 2) { char t[40]; std::snprintf(t, sizeof(t), "%.*f", digits, v); return t; }

static Turn About(float x, float y, float z, float angle) {
    const float n = std::sqrt(x * x + y * y + z * z), s = std::sin(angle / 2) / n;
    return {x * s, y * s, z * s, std::cos(angle / 2)};
}

// ---------------------------------------------------------------- an invented skeleton

/// Common bones that an animation moves, others that the game works out from them, and clothes. As in the game, some bones have no
/// room of their own in the block of numbers.
class Doll {
public:
    static constexpr int kCommon = 140, kTotal = 180;

    explicit Doll(unsigned print = 0) {
        for (int i = 0; i < kTotal; ++i) {
            // Pelvis, a column, and limbs of eight bones that hang from it.
            int p = i < 4 ? i - 1 : i < 12 ? i - 1 : 4 + (i - 12) / 8 % 8;
            if (i >= 12 && (i - 12) % 8 != 0) p = i - 1;
            if (i >= kCommon) p = i - kCommon;
            if (i == 20 && print != 0) p = 6;
            parents[i] = static_cast<int16_t>(p);
            restAt[i] = i == 0 ? Spot{0, 0, 0} : i < 12 ? Spot{0.01f, 0.0f, 0.08f} : Spot{0.02f + 0.02f * (i % 3), 0.01f, -0.06f};
        }
        slotOf.assign(kTotal, -1);
        int slot = 0;
        for (int i = 0; i < kTotal; ++i) if (i % 23 != 22) slotOf[i] = static_cast<int16_t>(slot++);
        slots = slot;
        const size_t bytes = 48ull * (2ull * slots + 1) + 2ull * kTotal;
        memory.assign(bytes / 16 + 2, Line{});
        auto* rows = reinterpret_cast<uint8_t*>(memory.data());
        std::memcpy(rows + 48ull * (2ull * slots + 1), slotOf.data(), 2ull * kTotal);
        rest.assign(80 * kCommon, 0);
        for (int i = 0; i < kCommon; ++i) { const float w = 1; std::memcpy(&rest[80 * i + 12], &w, 4); std::memcpy(&rest[80 * i + 16], &restAt[i], 12); }
        const auto put = [](std::vector<uint8_t>& to, size_t at, uint64_t v, size_t n) { std::memcpy(&to[at], &v, n); };
        piece.assign(0x80, 0);
        put(piece, 0x28, reinterpret_cast<uint64_t>(rest.data()), 8);
        put(piece, 0x40, reinterpret_cast<uint64_t>(parents), 8);
        put(piece, 0x6C, kCommon, 2);
        skeleton.assign(0x200, 0);
        put(skeleton, 0, reinterpret_cast<uint64_t>(rows), 8);
        put(skeleton, 0x18, reinterpret_cast<uint64_t>(piece.data()), 8);
        put(skeleton, 0x1D0, kCommon, 4);
        put(skeleton, 0x1D4, kTotal, 4);
        put(skeleton, 0x1D8, static_cast<uint64_t>(slots), 4);
        // The block: a place and a turn for each bone, and one without room that all share.
        block.assign(2 * kTotal + 1, Line{});
        map.assign(6 * kTotal + 16, 0);
        for (int i = 0; i < kTotal; ++i) {
            const bool no = slotOf[i] < 0;
            map[16 + 6 * i] = static_cast<uint16_t>(no ? 0x8000 | 8 * kTotal : 8 * i);
            map[16 + 6 * i + 1] = static_cast<uint16_t>(no ? 0x8000 | 8 * kTotal : 8 * i + 4);
        }
        std::memset(&memory[0], 0, 48);
    }
    static bool Animated(int i) { return i < 12 || (i < kCommon && (i - 12) % 8 < 5); }

    uintptr_t Skeleton() const { return reinterpret_cast<uintptr_t>(skeleton.data()); }
    uintptr_t Block() const { return reinterpret_cast<uintptr_t>(block.data()); }
    uintptr_t Map() const { return reinterpret_cast<uintptr_t>(map.data() + 16); }

    /// The animation of this game: it says how its bones are, and nothing of the rest.
    void Animate(double t, float size = 1.0f) {
        for (int i = 0; i < kTotal; ++i) {
            if (slotOf[i] < 0) continue;
            if (!Animated(i)) { std::memset(&block[2 * i], 0xFF, 32); continue; }
            const Turn q = About(1.0f + i % 3, static_cast<float>(i % 5), 1.0f, size * 0.6f * static_cast<float>(std::sin(t * (1.5 + 0.1 * (i % 7)) + i)));
            Spot at = restAt[i];
            if (i == 1) at.z += size * 0.05f * static_cast<float>(std::sin(t * 6));
            std::memcpy(&block[2 * i], &at, 12);
            std::memcpy(&block[2 * i + 1], &q, 16);
        }
    }
    /// What the job of the muscles does here: the others are half of the one that they hang from.
    void Muscles() {
        for (int i = 0; i < kTotal; ++i) {
            if (slotOf[i] < 0 || Animated(i)) continue;
            Turn up;
            if (slotOf[parents[i]] >= 0) std::memcpy(&up, &block[2 * parents[i] + 1], 16);
            const Turn half = Between(Turn{}, up, 0.5f);
            std::memcpy(&block[2 * i], &restAt[i], 12);
            std::memcpy(&block[2 * i + 1], &half, 16);
        }
    }
    void Compose() {
        auto* rows = reinterpret_cast<rig::Row*>(memory.data());
        for (int i = 0; i < kTotal; ++i) {
            if (slotOf[i] < 0) continue;
            rig::Row local{};
            Spot at;
            std::memcpy(&at, &block[2 * i], 12);
            std::memcpy(&local.q, &block[2 * i + 1], 16);
            uint32_t no; std::memcpy(&no, &local.q, 4);
            if (no == 0xFFFFFFFFu) { local.q = Turn{}; at = restAt[i]; }
            local.at[0] = at.x; local.at[1] = at.y; local.at[2] = at.z;
            for (float& k : local.size) k = 1;
            rows[slotOf[i]] = local;
            const int p = parents[i];
            if (p >= 0 && slotOf[p] >= 0) {
                const rig::Row& up = rows[slots + 1 + slotOf[p]];
                const Spot to = Spot{up.at[0], up.at[1], up.at[2]} + up.q * at;
                local.q = up.q * local.q;
                Settle(local.q);
                local.at[0] = to.x; local.at[1] = to.y; local.at[2] = to.z;
            }
            rows[slots + 1 + slotOf[i]] = local;
        }
    }
    void Frame(double t, float size = 1.0f) {
        Stage& s = TheStage();
        Animate(t, size);
        if (s.IsOwn(Skeleton())) { uint8_t said[kMostBones]; const int n = s.Note(Block(), Map(), said, 0); Muscles(); s.Note(Block(), Map(), said, n); }
        else { s.Write(Skeleton(), Block(), Map()); Muscles(); }
        s.Write(Skeleton(), Block(), Map());
        Compose();
    }
    Spot Placed(int i) const { const auto& r = reinterpret_cast<const rig::Row*>(memory.data())[slots + 1 + slotOf[i]]; return {r.at[0], r.at[1], r.at[2]}; }
    /// How far its bones are from those of another: on average, and the worst.
    std::pair<double, double> Off(const Doll& o) const {
        double sum = 0, most = 0; int n = 0;
        for (int i = 0; i < kTotal; ++i) if (slotOf[i] >= 0) { const double d = Apart(Placed(i), o.Placed(i)); sum += d; most = (std::max)(most, d); ++n; }
        return {sum / n, most};
    }

    struct alignas(16) Line { float v[4]{}; };
    int16_t parents[kTotal]{};
    Spot restAt[kTotal];
    std::vector<int16_t> slotOf;
    int slots = 0;
    std::vector<Line> memory, block;
    std::vector<uint8_t> rest, piece, skeleton;
    std::vector<uint16_t> map;
};

// ---------------------------------------------------------------- the numbers

static void Numbers() {
    std::printf("numbers\n");
    std::mt19937 rng(7);
    std::normal_distribution<float> n;
    double fine = 0, rough = 0, back = 0;
    for (int i = 0; i < 20000; ++i) {
        Turn q{n(rng), n(rng), n(rng), n(rng)};
        const float k = 1.0f / std::sqrt(Dot(q, q));
        q = {q.x * k, q.y * k, q.z * k, q.w * k};
        const auto off = [&](Turn r) { const Spot a = q * Spot{0.3f, 0.5f, 0.8f}, b = r * Spot{0.3f, 0.5f, 0.8f}; return static_cast<double>(Apart(a, b)) / 0.99; };
        fine = (std::max)(fine, off(wire::Unpack<12>(wire::Pack<12>(q))));
        rough = (std::max)(rough, off(wire::Unpack<10>(wire::Pack<10>(q))));
        const Spot v{0.1f, -0.7f, 0.4f};
        back = (std::max)(back, static_cast<double>(Apart(Back(q) * (q * v), v)));
    }
    Check(fine < 0.001, "a long bone is turned with less than a millimetre of error for each metre: " + F(fine * 1000, 2) + " mm");
    Check(rough < 0.004, "a short one with less than four: " + F(rough * 1000, 2) + " mm");
    Check(back < 1e-5, "a turn and its opposite leave things where they were");
    Turn bad{0, 0, 0, 0};
    Check(!Settle(bad) && bad.w == 1.0f, "what is not a turn stays as none");
    Turn nan{NAN, 0, 0, 1};
    Check(!Settle(nan) && nan.w == 1.0f, "nor what is not a number");
}

static Pose Example() {
    Pose p;
    p.slot = 513; p.seq = 70000; p.stampMs = 0xFFFFFFF0u; p.stepMs = 45; p.flags = kPoseAir | kPoseHeld; p.rig = 0xCAFEBABEu;
    p.x = -1234.567; p.y = 4321.1; p.z = 33.25; p.heading = 3.0; p.vx = 1.5f; p.vy = -2.25f; p.vz = 4.0f;
    p.shifts = {{0, {0, 0, 0.1f}}, {1, {0.01f, -0.02f, 0.95f}}};
    for (int i : {0, 1, 2, 3, 7, 8, 9, 300, 301, 1023}) p.joints.push_back(Joint{static_cast<uint16_t>(i), i < 9, About(1, 2, 3, 0.1f * (i % 11))});
    return p;
}

static void Bytes() {
    std::printf("bytes\n");
    const Pose p = Example();
    const std::vector<uint8_t> b = wire::Encode(p);
    Pose q;
    Check(wire::Decode(b.data(), b.size(), q), "it comes back");
    bool same = q.slot == p.slot && q.seq == p.seq && q.stampMs == p.stampMs && q.stepMs == p.stepMs && q.flags == p.flags && q.rig == p.rig && q.joints.size() == p.joints.size() && q.shifts.size() == 2;
    for (size_t i = 0; same && i < p.joints.size(); ++i) same = q.joints[i].bone == p.joints[i].bone && q.joints[i].fine == p.joints[i].fine && Angle(q.joints[i].turn, p.joints[i].turn) < 0.01f;
    Check(same, "and it is the same");
    Check(std::fabs(q.x - p.x) < 0.0011 && std::fabs(q.y - p.y) < 0.0011 && std::fabs(q.heading - p.heading) < 0.001 && Apart(q.shifts[1].at, p.shifts[1].at) < 0.0001f, "its place, with two millimetres");
    Check(wire::Encode(q) == b, "said again, the same bytes");
    std::string hex;
    for (const uint8_t v : b) { char t[3]; std::snprintf(t, sizeof(t), "%02x", v); hex += t; }
    std::printf("  vector: %s\n", hex.c_str());
    const char* const kVector = "";
    if (kVector[0] != 0) Check(hex == kVector, "the bytes that the server also knows");
    int taken = 0;
    for (size_t n = 0; n < b.size(); ++n) { Pose cut; taken += wire::Decode(b.data(), n, cut) ? 1 : 0; }
    Check(taken == 0, "a piece of it is not taken for a whole one");
    std::mt19937 rng(3);
    for (int i = 0; i < 200000; ++i) {
        std::vector<uint8_t> c = b;
        for (int k = 0; k < 4; ++k) c[rng() % c.size()] = static_cast<uint8_t>(rng());
        Pose any;
        if (wire::Decode(c.data(), c.size(), any)) for (const Joint& j : any.joints) if (j.bone >= kMostBones || std::fabs(Dot(j.turn, j.turn) - 1) > 0.01f) ++taken;
    }
    Check(taken == 0, "and with any bytes changed nothing strange comes out");
}

// ---------------------------------------------------------------- the skeleton

static void Skeletons() {
    std::printf("skeleton\n");
    Doll a, b(1);
    TheStage().Clear();
    a.Frame(0.3);
    auto body = std::make_unique<Body>();
    Check(rig::ReadBody(a.Skeleton(), *body) == 1 && body->bones == Doll::kCommon, "it is read");
    double off = 0;
    for (int i = 0; i < Doll::kCommon; ++i) {
        if (a.slotOf[i] < 0 || (a.parents[i] >= 0 && a.slotOf[a.parents[i]] < 0)) continue;
        Turn q; std::memcpy(&q, &a.block[2 * i + 1], 16);
        off = (std::max)(off, static_cast<double>(Angle(q, body->turn[i])));
    }
    Check(off < 0.002, "each bone under its parent, as the animation had said: " + F(off, 5) + " rad");
    Check(body->reach[4] > 0.3f && body->reach[139] == 0.0f, "how far each one reaches: " + F(body->reach[4]) + " m for the column");
    const uint32_t print = body->rig;
    rig::ReadBody(b.Skeleton(), *body);
    Check(body->rig != print, "one whose bones hang in another way has another print");
    Check(rig::ReadBody(0x10, *body) <= 0 && rig::ReadBody(0x7FFF00000000ull, *body) <= 0, "what is not a skeleton does not close anything");

    for (int i = 0; i < 200; ++i) { TheStage().Learn(a.Skeleton(), print, Doll::kCommon); a.Frame(i * 0.016); }
    int wrong = 0;
    for (int i = 0; i < Doll::kCommon; ++i) if (a.slotOf[i] >= 0 && TheStage().Who().Animated(i) != Doll::Animated(i)) ++wrong;
    Check(TheStage().Who().Known() && wrong == 0, "it learns which bones the game works out by itself");
}

// ---------------------------------------------------------------- from one to another

struct Trip { double mean = 0, worst = 0, place = 0, reserve = 0, bytes = 0, hz = 0, shake = 0; int shown = 0; };

/// One moves, another computer shows it. The network delays, loses and changes the order.
static Trip Travel(unsigned seed, double delayMs, double unevenMs, double lost, double frameMs, int keepOneOf = 1, double stillUntil = 0) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0, 1);
    Doll mine, copy;
    auto body = std::make_unique<Body>();
    auto teller = std::make_unique<Teller>();
    PosePlayer player;
    bool animated[kMostBones]{};
    for (int i = 0; i < Doll::kCommon; ++i) animated[i] = Doll::Animated(i) && mine.slotOf[i] >= 0;
    struct Flying { double at; std::vector<uint8_t> b; };
    std::vector<Flying> air;
    Trip r;
    const double skew = 123456.0;
    double nextLook = 0, sum = 0;
    int said = 0, samples = 0, count = 0;
    Shown shown;
    const auto time = [&](double ms) { return ms < stillUntil ? 0.0 : (ms - stillUntil) / 1000.0; };
    TheStage().Clear();
    for (double now = 0; now < 12000; now += 1) {
        if (now >= nextLook) {
            nextLook += Teller::kStepMs;
            const double t = time(now);
            mine.Frame(t);
            rig::ReadBody(mine.Skeleton(), *body);
            body->x = 3 * t; body->y = std::sin(t); body->z = 10; body->vx = now < stillUntil ? 0.0f : 3.0f; body->vy = now < stillUntil ? 0.0f : static_cast<float>(std::cos(t));
            Pose p;
            if (teller->Tell(*body, animated, now + skew, p)) {
                ++said;
                const std::vector<uint8_t> b = wire::Encode(p);
                r.bytes += static_cast<double>(b.size());
                if (++count % keepOneOf == 0 && u(rng) >= lost) air.push_back({now + delayMs + unevenMs * u(rng) * u(rng), b});
            }
        }
        for (size_t i = 0; i < air.size();) {
            if (air[i].at > now) { ++i; continue; }
            Pose p;
            if (wire::Decode(air[i].b.data(), air[i].b.size(), p)) player.Hear(std::move(p), now);
            air.erase(air.begin() + static_cast<ptrdiff_t>(i));
        }
        if (std::fmod(now, frameMs) >= 1) continue;
        TheStage().Begin();
        const bool any = player.At(now, shown);
        if (any) TheStage().Put(copy.Skeleton(), Doll::kCommon, shown);
        TheStage().End();
        copy.Frame(now / 1000.0 * 1.7, 0.4f);  // its own animation is another one
        if (!any || now < 2000) continue;
        ++r.shown;
        const double seen = player.LeftMs();
        const double at = now - (delayMs + player.ReserveMs());
        (void)seen;
        // Compared with how it really was at the moment that is being shown.
        double bestPlace = 1e9, best = 1e9;
        for (double d = -delayMs - 60; d <= 60; d += 2) {
            const double t = time((std::max)(0.0, at + d));
            const double place = std::hypot(shown.x - 3 * t, shown.y - std::sin(t));
            if (place < bestPlace) { bestPlace = place; best = at + d; }
        }
        if (now < stillUntil) best = 0;
        mine.Frame(time((std::max)(0.0, best)));
        const auto [mean, worst] = copy.Off(mine);
        sum += mean;
        ++samples;
        r.worst = (std::max)(r.worst, worst);
        r.place = (std::max)(r.place, bestPlace);
    }
    r.mean = samples > 0 ? sum / samples : 9;
    r.reserve = player.ReserveMs();
    r.bytes /= (std::max)(1, said);
    r.hz = said / 12.0;
    return r;
}

static void Trips() {
    std::printf("from one to another\n");
    const auto tell = [](const char* name, const Trip& t) {
        std::printf("  %-26s %.1f mm on average, %.0f mm the worst bone, %.0f mm its place; %.0f ms late, %.0f bytes, %.1f each second, %d frames\n",
            name, t.mean * 1000, t.worst * 1000, t.place * 1000, t.reserve, t.bytes, t.hz, t.shown);
    };
    const Trip home = Travel(1, 4, 6, 0, 16.7);
    tell("at home", home);
    Check(home.mean < 0.008 && home.worst < 0.05, "at home the copy is like its player, with less than a centimetre of error");
    Check(home.reserve < 90, "and less than 90 ms late");
    const Trip wifi = Travel(2, 30, 60, 0.02, 33);
    tell("wifi", wifi);
    Check(wifi.mean < 0.010 && wifi.worst < 0.10, "through a wifi that loses two of each hundred too");
    const Trip bad = Travel(3, 90, 120, 0.10, 33);
    tell("bad line", bad);
    Check(bad.mean < 0.03, "with one of each ten lost it is still recognized");
    const Trip away = Travel(4, 30, 20, 0, 33, 3);
    tell("one of each three", away);
    Check(away.mean < 0.05 && away.reserve < 240, "from far away one of each three is enough");
    const Trip wakes = Travel(5, 20, 10, 0, 16.7, 1, 6000);
    tell("still, and then it moves", wakes);
    Check(wakes.mean < 0.01 && wakes.worst < 0.10, "whoever stood still and sets off is seen setting off, and not sliding before");
    const Trip still = Travel(6, 20, 10, 0, 16.7, 1, 12000);
    tell("still", still);
    Check(still.hz < 5 && still.mean < 0.002, "of somebody who stands still almost nothing is said");
}

// ---------------------------------------------------------------- time

static void Clocks() {
    std::printf("time\n");
    PosePlayer player;
    Pose p = Example();
    p.flags = 0;
    p.vx = p.vy = p.vz = 0;
    p.stampMs = 0xFFFFFF00u;
    double now = 1000;
    bool went = true;
    Shown s;
    double last = -1e18;
    int backwards = 0;
    for (int i = 0; i < 40; ++i, now += 45) {
        p.seq = 100 + i;
        p.x = i;
        went = player.Hear(p, now) && went;
        p.stampMs += 45;
        player.At(now, s);
        if (s.x < last - 1e-9) ++backwards;
        last = s.x;
    }
    Check(went && backwards == 0 && s.x > 35, "the clock of the other may start again from zero: " + F(s.x));
    Pose old = p;
    old.stampMs -= 45 * 30;
    Check(!player.Hear(old, now), "one that is too old is not taken");
    for (int i = 0; i < 100; ++i) { now += 16; player.At(now, s); }
    Check(s.weight == 0, "nobody says anything more, and the body goes back to this game");
    p.rig = 1;
    p.stampMs = 5000;
    Check(player.Hear(p, now), "it changes body, and begins again");
    player.At(now + 20, s);
    player.At(now + 200, s);
    Check(s.rig == 1 && s.weight > 0.9f, "with the new one");

    PosePlayer jumps;
    Pose j = Example();
    j.flags = 0;
    j.vx = j.vy = j.vz = 0;
    int cuts = 0, between = 0;
    now = 0;
    for (int i = 0; i < 40; ++i) {
        j.seq = i; j.stampMs = 1000 + 45 * i; j.x = i < 20 ? 0 : 800;
        jumps.Hear(j, now);
        for (int k = 0; k < 3; ++k, now += 15) if (jumps.At(now, s)) { cuts += s.cut ? 1 : 0; between += s.x > 1 && s.x < 799 ? 1 : 0; }
    }
    Check(cuts == 1 && between == 0, "whoever appears somewhere else is not seen flying there");
}

static void Guides() {
    std::printf("capsule\n");
    // A body that its game moves at its own pace, slower than its player, and that does not say so.
    for (const double wrong : {0.0, 2.0, 6.0}) {
        Guide g;
        double x = 0, most = 0;
        Shown s;
        s.vx = 5;
        int orders = 0;
        for (int i = 0; i < 300; ++i) {
            const double dt = i % 7 == 0 ? 0.05 : 0.025;
            s.x += 5 * dt;
            if (i > 60) most = (std::max)(most, std::fabs(s.x - x));
            const Guide::Move m = g.Step(dt, s, x, 0, 0);
            if (m.any) { x = m.x; ++orders; }
            x += wrong * dt;
        }
        Check(most < 0.16, "a body that goes at " + F(wrong, 0) + " m/s by itself stays with its player, who goes at 5: " + F(most) + " m at the most");
    }
    Guide g;
    Shown s;
    s.flags = kPoseAir;
    double z = 0, vz = 0, most = 0;
    g.Step(0.016, s, 0, 0, 0);
    for (int i = 0; i < 50; ++i) {
        const double t = i * 0.016;
        s.z = 4.0 * t - 4.9 * t * t;
        s.vz = static_cast<float>(4.0 - 9.8 * t);
        if (s.z < 0) break;
        const Guide::Move m = g.Step(0.016, s, 0, 0, z);
        if (m.any) z = m.z;
        most = (std::max)(most, std::fabs(z - s.z));
        vz -= 9.8 * 0.016;
        z += (std::max)(-1.0, vz) * 0.016;
    }
    Check(most < 0.20, "a jump goes up and down with its player: " + F(most) + " m at the most");
}

// ---------------------------------------------------------------- threads

static void Threads() {
    std::printf("threads\n");
    Stage& stage = TheStage();
    stage.Clear();
    Doll copy;
    std::atomic<bool> stop{false};
    std::atomic<int> mixed{0}, looked{0};
    Shown s;
    s.weight = 1;
    for (int i = 0; i < 100; ++i) s.joints.push_back(Joint{static_cast<uint16_t>(i), true, Turn{}});
    std::vector<std::thread> crew;
    for (int k = 0; k < 4; ++k) crew.emplace_back([&] {
        Doll own;
        // Same map, another block: as when several jobs of one body run at once.
        while (!stop) {
            std::vector<Doll::Line> block(own.block.size());
            stage.Write(copy.Skeleton(), reinterpret_cast<uintptr_t>(block.data()), copy.Map());
            float first = 2;
            for (int i = 0; i < 100; ++i) {
                if (copy.slotOf[i] < 0) continue;
                const float w = block[2 * i + 1].v[3];
                if (first == 2) first = w;
                if (w != first) { ++mixed; break; }
            }
            ++looked;
        }
    });
    for (int f = 0; f < 3000; ++f) {
        const Turn q = About(0, 0, 1, 0.001f * static_cast<float>(f % 1000));
        for (Joint& j : s.joints) j.turn = q;
        stage.Begin();
        if (f % 50 != 0) stage.Put(copy.Skeleton(), Doll::kCommon, s);
        stage.End();
        if (f % 20 == 0) Sleep(1); else SwitchToThread();
    }
    stop = true;
    for (std::thread& t : crew) t.join();
    Check(mixed == 0 && !stage.Broken(), "four threads never see half of one posture and half of another, in " + std::to_string(looked.load()) + " times");
    stage.Clear();
    Check(stage.Idle(), "and with nobody to show, nothing is done");
}

int main() {
    Numbers();
    Bytes();
    Skeletons();
    Trips();
    Clocks();
    Guides();
    Threads();
    std::printf("selfcheck_pose: %d failed\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
