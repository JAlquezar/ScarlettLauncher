// SPDX-License-Identifier: Apache-2.0
// What a driver does with a vehicle: its wheel and pedals, and the windows and small lights that no native tells. The pedals of a
// copy are the ones of its driver, so its wheels turn and its engine sounds as there; where it is still comes from its pose.
// Every function of the game is recognized by its first bytes before the first call. Build 1.0.2.1.
#pragma once

#include "GameReads.h"

#include <algorithm>
#include <cmath>

namespace scarlett::game {

/// The number that the game has for each kind in its models (the functions IS_THIS_MODEL_A_... look at the same one).
enum class Ride : uint8_t { Car = 0, Plane = 1, Quad = 2, Heli = 5, Blimp = 6, Bike = 7, Bicycle = 8, Boat = 9, Canoe = 10, Rowboat = 11, Train = 12, Unknown = 255 };
inline bool HasPedals(Ride r) { return r == Ride::Car || r == Ride::Quad || r == Ride::Bike; }
inline bool Flies(Ride r) { return r == Ride::Plane || r == Ride::Heli || r == Ride::Blimp; }
inline bool Floats(Ride r) { return r == Ride::Boat || r == Ride::Canoe || r == Ride::Rowboat; }

/// @param steer all the way to the left is 1
/// @param throttle below zero goes backwards
struct Pedals { float steer = 0, throttle = 0, brake = 0; bool handbrake = false; };

/// They travel in bits of the state of a vehicle that were free. Whoever does not know them does not look at them.
constexpr uint32_t kPedalsTold = 1u << 20, kPedalsBack = 1u << 21, kPedalsBits = 0x3FFu << 20;
inline uint32_t PackPedals(const Pedals& p) {
    const auto part = [](float v) { return static_cast<uint32_t>((std::min)(1.0f, std::fabs(v)) * 15.0f + 0.5f); };
    return kPedalsTold | (p.throttle < 0 ? kPedalsBack : 0u) | part(p.throttle) << 22 | part((std::max)(0.0f, p.brake)) << 26;
}
/// @param hand, gas, stop what a game that only says yes or no told
inline Pedals UnpackPedals(uint32_t flags, float steer, bool hand, bool gas, bool stop) {
    Pedals p;
    p.steer = std::isfinite(steer) ? (std::max)(-1.0f, (std::min)(1.0f, steer)) : 0.0f;
    p.handbrake = hand;
    if ((flags & kPedalsTold) == 0) { p.throttle = gas ? 1.0f : 0.0f; p.brake = stop ? 1.0f : 0.0f; return p; }
    p.throttle = static_cast<float>(flags >> 22 & 15u) / 15.0f * ((flags & kPedalsBack) != 0 ? -1.0f : 1.0f);
    p.brake = static_cast<float>(flags >> 26 & 15u) / 15.0f;
    return p;
}

constexpr uint32_t kMarkCabin = 0xBD3F844Bu;  // one more of the lights of VehicleMark()
constexpr int kRolling = 4;                   // windows that go up and down
constexpr int kPatterns = 5;

#ifdef SCARLETT_FAKE_GAME

inline Ride RideOf(uintptr_t base, abi::NativeHandle veh) { const abi::Ent* e = abi::E(base, veh); return e != nullptr && e->vehicle ? static_cast<Ride>(e->ride) : Ride::Unknown; }
inline bool ReadPedals(uintptr_t base, abi::NativeHandle veh, Pedals& out) {
    const abi::Ent* e = abi::E(base, veh);
    if (e == nullptr || !e->vehicle || !HasPedals(static_cast<Ride>(e->ride))) return false;
    out = Pedals{e->wheel, e->gas, e->stop, e->hand};
    return true;
}
inline bool PressPedals(uintptr_t base, abi::NativeHandle veh, const Pedals& p) {
    abi::Ent* e = abi::E(base, veh);
    if (e == nullptr || !e->vehicle || !HasPedals(static_cast<Ride>(e->ride))) return false;
    if (!e->noPedals) { e->wheel = p.steer; e->gas = p.throttle; e->stop = p.brake; e->hand = p.handbrake; }
    return true;
}
inline int WindowsDown(uintptr_t base, abi::NativeHandle veh) { const abi::Ent* e = abi::E(base, veh); return e != nullptr && e->vehicle ? e->rolled : -1; }
inline int SirenPattern(uintptr_t base, abi::NativeHandle veh) { const abi::Ent* e = abi::E(base, veh); return e != nullptr && e->siren ? e->pattern : 0; }

#else

namespace detail {
constexpr uintptr_t kPressControl = 0x01631990, kControlWheel = 0x054943E0, kControlGas = 0x04EC2D60, kControlStop = 0x04EC2F00, kControlHand = 0x04FCF9D0,
                    kVehicleGlass = 0x04F1BF10, kGlassMoves = 0x0528A800, kMovingPart = 0x011756D0, kGlassNames = 0x065441F0;
constexpr uint32_t kFirstGlass = 0x53;  // the number of the first window among the parts of a vehicle
constexpr uint32_t kOverTheRest = 0x20000;  // the order of somebody stronger than the driver of the copy

inline Part& Controls() { static Part p; return p; }
inline Part& Glass() { static Part p; return p; }

inline bool CheckControls(uintptr_t base) {
    static constexpr uint8_t find[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1};
    static constexpr uint8_t press[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x58, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x40, 0xC4, 0xC1, 0x78, 0x28, 0x30, 0x44, 0x89, 0xCE};
    static constexpr uint8_t wheel[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xCF, 0x8B, 0x49, 0x1C, 0x48, 0xBE, 0x00, 0x00, 0x00, 0x00, 0x91};
    static constexpr uint8_t gas[] = {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0x54, 0x24, 0x20, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xDC, 0x51, 0x01, 0xEA};
    static constexpr uint8_t stop[] = {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0x54, 0x24, 0x20, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x3C, 0x63, 0x83, 0x0E};
    static constexpr uint8_t hand[] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x28, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xA5, 0x61, 0x1E, 0x28};
    return CheckMarks(base) && abi::MatchesPrologue(base, abi::kRvaVehicleControls, find, sizeof(find)) && abi::MatchesPrologue(base, kPressControl, press, sizeof(press)) &&
           abi::MatchesPrologue(base, kControlWheel, wheel, sizeof(wheel)) && abi::MatchesPrologue(base, kControlGas, gas, sizeof(gas)) &&
           abi::MatchesPrologue(base, kControlStop, stop, sizeof(stop)) && abi::MatchesPrologue(base, kControlHand, hand, sizeof(hand));
}
inline bool CheckGlass(uintptr_t base) {
    static constexpr uint8_t find[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x23, 0x81, 0xE1};
    static constexpr uint8_t moves[] = {0x8D, 0x42, 0xAD, 0x83, 0xF8, 0x0B, 0x77, 0x0C, 0x89, 0xD0, 0x48, 0x29, 0xC1, 0x8A, 0x81, 0x2A, 0x05, 0x00, 0x00, 0xC3};
    static constexpr uint8_t part[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x36, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x22, 0x4C, 0x8B, 0x00};
    return CheckMarks(base) && abi::MatchesPrologue(base, kVehicleGlass, find, sizeof(find)) && abi::MatchesPrologue(base, kGlassMoves, moves, sizeof(moves)) &&
           abi::MatchesPrologue(base, kMovingPart, part, sizeof(part));
}

/// One call to the game for each of these, with the lock of its own functions.
struct CarAsk {
    uintptr_t base = 0;
    alignas(16) abi::NativeHandle veh{};
    enum What : uint8_t { Kind, Read, Press, Windows, Pattern } what = Kind;
    Pedals pedals{};
    int out = -1;
};

inline void AnswerCar(void* at) {
    CarAsk& q = *static_cast<CarAsk*>(at);
    void* gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexLock)(gate);
    const uintptr_t v = reinterpret_cast<uintptr_t(__fastcall*)(const abi::NativeHandle*)>(q.base + kVehicleObject)(&q.veh);
    const uint32_t id = v != 0 ? *reinterpret_cast<const uint32_t*>(v + 0x9C) : 0;
    const auto of = [&](uintptr_t where) { return reinterpret_cast<uintptr_t(__fastcall*)(uint32_t)>(q.base + where)(id); };
    if (v == 0) {
    } else if (q.what == CarAsk::Kind) {
        const uintptr_t model = *reinterpret_cast<const uintptr_t*>(v + 0x20);
        if (model != 0) q.out = static_cast<int>(*reinterpret_cast<const uint32_t*>(model + 0x1DC) & 0xFF);
    } else if (q.what == CarAsk::Read) {
        const uintptr_t c = of(abi::kRvaVehicleControls);
        if (c != 0) {
            const auto tell = [&](uintptr_t which) { return reinterpret_cast<float(__fastcall*)(uintptr_t)>(q.base + which)(c); };
            q.pedals.steer = tell(kControlWheel);
            q.pedals.throttle = tell(kControlGas);
            q.pedals.brake = tell(kControlStop);
            q.pedals.handbrake = reinterpret_cast<uint8_t(__fastcall*)(uintptr_t)>(q.base + kControlHand)(c) != 0;
            q.out = 1;
        }
    } else if (q.what == CarAsk::Press) {
        if (of(abi::kRvaVehicleControls) != 0) {
            const std::pair<uint32_t, float> all[] = {{0x74D5E091u, q.pedals.steer}, {0xEA0151DCu, q.pedals.throttle}, {0x0E83633Cu, q.pedals.brake}, {0x281E61A5u, q.pedals.handbrake ? 1.0f : 0.0f}};
            for (const auto& one : all) {
                alignas(16) float value[4] = {one.second, 0, 0, 0};
                reinterpret_cast<void(__fastcall*)(uint32_t, uint64_t, const float*, uint32_t)>(q.base + kPressControl)(id, static_cast<uint64_t>(one.first) << 32, value, kOverTheRest);
            }
            q.out = 1;
        }
    } else if (q.what == CarAsk::Windows) {
        const uintptr_t glass = of(kVehicleGlass);
        if (glass != 0) {
            q.out = 0;
            for (uint32_t i = 0; i < static_cast<uint32_t>(kRolling); ++i) {
                bool down = false;
                // Some models move their glass like any other part, and the rest only know whether it is there.
                if (reinterpret_cast<uint8_t(__fastcall*)(uintptr_t, uint32_t)>(q.base + kGlassMoves)(glass, kFirstGlass + i) != 0) {
                    const uintptr_t part = reinterpret_cast<uintptr_t(__fastcall*)(uint32_t, uint32_t)>(q.base + kMovingPart)(id, reinterpret_cast<const uint32_t*>(q.base + kGlassNames)[i]);
                    down = part != 0 && *reinterpret_cast<const float*>(part + 0xF4) > 0.5f;
                } else {
                    down = *reinterpret_cast<const uint8_t*>(glass + 0x4C0 + (0x5E - kFirstGlass - i)) == 1;
                }
                if (down) q.out |= 1 << i;
            }
        }
    } else {
        const uintptr_t lights = of(kVehicleStore);
        q.out = lights != 0 ? *reinterpret_cast<const uint8_t*>(lights + 0x60) >> 3 & 7 : 0;
    }
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}

inline bool AskCar(CarAsk& q, uintptr_t name) {
    const uint64_t args[3] = {q.veh.lo, q.veh.hi, static_cast<uint64_t>(q.what)};
    return calls::Run(name, &AnswerCar, &q, args, 3, true) && q.out >= 0;
}
}  // namespace detail

inline Ride RideOf(uintptr_t base, abi::NativeHandle veh) {
    if (!veh.IsValid() || !detail::Good(detail::Marks(), &detail::CheckMarks, base)) return Ride::Unknown;
    detail::CarAsk q;
    q.base = base; q.veh = veh;
    return detail::AskCar(q, detail::kVehicleObject) && q.out <= 14 ? static_cast<Ride>(q.out) : Ride::Unknown;
}
/// Of the vehicle that this player drives: what reached the wheels, whatever it was asked with.
inline bool ReadPedals(uintptr_t base, abi::NativeHandle veh, Pedals& out) {
    if (!veh.IsValid() || !detail::Good(detail::Controls(), &detail::CheckControls, base)) return false;
    detail::CarAsk q;
    q.base = base; q.veh = veh; q.what = detail::CarAsk::Read;
    if (!detail::AskCar(q, detail::kControlWheel) || !std::isfinite(q.pedals.steer) || !std::isfinite(q.pedals.throttle) || !std::isfinite(q.pedals.brake)) return false;
    out = q.pedals;
    return true;
}
/// They last one frame, except that the last ones stay: whoever stops pressing them has to release them.
inline bool PressPedals(uintptr_t base, abi::NativeHandle veh, const Pedals& p) {
    if (!veh.IsValid() || !detail::Good(detail::Controls(), &detail::CheckControls, base)) return false;
    detail::CarAsk q;
    q.base = base; q.veh = veh; q.what = detail::CarAsk::Press; q.pedals = p;
    return detail::AskCar(q, detail::kPressControl);
}
/// One bit for each one that is down, or -1.
inline int WindowsDown(uintptr_t base, abi::NativeHandle veh) {
    if (!veh.IsValid() || !detail::Good(detail::Glass(), &detail::CheckGlass, base)) return -1;
    detail::CarAsk q;
    q.base = base; q.veh = veh; q.what = detail::CarAsk::Windows;
    return detail::AskCar(q, detail::kVehicleGlass) ? q.out : -1;
}
/// How the lights of the siren turn: 0 is off, and there are five.
inline int SirenPattern(uintptr_t base, abi::NativeHandle veh) {
    if (!veh.IsValid() || !detail::Good(detail::Marks(), &detail::CheckMarks, base)) return 0;
    detail::CarAsk q;
    q.base = base; q.veh = veh; q.what = detail::CarAsk::Pattern;
    return detail::AskCar(q, detail::kVehicleStore) && q.out <= kPatterns ? q.out : 0;
}

#endif

/// Presses the pedals of a copy, and finds out whether the game listens. One that does not is left to the older way.
class CopyPedals {
public:
    static constexpr int kMostDeaf = 60;

    bool On() const { return on_; }
    bool Deaf() const { return deaf_ >= kMostDeaf; }

    /// @returns whether the copy has them
    bool Press(uintptr_t base, abi::NativeHandle veh, const Pedals& p) {
        if (Deaf()) return false;
        Pedals had;
        // The driver of a copy adds some steering of its own, so only the pedals tell.
        if (on_ && ReadPedals(base, veh, had)) {
            const bool asked = std::fabs(last_.throttle) > 0.1f || last_.brake > 0.1f;
            const bool heard = std::fabs(had.throttle - last_.throttle) < 0.1f && std::fabs(had.brake - last_.brake) < 0.1f;
            if (asked) deaf_ = heard ? 0 : deaf_ + 1;
        }
        if (Deaf() || !PressPedals(base, veh, p)) { Release(base, veh); return false; }
        last_ = p;
        on_ = true;
        return true;
    }
    void Release(uintptr_t base, abi::NativeHandle veh) {
        if (!on_) return;
        on_ = false;
        PressPedals(base, veh, Pedals{});
    }

private:
    Pedals last_{};
    bool on_ = false;
    int deaf_ = 0;
};

}  // namespace scarlett::game
