// SPDX-License-Identifier: Apache-2.0
// Whose a vehicle is: its fuel, what its plate says, who it opens for, and that the police does not look for it.
#pragma once

#include "CarLights.h"

#include <array>
#include <cmath>
#include <cstring>
#include <string>

namespace scarlett::game {

constexpr int kPlate = 8;
using Plate = std::array<char, kPlate>;  // all zeros when it is not known
constexpr int32_t kDoorsOpen = 1, kDoorsShut = 2;
constexpr uint8_t kNoFuel = 255;         // a vehicle without tank, or not known

inline bool Written(const Plate& p) { return p[0] != 0; }

/// Eight places as the game shows them. The badge of the state covers the two in the middle, and when the last one is empty the game
/// writes another plate. So two short groups go one on each side, and everything else ends at the right. All zeros when it cannot be a plate.
inline Plate PlateFrom(const std::string& text) {
    Plate none{}, out{};
    std::string t;
    for (const char c : text) {
        const char up = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        if (up != ' ' && !(up >= 'A' && up <= 'Z') && !(up >= '0' && up <= '9')) return none;
        t += up;
    }
    while (!t.empty() && t.back() == ' ') t.pop_back();
    while (!t.empty() && t.front() == ' ') t.erase(0, 1);
    if (t.empty() || t.size() > kPlate) return none;
    const size_t cut = t.find(' '), after = cut == std::string::npos ? cut : t.find_first_not_of(' ', cut);
    if (cut != std::string::npos && cut <= 3 && t.size() - after <= 3 && t.find(' ', after) == std::string::npos)
        t = t.substr(0, cut) + std::string(kPlate - cut - (t.size() - after), ' ') + t.substr(after);
    out.fill(' ');
    std::copy(t.begin(), t.end(), out.begin() + static_cast<std::ptrdiff_t>(kPlate - t.size()));
    return out;
}
inline std::string TextOf(const Plate& p) {
    std::string t(p.begin(), p.end());
    t.resize(std::strlen(t.c_str()));
    const size_t from = t.find_first_not_of(' ');
    return from == std::string::npos ? std::string() : t.substr(from);
}

#ifdef SCARLETT_FAKE_GAME

inline Plate ReadPlate(uintptr_t base, abi::NativeHandle veh) { const abi::Ent* e = abi::E(base, veh); return e != nullptr && e->vehicle ? e->plate : Plate{}; }
inline bool WritePlate(uintptr_t base, abi::NativeHandle veh, const Plate& p) {
    abi::Ent* e = abi::E(base, veh);
    if (e == nullptr || !e->vehicle || !Written(p)) return false;
    e->plate = p;
    ++e->plates;
    return true;
}

#else

namespace detail {
constexpr uintptr_t kVehicleLook = 0x04EC8C40, kPlateOf = 0x0037D880, kPlateSet = 0x038A34C0, kPlateDraw = 0x03D3B2B0, kPlateText = 0x012941F0, kVehicleParts = 0x04E681D0;

inline Part& Plates() { static Part p; return p; }
inline bool CheckPlates(uintptr_t base) {
    static constexpr uint8_t look[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00};
    static constexpr uint8_t of[] = {0x48, 0x83, 0xE1, 0xF0, 0x48, 0x8B, 0x41, 0x28, 0x48, 0x85, 0xC0, 0x74, 0x12, 0x8B, 0x88, 0x54, 0x08, 0x00, 0x00};
    static constexpr uint8_t set[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xB9, 0x88, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x84};
    static constexpr uint8_t draw[] = {0x48, 0x83, 0xE1, 0xF0, 0x48, 0x8B, 0x41, 0x28, 0x48, 0x85, 0xC0, 0x74, 0x15, 0x49, 0x89, 0xD0, 0x8B, 0x88, 0x54, 0x08};
    static constexpr uint8_t text[] = {0x48, 0x8B, 0x81, 0x88, 0x00, 0x00, 0x00, 0x48, 0x8D, 0x91, 0x80, 0x00, 0x00, 0x00, 0x48, 0x89, 0xC1, 0xE9};
    static constexpr uint8_t parts[] = {0xB8, 0x11, 0x05, 0x00, 0x00, 0x48, 0x8D, 0x15, 0xD4, 0x71, 0xD5, 0x05, 0xC4, 0xE2, 0x78, 0xF7, 0xC1};
    return CheckMarks(base) && abi::MatchesPrologue(base, kVehicleLook, look, sizeof(look)) && abi::MatchesPrologue(base, kPlateOf, of, sizeof(of)) &&
           abi::MatchesPrologue(base, kPlateSet, set, sizeof(set)) && abi::MatchesPrologue(base, kPlateDraw, draw, sizeof(draw)) &&
           abi::MatchesPrologue(base, kPlateText, text, sizeof(text)) && abi::MatchesPrologue(base, kVehicleParts, parts, sizeof(parts));
}

struct PlateAsk {
    uintptr_t base = 0;
    alignas(16) abi::NativeHandle veh{};
    bool write = false, done = false;
    char text[kPlate + 1]{};
};

/// The same steps that the game takes when it gives a vehicle a new plate.
inline void AnswerPlate(void* at) {
    PlateAsk& q = *static_cast<PlateAsk*>(at);
    void* gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexLock)(gate);
    const uintptr_t v = reinterpret_cast<uintptr_t(__fastcall*)(const abi::NativeHandle*)>(q.base + kVehicleObject)(&q.veh);
    const uint32_t id = v != 0 ? *reinterpret_cast<const uint32_t*>(v + 0x9C) : 0;
    const uintptr_t look = v != 0 ? reinterpret_cast<uintptr_t(__fastcall*)(uint32_t)>(q.base + kVehicleLook)(id) : 0;
    const uintptr_t owner = look != 0 ? *reinterpret_cast<const uintptr_t*>(look + 8) : 0;
    const uintptr_t plate = owner != 0 ? reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(q.base + kPlateOf)(owner) : 0;
    // Without letters it has no plate: a bicycle, a boat.
    if (plate != 0 && *reinterpret_cast<const uintptr_t*>(plate + 0x88) != 0) {
        if (q.write) {
            reinterpret_cast<void(__fastcall*)(uintptr_t, const char*, int32_t, int32_t)>(q.base + kPlateSet)(plate, q.text, 0, kPlate);
            reinterpret_cast<void(__fastcall*)(uintptr_t, uintptr_t)>(q.base + kPlateDraw)(owner, plate);
            const uintptr_t parts = reinterpret_cast<uintptr_t(__fastcall*)(uint32_t)>(q.base + kVehicleParts)(id);
            if (parts != 0) {
                std::memcpy(reinterpret_cast<void*>(parts + 0x508), q.text, kPlate);
                *reinterpret_cast<uint8_t*>(parts + 0x510) |= 1;
            }
            q.done = true;
        } else if (const char* now = reinterpret_cast<const char*(__fastcall*)(uintptr_t)>(q.base + kPlateText)(plate)) {
            std::memcpy(q.text, now, kPlate);
            q.done = true;
        }
    }
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}
}  // namespace detail

/// What the game shows now. All zeros when it has no plate.
inline Plate ReadPlate(uintptr_t base, abi::NativeHandle veh) {
    Plate out{};
    if (!veh.IsValid() || !detail::Good(detail::Plates(), &detail::CheckPlates, base)) return out;
    detail::PlateAsk q;
    q.base = base; q.veh = veh;
    const uint64_t args[2] = {veh.lo, veh.hi};
    if (!calls::Run(detail::kPlateText, &detail::AnswerPlate, &q, args, 2, true) || !q.done) return out;
    for (const char c : q.text) if (c != 0 && c != ' ' && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9')) return out;
    std::memcpy(out.data(), q.text, kPlate);
    return out;
}
inline bool WritePlate(uintptr_t base, abi::NativeHandle veh, const Plate& p) {
    if (!veh.IsValid() || !Written(p) || !detail::Good(detail::Plates(), &detail::CheckPlates, base)) return false;
    detail::PlateAsk q;
    q.base = base; q.veh = veh; q.write = true;
    std::memcpy(q.text, p.data(), kPlate);
    const uint64_t args[2] = {veh.lo, veh.hi};
    return calls::Run(detail::kPlateSet, &detail::AnswerPlate, &q, args, 2, true) && q.done;
}

#endif

/// How full it is, from 0 to 1, as its needle says. Below zero when it has no tank.
inline float Fuel(uintptr_t base, abi::NativeHandle veh) {
    float most[4]{}, now[4]{};
    GetVehicleTank(base, veh, most, now);
    return std::isfinite(most[0]) && std::isfinite(now[0]) && most[0] > 0 ? (std::min)(1.0f, (std::max)(0.0f, now[0] / most[0])) : -1.0f;
}
inline void SetFuel(uintptr_t base, abi::NativeHandle veh, float share) { if (std::isfinite(share)) SetVehicleTank(base, veh, (std::min)(1.0f, (std::max)(0.0f, share))); }

/// Somebody inside of a vehicle that is shut under them could not get out as always, and its doors would open for anybody.
inline bool Empty(uintptr_t base, abi::NativeHandle veh) {
    for (int32_t s = -1; s <= 6; ++s) if (abi::GetPedInVehicleSeat(base, veh, s).IsValid()) return false;
    return true;
}
/// @returns whether its doors are already so: with somebody inside they wait
inline bool LockDoors(uintptr_t base, abi::NativeHandle veh, int32_t how) {
    const int32_t now = GetVehicleDoorLockStatus(base, veh);
    if (now == how || (now <= kDoorsOpen && how <= kDoorsOpen)) return true;
    if (how > kDoorsOpen && !Empty(base, veh)) return false;
    SetVehicleDoorsLocked(base, veh, (std::max)(how, kDoorsOpen));
    return true;
}
/// Without its key the engine does not start, as the cars that this game has locked.
inline void AskForKey(uintptr_t base, abi::NativeHandle veh, bool on) {
    if (IsVehicleKeyLocked(base, veh) == on) return;
    SetVehicleNeedsKeys(base, veh, on);
    if (!on) SetVehicleNeverUnlocks(base, veh, false);
}

/// A vehicle that the server gave is of whoever drives it. The game takes it for a stolen one, or asks for its key, when it sees somebody get in.
class GivenCar {
public:
    static constexpr uint64_t kNewMs = 5000;

    void Look(uintptr_t base, uint64_t now, abi::NativeHandle veh) {
        if (veh_ != veh) {
            veh_ = veh;
            sinceMs_ = now;
            SetVehicleHasBeenOwnedByPlayer(base, veh, true);
        }
        if (IsVehicleStolen(base, veh)) SetVehicleIsStolen(base, veh, false);
        if (now - sinceMs_ < kNewMs) AskForKey(base, veh, false);
    }

private:
    abi::NativeHandle veh_{};
    uint64_t sinceMs_ = 0;
};

}  // namespace scarlett::game
