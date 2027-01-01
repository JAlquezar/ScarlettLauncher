// SPDX-License-Identifier: Apache-2.0
// How the motor of a steering wheel pushes, from what the car does. Everything is a single number from -1 to 1, to the right is
// positive, and it can always be cut: a wheel has enough strength to hurt a hand. So it ends at once and it comes back little by little.
// The numbers are ours and nobody has felt them yet with a real wheel. Without Windows, so selfcheck_wheel.cpp can run it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace scarlett::wheel {

/// What the thread of the game tells of the car, some sixty times each second. To the right is positive.
struct Drive {
    bool driving = false, menu = false, air = false;
    float speed = 0, side = 0;  // metres each second, forwards and sideways
    float yaw = 0;              // radians each second
    float steer = 0;            // what reached its wheels, -1 to 1
    uint64_t car = 0, ms = 0;
};

class Force {
public:
    static constexpr float kRise = 0.7f;      // seconds until it is whole again
    static constexpr float kSlope = 6.0f;     // how much it can change in a second
    static constexpr float kAngle = 0.6f;     // radians that the front wheels turn, more or less
    static constexpr float kNose = 1.4f;      // metres from the middle of a car to them
    static constexpr float kHitMs = 120, kHitMost = 0.6f, kEdgeMost = 0.6f;

    void Cut() { whole_ = out_ = 0; hit_ = 0; known_ = false; light_ = 0; wanted_ = 0; }

    /// @param turn    how far it is turned, in steerings. Over 1 the steering has ended, and the wheel goes on
    /// @param rate    how fast, in steerings each second
    /// @param seconds since the last time
    float Step(const Drive& d, float turn, float rate, float seconds) {
        if (!(std::isfinite(d.speed) && std::isfinite(d.side) && std::isfinite(d.yaw) && std::isfinite(d.steer) && std::isfinite(turn) && std::isfinite(rate))) { Cut(); return 0; }
        seconds = (std::clamp)(seconds, 0.0f, 0.05f);
        Feel(d, seconds);

        // The front wheels want to go where the car goes: straight ahead, or to where it slides.
        const float fast = std::fabs(d.speed);
        const float heading = d.speed > 3.0f ? (std::clamp)(std::atan2(d.side + d.yaw * kNose, d.speed) / kAngle, -1.0f, 1.0f) : 0.0f;
        const float gain = (0.15f + 0.65f * fast / (fast + 15.0f)) * (std::min)(fast / 2.0f, 1.0f) * (d.speed < 0 ? 0.4f : 1.0f);
        float sum = std::tanh((heading * 0.7f - turn) * 2.5f) * gain * (1.0f - 0.6f * light_);
        sum -= (std::clamp)(rate * 0.06f, -0.25f, 0.25f);
        if (d.air) sum *= 0.1f;
        if (const float past = std::fabs(turn) - 1.0f; past > 0) sum -= std::copysign((std::min)(past * 6.0f, kEdgeMost), turn);
        if (hit_ != 0) {
            const float left = 1.0f - float(d.ms > hitMs_ ? d.ms - hitMs_ : 0) / kHitMs;
            if (left > 0) sum += hit_ * left; else hit_ = 0;
        }
        whole_ = (std::min)(1.0f, whole_ + seconds / kRise);
        const float want = (std::clamp)(sum, -1.0f, 1.0f) * whole_, most = kSlope * seconds;
        out_ += (std::clamp)(want - out_, -most, most);
        return out_;
    }

    float Light() const { return light_; }
    uint32_t Hits() const { return hits_; }

private:
    void Feel(const Drive& d, float seconds) {
        // What the car turns comes a little after what is asked of its wheels.
        wanted_ += (d.steer - wanted_) * (std::min)(1.0f, seconds / 0.25f);
        float light = 0;
        if (d.speed > 6.0f) {
            const float going = std::atan2(d.side + d.yaw * kNose, d.speed);
            light = (std::clamp)((std::fabs(wanted_ * kAngle - going) - 0.25f) / 0.3f, 0.0f, 1.0f);
        }
        light_ += (light - light_) * (std::min)(1.0f, seconds / 0.1f);

        if (d.ms == ms_) return;
        // A change of speed that neither the brakes nor the engine can make. After a stop of the game nothing can be said.
        if (known_ && d.car == car_ && d.ms > ms_ && d.ms - ms_ < 150) {
            const float ahead = d.speed - speed_, across = d.side - side_, all = std::sqrt(ahead * ahead + across * across);
            if (all > 1.5f + 0.025f * float(d.ms - ms_) && (hit_ == 0 || d.ms - hitMs_ > 200)) {
                // A blow from a side turns it towards there. One from the front, each time to a side.
                const float way = std::fabs(across) > 0.3f * all ? (across > 0 ? 1.0f : -1.0f) : (++hits_ & 1) != 0 ? 1.0f : -1.0f;
                if (std::fabs(across) > 0.3f * all) ++hits_;
                hit_ = way * (std::min)(all * 0.06f, kHitMost);
                hitMs_ = d.ms;
            }
        }
        known_ = true;
        car_ = d.car;
        ms_ = d.ms;
        speed_ = d.speed;
        side_ = d.side;
    }

    float whole_ = 0, out_ = 0, wanted_ = 0, light_ = 0, hit_ = 0, speed_ = 0, side_ = 0;
    bool known_ = false;
    uint64_t car_ = 0, ms_ = 0, hitMs_ = 0;
    uint32_t hits_ = 0;
};

/// Which way a positive force turns this wheel: not all of them agree, and the wrong way would throw it to its end. Two soft pushes,
/// one to each side, and where it went. With the hands firm on it nothing moves, and it has to be asked again.
class PushTest {
public:
    static constexpr float kFirst = 0.08f, kMore = 0.04f, kMost = 0.20f, kMoved = 0.004f;
    static constexpr uint64_t kPushMs = 250, kRestMs = 250;

    void Begin(uint64_t now) { *this = PushTest{}; since_ = now; on_ = true; }
    void End() { on_ = false; }
    bool On() const { return on_; }
    /// 1 or -1. 0: it could not be known.
    int Said() const { return said_; }

    /// @param at where the wheel is, 0 to 1, growing to the right
    /// @returns the force of now
    float Step(uint64_t now, float at) {
        if (!on_) return 0;
        const uint64_t in = now - since_;
        switch (part_) {
            case 0: if (in >= kRestMs) Next(now, at); return 0;
            case 1: if (in >= kPushMs) { first_ = at - from_; Next(now, at); return 0; } return force_;
            case 2: if (in >= kRestMs) Next(now, at); return 0;
            default: break;
        }
        if (in < kPushMs) return -force_;
        const float second = at - from_;
        if (std::fabs(first_) > kMoved && std::fabs(second) > kMoved && (first_ > 0) != (second > 0)) { said_ = first_ > 0 ? 1 : -1; on_ = false; }
        else if (force_ + kMore > kMost + 0.001f) on_ = false;
        else { force_ += kMore; part_ = 0; since_ = now; }
        return 0;
    }

private:
    void Next(uint64_t now, float at) { ++part_; since_ = now; from_ = at; }

    bool on_ = false;
    int part_ = 0, said_ = 0;
    float force_ = kFirst, from_ = 0, first_ = 0;
    uint64_t since_ = 0;
};

/// The wheel at its very end, with the motor pushing it to the middle and the car moving: it pushes the wrong way, or somebody left it.
class Runaway {
public:
    static constexpr uint64_t kMs = 2500;
    /// @param end how near it is to its end, 0 to 1
    bool Step(uint64_t now, float end, float force, float speed) {
        if (end < 0.96f || std::fabs(force) < 0.05f || std::fabs(speed) < 5.0f) since_ = 0;
        else if (since_ == 0) since_ = now;
        return since_ != 0 && now - since_ > kMs;
    }

private:
    uint64_t since_ = 0;
};

}  // namespace scarlett::wheel
