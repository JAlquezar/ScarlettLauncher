// SPDX-License-Identifier: Apache-2.0
// The parts of the map that the game has and does not always show. It keeps them in one table, by a key of 64 bits that is made from the name
// like the one of a model. Asking for one that is not there makes an empty one, so the table is read before.
#pragma once

#include "CallGuard.h"
#include "GameAbi.h"

#include <atomic>
#include <cstdint>

namespace scarlett::mapparts {

namespace detail {

inline constexpr uintptr_t kTable = 0x09DF7928, kLook = 0x023D7402;  // how many groups, and 8 bytes later where they are
inline constexpr size_t kGroup = 0x210, kEach = 0x20;                // 16 marks of one byte, and the 16 that they speak of
inline constexpr uint8_t kFree = 0x80;

struct Ask { uintptr_t base = 0; uint64_t key = 0; bool there = false; };

inline bool Ready(uintptr_t base) {
    static std::atomic<int> s_ready{0};
    const int known = s_ready.load(std::memory_order_acquire);
    if (known != 0) return known > 0;
    static constexpr uint8_t kCode[] = {0x44, 0x8B, 0x0D, 0x1F, 0x05, 0xA2, 0x07, 0xB0, 0x03, 0x45, 0x85, 0xC9};
    const bool ok = abi::MatchesPrologue(base, kLook, kCode, sizeof(kCode));
    s_ready.store(ok ? 1 : -1, std::memory_order_release);
    return ok;
}

/// Runs guarded, and with the lock of the functions of the game: nobody else changes the table then.
inline void __fastcall Look(void* p) {
    Ask& q = *static_cast<Ask*>(p);
    using LockFn = void(__fastcall*)(void*);
    void* const gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<LockFn>(q.base + abi::kRvaScriptMutexLock)(gate);
    const uint32_t groups = *reinterpret_cast<const uint32_t*>(q.base + kTable);
    const uint8_t* const data = *reinterpret_cast<const uint8_t* const*>(q.base + kTable + 8);
    if (groups != 0 && (groups & (groups - 1)) == 0 && data != nullptr) {
        const uint8_t mark = uint8_t(q.key & 0x7F);
        uint32_t at = uint32_t(q.key) >> 7;
        for (uint32_t looked = 0; looked < groups && !q.there; ++looked, ++at) {
            const uint8_t* const group = data + size_t(at & (groups - 1)) * kGroup;
            bool room = false;
            for (int i = 0; i < 16; ++i) {
                room |= group[i] == kFree;
                const uint8_t* const one = group + 16 + size_t(i) * kEach;
                // One without pieces is a name that somebody asked for and this game does not have.
                if (group[i] == mark && *reinterpret_cast<const uint64_t*>(one) == q.key && *reinterpret_cast<const uint32_t*>(one + 0x0C) != 0) q.there = true;
            }
            if (room) break;
        }
    }
    reinterpret_cast<LockFn>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}

}  // namespace detail

/// Only from the thread of the game.
inline bool Has(uintptr_t base, uint64_t key) {
    if (base == 0 || key == 0 || !detail::Ready(base)) return false;
    detail::Ask q{base, key};
    return calls::Run(detail::kLook, &detail::Look, &q, &key, 1, false) && q.there;
}

}  // namespace scarlett::mapparts
