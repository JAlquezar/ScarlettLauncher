// SPDX-License-Identifier: Apache-2.0
// The health of a vehicle. For the game it goes from 1, whole, to 0, ruined: 1 minus the damage of that group of parts. In our
// messages, and in the rest of this program, it goes from 1000 to 0. Only this file knows both.
// It goes after the functions of the game: GameAbi.h, or the invented ones of fake_game.h.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <utility>

namespace scarlett::carhealth {

constexpr float kWhole = 1000.0f;

/// A vehicle without tank explodes at once. That is only decided in the game of its owner, so a copy always keeps a part.
constexpr float kLeastTankOfCopy = 0.25f;

/// Nor does a copy get to zero while its owner still has it in one piece.
/// With players, copies that got 15 of 1000 broke a third of a second later, again and again.
constexpr float kLeastOfCopy = 100.0f;

inline float FromGame(float v) { return std::isfinite(v) ? (std::max)(0.0f, (std::min)(kWhole, v * kWhole)) : kWhole; }
inline float ToGame(float v) { return std::isfinite(v) ? (std::max)(0.0f, (std::min)(1.0f, v / kWhole)) : 1.0f; }

inline float Engine(uintptr_t base, abi::NativeHandle veh) { return FromGame(abi::GetVehicleEngineHealth(base, veh)); }
inline float Body(uintptr_t base, abi::NativeHandle veh) { return FromGame(abi::GetVehicleBodyHealth(base, veh)); }

/// What is written as the health of the body is read back as 0.2 and 0.8 of it (0x01A9C9C0): a body with nothing left reads 200.
constexpr float kLeastBody = 200.0f;
inline float BodyToGame(float v) { return ToGame(std::isfinite(v) ? (v - kLeastBody) * kWhole / (kWhole - kLeastBody) : kWhole); }

/// Every write makes the game keep a record of 6 KB for as long as that vehicle exists (0x01D68D90), also when it changes nothing.
/// So what is already there is not written again, and no vehicle gets more than these.
class Writes {
public:
    static constexpr float kSame = 5.0f;
    static constexpr double kAtOnce = 24, kMsForOne = 1000;
    static constexpr int kMost = 500;

    enum : int { kEngine, kBody, kTank };

    /// @param want, is from 0 to 1000, as it is read
    /// @param must a vehicle that has to blow up: that happens once, and without it the players would not see the same
    bool May(abi::NativeHandle veh, int part, float want, float is, uint64_t now, bool must = false) {
        if (std::fabs(want - is) < kSame) return false;
        std::lock_guard<std::mutex> lock(mu_);
        if (cars_.size() > 256) for (auto it = cars_.begin(); it != cars_.end();) it = now - it->second.ms > 600000 ? cars_.erase(it) : std::next(it);
        Car& c = cars_[{veh.lo, veh.hi}];
        Part& p = c.part[part % 3];
        // The game takes a moment, or does not listen now: the same again would only be one more record.
        if (p.ms != 0 && now - p.ms < 2000 && std::fabs(p.want - want) < kSame && std::fabs(p.was - is) < kSame) return false;
        c.left = (std::min)(kAtOnce, c.left + static_cast<double>(now - c.ms) / kMsForOne);
        c.ms = now;
        if (!must && (c.left < 1 || c.all >= kMost)) { ++refused_; return false; }
        c.left = (std::max)(0.0, c.left - 1);
        ++c.all;
        ++done_;
        p = Part{want, is, now};
        return true;
    }
    std::pair<uint32_t, uint32_t> Count() { std::lock_guard<std::mutex> lock(mu_); return {done_, refused_}; }

private:
    struct Part { float want = 0, was = 0; uint64_t ms = 0; };
    struct Car { Part part[3]; double left = kAtOnce; uint64_t ms = 0; int all = 0; };
    std::mutex mu_;
    std::map<std::pair<uint64_t, uint64_t>, Car> cars_;
    uint32_t done_ = 0, refused_ = 0;
};
inline Writes& TheWrites() { static Writes w; return w; }

inline uint64_t Now() {
#ifdef SCARLETT_FAKE_GAME
    return GetTickCount64() + abi::ClockAhead();
#else
    return GetTickCount64();
#endif
}

inline void SetEngine(uintptr_t base, abi::NativeHandle veh, float v, bool must = false) {
    const float want = ToGame(v);
    if (veh.IsValid() && TheWrites().May(veh, Writes::kEngine, want * kWhole, Engine(base, veh), Now(), must)) abi::SetVehicleEngineHealth(base, veh, want);
}
inline void SetBody(uintptr_t base, abi::NativeHandle veh, float v, bool must = false) {
    const float want = BodyToGame(v);
    if (veh.IsValid() && TheWrites().May(veh, Writes::kBody, kLeastBody + want * (kWhole - kLeastBody), Body(base, veh), Now(), must)) abi::SetVehicleBodyHealth(base, veh, want);
}
/// The hits of the others have left nothing of it. Not zero: the body never reads less than that, and what is almost there is not written.
inline void TakeAll(uintptr_t base, abi::NativeHandle veh) { SetEngine(base, veh, 0.0f, true); SetBody(base, veh, 0.0f, true); }
inline bool NothingLeft(uintptr_t base, abi::NativeHandle veh) { return Engine(base, veh) <= Writes::kSame && Body(base, veh) <= kLeastBody + Writes::kSame; }
inline int32_t Whole(float v) { return static_cast<int32_t>(std::lround(v)); }

}  // namespace scarlett::carhealth
