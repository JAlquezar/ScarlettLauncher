// SPDX-License-Identifier: Apache-2.0
// Whether something with one of some models stands near a place, also when it is a piece of the map: the functions of the game that look for an
// object do not find those. It is the search with which the game hides a model of the map, asked in the same way and with another answer.
#pragma once

#include "CallGuard.h"
#include "GameAbi.h"

#include <atomic>
#include <cstdint>

namespace scarlett::mapthings {

inline constexpr size_t kMostModels = 16;  // as kMostMapModels of ScriptWorldPlaces.h
inline constexpr float kFarthest = 50;

namespace detail {

inline constexpr uintptr_t kSearch = 0x00637630, kSearchBody = 0x00637640, kHide = 0x02761C20, kHideSees = 0x02761CF0, kKinds = 0x0AAD4060;
inline constexpr uint32_t kPerson = 3;  // the game leaves them out too

struct alignas(16) Shape {
    float least[4], most[4], ball[4];
    uint64_t rest[6];
};
static_assert(sizeof(Shape) == 0x60, "as the game makes it");

struct Ask {
    uintptr_t base = 0;
    Shape shape{};
    const uint64_t* models = nullptr;
    size_t count = 0;
    int found = -1;
};

inline bool Ready(uintptr_t base) {
    static std::atomic<int> s_ready{0};
    const int known = s_ready.load(std::memory_order_acquire);
    if (known != 0) return known > 0;
    static constexpr uint8_t kGoes[] = {0xE9, 0x0B, 0x00, 0x00, 0x00};
    static constexpr uint8_t kBody[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x8B, 0xBC, 0x24, 0xA8, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x84, 0x24, 0x90, 0x00, 0x00, 0x00};
    static constexpr uint8_t kAsks[] = {0x48, 0x81, 0xEC, 0xD8, 0x00, 0x00, 0x00, 0x4C, 0x89, 0xC0, 0x4C, 0x8D, 0x44, 0x24, 0x50, 0x41, 0xB9, 0x12, 0x10, 0x00, 0x00};
    static constexpr uint8_t kSees[] = {0x48, 0x85, 0xC9, 0x0F, 0x94, 0xC0, 0x48, 0x85, 0xD2, 0x41, 0x0F, 0x94, 0xC0, 0x41, 0x08, 0xC0, 0x0F, 0x85, 0xB7, 0x00, 0x00, 0x00, 0xB8, 0x01, 0x05, 0x00, 0x00,
        0xC4, 0xE2, 0x78, 0xF7, 0x81, 0xB4, 0x00, 0x00, 0x00, 0x83, 0xF8, 0x03, 0x0F, 0x84, 0xA0, 0x00, 0x00, 0x00, 0x4C, 0x8B, 0x41, 0x20, 0x4D, 0x8B, 0x40, 0x60};
    const bool ok = abi::MatchesPrologue(base, kSearch, kGoes, sizeof(kGoes)) && abi::MatchesPrologue(base, kSearchBody, kBody, sizeof(kBody)) &&
                    abi::MatchesPrologue(base, kHide, kAsks, sizeof(kAsks)) && abi::MatchesPrologue(base, kHideSees, kSees, sizeof(kSees));
    s_ready.store(ok ? 1 : -1, std::memory_order_release);
    return ok;
}

/// The game calls it with each thing that touches the ball. One goes on with the search.
inline uint8_t __fastcall Sees(const uint8_t* thing, Ask* q) {
    if (thing == nullptr || q == nullptr || q->found == 0) return 1;
    if (((*reinterpret_cast<const uint32_t*>(thing + 0xB4) >> 1) & 31) == kPerson) return 1;
    const uint8_t* const is = *reinterpret_cast<const uint8_t* const*>(thing + 0x20);
    if (is == nullptr) return 1;
    const uint64_t model = *reinterpret_cast<const uint64_t*>(is + 0x60);
    for (size_t i = 0; i < q->count; ++i) if (q->models[i] == model && (q->found < 0 || int(i) < q->found)) q->found = int(i);
    return 1;
}

/// Runs guarded, and with the lock of the functions of the game, as the one that it copies.
inline void __fastcall Look(void* p) {
    Ask& q = *static_cast<Ask*>(p);
    using LockFn = void(__fastcall*)(void*);
    using SearchFn = void(__fastcall*)(Shape*, uint8_t(__fastcall*)(const uint8_t*, Ask*), Ask*, uint32_t, const void*, uint32_t, uint32_t, uint32_t, uint32_t);
    void* const gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<LockFn>(q.base + abi::kRvaScriptMutexLock)(gate);
    reinterpret_cast<SearchFn>(q.base + kSearch)(&q.shape, &Sees, &q, 0x1012, reinterpret_cast<const void*>(q.base + kKinds), 3, 3, 2, 0x20);
    reinterpret_cast<LockFn>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}

}  // namespace detail

/// Only from the thread of the game. What counts is that the thing touches the ball, not where its middle is.
/// @return which of the models, the first one of the list that is there, or -1
inline int Near(uintptr_t base, const float at[3], float reach, const uint64_t* models, size_t count) {
    if (base == 0 || count == 0 || count > kMostModels || !(reach >= 0.1f && reach <= kFarthest) || !detail::Ready(base)) return -1;
    detail::Ask q;
    q.base = base;
    q.models = models;
    q.count = count;
    for (int i = 0; i < 3; ++i) { q.shape.least[i] = at[i] - reach; q.shape.most[i] = at[i] + reach; q.shape.ball[i] = at[i]; }
    q.shape.ball[3] = reach;
    q.shape.rest[5] = 0x100000000ull;
    const uint64_t args[1] = {models[0]};
    return calls::Run(detail::kSearch, &detail::Look, &q, args, 1, false) ? q.found : -1;
}

}  // namespace scarlett::mapthings
