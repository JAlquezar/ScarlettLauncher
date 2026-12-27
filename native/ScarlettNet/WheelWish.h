// SPDX-License-Identifier: Apache-2.0
// What a player wants when they go for the wheel of a car that another player drives. A short press is a seat beside them. Holding
// the key is taking the car, and that is for the server to allow. Free of the game so selfcheck_sync.cpp can run it.
#pragma once

#include <cstdint>

namespace scarlett {

class WheelWish {
public:
    enum class Do : uint8_t {
        Nothing,
        Passenger,  // to a free seat
        Ask,        // tell the server that this player takes the car
        Refused,    // the server said no: to a free seat, and tell the player
        Allowed,    // the wheel is theirs: let the driver be pulled out
        GetIn,      // the game is not doing it by itself
    };
    static constexpr uint64_t kHoldMs = 450, kAnswerMs = 1500, kGetInMs = 8000, kAgainMs = 1800, kWalkMs = 6000;

    struct Seen {
        uint64_t now = 0;
        bool key = false;        // the one to get in, held
        uint32_t car = 0;        // the one whose wheel the game goes for, with another player driving it. Zero: none
        bool shared = false;     // the server knows that car, so it can be taken
        bool beside = false;      // beside it: nobody is pulled out by somebody who is still on the way
        bool busy = false;       // on the way into some car, in the eyes of the game
        bool atWheel = false;    // already there
        bool wheelFree = false;  // nobody sits there in this game
        int answer = 0;          // of the server: 1 yes, -1 no
    };

    Do Step(const Seen& s) {
        if (!s.key) keyMs_ = 0;
        else if (keyMs_ == 0) keyMs_ = s.now;
        switch (state_) {
            case State::Idle:
                if (s.car == 0) return Do::Nothing;
                car_ = s.car;
                if (!s.key || !s.shared) return Do::Passenger;
                Go(State::Deciding, s.now);
                [[fallthrough]];
            case State::Deciding:
                if (!s.key) { Go(State::Idle, s.now); return Do::Passenger; }
                if (s.now - keyMs_ < kHoldMs) return Do::Nothing;
                Go(State::Coming, s.now);
                [[fallthrough]];
            case State::Coming:
                // Whoever moves away or is stopped on the way gave it up.
                if (!s.beside) { if (!s.busy || s.now - sinceMs_ >= kWalkMs) Go(State::Idle, s.now); return Do::Nothing; }
                Go(State::Asked, s.now);
                return Do::Ask;
            case State::Asked:
                if (s.answer > 0) { Go(State::Taking, s.now); orderMs_ = s.now; return Do::Allowed; }
                if (s.answer == 0 && s.now - sinceMs_ < kAnswerMs) return Do::Nothing;
                Go(State::Idle, s.now);
                return Do::Refused;
            case State::Taking:
                if (s.atWheel || s.now - sinceMs_ >= kGetInMs) { Go(State::Idle, s.now); return Do::Nothing; }
                // The game pulls the driver out by itself. If it left it half way, it is told to get in once the seat is empty.
                if (s.busy || !s.wheelFree) { if (s.busy) orderMs_ = s.now; return Do::Nothing; }
                if (s.now - orderMs_ < (told_ ? kAgainMs : 300)) return Do::Nothing;
                orderMs_ = s.now;
                told_ = true;
                return Do::GetIn;
        }
        return Do::Nothing;
    }

    bool Deciding() const { return state_ == State::Deciding || state_ == State::Coming || state_ == State::Asked; }
    bool Taking() const { return state_ == State::Taking; }
    uint32_t Car() const { return car_; }

private:
    enum class State : uint8_t { Idle, Deciding, Coming, Asked, Taking };
    void Go(State s, uint64_t now) { state_ = s; sinceMs_ = now; told_ = false; }

    State state_ = State::Idle;
    uint32_t car_ = 0;
    uint64_t keyMs_ = 0, sinceMs_ = 0, orderMs_ = 0;
    bool told_ = false;
};

}  // namespace scarlett
