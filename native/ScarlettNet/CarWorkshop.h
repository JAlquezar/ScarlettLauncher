// SPDX-License-Identifier: Apache-2.0
// What the kit of a vehicle has: the places where something can be changed and the parts that fit in each one. The game gives both only
// through lists of its own scripts, so the two functions behind are called here with a list of this plugin. They only read.
// Putting, taking off and asking for one part are ordinary functions of the game (tools/natives/natives.txt).
#pragma once

#include "CallGuard.h"
#include "GameAbi.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace scarlett::workshop {

namespace detail {

inline constexpr uintptr_t kPlacesOf = 0x03816DB0, kPartsOf = 0x03817190, kCatalogue = 0x0AB83EB8, kCatalogueData = 0x0AB83EC0;
inline constexpr uint32_t kRoom = 65536;  // more than all the parts of the game: the list is never full, so the game never makes it bigger

struct List { uint32_t room = kRoom, count = 0; uint32_t* data = nullptr; };

struct Ask {
    uintptr_t base = 0, which = 0;
    abi::NativeHandle vehicle{};
    uint32_t place = 0;
    List list;
};

inline uint32_t* Room() { static uint32_t room[kRoom]; return room; }

inline bool Ready(uintptr_t base) {
    static std::atomic<int> s_ready{0};
    const int known = s_ready.load(std::memory_order_acquire);
    if (known != 0) return known > 0;
    static constexpr uint8_t kPlacesSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38};
    static constexpr uint8_t kPartsSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x48};
    const bool ok = abi::VerifyVehCustomPrologues(base) && abi::MatchesPrologue(base, kPlacesOf, kPlacesSig, sizeof(kPlacesSig))
        && abi::MatchesPrologue(base, kPartsOf, kPartsSig, sizeof(kPartsSig));
    s_ready.store(ok ? 1 : -1, std::memory_order_release);
    return ok;
}

/// Runs guarded: nothing here has anything to clean.
inline void __fastcall Call(void* p) {
    Ask& q = *static_cast<Ask*>(p);
    using LockFn = void(__fastcall*)(void*);
    void* const gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<LockFn>(q.base + abi::kRvaScriptMutexLock)(gate);
    alignas(16) abi::NativeHandle handle = q.vehicle;
    const uintptr_t vehicle = reinterpret_cast<uintptr_t(__fastcall*)(const abi::NativeHandle*)>(q.base + abi::kRvaVehicleResolve)(&handle);
    const uint32_t id = vehicle >= 0x10000 ? *reinterpret_cast<const uint32_t*>(vehicle + 0x9C) : 0;
    if (id != 0) {
        if (q.which == kPlacesOf) reinterpret_cast<void(__fastcall*)(uint32_t, List*)>(q.base + q.which)(id, &q.list);
        else reinterpret_cast<void(__fastcall*)(uint32_t, uint32_t, List*)>(q.base + q.which)(id, q.place, &q.list);
    }
    reinterpret_cast<LockFn>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}

/// The catalogue of all the parts: in order of their hash, each one with the place where it goes.
inline uint32_t Walk(uintptr_t base, uint32_t place, uint32_t* out) noexcept {
    uint32_t n = 0;
    __try {
        const uintptr_t head = *reinterpret_cast<const uintptr_t*>(base + kCatalogue), data = *reinterpret_cast<const uintptr_t*>(base + kCatalogueData);
        if (head < 0x10000 || data < 0x10000) return 0;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(head + 0x14);
        const uint32_t* const offsets = *reinterpret_cast<const uint32_t* const*>(head + 0x18);
        if (offsets == nullptr || count > kRoom) return 0;
        for (uint32_t i = 0; i < count; ++i) {
            if (offsets[i] == 0) continue;
            const uintptr_t entry = data + offsets[i], about = *reinterpret_cast<const uintptr_t*>(entry + 0x10);
            if (*reinterpret_cast<const uint8_t*>(entry + 0x19) != 1 || about < 0x10000) continue;
            if (*reinterpret_cast<const uint32_t*>(about + 0x0C) == place) out[n++] = *reinterpret_cast<const uint32_t*>(entry + 0x20);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return n;
}

inline std::vector<uint32_t> Run(uintptr_t base, uintptr_t which, abi::NativeHandle vehicle, uint32_t place) {
    if (base == 0 || !vehicle.IsValid() || !Ready(base) || !abi::DoesEntityExist(base, vehicle)) return {};
    Ask q;
    q.base = base; q.which = which; q.vehicle = vehicle; q.place = place;
    q.list.data = Room();
    const uint64_t args[3] = {vehicle.lo, vehicle.hi, place};
    if (!calls::Run(which, &Call, &q, args, 3, false) || q.list.data != Room() || q.list.count > kRoom) return {};
    return std::vector<uint32_t>(q.list.data, q.list.data + q.list.count);
}

}  // namespace detail

// Only from the thread of the game: they share one list.

inline std::vector<uint32_t> Places(uintptr_t base, abi::NativeHandle vehicle) { return detail::Run(base, detail::kPlacesOf, vehicle, 0); }
inline std::vector<uint32_t> Parts(uintptr_t base, abi::NativeHandle vehicle, uint32_t place) { return detail::Run(base, detail::kPartsOf, vehicle, place); }
/// The parts of any vehicle that go in that place.
inline std::vector<uint32_t> AllParts(uintptr_t base, uint32_t place) {
    if (base == 0 || !detail::Ready(base)) return {};
    const uint32_t n = detail::Walk(base, place, detail::Room());
    return std::vector<uint32_t>(detail::Room(), detail::Room() + n);
}

}  // namespace scarlett::workshop
