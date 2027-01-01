// SPDX-License-Identifier: Apache-2.0
// "Turn it to the left", "press the accelerator": which axis is each thing is seen by asking the player to move it. It is done once for
// each wheel. A second one asks for the buttons. Without Windows, so selfcheck_wheel.cpp can run it.
#pragma once

#include "WheelForce.h"
#include "WheelSetup.h"

namespace scarlett::wheel {

enum class Ask : uint8_t { None, Still, Left, Gas, Brake, Clutch, Hand, Push, Button, Done };
inline const char* NameOf(Ask a) {
    constexpr const char* names[] = {"", "still", "left", "gas", "brake", "clutch", "hand", "push", "button", "done"};
    return names[size_t(a)];
}

/// The buttons that are asked for, in this order. The cross is the one of the wheel, if it has one.
struct Asked { uint32_t pad; const char* name; };
inline constexpr Asked kAsked[] = {{pads::kY, "Y"}, {pads::kA, "A"}, {pads::kB, "B"}, {pads::kX, "X"}, {pads::kL1, "LB"}, {pads::kR1, "RB"}, {pads::kL3, "L3"}, {pads::kR3, "R3"}, {pads::kView, "VIEW"}, {pads::kMenu, "MENU"}};
inline constexpr int kAskedCount = int(std::size(kAsked));

class Guide {
public:
    static constexpr uint64_t kStillMs = 800, kHeldMs = 300, kBackMs = 300;
    static constexpr float kTurned = 0.06f, kPressed = 0.3f;

    void Begin(const Setup& was, bool motor) {
        *this = Guide{};
        setup_ = was;
        setup_.turn = setup_.gas = setup_.brake = setup_.clutch = setup_.hand = Source{};
        setup_.push = 0;
        motor_ = motor;
        now_ = Ask::Still;
    }
    void BeginButtons(const Setup& was) {
        *this = Guide{};
        setup_ = was;
        now_ = Ask::Button;
    }
    void Cancel() { now_ = Ask::None; }
    bool On() const { return now_ != Ask::None; }
    Ask Now() const { return now_; }
    int Which() const { return which_; }
    /// How far the thing that it asks for has moved, 0 to 1.
    float Seen() const { return seen_; }
    /// It has just woken up, and the same is asked for once more.
    bool Again() const { return again_; }
    /// The rest can be left out: a car needs the steering, the accelerator and the brake.
    bool MaySkip() const { return now_ == Ask::Clutch || now_ == Ask::Hand || now_ == Ask::Push || now_ == Ask::Button; }
    void Skip() { if (MaySkip()) Next(); }
    const Setup& Result() const { return setup_; }

    /// @returns the force to do: only while it is looking at which way the motor pushes
    float Step(uint64_t now, const Readings& all) {
        if (all.empty()) return 0;
        if (fresh_) { fresh_ = false; base_ = low_ = high_ = last_ = all; moved_ = now; held_ = 0; seen_ = 0; }
        // One that has just appeared: it begins to be looked at from where it is.
        for (const auto& r : all) if (Of(base_, r.first) == nullptr) { base_.push_back(r); low_.push_back(r); high_.push_back(r); last_.push_back(r); }
        switch (now_) {
            case Ask::Still: Still(now, all); break;
            case Ask::Left: Left(now, all); break;
            case Ask::Gas: Press(now, all, setup_.gas); break;
            case Ask::Brake: Press(now, all, setup_.brake); break;
            case Ask::Clutch: Press(now, all, setup_.clutch); break;
            case Ask::Hand: if (!ButtonInto(all, setup_.hand)) Press(now, all, setup_.hand); break;
            case Ask::Push: return Push(now, all);
            case Ask::Button: OneButton(all); break;
            default: break;
        }
        return 0;
    }

private:
    static Reading* In(Readings& all, const std::string& id) { for (auto& r : all) if (r.first == id) return &r.second; return nullptr; }

    void Next() {
        fresh_ = true;
        again_ = false;
        if (now_ == Ask::Button && ++which_ < kAskedCount) return;
        now_ = now_ == Ask::Button ? Ask::Done : Ask(int(now_) + 1);
        if (now_ == Ask::Push && !motor_) now_ = Ask::Done;
        if (now_ == Ask::Button) now_ = Ask::Done;  // that is the other one
        if (now_ == Ask::Push) test_ = PushTest{};
    }

    /// Whether anything has moved since the last time that something did.
    bool Quiet(uint64_t now, const Readings& all, float much, uint64_t ms) {
        for (const auto& r : all) {
            Reading* was = In(last_, r.first);
            for (int a = 0; a < kAxes; ++a) if (std::fabs(r.second.axis[a] - was->axis[a]) > much) { *was = r.second; moved_ = now; }
        }
        return now - moved_ >= ms;
    }

    void Still(uint64_t now, const Readings& all) {
        if (!Quiet(now, all, 0.02f, kStillMs)) return;
        straight_ = all;
        Next();
    }

    void Left(uint64_t now, const Readings& all) {
        const std::string* device = nullptr;
        int axis = -1;
        float most = 0;
        for (const auto& r : all) {
            const Reading* was = Of(straight_, r.first);
            // A pedal rests at one end, and a wheel that is straight is in the middle.
            for (int a = 0; was != nullptr && a < kAxes; ++a) if (const float away = std::fabs(r.second.axis[a] - was->axis[a]); away > most && Middle(was->axis[a])) { most = away; axis = a; device = &r.first; }
        }
        seen_ = (std::min)(1.0f, most / kTurned);
        if (most < kTurned || axis < 0) { held_ = 0; return; }
        if (held_ == 0 || heldAxis_ != axis || heldDevice_ != *device) { held_ = now; heldAxis_ = axis; heldDevice_ = *device; }
        if (now - held_ < kHeldMs) return;
        const float from = Of(straight_, *device)->axis[axis];
        const float middle = std::fabs(from - 0.5f) < 0.03f ? from : 0.5f;  // nobody leaves it exactly straight, but far from it is not the middle
        setup_.turn = {*device, axis, -1, middle, Of(all, *device)->axis[axis] > from ? 0.0f : 1.0f};
        Next();
    }

    /// Whether that axis already is another thing. Two pedals can share one, each to its side of the middle.
    bool Taken(const std::string& device, int axis, bool up) const {
        const auto is = [&](const Source& s) { return &s != into_ && s.device == device && s.axis == axis; };
        if (is(setup_.turn) || is(setup_.clutch) || is(setup_.hand)) return true;
        for (const Source* s : {&setup_.gas, &setup_.brake}) if (is(*s) && (std::fabs(s->rest - 0.5f) > 0.2f || (s->full > s->rest) == up)) return true;
        return false;
    }

    /// Pressed and released. Some pedals say that they are in the middle until somebody touches them: then it is asked for again, or
    /// the end of a pedal would be taken for its beginning, and the car would accelerate by itself.
    void Press(uint64_t now, const Readings& all, Source& into) {
        into_ = &into;
        const std::string* device = nullptr;
        int axis = -1;
        float most = 0;
        for (const auto& r : all) {
            Reading &low = *In(low_, r.first), &high = *In(high_, r.first);
            const Reading &base = *Of(base_, r.first), *free = Of(straight_, r.first);
            for (int a = 0; a < kAxes; ++a) {
                low.axis[a] = (std::min)(low.axis[a], r.second.axis[a]);
                high.axis[a] = (std::max)(high.axis[a], r.second.axis[a]);
                const float wide = high.axis[a] - low.axis[a];
                if (wide <= most || Taken(r.first, a, high.axis[a] - base.axis[a] > base.axis[a] - low.axis[a])) continue;
                // It was already down when it was asked for.
                if (free != nullptr && !Middle(free->axis[a]) && std::fabs(free->axis[a] - base.axis[a]) > 0.15f) { if (std::fabs(free->axis[a] - r.second.axis[a]) < 0.1f) fresh_ = true; continue; }
                most = wide; axis = a; device = &r.first;
            }
        }
        seen_ = (std::min)(1.0f, most / kPressed);
        const bool quiet = Quiet(now, all, 0.03f, kBackMs);
        if (axis < 0 && quiet) low_ = high_ = all;  // what was touched is already another thing
        if (axis < 0 || most < kPressed || !quiet) return;
        const float at = Of(all, *device)->axis[axis], base = Of(base_, *device)->axis[axis], low = Of(low_, *device)->axis[axis], high = Of(high_, *device)->axis[axis];
        if (base - low > 0.15f && high - base > 0.15f) { fresh_ = again_ = true; return; }
        if (std::fabs(at - base) > 0.1f * most) return;  // still down
        const float full = high - base > base - low ? high : low;
        // A little less at each end: a foot that rests on it is not pressing, and it does not have to reach the floor.
        into = {*device, axis, -1, at + (full - at) * 0.03f, full - (full - at) * 0.03f};
        Next();
    }
    static bool Middle(float v) { return v > 0.3f && v < 0.7f; }

    bool ButtonInto(const Readings& all, Source& into) {
        std::string device;
        const int n = NewButton(all, device);
        if (n < 0) return false;
        into = {device, -1, n, 0, 1};
        Next();
        return true;
    }

    /// One that was not down when it was asked for. One that is released can be pressed again.
    int NewButton(const Readings& all, std::string& device) {
        for (const auto& r : all) {
            Reading& was = *In(base_, r.first);
            for (int n = 0; n < kAllButtons; ++n) {
                if (!r.second.Down(n)) was.Press(n, false);
                else if (!was.Down(n)) { device = r.first; return n; }
            }
        }
        return -1;
    }

    void OneButton(const Readings& all) {
        std::string device;
        const int n = NewButton(all, device);
        if (n < 0) return;
        const uint32_t pad = kAsked[which_].pad;
        auto& b = setup_.buttons;
        b.erase(std::remove_if(b.begin(), b.end(), [&](const wheel::Button& x) { return x.pad == pad || (x.number == n && x.device == device); }), b.end());
        b.push_back({device, n, pad});
        Next();
    }

    float Push(uint64_t now, const Readings& all) {
        const Reading* r = Of(all, setup_.turn.device);
        if (r == nullptr) { Next(); return 0; }
        if (!test_.On()) test_.Begin(now);
        const float force = test_.Step(now, 0.5f + 0.5f * setup_.turn.At(*r));
        seen_ = (std::min)(1.0f, std::fabs(force) / PushTest::kMost);
        if (!test_.On()) { setup_.push = test_.Said(); Next(); }
        return force;
    }

    Setup setup_;
    bool motor_ = false, fresh_ = true, again_ = false;
    Ask now_ = Ask::None;
    int which_ = 0, heldAxis_ = -1;
    float seen_ = 0;
    uint64_t moved_ = 0, held_ = 0;
    std::string heldDevice_;
    Readings straight_, base_, low_, high_, last_;
    const Source* into_ = nullptr;
    PushTest test_;
};

}  // namespace scarlett::wheel
