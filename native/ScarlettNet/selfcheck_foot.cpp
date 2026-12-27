// A copy that walks after its player, on a body like those of the game and a network like the real one.
#include "FootFollow.h"

#include <cstdio>
#include <deque>
#include <random>
#include <vector>

using namespace scarlett::foot;

static int g_failed = 0;
static void Check(bool ok, const char* what) {
    if (!ok) ++g_failed;
    std::printf("%s %s\n", ok ? "OK   " : "WRONG", what);
}

/// It starts a while after the order, gains and loses speed little by little, and slows down near its goal.
struct GameBody {
    double x = 0, y = 0, vx = 0, vy = 0, gx = 0, gy = 0, ratio = 1, quick = 1;
    double wait = 0;
    bool goes = false;
    double wall = 1e9;  // nothing gets past this x
    double lazy = 0.12, grip = 9.0;  // how long it takes to start, and how fast it gains speed
    static double SpeedOf(double r) { return r <= 1 ? 1.75 * r : r <= 2 ? 1.75 + 3.0 * (r - 1) : 4.75 + 2.4 * (r - 2); }
    /// As the game turned out to be on 2026-12-25: whoever stands begins again with each order, and one that was given at a walk
    /// stays a walk, whatever is asked for afterwards.
    bool stubborn = false;
    double given = 3;
    /// And as it was on the same day at a run: each new order begins the stride again, and putting it somewhere ends its order.
    bool shaken = false;
    void Put(double tx, double ty) { x = tx; y = ty; if (shaken) { goes = false; vx = vy = 0; } }
    void Go(double tx, double ty) {
        if (!goes || (stubborn && std::hypot(vx, vy) < 1.5)) wait = lazy;
        if (shaken && goes) { vx *= 0.5; vy *= 0.5; }
        goes = true; gx = tx; gy = ty;
        given = stubborn ? ratio + 0.35 : 3;
    }
    void Stop() { goes = false; }
    void Step(double dt) {
        double wx = 0, wy = 0;
        if (goes && (wait -= dt) <= 0) {
            const double d = std::hypot(gx - x, gy - y), s = (std::min)(SpeedOf((std::min)(ratio, given)) * quick, d * 2.0);
            if (d < 0.1) goes = false; else { wx = (gx - x) / d * s; wy = (gy - y) / d * s; }
        }
        const double ax = wx - vx, ay = wy - vy, a = std::hypot(ax, ay), most = (goes ? grip : 12.0) * dt;
        if (a <= most) { vx = wx; vy = wy; } else { vx += ax / a * most; vy += ay / a * most; }
        x += vx * dt; y += vy * dt;
        if (x > wall) { x = wall; vx = 0; }
    }
};

struct Leg { double seconds, speed, way; };

/// What goes wrong on the way: a wall that its player does not have, and the moment in which the game forgets its order.
struct Trouble { double wall = 1e9, forgetAt = 1e9; bool stopsInSilence = false; };

struct Result { double worst = 0, past = 0, rest = 0, back = 0, after = 0; int orders = 0, stops = 0, late = 0; };

static Result Walk(const std::vector<Leg>& legs, double loss, double delay, double jitter, double cutAt, double cutFor, double quick, uint32_t seed, Trouble trouble = {}) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> dice(0.0, 1.0);
    struct Mail { double at; Heard h; double sent; };
    std::deque<Mail> way;
    Follower f;
    GameBody b;
    b.quick = quick;
    b.wall = trouble.wall;
    Result r;
    Heard last;
    double px = 0, py = 0, pvx = 0, pvy = 0, lastAt = 0, lastSent = -1, nextSend = 0, t = 0, stillFor = 0;
    const double dt = 1.0 / 40.0;
    for (const Leg& leg : legs) for (double end = t + leg.seconds; t < end; t += dt) {
        const double wx = std::cos(leg.way) * leg.speed - pvx, wy = std::sin(leg.way) * leg.speed - pvy, a = std::hypot(wx, wy), most = 14.0 * dt;
        if (a <= most) { pvx += wx; pvy += wy; } else { pvx += wx / a * most; pvy += wy / a * most; }
        px += pvx * dt; py += pvy * dt;
        if (t >= nextSend) {
            nextSend = t + 0.05;
            const bool cut = t >= cutAt && t < cutAt + cutFor;
            if (!cut && dice(rng) >= loss) {
                Heard h;
                h.x = px; h.y = py; h.vx = pvx; h.vy = pvy; h.sprint = leg.speed > 6;
                way.push_back({t + delay + dice(rng) * jitter, h, t});
            }
        }
        for (auto it = way.begin(); it != way.end();) {
            if (it->at > t) { ++it; continue; }
            if (it->sent > lastSent) { lastSent = it->sent; last = it->h; lastAt = t; }
            it = way.erase(it);
        }
        last.ageMs = static_cast<uint64_t>((t - lastAt) * 1000);
        if (last.ageMs >= 500) last.vx = last.vy = 0;  // RemotePeers.h does this
        const Order o = f.Step(static_cast<uint64_t>(t * 1000) + 1000, last, {b.x, b.y, b.vx, b.vy});
        if (t >= trouble.forgetAt) { b.Stop(); trouble.forgetAt = 1e9; }
        if (o.kind != Order::Kind::Nothing && stillFor > 4.0) ++r.late;
        if (o.kind == Order::Kind::Go) { b.Go(o.x, o.y); ++r.orders; }
        if (o.kind == Order::Kind::Stop) { b.Stop(); ++r.stops; }
        if (o.kind == Order::Kind::Ease) { b.x = o.x; b.y = o.y; }
        if (f.Going()) b.ratio = f.Ratio();
        b.quick = quick * (1.0 + 0.15 * f.Lack());
        const double ox = b.x, oy = b.y;
        b.Step(dt);
        // In the silence: how much it turns round and comes back.
        if (t >= cutAt && t < cutAt + cutFor) r.after += (std::max)(0.0, -((b.x - ox) * std::cos(leg.way) + (b.y - oy) * std::sin(leg.way)));
        const double gap = std::hypot(px - b.x, py - b.y);
        const bool cutNow = t >= cutAt && t < cutAt + cutFor + 1.5;
        if (!cutNow) r.worst = (std::max)(r.worst, gap);
        stillFor = std::hypot(pvx, pvy) < 0.05 ? stillFor + dt : 0;
        if (leg.speed == 0) {
            // How far past the place of its player it goes, along the way in which they were going.
            r.past = (std::max)(r.past, (b.x - px) * std::cos(leg.way) + (b.y - py) * std::sin(leg.way));
            if (stillFor > 2.5 && (t < cutAt || t > cutAt + cutFor + 3.0)) r.rest = (std::max)(r.rest, gap);
        } else if (stillFor == 0 && std::hypot(pvx, pvy) > leg.speed * 0.9) {
            r.back += (std::max)(0.0, -((b.x - ox) * std::cos(leg.way) + (b.y - oy) * std::sin(leg.way)));
        }
    }
    return r;
}

static void Say(const char* what, const Result& r) {
    std::printf("     %s: %.2f m away at worst, %.2f m past a stop, %.2f m at rest, %.2f m back in silence, %d orders, %d stops\n", what, r.worst, r.past, r.rest, r.after, r.orders, r.stops);
}

struct Sprint { int placed = 0; double worst = 0, end = 0, back = 0; };

/// Somebody that sprints for a long time, and a copy that needs a while to get to that speed and cannot go any faster.
/// @param stops as before: whenever it is put further on, it is stopped
static Sprint Sprints(bool stops, bool catches) {
    Follower f;
    Placer place;
    GameBody b;
    b.lazy = 0.35; b.grip = 5.0;
    Sprint r;
    double px = 0, pv = 0;
    int frame = 0;
    for (double t = 0; t < 25.0; t += 1.0 / 60.0, ++frame) {
        const double dt = 1.0 / 60.0;
        pv = (std::min)(7.1, pv + 14.0 * dt);
        px += pv * dt;
        const uint64_t now = static_cast<uint64_t>(t * 1000) + 1000;
        Heard h;
        h.x = px - pv * 0.04; h.vx = pv; h.ageMs = 40; h.sprint = true;
        Placer::Look l;
        l.gap = std::fabs(px - b.x); l.speed = pv; l.going = f.Going();
        const Placer::Do what = place.Step(now, l);
        if (what != Placer::Do::Walk) {
            ++r.placed;
            b.x = px;
            if (stops || what == Placer::Do::Put) { b.vx = 0; b.Stop(); f.Reset(); }
            else { b.vx = pv; f.Moved(); }
            continue;
        }
        const Order o = f.Step(now, h, {b.x, b.y, b.vx, b.vy});
        if (o.kind == Order::Kind::Go) b.Go(o.x, o.y);
        if (o.kind == Order::Kind::Stop) b.Stop();
        b.ratio = f.Ratio();
        double x = 0, y = 0;
        const double was = b.x;
        b.Step(dt);
        // Whoever is put somewhere loses its own step of that frame.
        if (catches && f.CatchUp(dt, {was, b.y, b.vx, b.vy}, x, y)) b.x = was + x;
        r.back += (std::max)(0.0, was - b.x);
        const double gap = px - b.x;
        if (t > 1) r.worst = (std::max)(r.worst, gap);
        if (t > 15) r.end = (std::max)(r.end, gap);
    }
    return r;
}

struct Start { double worst = 0, own = 0, worstEnd = 0; int orders = 0, placed = 0, kicks = 0; };

/// Somebody who starts to run from rest, as heard over the network, and a body that is as stubborn as the ones of the game.
static Start Starts(double top, double lazy, double gain, double seconds, double knockedAt = 1e9) {
    Follower f;
    Placer place;
    GameBody b;
    b.stubborn = true; b.lazy = lazy; b.grip = 7.0;
    Start r;
    std::deque<std::pair<double, Heard>> way;
    Heard last;
    double px = 0, pv = 0, lastAt = 0, sent = -1, owns = 0;
    int frame = 0, owned = 0;
    const double dt = 1.0 / 35.0;
    for (double t = 0; t < seconds; t += dt, ++frame) {
        pv = t < 0.5 ? 0 : (std::min)(top, pv + gain * dt);
        px += pv * dt;
        if (t >= sent + 0.038) {
            sent = t;
            Heard h;
            h.x = px; h.vx = pv; h.sprint = top > 6 && pv > 5;
            way.push_back({t + 0.03, h});
        }
        while (!way.empty() && way.front().first <= t) { last = way.front().second; lastAt = t; way.pop_front(); }
        last.ageMs = static_cast<uint64_t>((t - lastAt) * 1000);
        if (t >= knockedAt) { b.goes = false; b.vx = 0; knockedAt = 1e9; }
        Placer::Look l;
        l.gap = std::fabs(last.x + last.vx * last.ageMs / 1000.0 - b.x); l.speed = last.vx; l.going = f.Going();
        if (const Placer::Do what = place.Step(static_cast<uint64_t>(t * 1000) + 1000, l); what != Placer::Do::Walk) {
            ++r.placed;
            b.x += l.gap;
            if (what == Placer::Do::Put) { b.vx = 0; b.Stop(); f.Reset(); } else { b.vx = l.speed; f.Moved(); }
            continue;
        }
        if (f.Kick(static_cast<uint64_t>(t * 1000) + 1000)) ++r.kicks;
        const Order o = f.Step(static_cast<uint64_t>(t * 1000) + 1000, last, {b.x, b.y, b.vx, b.vy});
        if (f.Going()) b.ratio = o.kind == Order::Kind::Go ? f.OrderRatio() : f.Ratio();
        if (o.kind == Order::Kind::Go) { b.Go(o.x, o.y); ++r.orders; }
        if (o.kind == Order::Kind::Stop) b.Stop();
        if (f.Going()) b.ratio = f.Ratio();
        const double was = b.x;
        b.Step(dt);
        double x = 0, y = 0;
        if (f.CatchUp(dt, {was, b.y, b.vx, b.vy}, x, y)) b.x = was + x;
        r.worst = (std::max)(r.worst, px - b.x);
        if (t > seconds - 1.0) r.worstEnd = (std::max)(r.worstEnd, px - b.x);
        if (t > 3.0) { owns += b.vx; ++owned; }
    }
    r.own = owns / (std::max)(1, owned);
    return r;
}

struct Weave { double own = 0, worst = 0; int orders = 0, placed = 0; };

/// Somebody who runs through a street: never quite straight, and with a corner now and then.
static Weave Weaves(double lazy, double sway, double fps) {
    Follower f;
    Placer place;
    GameBody b;
    b.stubborn = b.shaken = true; b.lazy = lazy; b.grip = 9.0;
    Weave r;
    std::deque<std::pair<double, Heard>> way;
    Heard last;
    double px = 0, py = 0, pv = 0, lastAt = 0, sent = -1, owns = 0;
    int counted = 0;
    const double dt = 1.0 / fps;
    for (double t = 0; t < 30.0; t += dt) {
        pv = t < 0.5 ? 0 : (std::min)(6.9, pv + 9.0 * dt);
        const double heads = sway * std::sin(t * 1.3) + 0.8 * std::floor(t / 6.0);
        px += std::cos(heads) * pv * dt; py += std::sin(heads) * pv * dt;
        if (t >= sent + 0.045) {
            sent = t;
            Heard h;
            h.x = px; h.y = py; h.vx = std::cos(heads) * pv; h.vy = std::sin(heads) * pv; h.sprint = pv > 5;
            way.push_back({t + 0.03, h});
        }
        while (!way.empty() && way.front().first <= t) { last = way.front().second; lastAt = t; way.pop_front(); }
        last.ageMs = static_cast<uint64_t>((t - lastAt) * 1000);
        const uint64_t now = static_cast<uint64_t>(t * 1000) + 1000;
        const double sx = last.x + last.vx * last.ageMs / 1000.0, sy = last.y + last.vy * last.ageMs / 1000.0;
        Placer::Look l;
        l.gap = std::hypot(sx - b.x, sy - b.y); l.speed = std::hypot(last.vx, last.vy); l.going = f.Going();
        if (const Placer::Do what = place.Step(now, l); what != Placer::Do::Walk) {
            ++r.placed;
            const double ahead = what == Placer::Do::PutRunning ? Placer::Ahead(l.speed) : 0.0;
            b.Put(sx + last.vx * ahead, sy + last.vy * ahead);
            if (what == Placer::Do::Put) f.Reset(); else f.Moved();
        }
        const Order o = f.Step(now, last, {b.x, b.y, b.vx, b.vy});
        if (f.Going()) b.ratio = o.kind == Order::Kind::Go ? f.OrderRatio() : f.Ratio();
        if (o.kind == Order::Kind::Go) { b.Go(o.x, o.y); ++r.orders; }
        if (o.kind == Order::Kind::Stop) b.Stop();
        if (f.Going()) b.ratio = f.Ratio();
        const double wx = b.x, wy = b.y;
        b.Step(dt);
        double x = 0, y = 0;
        if (f.CatchUp(dt, {wx, wy, b.vx, b.vy}, x, y)) { b.x = wx + x; b.y = wy + y; }
        if (t > 3.0) { r.worst = (std::max)(r.worst, std::hypot(px - b.x, py - b.y)); owns += std::hypot(b.vx, b.vy); ++counted; }
    }
    r.own = owns / counted;
    return r;
}

static void Streets() {
    for (const double lazy : {0.5, 0.8}) for (const double sway : {0.1, 0.35, 0.6}) for (const double fps : {18.0, 40.0}) {
        const Weave w = Weaves(lazy, sway, fps);
        std::printf("     through a street, swaying %.2f, sets off after %.1f s, at %.0f fps: it does %.2f m/s, %.1f m away at worst, %d orders, put %d times\n", sway, lazy, fps, w.own, w.worst, w.orders, w.placed);
        Check(w.own > 5.5 && w.placed <= 2, "a copy keeps on running after somebody who does not run straight");
    }
}

static void Setting() {
    for (const double lazy : {0.35, 0.6, 1.0}) for (const double gain : {4.0, 14.0}) for (const double top : {1.8, 4.4, 6.8}) {
        const Start s = Starts(top, lazy, gain, 9.0);
        std::printf("     %.1f m/s, sets off after %.2f s, gaining %.0f: it does %.2f m/s, %.2f m behind at worst and %.2f at the end, %d orders, put %d times\n", top, lazy, gain, s.own, s.worst, s.worstEnd, s.orders, s.placed);
        Check(s.own > 0.93 * top && s.worst < 9.0 && s.worstEnd < 1.0 && s.orders <= 6 && s.placed <= 1, "whoever starts to run is followed at a run, with few orders");
        Check(s.kicks == (top > 3.5 ? 1 : 0), "and only somebody who runs is put in a run, once");
    }
    const Start knocked = Starts(6.8, 0.5, 14.0, 9.0, 4.0);
    std::printf("     knocked down on the way: %.2f m behind at worst, %d orders, put %d times\n", knocked.worst, knocked.orders, knocked.placed);
    Check(knocked.orders <= 9 && knocked.placed <= 3 && knocked.worstEnd < 1.0, "and one that lost its order gets another, but not one after another");
}

static void Placing() {
    const Sprint before = Sprints(true, false), now = Sprints(false, true);
    std::printf("     25 seconds of a sprint: stopping it %d times put further on; without stopping it %d times, %.2f m behind at worst, %.2f m at the end\n", before.placed, now.placed, now.worst, now.end);
    Check(before.placed >= 4, "a copy that is stopped whenever it is put further on falls behind again and again");
    Check(now.placed <= 1 && now.end < 1.7 && now.back == 0, "without stopping it, it stays with its player until the end");

    Placer p;
    Placer::Look l;
    l.appeared = true; l.gap = 0.2;
    Check(p.Step(1000, l) == Placer::Do::Walk, "whoever gets out of a car and is already in its place is not touched");
    l.gap = 3;
    Check(p.Step(1100, l) == Placer::Do::Put, "and further away it is put there once");
    l = {}; l.up = 1.8;
    const bool waits = p.Step(1200, l) == Placer::Do::Walk;
    Check(waits && p.Step(3300, l) == Placer::Do::Put, "a copy that stays below its player gets up there");
    l = {}; l.gap = 20; l.sure = false;
    Check(p.Step(3400, l) == Placer::Do::Walk, "old news do not move anybody");
    l = {}; l.gap = 0.7;
    int times = 0;
    for (uint64_t t = 10000; t < 130000; t += 16) times += p.Step(t, l) != Placer::Do::Walk ? 1 : 0;
    Check(times >= 2 && times <= 4, "somebody pushed out of its place is not put there without end");

    // Its player stands on something that only exists in the other game: the copy goes up and falls.
    p.Reset();
    times = 0;
    uint64_t fallsAt = 0;
    for (uint64_t t = 200000; t < 320000; t += 16) {
        l = {};
        l.up = t < fallsAt ? 0.2 : 1.8;
        if (p.Step(t, l) != Placer::Do::Walk) { ++times; fallsAt = t + 600; }
    }
    Check(times >= 3 && times <= 7, "a copy that falls from something that is not there is not put up there without end");
    for (uint64_t t = 320000; t < 326000; t += 16) { l = {}; p.Step(t, l); }
    l.up = 1.8;
    p.Step(326000, l);
    Check(p.Step(328100, l) == Placer::Do::Put, "and once it is level again, it goes up at once the next time");

    Runaway r;
    int cuts = 0;
    for (uint64_t t = 0; t < 3000; t += 16) cuts += r.Step(t + 1, true, 1.5, [] { return true; }) != Runaway::Do::Nothing ? 1 : 0;
    Check(cuts == 0, "a body that staggers from a blow is left alone");
    std::vector<Runaway::Do> did;
    for (uint64_t t = 5000; t < 7000; t += 16) if (const auto d = r.Step(t, true, 1.5, [] { return false; }); d != Runaway::Do::Nothing) did.push_back(d);
    Check(did.size() == 2 && did[0] == Runaway::Do::Ask && did[1] == Runaway::Do::Stop, "one that goes on walking is asked first, and stopped later");
}

int main() {
    const double kNone = 1e9;
    Placing();
    Setting();
    Streets();
    std::vector<Leg> stops;
    for (int i = 0; i < 6; ++i) for (double s : {1.8, 4.4, 6.8}) { stops.push_back({2.5, s, 0.7 * i}); stops.push_back({3.0, 0, 0.7 * i}); }
    const Result home = Walk(stops, 0.0, 0.03, 0.01, kNone, 0, 1.0, 1);
    Say("stops at every pace, good network", home);
    Check(home.past < 0.45 && home.rest < 0.2, "when its player stops, the copy stops there and does not go past");
    Check(home.worst < 2.4, "it is never far from its player");
    Check(home.back < 0.05, "it does not go back while its player goes forward");

    const Result street = Walk(stops, 0.05, 0.08, 0.06, kNone, 0, 1.0, 2);
    Say("the same with 5% lost and 80 to 140 ms", street);
    Check(street.past < 0.8 && street.rest < 0.2 && street.worst < 3.0, "nor with a worse network");

    const Result slow = Walk(stops, 0.02, 0.05, 0.03, kNone, 0, 0.88, 3);
    Say("a character that moves slower than usual", slow);
    Check(slow.worst < 2.8 && slow.rest < 0.2, "a slower character gets there too");

    const Result run = Walk({{12.0, 6.8, 0.3}}, 0.0, 0.05, 0.02, kNone, 0, 1.0, 4);
    Say("twelve seconds of a straight run", run);
    Check(run.orders <= 8, "a straight run is a few orders, not one after another");

    std::vector<Leg> turns;
    for (int i = 0; i < 20; ++i) turns.push_back({0.8, 4.4, (i % 2) != 0 ? 1.5 : 0.0});
    const Result zig = Walk(turns, 0.02, 0.05, 0.03, kNone, 0, 1.0, 5);
    Say("twenty turns of a right angle", zig);
    Check(zig.worst < 2.0, "it takes the turns of its player");

    const Result taps = Walk([] { std::vector<Leg> v; for (int i = 0; i < 15; ++i) { v.push_back({0.35, 1.8, 0}); v.push_back({0.5, 0, 0}); } v.push_back({3.0, 0, 0}); return v; }(), 0.0, 0.05, 0.02, kNone, 0, 1.0, 6);
    Say("fifteen short steps", taps);
    Check(taps.past < 0.5 && taps.rest < 0.2, "short steps do not add up");

    const Result cut = Walk({{3.0, 6.8, 0}, {1.0, 6.8, 0}, {6.0, 0, 0}}, 0.0, 0.05, 0.02, 3.2, 3.0, 1.0, 7);
    Say("the network goes silent for three seconds and the player stops meanwhile", cut);
    Check(cut.past < 0.8 && cut.rest < 0.2, "in silence it does not run away");

    const Result silent = Walk({{6.0, 6.8, 0}}, 0.0, 0.05, 0.02, 3.0, 2.0, 1.0, 8);
    Say("two seconds of silence while it runs", silent);
    Check(silent.after < 0.05, "in silence it does not turn round and walk back");

    Trouble wall;
    for (const double x : {3.4, 4.1, 4.4}) {
        wall.wall = x;
        const Result stuck = Walk({{2.5, 1.8, 0}, {12.0, 0, 0}}, 0.0, 0.04, 0.02, kNone, 0, 1.0, 9, wall);
        char what[96];
        std::snprintf(what, sizeof(what), "something stops it %.2f m before its place", stuck.rest);
        Say(what, stuck);
        Check(stuck.late == 0, "it does not walk on the spot against an obstacle");
    }

    Trouble forgets;
    forgets.forgetAt = 4.0;
    const Result lost = Walk({{9.0, 4.4, 0}}, 0.0, 0.04, 0.02, kNone, 0, 1.0, 10, forgets);
    Say("the game forgets its order while it runs", lost);
    Check(lost.worst < 6.0, "it is told again to walk before it falls behind for good");

    const Result eases = Walk({{2.0, 6.8, 0}, {4.0, 1.8, 0}, {2.0, 4.4, 0}, {4.0, 1.8, 0}}, 0.0, 0.05, 0.02, kNone, 0, 1.0, 11);
    Say("from running to walking, without stopping", eases);
    Check(eases.stops <= 3 && eases.worst < 2.4, "when its player only slows down it goes on with them");

    Follower car;
    Heard here;
    here.vx = 4.4;
    const bool began = car.Step(10000, here, {}).kind == Order::Kind::Go;
    const bool quiet = car.Step(10016, here, {}).kind == Order::Kind::Nothing;
    Check(began && quiet && car.Step(12000, here, {}).kind == Order::Kind::Go, "after a while in a car it gets its order again");

    std::printf("selfcheck_foot: %s\n", g_failed == 0 ? "OK" : "FAILED");
    return g_failed == 0 ? 0 : 1;
}
