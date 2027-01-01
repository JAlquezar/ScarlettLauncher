// SPDX-License-Identifier: Apache-2.0
// What the hands and the feet do on the wheel, as the game wants to hear it: the left stick, the two triggers and some buttons.
// Without Windows, so selfcheck_wheel.cpp can run it.
#pragma once

#include "PadGame.h"
#include "WheelSetup.h"

namespace scarlett::wheel {

struct Hands {
    float steer = 0;  // -1 to 1, to the right is positive
    float gas = 0, brake = 0;
    uint32_t buttons = 0;  // with the numbers of XInput
};

/// How far it is turned, in steerings: 1 is all of it to the right, and it may go past.
inline float TurnOf(const Setup& s, const Reading& r) { return s.turn.At(r) * float(s.degrees) / float((std::max)(s.lock, 1)); }

class Hand {
public:
    /// The wheel has just been plugged in, or it is another one.
    void Forget() { for (bool& f : freed_) f = false; Wait(); }
    /// It is not driving: what is down now is not for the car until it is pressed again.
    void Wait() { waiting_ = true; }

    Hands Step(const Setup& s, const Readings& all) {
        Hands h;
        if (const Reading* r = Of(all, s.turn.device); r != nullptr && s.turn.Set()) h.steer = Steer(s, TurnOf(s, *r));
        const float clutch = Pedal(s.clutch, all, 0);
        h.gas = Pedal(s.gas, all, 1) * (1.0f - clutch);
        h.brake = Pedal(s.brake, all, 2);
        uint32_t now = Pedal(s.hand, all, 3) > 0.5f ? pads::kR1 : 0;  // the handbrake of a gamepad
        for (const Button& b : s.buttons) if (const Reading* r = Of(all, b.device); r != nullptr && r->Down(b.number)) now |= b.pad;
        if (waiting_) { stale_ = now; waiting_ = false; }
        stale_ &= now;
        h.buttons = now & ~stale_;
        return h;
    }

    static float Steer(const Setup& s, float turn) {
        const float dead = float(s.dead) / 100.0f, much = (std::min)(std::fabs(turn), 1.0f);
        if (!(much > dead)) return 0;  // also what is not a number
        return std::copysign(std::pow((much - dead) / (1.0f - dead), float(s.curve) / 100.0f), turn);
    }

private:
    /// Some wheels say that their pedals are half down until somebody touches them. One does not count until it has been seen up.
    float Pedal(const Source& source, const Readings& all, int which) {
        const Reading* r = source.Set() ? Of(all, source.device) : nullptr;
        if (r == nullptr) { freed_[which] = false; return 0; }
        const float at = source.At(*r);
        if (at < 0.1f) freed_[which] = true;
        return freed_[which] ? (std::clamp)(at, 0.0f, 1.0f) : 0.0f;
    }

    bool freed_[4]{}, waiting_ = true;
    uint32_t stale_ = 0;
};

/// The part of each stick and trigger that the game does not listen to: at the beginning and at the end.
struct Deaf { float stick[2]{}, left[2]{}, right[2]{}; };

/// A wheel is exact: what the game would take away is given to it, so that the first degree already turns.
inline float Past(float v, const float (&deaf)[2]) { return v == 0 ? 0 : std::copysign(deaf[0] + (1.0f - deaf[0] - deaf[1]) * std::fabs(v), v); }

/// Together with whatever else the player has in the hands: the strongest of the two, never the sum. So a wheel that the game already
/// hears as a gamepad counts once.
inline void Mix(const Hands& h, const Deaf& deaf, pads::GameState& s) {
    if (const float x = Past(h.steer, deaf.stick); std::fabs(x) > std::fabs(s.leftX)) s.leftX = x;
    s.rightTrigger = (std::max)(s.rightTrigger, Past(h.gas, deaf.right));
    s.leftTrigger = (std::max)(s.leftTrigger, Past(h.brake, deaf.left));
    s.buttons |= pads::ToGame(h.buttons);
}

}  // namespace scarlett::wheel
