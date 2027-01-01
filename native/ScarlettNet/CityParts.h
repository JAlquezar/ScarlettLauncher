// SPDX-License-Identifier: Apache-2.0
// The pieces of the city, as the game keeps them: which ones touch a sphere and how big they are, and whether one of its parts that come
// and go is in sight. Build 1.0.2.1. Every function is looked at before its first call, and in another build nothing is asked.
#pragma once

#include "CityKeeper.h"
#include "GameAbi.h"
#include "GameCalls.h"

#include <intrin.h>

#include <cmath>
#include <cstring>

namespace scarlett::city {

struct Piece {
    uint64_t model = 0;
    uint32_t kind = 0;          // 12 is a piece of the map itself, and 5 a thing
    float low[4]{}, high[4]{};  // the box that it fills
};
inline constexpr int kMostPieces = 128;
inline constexpr uint32_t kCar = 3, kPerson = 4;

namespace detail {

constexpr uintptr_t kFind = 0x00637630, kFindBody = 0x00637640, kBox = 0x04F412B0, kHideEach = 0x02761CE0, kHideReads = 0x02761D06, kTree = 0x0AAD4060;
constexpr uintptr_t kPartLook = 0x023D7400, kPartCount = 0x09DF7928;
constexpr size_t kRow = 0x210, kEntry = 0x20;

/// The functions of the game, where they were when they were read. kHideReads is how the game itself reads the kind and the model of a piece.
inline bool FindIsThere(uintptr_t base) {
    static const bool there = [base] {
        static constexpr uint8_t find[] = {0xE9, 0x0B, 0x00, 0x00, 0x00, 0xCC}, body[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x8B, 0xBC, 0x24, 0xA8};
        static constexpr uint8_t box[] = {0x48, 0x83, 0xEC, 0x48, 0xC5, 0x78, 0x29, 0x4C, 0x24, 0x30, 0xC5, 0x78, 0x29, 0x44, 0x24, 0x20};
        static constexpr uint8_t each[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x85, 0xC9};
        static constexpr uint8_t reads[] = {0xB8, 0x01, 0x05, 0x00, 0x00, 0xC4, 0xE2, 0x78, 0xF7, 0x81, 0xB4, 0x00, 0x00, 0x00, 0x83, 0xF8, 0x03, 0x0F, 0x84,
                                            0xA0, 0x00, 0x00, 0x00, 0x4C, 0x8B, 0x41, 0x20, 0x4D, 0x8B, 0x40, 0x60};
        return base != 0 && abi::MatchesPrologue(base, kFind, find, sizeof(find)) && abi::MatchesPrologue(base, kFindBody, body, sizeof(body)) &&
               abi::MatchesPrologue(base, kBox, box, sizeof(box)) && abi::MatchesPrologue(base, kHideEach, each, sizeof(each)) &&
               abi::MatchesPrologue(base, kHideReads, reads, sizeof(reads));
    }();
    return there;
}
inline bool PartsAreThere(uintptr_t base) {
    static const bool there = [base] {
        static constexpr uint8_t look[] = {0x56, 0x57, 0x44, 0x8B, 0x0D, 0x1F, 0x05, 0xA2, 0x07, 0xB0, 0x03, 0x45, 0x85, 0xC9};
        return base != 0 && abi::MatchesPrologue(base, kPartLook, look, sizeof(look));
    }();
    return there;
}

#pragma warning(push)
#pragma warning(disable : 4324)  // the game reads it sixteen bytes at a time
struct alignas(16) Around { float low[4], high[4], ball[4]; uint64_t rest[8]; };
struct Seen { uintptr_t base; Piece* out; int most, count; };

/// Called by the game for each piece that touches the sphere. What is read of it is copied here, while the lock of the game holds it.
inline uint8_t __fastcall See(uintptr_t piece, Seen* seen) {
    if (piece == 0 || seen == nullptr || seen->count >= seen->most) return 1;
    uint32_t bits = 0;
    uintptr_t about = 0;
    std::memcpy(&bits, reinterpret_cast<const void*>(piece + 0xB4), 4);
    std::memcpy(&about, reinterpret_cast<const void*>(piece + 0x20), 8);
    if (about == 0) return 1;
    Piece& p = seen->out[seen->count];
    p.kind = bits >> 1 & 31;
    std::memcpy(&p.model, reinterpret_cast<const void*>(about + 0x60), 8);
    alignas(16) float box[8]{};
    reinterpret_cast<void(__fastcall*)(uintptr_t, float*)>(seen->base + kBox)(piece, box);
    std::memcpy(p.low, box, sizeof(p.low));
    std::memcpy(p.high, box + 4, sizeof(p.high));
    ++seen->count;
    return 1;
}

struct Asked { uintptr_t base; Around around; Seen seen; };
#pragma warning(pop)
inline void __fastcall Look(void* at) {
    Asked& q = *static_cast<Asked*>(at);
    void* gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexLock)(gate);
    using Find = uintptr_t(__fastcall*)(Around*, uint8_t(__fastcall*)(uintptr_t, Seen*), Seen*, uint32_t, uintptr_t, uint32_t, uint32_t, uint32_t, uint32_t);
    reinterpret_cast<Find>(q.base + kFind)(&q.around, &See, &q.seen, 0x1012, q.base + kTree, 3, 3, 2, 0x20);
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}

/// The place of a name in a table of the game: rows of sixteen with one byte of the name for each, and the next row if it is not in this one.
/// 3 is out of sight, and -1 that there is no such name or that nothing of the map goes with it.
inline int StateIn(const uint8_t* table, uint32_t rows, uint64_t key) {
    if (table == nullptr || rows == 0 || (rows & (rows - 1)) != 0 || rows > 1u << 16) return -1;
    const uint8_t tag = uint8_t(key) & 0x7F;
    for (uint32_t n = 0, at = uint32_t(key) >> 7; n < rows; ++n, ++at) {
        const uint8_t* const row = table + size_t(at & (rows - 1)) * kRow;
        bool ends = false;
        for (size_t i = 0; i < 16; ++i) {
            ends = ends || row[i] == 0x80;
            if (row[i] != tag) continue;
            const uint8_t* const e = row + 16 + i * kEntry;
            uint64_t name = 0;
            uint32_t pieces = 0;
            std::memcpy(&name, e, 8);
            std::memcpy(&pieces, e + 12, 4);
            if (name == key) return pieces != 0 ? e[0x18] : -1;
        }
        if (ends) return -1;
    }
    return -1;
}
inline int ReadState(uintptr_t base, uint64_t key) noexcept {
    __try {
        return StateIn(*reinterpret_cast<const uint8_t* const*>(base + kPartCount + 8), *reinterpret_cast<const uint32_t*>(base + kPartCount), key);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

}  // namespace detail

/// The pieces that touch a sphere. -1: this build is another one, or the game failed.
inline int Find(uintptr_t base, float x, float y, float z, float radius, Piece (&out)[kMostPieces]) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !(radius > 0 && radius <= 50) || !detail::FindIsThere(base)) return -1;
    detail::Asked q{};
    q.base = base;
    q.around = {{x - radius, y - radius, z - radius, 0}, {x + radius, y + radius, z + radius, 0}, {x, y, z, radius}, {0, 0, 0, 0, 0, 0, 0, 0x100000000ull}};
    q.seen = {base, out, kMostPieces, 0};
    const uint64_t args[3]{};
    return calls::Run(detail::kFind, &detail::Look, &q, args, 3, false) ? q.seen.count : -1;
}

/// The smallest piece that holds the point: what somebody looks at is in front of a wall, and the wall is in a street. Cars and people are not of the city.
inline const Piece* Smallest(const Piece* all, int count, float x, float y, float z) {
    const Piece* best = nullptr;
    float least = 0;
    for (int i = 0; i < count; ++i) {
        const Piece& p = all[i];
        if (p.kind == kCar || p.kind == kPerson || p.model == 0) continue;
        float size = 1;
        bool holds = true;
        const float at[3] = {x, y, z};
        for (int k = 0; k < 3; ++k) {
            holds = holds && std::isfinite(p.low[k]) && std::isfinite(p.high[k]) && at[k] >= p.low[k] - 0.3f && at[k] <= p.high[k] + 0.3f;
            size *= (std::max)(p.high[k] - p.low[k], 0.05f);
        }
        if (holds && (best == nullptr || size < least)) { best = &p; least = size; }
    }
    return best;
}

/// The piece that is in the middle of the view. False when there is none so near, or the game does not say.
inline bool InFront(uintptr_t base, const abi::NativeHandle& me, float metres, places::Ahead& out) {
    const abi::Vec3 from = abi::GetGameplayCamCoord(base), turn = abi::GetGameplayCamRot(base);
    const float up = turn.x, side = turn.z;  // radians, as the game gives them
    const abi::Vec3 to{from.x - std::sin(side) * std::cos(up) * metres, from.y + std::cos(side) * std::cos(up) * metres, from.z + std::sin(up) * metres};
    abi::Vec3 at{};
    abi::NativeHandle what{};
    if (abi::FirstInTheWay(base, from, to, me, at, what) != 1) return false;
    static Piece all[kMostPieces];  // only the thread of the game comes here, and it is too much for its stack
    const int count = Find(base, at.x, at.y, at.z, 0.15f, all);
    const Piece* const p = Smallest(all, count, at.x, at.y, at.z);
    if (p == nullptr) return false;
    out.model = p->model;
    out.kind = p->kind;
    out.middle = {(p->low[0] + p->high[0]) / 2, (p->low[1] + p->high[1]) / 2, (p->low[2] + p->high[2]) / 2};
    out.size = {p->high[0] - p->low[0], p->high[1] - p->low[1], p->high[2] - p->low[2]};
    for (out.screens = 0; out.screens < 4 && game::RenderTargetHashOfModel(base, out.model, out.screens) != 0;) ++out.screens;
    out.metres = std::sqrt((at.x - from.x) * (at.x - from.x) + (at.y - from.y) * (at.y - from.y) + (at.z - from.z) * (at.z - from.z));
    return true;
}

inline places::PartIs StateOf(uintptr_t base, uint64_t key) {
    const int is = detail::PartsAreThere(base) ? detail::ReadState(base, key) : -1;
    return is < 0 ? places::PartIs::Unknown : is == 3 ? places::PartIs::Hidden : places::PartIs::Shown;
}

inline bool HidePiece(uintptr_t base, const places::Hide& h, bool hide) {
    const abi::Vec3 at{h.at.x, h.at.y, h.at.z};
    const game::Fn fn = hide ? game::Fn::CreateModelHideExcludingScriptObjects : game::Fn::RemoveModelHide;
    if (hide) game::CreateModelHideExcludingScriptObjects(base, at, h.radius, h.model); else game::RemoveModelHide(base, at, h.radius, h.model);
    return game::StateOf(fn).load(std::memory_order_relaxed) == 1;
}
inline void ShowPart(uintptr_t base, uint64_t key, bool show) { if (show) game::RequestIplHash(base, key); else game::RemoveIplHash(base, key); }

}  // namespace scarlett::city
