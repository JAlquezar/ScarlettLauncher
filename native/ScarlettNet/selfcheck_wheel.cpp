// SPDX-License-Identifier: Apache-2.0
// Development tool: the steering wheels, with invented ones that turn by themselves when their motor pushes. What the game receives, the
// guide that asks for each pedal, and above all when the motor has to stop. No real wheel is opened unless SCARLETT_REAL_WHEELS=1.
// Build and run: selfcheck.ps1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "WheelGame.h"
#include "WheelOrders.h"

#include <cstdio>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace scarlett;
using namespace scarlett::wheel;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str());
    if (!ok) ++g_failed;
}
static bool Near(float a, float b, float much = 0.02f) { return std::fabs(a - b) < much; }

static const char kG29[] = "046d:c24f", kOther[] = "346e:0002", kPedals[] = "30b7:1001";

/// A G29 with the wheel straight and nobody on the pedals.
static Reading Rest() { Reading r; for (float& a : r.axis) a = 0; r.axis[0] = 0.5f; r.axis[1] = r.axis[5] = r.axis[6] = 1; return r; }

static void Files() {
    Check(IsWheel(0x046D, 0xC24F) && IsWheel(0x346E, 0x0002) && IsWheel(0x0EB7, 0x0006) && IsWheel(0x044F, 0xB66E), "one of Logitech, of Moza, of Fanatec and of Thrustmaster are known");
    Check(!IsWheel(0x054C, 0x0CE6) && !IsWheel(0x045E, 0x0B12) && !IsWheel(0x046D, 0xC21D), "a gamepad is not one");
    const Setup g = Factory({kG29, "G29", true, true});
    Check(g.Ready() && g.force == 50 && g.push == 0, "a G29 drives without adjusting anything, and nobody supposes which way its motor pushes");
    const Setup m = Factory({kOther, "R9", true, true});
    Check(!m.Ready() && m.force <= 30, "of a Moza nobody has said which axis is which: it waits, and its motor is left low");

    Setup s = g;
    s.name = "Volante = 1";
    s.hand = {kPedals, -1, 3, 0, 1};
    s.brake = {kPedals, 2, -1, 0.25f, 0.75f};
    SetNumber(s, "lock", 360);
    SetNumber(s, "curve", 130);
    SetNumber(s, "push", -1);
    const std::vector<Setup> back = FromText(Text({s, m}));
    Check(back.size() == 2 && back[0].wheel == kG29 && back[0].name == s.name && back[0].lock == 360 && back[0].curve == 130 && back[0].push == -1 && back[0].brake.device == kPedals && back[0].brake.axis == 2 &&
          Near(back[0].brake.rest, 0.25f) && back[0].hand.button == 3 && back[0].buttons.size() == s.buttons.size() && !back[1].Ready(), "what is written is what is read, with pedals of another maker");
    const std::vector<Setup> bad = FromText("gas=x axis 1 0 1\n[a:b]\r\nturn=a:b axis 99 0 1\ngas=a:b axis 1 nan 1\nbrake=a:b axis 1 0\nforce=9999\nlock=-5\nbutton=a:b 500 1\nbutton=\nwhatever\n=\n[");
    Check(bad.size() == 1 && !bad[0].turn.Set() && !bad[0].gas.Set() && !bad[0].brake.Set() && bad[0].force == 100 && bad[0].lock == 90 && bad[0].buttons.empty(), "a file that somebody broke gives nothing that is not valid");
    Setup n;
    Check(SetNumber(n, "degrees", 270) && n.lock == 270 && SetNumber(n, "lock", 900) && n.lock == 270 && !SetNumber(n, "name", 1), "the steering never ends after the wheel does");
}

static void Driving() {
    const Setup s = Factory({kG29, "G29", true, true});
    Hand hand;
    Readings all{{kG29, Rest()}};
    Reading& r = all[0].second;
    Hands h = hand.Step(s, all);
    Check(h.steer == 0 && h.gas == 0 && h.brake == 0 && h.buttons == 0, "nobody touches it: nothing");
    r.axis[0] = 0.5f + 135.0f / 900.0f;
    h = hand.Step(s, all);
    Check(Near(h.steer, 0.5f), "135 degrees to the right are half of the steering");
    r.axis[0] = 0.5f - 400.0f / 900.0f;
    h = hand.Step(s, all);
    Check(h.steer == -1, "and past the end to the left, all of it");
    r.axis[0] = 0.502f;
    Check(hand.Step(s, all).steer == 0, "the dead zone of the middle");
    Setup fine = s;
    fine.curve = 200;
    r.axis[0] = 0.5f + 135.0f / 900.0f;
    Check(Near(hand.Step(fine, all).steer, 0.25f), "with more curve, finer in the middle");

    r = Rest();
    r.axis[1] = 0.5f;
    Check(Near(hand.Step(s, all).gas, 0.5f), "half of the accelerator");
    r.axis[6] = 0;
    Check(hand.Step(s, all).gas == 0, "the clutch takes it away");
    r = Rest();
    r.axis[5] = 0;
    h = hand.Step(s, all);
    Check(h.brake == 1 && h.gas == 0, "all of the brake");

    hand.Forget();
    r.axis[1] = r.axis[5] = r.axis[6] = 0.5f;
    hand.Step(s, all);
    h = hand.Step(s, all);
    Check(h.gas == 0 && h.brake == 0, "pedals that say that they are half down when they are plugged in do not move the car");
    r.axis[1] = 1;
    hand.Step(s, all);
    r.axis[1] = 0.5f;
    Check(Near(hand.Step(s, all).gas, 0.5f), "until they have been seen up");

    r = Rest();
    hand.Wait();
    r.Press(3);
    Check(hand.Step(s, all).buttons == 0 && hand.Step(s, all).buttons == 0, "a button that was already down when they got in is not for the car");
    r.Press(3, false);
    hand.Step(s, all);
    r.Press(3);
    r.Press(4);
    r.Press(kCross);
    Check(hand.Step(s, all).buttons == (pads::kY | pads::kR1 | pads::kUp), "the next time it is, with the paddle and the cross");
    Setup brake = s;
    brake.hand = {kPedals, 0, -1, 0, 1};
    Readings two{{kG29, Rest()}, {kPedals, Reading{}}};
    hand.Step(brake, two);
    two[1].second.axis[0] = 0.9f;
    Check(hand.Step(brake, two).buttons == pads::kR1, "a handbrake with its own cable is the one of the gamepad");
    two.pop_back();
    hand.Step(brake, two);
    two.push_back({kPedals, Reading{}});
    two[1].second.axis[0] = 0.9f;
    Check(hand.Step(brake, two).buttons == 0, "and after unplugging it, it has to be seen up again");

    const Deaf deaf{{0.24f, 0.05f}, {0.1f, 0}, {0.1f, 0.02f}};
    pads::GameState g;
    Mix(Hands{0.01f, 0, 0.5f, pads::kY}, deaf, g);
    Check(g.leftX > 0.24f && g.leftX < 0.26f && g.rightTrigger == 0 && Near(g.leftTrigger, 0.55f) && g.buttons == 0x20, "the first degree is already past what the game does not listen to, and a pedal at rest is exactly nothing");
    g = {};
    Mix(Hands{-1, 1, 1, 0}, deaf, g);
    Check(Near(g.leftX, -0.95f, 0.001f) && Near(g.rightTrigger, 0.98f, 0.001f) && Near(g.leftTrigger, 1, 0.001f), "and all of it is where the game already has all of it");
    g = {};
    g.leftX = -0.9f;
    g.rightTrigger = 0.8f;
    g.buttons = 4;
    Mix(Hands{0.3f, 0.2f, 0, pads::kA}, Deaf{}, g);
    Check(g.leftX == -0.9f && g.rightTrigger == 0.8f && g.buttons == 4, "with a gamepad at the same time the strongest one goes, and they are not added up");
}

/// Moves something little by little, as a foot does.
struct Player {
    Guide g;
    Readings all;
    uint64_t now = 1000;
    float force = 0;
    void Wait(uint64_t ms) { for (uint64_t end = now + ms; now < end; now += 5) force = g.Step(now, all); }
    void Move(const std::string& device, int axis, float to, uint64_t ms = 200) {
        Reading* r = nullptr;
        for (auto& a : all) if (a.first == device) r = &a.second;
        const float from = r->axis[axis];
        for (uint64_t at = 0; at <= ms; at += 5, now += 5) { r->axis[axis] = from + (to - from) * float(at) / float(ms); force = g.Step(now, all); }
    }
};

static void Guided() {
    {
        Player p;
        p.all = {{kOther, Rest()}};
        p.g.Begin(Factory({kOther, "R9", true, true}), false);
        p.Move(kOther, 0, 0.53f);
        p.Wait(300);
        Check(p.g.Now() == Ask::Still && !p.g.MaySkip(), "it waits until nothing moves");
        p.Wait(700);
        Check(p.g.Now() == Ask::Left, "and then it asks to turn it to the left");
        p.Move(kOther, 0, 0.50f);
        p.Wait(600);
        Check(p.g.Now() == Ask::Left, "a wheel that settles has not been turned");
        p.Move(kOther, 0, 0.35f);
        p.Wait(400);
        Check(p.g.Now() == Ask::Gas && p.g.Result().turn.axis == 0 && p.g.Result().turn.full == 1, "that axis is the steering, and to the right it grows");
        p.Move(kOther, 0, 0.5f);
        p.Wait(500);
        Check(p.g.Now() == Ask::Gas, "going back to the middle is not a pedal");
        p.Move(kOther, 1, 0);
        p.Wait(1000);
        Check(p.g.Now() == Ask::Gas && p.g.Seen() == 1, "while it is down it waits");
        p.Move(kOther, 1, 1);
        p.Wait(400);
        Check(p.g.Now() == Ask::Brake && p.g.Result().gas.axis == 1 && p.g.Result().gas.rest > 0.95f && p.g.Result().gas.full < 0.05f, "released: the accelerator, which goes backwards");
        p.Move(kOther, 1, 0);
        p.Move(kOther, 1, 1);
        p.Wait(500);
        Check(p.g.Now() == Ask::Brake, "the accelerator cannot be the brake too");
        p.Move(kOther, 5, 0.1f);
        p.Move(kOther, 5, 1);
        p.Wait(400);
        Check(p.g.Now() == Ask::Clutch && p.g.MaySkip() && p.g.Result().brake.axis == 5, "the brake, although nobody reached the floor");
        p.g.Skip();
        p.Wait(20);
        p.all[0].second.Press(9);
        p.Wait(20);
        Check(p.g.Now() == Ask::Done && !p.g.Result().clutch.Set() && p.g.Result().hand.button == 9 && p.g.Result().Ready(), "without a clutch, with a button as the handbrake, and without a motor there is nothing else to ask");
        Hand hand;
        p.all[0].second = Rest();
        hand.Step(p.g.Result(), p.all);
        p.all[0].second.axis[1] = 0;
        Check(hand.Step(p.g.Result(), p.all).gas == 1, "and it drives");
    }
    {
        // Until somebody touches them they say that they are in the middle.
        Player p;
        Reading r = Rest();
        r.axis[1] = r.axis[5] = 0.5f;
        p.all = {{kOther, r}};
        p.g.Begin(Factory({kOther, "", true, false}), false);
        p.Wait(900);
        p.Move(kOther, 0, 0.7f);
        p.Wait(400);
        Check(p.g.Result().turn.full == 0, "one that grows to the left");
        p.Move(kOther, 1, 0.98f, 5);
        p.Move(kOther, 1, 0);
        p.Move(kOther, 1, 1);
        p.Wait(400);
        Check(p.g.Now() == Ask::Gas && p.g.Again(), "a pedal that has just woken up is asked for again");
        p.Move(kOther, 1, 0);
        p.Move(kOther, 1, 1);
        p.Wait(400);
        Check(p.g.Now() == Ask::Brake && !p.g.Again() && p.g.Result().gas.rest > 0.9f, "and then it is known where it rests");
        p.Move(kOther, 5, 0, 5);  // all at once, without going through its rest
        p.Wait(800);
        p.Move(kOther, 5, 1);
        p.Wait(400);
        p.Move(kOther, 5, 0);
        p.Move(kOther, 5, 1);
        p.Wait(400);
        Check(p.g.Now() == Ask::Clutch && p.g.Result().brake.rest > 0.9f, "also when the first time it went to the floor in one go");
    }
    {
        // Both pedals in one axis, as some old wheels have them.
        Player p;
        Reading r;
        for (float& a : r.axis) a = 0.5f;
        p.all = {{kOther, r}};
        p.g.Begin(Setup{}, false);
        p.Wait(900);
        p.Move(kOther, 0, 0.3f);
        p.Wait(400);
        p.Move(kOther, 1, 1);
        p.Move(kOther, 1, 0.5f);
        p.Wait(400);
        p.Move(kOther, 1, 1);
        p.Move(kOther, 1, 0.5f);
        p.Wait(400);
        Check(p.g.Now() == Ask::Brake, "with one axis for both, the side of the accelerator is not the brake");
        p.Move(kOther, 1, 0);
        p.Move(kOther, 1, 0.5f);
        p.Wait(400);
        const Setup& s = p.g.Result();
        Check(p.g.Now() == Ask::Clutch && s.gas.axis == 1 && s.brake.axis == 1 && s.gas.full > 0.9f && s.brake.full < 0.1f, "and the other side is");
    }
    {
        // Somebody already had the foot on the accelerator when it was asked for.
        Player p;
        p.all = {{kOther, Rest()}, {kPedals, Reading{}}};
        p.g.Begin(Setup{}, false);
        p.Wait(900);
        p.Move(kOther, 0, 0.3f, 50);
        p.Move(kPedals, 2, 1, 50);
        p.Wait(400);
        p.Move(kPedals, 2, 0);
        p.Wait(400);
        Check(p.g.Now() == Ask::Gas, "a pedal that was down before does not count backwards");
        p.Move(kPedals, 2, 1);
        p.Move(kPedals, 2, 0);
        p.Wait(400);
        Check(p.g.Now() == Ask::Brake && p.g.Result().gas.device == kPedals && p.g.Result().gas.rest < 0.05f, "pressed again it does, and these are of another maker");
    }
    {
        Player p;
        p.all = {{kOther, Rest()}};
        p.all[0].second.Press(0);
        Setup s = Factory({kG29, "", true, true});
        p.g.BeginButtons(s);
        p.Wait(50);
        Check(p.g.Now() == Ask::Button && p.g.Which() == 0, "a button that is stuck is not an answer");
        p.all[0].second.Press(7);
        p.Wait(50);
        Check(p.g.Which() == 1, "the one that is pressed is, and only once");
        p.all[0].second.Press(7, false);
        p.Wait(20);
        p.all[0].second.Press(7);
        p.Wait(20);
        int ys = 0, as = 0;
        for (const Button& b : p.g.Result().buttons) { ys += b.pad == pads::kY; as += b.pad == pads::kA; }
        Check(p.g.Which() == 2 && ys == 0 && as == 1, "one button is one thing: the last one that was said");
        while (p.g.Now() == Ask::Button) { p.g.Skip(); p.Wait(10); }
        Check(p.g.Now() == Ask::Done && p.g.Result().turn.axis == 0, "the rest stays as it was");
    }
}

static Drive Car(uint64_t ms, float speed) { Drive d; d.driving = true; d.speed = speed; d.ms = ms; d.car = 7; return d; }

/// What it pushes after a while with the car and the wheel like that.
static float Settled(float speed, float turn, void (*more)(Drive&) = nullptr) {
    Force f;
    float out = 0;
    for (uint64_t now = 1000; now < 3000; now += 8) { Drive d = Car(now, speed); if (more) more(d); out = f.Step(d, turn, 0, 0.008f); }
    return out;
}

static void Pushing() {
    Check(Settled(0, 0.5f) == 0, "with the car still, nothing");
    const float slow = Settled(8, 0.3f), fast = Settled(35, 0.3f);
    Check(slow < -0.05f && fast < slow - 0.1f && Settled(35, -0.3f) > 0.1f, "it goes to the middle, and more with more speed");
    Check(Near(Settled(35, 0), 0), "straight ahead it does not push");
    Check(Settled(25, 0, [](Drive& d) { d.side = 10; }) > 0.15f, "when the back slides to the right the wheel goes there by itself");
    const float holds = Settled(20, 0.6f, [](Drive& d) { d.steer = 0.3f; d.yaw = 1; }), slides = Settled(20, 0.6f, [](Drive& d) { d.steer = 1; d.yaw = 0.1f; });
    Check(holds < -0.2f && slides > holds * 0.6f && slides < 0, "when the front wheels slide it is lighter");
    Check(std::fabs(Settled(35, 0.3f, [](Drive& d) { d.air = true; })) < std::fabs(fast) * 0.2f, "in the air, almost nothing");
    Check(Settled(0, 1.2f) < -0.4f && Settled(0, -1.2f) > 0.4f, "where the steering ends there is an end");

    {
        Force f;
        float most = 0, last = 0, jump = 0;
        uint64_t whole = 0;
        for (uint64_t now = 1000; now < 3000; now += 4) {
            const float out = f.Step(Car(now, 60), 1.4f, 0, 0.004f);
            jump = (std::max)(jump, std::fabs(out - last));
            if (now == 1100) most = std::fabs(out);
            if (whole == 0 && std::fabs(out) > 0.9f) whole = now;
            last = out;
        }
        Check(jump <= Force::kSlope * 0.004f + 0.001f && most < 0.25f && whole > 1500, "never all at once: a tenth of a second later it is still soft");
        f.Cut();
        Check(std::fabs(f.Step(Car(3004, 60), 1.4f, 0, 0.004f)) < 0.03f, "and after a cut it begins again from nothing");
    }
    {
        Force f;
        float peak = 0;
        uint64_t now = 1000;
        for (; now < 3000; now += 8) f.Step(Car(now, 25), 0, 0, 0.008f);
        for (; now < 3060; now += 8) { Drive d = Car(now, 20); d.side = -4; peak = (std::min)(peak, f.Step(d, 0, 0, 0.008f)); }
        Check(peak < -0.15f && peak > -Force::kHitMost - 0.1f && f.Hits() == 1, "a blow from the right throws it to the left, once and with a limit");
        for (; now < 3600; now += 8) f.Step(Car(now, 20), 0, 0, 0.008f);
        Check(f.Hits() <= 2 && Near(f.Step(Car(now, 20), 0, 0, 0.008f), 0, 0.03f), "and it is over in a moment");
        const uint32_t hits = f.Hits();
        float speed = 20;
        for (int i = 0; i < 200; ++i, now += 8, speed -= 0.1f) f.Step(Car(now, speed), 0, 0, 0.008f);
        Check(f.Hits() == hits, "braking hard is not a blow");
        now += 400;
        f.Step(Car(now, 30), 0, 0, 0.008f);
        Drive other = Car(now + 8, 0);
        other.car = 8;
        f.Step(other, 0, 0, 0.008f);
        Check(f.Hits() == hits, "neither is a stop of the game, nor getting into another car");
    }
    {
        Force f;
        for (uint64_t now = 1000; now < 2000; now += 8) f.Step(Car(now, 30), 0.5f, 0, 0.008f);
        Drive d = Car(2000, std::numeric_limits<float>::quiet_NaN());
        Check(f.Step(d, 0.5f, 0, 0.008f) == 0 && std::isfinite(f.Step(Car(2008, 30), 0.5f, 0, 0.008f)), "a number that is not a number stops the motor");
    }
    for (const int way : {1, -1}) {
        PushTest t;
        t.Begin(1000);
        float at = 0.5f, most = 0;
        for (uint64_t now = 1000; now < 8000 && t.On(); now += 4) { const float f = t.Step(now, at); at += f * float(way) * 0.004f; most = (std::max)(most, std::fabs(f)); }
        Check(t.Said() == way && most <= PushTest::kMost, way > 0 ? "two soft pushes say which way the motor goes" : "also when it goes the other way round");
    }
    {
        PushTest t;
        t.Begin(1000);
        uint64_t now = 1000;
        for (; now < 9000 && t.On(); now += 4) t.Step(now, 0.5f);
        Check(!t.On() && t.Said() == 0 && now < 6000, "with the hands firm on it nothing is supposed");
        t.Begin(now);
        for (float at = 0.5f; now < 15000 && t.On(); now += 4) t.Step(now, at += 0.0002f);
        Check(t.Said() == 0, "nor when it is a hand that turns it");
    }
}

/// Invented wheels. The motor turns them, and they keep pushing until somebody says something else or a quarter of a second passes.
struct Fake : Port {
    struct One { Device about; Reading now; float force = 0, damp = 0, mostForce = 0; bool taken = false; int way = 1; uint64_t pushedMs = 0; bool firm = false; };
    std::map<std::string, One> all;
    bool changed = false, front = true, refuses = false;
    int takes = 0, fails = 0;
    uint64_t now = 0;

    void Plug(const std::string& id, bool is, bool motor, Reading r) { all[id] = One{{id, "Wheel " + id, is, motor}, r}; changed = true; }
    void Unplug(const std::string& id) { all.erase(id); changed = true; }

    bool Look(std::vector<Device>& out) override {
        if (!changed) return false;
        changed = false;
        out.clear();
        for (const auto& o : all) out.push_back(o.second.about);
        return true;
    }
    bool Read(const std::string& id, Reading& out) override { const auto it = all.find(id); if (it == all.end()) return false; out = it->second.now; return true; }
    bool Take(const std::string& id, bool ours) override {
        const auto it = all.find(id);
        if (it == all.end() || (ours && refuses)) return false;
        if (ours) ++takes; else it->second.force = 0;
        it->second.taken = ours;
        return true;
    }
    bool Push(const std::string& id, float force, float damp) override {
        const auto it = all.find(id);
        if (it == all.end() || !it->second.taken) return false;
        if (fails > 0) { --fails; it->second.force = 0; return false; }
        One& o = it->second;
        o.force = force; o.damp = damp; o.pushedMs = now;
        o.mostForce = (std::max)(o.mostForce, std::fabs(force));
        return true;
    }
    bool InFront() override { return front; }
};

struct Bench {
    Fake port;
    Desk desk{port};
    std::string file;
    pads::Holds holds;
    std::vector<std::string> told, lines;
    uint64_t now = 10000;
    Drive car;
    bool game = true, may = true;  // the game says what its car does
    int asked = 0;
    float longest = 0;

    Bench() { car.driving = true; car.car = 7; }
    void Open() {
        Desk::Plugin p;
        p.load = [this] { return file; };
        p.save = [this](const std::string& s) { file = s; };
        p.holds = [this] { return holds; };
        p.tell = [this](const std::string& s) { told.push_back(s); };
        p.mayPush = [this] { ++asked; return may; };
        desk.Open(p);
    }
    void Run(uint64_t ms, bool shown = false) {
        for (const uint64_t end = now + ms; now < end; now += 4) {
            port.now = now;
            if (game && now % 16 == 0) { car.ms = now; desk.Tell(car); }
            if (shown) desk.State(now);
            desk.Turn(now);
            for (auto& o : port.all) {
                Fake::One& w = o.second;
                if (now - w.pushedMs > 250) w.force = 0;
                if (!w.firm) w.now.axis[0] = (std::clamp)(w.now.axis[0] + w.force * float(w.way) * 0.004f, 0.0f, 1.0f);
            }
        }
        desk.TakeLines(lines);
    }
    bool Hears(pads::GameState& s) { bool pause = false; s = {}; return desk.Into(now, holds, Deaf{}, s, pause); }
    bool Hears() { pads::GameState s; return Hears(s); }
    Fake::One& Wheel(const std::string& id = kG29) { return port.all[id]; }
    bool Said(const std::string& what) const { for (const std::string& s : lines) if (s.find(what) != std::string::npos) return true; return false; }
    bool Told(const std::string& what) const { for (const std::string& s : told) if (s.find(what) != std::string::npos) return true; return false; }
};

/// A G29 whose motor is already known, at some speed and turned a little.
static void Ready(Bench& b, float speed = 30) {
    Setup s = Factory({kG29, "G29", true, true});
    s.push = 1;
    b.file = Text({s});
    b.Open();
    b.port.Plug(kG29, true, true, Rest());
    b.car.speed = speed;
    b.Wheel().firm = true;
    b.Wheel().now.axis[0] = 0.6f;
    b.Run(1600);
}

static void Together() {
    i18n::SetLanguageFromCode("en");
    {
        Bench b;
        b.Open();
        b.Run(4000);
        Check(!b.desk.Wants() && !b.Hears() && b.desk.State(b.now).empty() && b.lines.empty() && b.asked == 0, "without a wheel nothing happens, and nothing is written");
        b.port.Plug("054c:0ce6", false, false, Reading{});
        b.port.Plug(kPedals, false, false, Reading{});
        b.Run(4000);
        Check(!b.desk.Wants(), "pedals alone are not a wheel");
        b.port.Plug(kG29, true, true, Rest());
        b.Run(3100);
        pads::GameState s;
        Check(b.desk.Wants() && b.Hears(s) && s.leftX == 0 && b.Said("it drives") && b.Told("ready"), "one that is plugged in while they play is seen, and it drives");
        b.Wheel().now.axis[0] = 0.8f;
        b.Wheel().now.axis[1] = 0;
        b.Wheel().firm = true;
        b.Run(20);
        Check(b.Hears(s) && s.leftX == 1 && s.rightTrigger == 1, "the steering is the left stick, and the accelerator a trigger");
        const bool before = b.desk.Brakes(b.now);
        b.Wheel().now.Press(4);
        b.Run(20);
        const bool pulled = b.desk.Brakes(b.now);
        Check(!before && pulled && !b.desk.Brakes(b.now + 1000), "its handbrake is told to the others too, and not after the wheel goes quiet");
        b.Wheel().now.Press(4, false);
        b.port.Unplug(kG29);
        b.Run(20);
        const bool quiet = b.Hears(s);
        b.Run(700);
        Check(!quiet && !b.Hears() && !b.desk.Wants() && b.Said("gone"), "unplugged in the middle of a curve: it lets go of everything");
        b.port.Plug(kG29, true, true, Rest());
        b.Run(3100);
        Check(b.Hears(s) && s.rightTrigger == 0, "and it can come back");
    }
    {
        Bench b;
        Ready(b);
        Check(b.Wheel().force < -0.05f && b.Wheel().taken && b.asked == 1, "at speed its motor goes to the middle");
        const auto cut = [&](const char* what, const std::function<void()>& so, const std::function<void()>& back, uint64_t within) {
            b.Run(1500);
            const bool was = b.Wheel().force < -0.05f && b.Hears();
            so();
            b.Run(within);
            const bool off = b.Wheel().force == 0 && !b.Hears();
            back();
            b.Run(60);
            const float soon = std::fabs(b.Wheel().force);
            b.Run(1500);
            Check(was && off && soon < 0.08f && b.Wheel().force < -0.05f && b.Hears(), what);
        };
        cut("out of the car: the motor stops at once, and it comes back little by little", [&] { b.car.driving = false; }, [&] { b.car.driving = true; }, 24);
        cut("the same in a menu of the game", [&] { b.car.menu = true; }, [&] { b.car.menu = false; }, 24);
        cut("with one of our menus or the chat", [&] { b.holds.menu = true; }, [&] { b.holds.menu = false; }, 8);
        cut("with a page that has the keys", [&] { b.holds.page = true; }, [&] { b.holds.page = false; }, 8);
        cut("with another window in front", [&] { b.port.front = false; }, [&] { b.port.front = true; }, 8);
        cut("with the game paused or stuck, in a quarter of a second", [&] { b.game = false; }, [&] { b.game = true; }, 272);
        b.Run(4000);
        b.car.driving = false;
        b.Run(5000);
        Check(!b.Wheel().taken && b.Said("it drove"), "on foot for a while, the motor is given back to Windows, and the log says how it went");
        pads::GameState s;
        b.Wheel().now.Press(3);
        b.Wheel().now.axis[1] = 0;
        b.Run(50);
        Check(!b.Hears(s) && s.buttons == 0 && s.rightTrigger == 0, "on foot, neither its buttons nor its pedals do anything");
        b.desk.Close();
        Check(!b.desk.Wants() && b.Wheel().force == 0, "and when the game closes nothing is left on");
    }
    {
        Bench b;
        Ready(b);
        b.holds.phone = true;
        b.holds.noPause = true;
        b.Wheel().now.Press(0);
        b.Wheel().now.Press(9);
        b.Wheel().now.Press(3);
        b.Run(20);
        pads::GameState s;
        bool pause = false;
        b.desk.Into(b.now, b.holds, Deaf{}, s, pause);
        Check(s.buttons == pads::ToGame(pads::kY) && pause, "with the phone out its buttons are of the phone, and the one of the pause is kept as with a gamepad");
        b.desk.Order("force", "0");
        b.Run(20);
        Check(b.Wheel().force == 0 && b.Hears() && FromText(b.file)[0].force == 0, "the force at zero is no force, and it is kept in the file");
        b.desk.Order("force", "100");
        b.Run(1500);
        b.port.fails = 1;
        b.Run(1100);
        Check(b.Wheel().taken && b.port.takes >= 2, "a motor that another program took is asked for again");
        b.port.refuses = true;
        b.port.fails = 1;
        b.Run(7000);
        Check(b.Said("does not answer") && b.Hears(), "and if it never answers, the wheel still drives without it");
    }
    {
        Bench b;
        b.may = false;
        Ready(b);
        b.Run(3000);
        Check(b.asked == 1 && b.port.takes == 0 && b.Hears() && b.Said("closed twice"), "if the game fell twice with the motor, it is not touched");
    }
    for (const int way : {1, -1}) {
        Bench b;
        b.Open();
        b.port.Plug(kG29, true, true, Rest());
        b.Wheel().way = way;
        b.Run(6000);
        const std::vector<Setup> kept = FromText(b.file);
        Check(kept.size() == 1 && kept[0].push == way && b.Wheel().mostForce <= PushTest::kMost, way > 0 ? "with the car still it looks once which way the motor pushes" : "and the other way round");
        b.car.speed = 30;
        b.Wheel().now.axis[0] = 0.7f;
        b.Run(3000);
        Check(Near(b.Wheel().now.axis[0], 0.5f, 0.05f), "and then the wheel goes to the middle by itself");
    }
    {
        Bench b;
        b.Open();
        b.port.Plug(kG29, true, true, Rest());
        b.Wheel().firm = true;
        b.car.speed = 20;
        b.Run(3000);
        Check(b.Wheel().mostForce == 0, "until it is known there is no force");
        b.car.speed = 0;
        b.Run(120000);
        const int takes = b.port.takes;
        b.Run(20000);
        Check(b.Said("could not be seen") && FromText(b.file).empty() && b.Wheel().force == 0 && b.port.takes == takes, "with the hands always firm on it, it gives up and stays still");
    }
    {
        // It was adjusted in another computer, and here it goes the other way round.
        Bench b;
        Ready(b);
        b.Wheel().way = -1;
        b.Wheel().firm = false;
        b.Run(9000);
        Check(b.Said("WARNING it stayed at its end") && b.Wheel().force == 0 && b.Told("turned off"), "a wheel that runs away to its end turns its motor off");
        b.desk.Order("force", "40");
        b.Wheel().firm = true;
        b.Wheel().now.axis[0] = 0.6f;
        b.Run(1500);
        Check(b.Wheel().force != 0, "until somebody touches its settings again");
    }
    {
        Bench b;
        b.Open();
        b.port.Plug(kOther, true, true, Rest());
        b.port.Plug(kPedals, false, false, Reading{});
        b.Run(100);
        Check(b.desk.Wants() && !b.Hears() && b.Said("nobody has said yet") && b.Told("adjusted once"), "one that is not known drives nothing until it is adjusted, and it says so");
        const std::string before = b.desk.State(b.now);
        b.Run(50, true);
        Check(b.desk.State(b.now).find("\"ready\":false") != std::string::npos && b.desk.State(b.now).find("\"motor\":true") != std::string::npos && b.desk.State(b.now).find("\"guide\":\"\"") != std::string::npos, "the panel knows that there is one to adjust");
        b.car.driving = false;
        b.desk.Order("guide", "");
        b.Run(1000, true);
        Check(b.desk.State(b.now).find("\"guide\":\"left\"") != std::string::npos, "the guide begins");
        const auto slow = [&](const std::string& id, int axis, float to) { float& a = b.port.all[id].now.axis[axis]; const float from = a; for (int i = 1; i <= 30; ++i) { a = from + (to - from) * float(i) / 30; b.Run(8, true); } };
        slow(kOther, 0, 0.3f);
        b.Run(400, true);
        slow(kOther, 0, 0.5f);
        slow(kPedals, 0, 1);
        slow(kPedals, 0, 0);
        b.Run(400, true);
        slow(kPedals, 1, 1);
        slow(kPedals, 1, 0);
        b.Run(400, true);
        Check(b.desk.State(b.now).find("\"guide\":\"clutch\"") != std::string::npos && b.desk.State(b.now).find("\"skip\":true") != std::string::npos, "it goes on through the pedals");
        b.desk.Order("skip", "");
        b.Run(20, true);
        b.desk.Order("skip", "");
        b.Run(20, true);
        Check(b.desk.State(b.now).find("\"guide\":\"push\"") != std::string::npos, "and with a motor, which way it pushes");
        b.Run(6000, true);
        const std::vector<Setup> kept = FromText(b.file);
        Check(b.desk.State(b.now).find("\"ready\":true") != std::string::npos && kept.size() == 1 && kept[0].wheel == kOther && kept[0].gas.device == kPedals && kept[0].push == 1, "and it is kept");
        b.car.driving = true;
        b.Run(300);
        b.port.all[kPedals].now.axis[0] = 1;
        b.Run(20);
        pads::GameState s;
        Check(b.Hears(s) && s.rightTrigger == 1, "and it drives, with the pedals of their own");
        b.port.Unplug(kPedals);
        b.Run(700);
        Check(!b.Hears(), "without its pedals it does not");
        Bench c;
        c.file = b.file;
        c.Open();
        c.port.Plug(kOther, true, true, Rest());
        c.port.Plug(kPedals, false, false, Reading{});
        c.Run(300);
        Check(c.Hears(), "the next time it is not asked for again");
        c.desk.Order("guide", "");
        c.Run(100, true);
        c.Run(3000);
        Check(c.Said("without an end") && c.Hears(), "a guide with the panel closed is left, and the wheel stays as it was");
        c.desk.Order("forget", "");
        c.Run(50);
        Check(!c.Hears() && FromText(c.file).empty(), "and it can be forgotten");
    }
}

/// What the invented gamepad of the game says, if it says something.
static bool g_says = true;
static bool __fastcall Answer(void*, pads::GameState* s) { if (!g_says) return false; *s = pads::GameState{}; s->buttons = 4; s->leftX = 0.1f; return true; }

static Bench* g_bench = nullptr;

static void InTheGame() {
    // As long as the image of the game up to there. Around the call, a function that keeps its first argument as the real one does.
    uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x800000, MEM_RESERVE, PAGE_READWRITE));
    uint8_t* page = base + (pads::kAsksPad & ~0xFFFu);
    VirtualAlloc(page, 0x2000, MEM_COMMIT, PAGE_READWRITE);
    //  push rsi; sub rsp, 0x20; mov rsi, rcx; mov rcx, rdx; mov rdx, r8; mov rax, [rcx]; nop...; the call; add rsp, 0x20; pop rsi; ret
    const uint8_t before[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x48, 0x89, 0xD1, 0x4C, 0x89, 0xC2, 0x48, 0x8B, 0x01};
    const uint8_t after[] = {0x48, 0x83, 0xC4, 0x20, 0x5E, 0xC3};
    uint8_t* call = base + pads::kAsksPad;
    std::memcpy(call - sizeof(before), before, sizeof(before));
    std::memcpy(call, pads::kAsksPadBytes, 6);
    std::memcpy(call + 6, after, sizeof(after));
    std::memcpy(base + pads::kKeepsSelf, pads::kKeepsSelfBytes, 3);
    DWORD old = 0;
    VirtualProtect(page, 0x2000, PAGE_EXECUTE_READ, &old);
    void* table[23]{};
    table[22] = reinterpret_cast<void*>(&Answer);
    void** reading = table;
    std::vector<uint8_t> receiver(0x500, 0);
    const auto put = [&](size_t at, float v) { std::memcpy(receiver.data() + at, &v, 4); };
    put(0x470, -1); put(0x120, 0.25f); put(0x478, -1); put(0x1D0, 0.05f);  // those of the game
    put(0x480, 0.1f); put(0x270, 0.5f); put(0x488, 0); put(0x398, 0.5f);   // those of the player
    put(0x484, 0.2f); put(0x304, 0.5f); put(0x48C, 0.1f); put(0x42C, 0.5f);
    const auto ask = reinterpret_cast<bool(__fastcall*)(void*, void*, pads::GameState*)>(call - sizeof(before));
    pads::GameState s;
    Check(ask(receiver.data(), &reading, &s) && s.buttons == 4, "the invented game asks its gamepad");

    Bench b;
    Ready(b);
    g_bench = &b;
    b.Wheel().now = Rest();
    b.Run(300);
    pads::PadGame::Also = [](uint64_t, const pads::Holds& h, const void* r, bool said, pads::GameState& g, bool& pause) { return IntoGame(g_bench->desk, g_bench->now, h, r, said, g, pause); };
    wchar_t folder[MAX_PATH]{};
    GetTempPathW(MAX_PATH, folder);
    const std::wstring directory = std::wstring(folder) + L"scarlett_wheel_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(directory.c_str(), nullptr);
    pads::PadGame::Open(directory, "check", reinterpret_cast<uintptr_t>(base), GetTickCount64());
    Check(ask(receiver.data(), &reading, &s) && s.buttons == 4 && s.leftX == 0.1f && s.rightTrigger == 0, "with the wheel straight the game receives the same as before");
    b.Wheel().now.axis[0] = 0.51f;
    b.Wheel().now.axis[1] = b.Wheel().now.axis[5] = 0;
    b.Run(20);
    Check(ask(receiver.data(), &reading, &s) && s.buttons == 4 && s.leftX > 0.25f && s.leftX < 0.29f && Near(s.rightTrigger, 0.9f, 0.001f) && Near(s.leftTrigger, 1, 0.001f), "a few degrees are already past the dead zone, which is asked of who adds them up");
    g_says = false;
    Check(ask(receiver.data(), &reading, &s) && s.rightTrigger > 0.8f && s.buttons == 0, "without any gamepad the wheel answers by itself");
    b.car.driving = false;
    b.Run(50);
    const bool once = ask(receiver.data(), &reading, &s);
    Check(once && s.rightTrigger == 0 && s.leftTrigger == 0 && s.leftX == 0 && !ask(receiver.data(), &reading, &s), "out of the car it says once that the pedals are up, or the game would stay with the last thing");
    g_says = true;
    input::detail::g_pageKeys.store(true);
    b.car.driving = true;
    b.Run(50);
    Check(ask(receiver.data(), &reading, &s) && s.rightTrigger == 0 && s.leftX == 0.1f, "with a page that has the keys it adds nothing");
    input::detail::g_pageKeys.store(false);
    put(0x120, std::numeric_limits<float>::quiet_NaN());
    Check(DeafOf(receiver.data()).stick[0] == 0 && DeafOf(receiver.data()).right[0] == 0 && DeafOf(nullptr).stick[0] == 0 && DeafOf(reinterpret_cast<void*>(0x10)).stick[0] == 0, "if those numbers are not there, nothing is supposed of them");
    Tried::OnExit();
    Check(RemoveDirectoryW(directory.c_str()) != 0, "the file of the trial goes away when the game closes in order");
    pads::PadGame::Also = nullptr;
}

static void Order() {
    i18n::SetLanguageFromCode("en");
    Bench b;
    bool on = true, changed = false;
    std::string said;
    b.Open();
    b.Run(100);
    Check(WheelOrder("/wheel", on, changed, b.desk, said) && on && !changed && said.find("none connected") != std::string::npos, "/wheel says that there is none");
    b.port.Plug(kG29, true, true, Rest());
    b.Run(3100);
    Check(WheelOrder("/wheel", on, changed, b.desk, said) && said.find(kG29) != std::string::npos && said.find("force 50%") != std::string::npos, "or which one, and its force");
    WheelOrder("/wheel force 20", on, changed, b.desk, said);
    b.Run(20);
    Check(said.find("force 20%") != std::string::npos && !changed && FromText(b.file)[0].force == 20, "/wheel force changes it");
    Check(WheelOrder("/wheel off", on, changed, b.desk, said) && !on && changed && said.find("is off") != std::string::npos, "/wheel off turns it off");
    changed = false;
    Check(WheelOrder("/wheel off", on, changed, b.desk, said) && !changed && WheelOrder("/wheel on", on, changed, b.desk, said) && on && changed, "and /wheel on brings it back");
    Check(!WheelOrder("/wheels", on, changed, b.desk, said) && !WheelOrder("wheel off", on, changed, b.desk, said), "another line is not for it");
}

/// With what there is in this computer: nothing is pushed, because no game says that it drives. Only when it is asked for.
static void Alive() {
    if (GetEnvironmentVariableW(L"SCARLETT_REAL_WHEELS", nullptr, 0) == 0) { std::printf("     the wheels of this computer were not opened: SCARLETT_REAL_WHEELS=1 does it\n"); return; }
    Wheel& w = Wheel::The();
    w.Open({});
    Check(!w.On(), "nobody is reading until it is asked for");
    for (int i = 0; i < 2; ++i) {
        w.Start();
        w.Start();
        Sleep(1500);
        const bool was = w.On(), there = w.TheDesk().Wants();
        const Desk::Now now = w.TheDesk().About();
        const ULONGLONG at = GetTickCount64();
        w.Stop();
        Check(was && !w.On() && GetTickCount64() - at < 1000 && !w.TheDesk().Wants(), there ? "it opens " + now.name + ", and lets go of it at once" : std::string("without a wheel it begins and ends at once"));
    }
    std::vector<std::string> lines;
    w.TheDesk().TakeLines(lines);
    for (const std::string& s : lines) std::printf("     %s\n", s.c_str());
}

int main() {
    Files();
    Driving();
    Guided();
    Pushing();
    Together();
    InTheGame();
    Order();
    Alive();
    std::printf(g_failed == 0 ? "All the checks of the steering wheels passed.\n" : "%d failed.\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
