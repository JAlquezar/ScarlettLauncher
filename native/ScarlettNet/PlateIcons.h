// SPDX-License-Identifier: Apache-2.0
// The plates of MapPlates.h as icons of the map of the real game, build 1.0.2.1, and how near its big map is. If a single byte is not the
// expected one nothing is done: there are no plates, and the map goes on as it was. Nothing is touched until a resource asks for the first one.
//
// The game finds an icon by its name in one list, in order, of names and cards; a card says which picture of its store it is. Its list is
// copied once with room at the end, and the game is given the copy: the code that searches in it is not touched, and what it had stays where
// it was. Ours go behind, with names greater than all of its own, so the order is kept. What was given to the game is never taken back.
#pragma once

#include "CallGuard.h"
#include "GameAbi.h"
#include "InlineHook.h"
#include "MapPlates.h"
#include "ModelKey.h"
#include "PictureStore.h"
#include "Trial.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include <intrin.h>
#include <unordered_map>

namespace scarlett::plates {

namespace game {

constexpr uintptr_t kIcons = 0x0999A9C8, kIconCount = 0x0999A9D0, kSearch = 0x01CC3750, kZoom = 0x022C7270, kMarks = 0x07BC6828;
constexpr size_t kCard = 0x70, kItsPicture = 0x08, kItsTexture = 0x40, kItsBack = 0x54, kItsFar = 0x5C;
constexpr uint32_t kLike = 0x9386A142;   // the icon of the houses of the player: ours have a card like its own

struct Icon { uint32_t name, pad; const uint8_t* card; };
static_assert(sizeof(Icon) == 16);

inline const Icon* FindIcon(const Icon* all, size_t count, uint32_t name) {
    const Icon* const end = all + count, *const it = std::lower_bound(all, end, name, [](const Icon& i, uint32_t n) { return i.name < n; });
    return it != end && it->name == name ? it : nullptr;
}
/// One for the map from near and the one that it names for the map from far: the same picture in both, and nothing behind it.
inline void Dress(uint8_t* card, const uint8_t* like, uint64_t picture, uint32_t texture, uint32_t far_) {
    const uint32_t none = 0;
    std::memcpy(card, like, kCard);
    std::memcpy(card + kItsPicture, &picture, 8);
    std::memcpy(card + kItsTexture, &texture, 4);
    std::memcpy(card + kItsBack, &none, 4);
    std::memcpy(card + kItsFar, &far_, 4);
}

/// 0 it is in, 1 the game has no icons yet, 2 they are not as they should be, 3 somebody else gave it another list, 4 no memory or no room.
struct Add {
    uintptr_t base; uint64_t picture; uint32_t texture; size_t room;
    Icon* mine;     // our copy, once there is one
    uint32_t name;  // what the game calls it
    int is;
};
inline void __fastcall PutIcon(void* at) {
    Add& q = *static_cast<Add*>(at);
    auto* const where = reinterpret_cast<Icon* volatile*>(q.base + kIcons);
    auto* const many = reinterpret_cast<volatile short*>(q.base + kIconCount);
    const auto allocate = reinterpret_cast<uint8_t*(__fastcall*)(uint64_t)>(q.base + picture::game::kAllocate);
    const size_t count = uint16_t(*many);
    Icon* const now = *where;
    q.is = 1;
    if (now == nullptr || count == 0) return;
    q.is = 3;
    if (q.mine != nullptr && q.mine != now) return;
    q.is = 2;
    const Icon* const like = FindIcon(now, count, kLike);
    if (like == nullptr || like->card == nullptr) return;
    uint32_t farLike = 0;
    std::memcpy(&farLike, like->card + kItsFar, 4);
    const Icon* const beyond = farLike != 0 ? FindIcon(now, count, farLike) : nullptr;
    const uint32_t last = now[count - 1].name;
    if (q.mine == nullptr) {
        for (size_t i = 1; i < count; ++i) if (now[i - 1].name >= now[i].name) return;
        q.is = 4;
        if (count + q.room > 0xFFFF || uint64_t(last) + q.room >= 0xFFFFFFFFull) return;
        Icon* const copy = reinterpret_cast<Icon*>(allocate((count + q.room) * sizeof(Icon)));
        if (copy == nullptr) return;
        std::memcpy(copy, now, count * sizeof(Icon));
        std::memset(copy + count, 0, q.room * sizeof(Icon));
        _InterlockedExchange64(reinterpret_cast<volatile long long*>(q.base + kIcons), static_cast<long long>(reinterpret_cast<uintptr_t>(copy)));
        q.mine = copy;
    }
    q.is = 4;
    uint8_t* const cards = allocate(2 * kCard);
    if (cards == nullptr) return;
    uint32_t after = 0;
    if (beyond != nullptr && beyond->card != nullptr) std::memcpy(&after, beyond->card + kItsFar, 4);
    Dress(cards, like->card, q.picture, q.texture, beyond != nullptr && beyond->card != nullptr ? last + 2 : 0);
    Dress(cards + kCard, beyond != nullptr && beyond->card != nullptr ? beyond->card : like->card, q.picture, q.texture, after);
    q.mine[count] = {last + 1, 0, cards};
    q.mine[count + 1] = {last + 2, 0, cards + kCard};
    // The game reads how many there are before where they are, so in this order it never sees one that is not written.
    _InterlockedExchange16(many, static_cast<short>(count + 2));
    q.name = last + 1;
    q.is = 0;
}

}  // namespace game

/// One for the process: what the game was given stays there.
class PlateIcons {
public:
    static constexpr size_t kMostIcons = 2000;  // different ones since the game was opened. Each one is 16 KB of picture
    static constexpr const char* kWait = picture::Shelf::kWait;

    static PlateIcons& The() { static PlateIcons& one = *new PlateIcons(); return one; }

    void Open(const std::wstring& directory, const std::string& version) { directory_ = directory; version_ = version; }

    /// Why there can be no plates in this game, "wait", or nothing. The first time, it begins to look at the big map.
    std::string Ready(uintptr_t base) {
        if (!broken_.empty()) return broken_;
        if (base == 0 || version_.empty()) return kWait;
        if (began_) return {};
        base_ = base;
        struct Known { uintptr_t rva; const char* bytes; size_t n; };
        static constexpr Known all[] = {
            {game::kSearch, "\x56\x0F\xB7\x15\x78\x72\xCD\x07\x48\x85\xD2\x74\x51\x4C\x8B\x05\x64\x72\xCD\x07", 20},  // how many, and then where
            {0x00EE35BC, "\xBA\x70\x00\x00\x00", 5},                                              // the size of a card
            {0x013017B8, "\x89\x51\x40\x89\xD1\xE8\x8E\x1F\x9C\x00\x48\x89\x46\x20", 14},        // a mark takes one
            {0x01517C68, "\x44\x8B\x46\x40\x48\x8B\x56\x08", 8},                                  // its picture is drawn
            {0x006233B8, "\x44\x8B\x7B\x54", 4}, {0x02A5E200, "\x45\x8B\x67\x5C", 4},             // what is behind, and the one from far away
            {picture::game::kAllocate, "\xBA\x10\x00\x00\x00\xE9", 6},
        };
        for (const Known& k : all) if (!abi::MatchesPrologue(base, k.rva, reinterpret_cast<const uint8_t*>(k.bytes), k.n)) return broken_ = "this is another build of the game";
        began_ = true;
        if (zoomTried_.Begin(directory_, L"scarlett_mapzoom.trial", version_, GetTickCount64())) Watch();
        return {};
    }

    /// @return why not, "wait", or nothing
    std::string Icon(const std::string& text, uint32_t& name) {
        if (std::string why = Ready(base_); !why.empty()) return why;
        if (const auto it = icons_.find(text); it != icons_.end()) { name = it->second; return {}; }
        if (!tried_ && !iconsTried_.Begin(directory_, L"scarlett_plates.trial", version_, GetTickCount64())) return broken_ = "the game closed twice just after the first one, so with this version there are none";
        tried_ = true;
        if (icons_.size() >= kMostIcons) return "there were already " + std::to_string(kMostIcons) + " different ones since the game was opened";
        uint64_t key = 0;
        uint32_t texture = 0;
        if (std::string why = picture::PictureStore::The().Keep("scarlett/plate/" + text, Draw(text), key, texture); !why.empty()) return why == kWait ? why : broken_ = why;
        game::Add q{base_, key, texture, kMostIcons * 2, mine_, 0, 1};
        const uint64_t args[2]{key};
        if (!calls::Run(game::kSearch, &game::PutIcon, &q, args, 1, false)) return broken_ = "the game failed while it took one";
        mine_ = q.mine;
        if (q.is == 1) return kWait;
        if (q.is != 0) return broken_ = q.is == 2 ? "the icons of the map are not as expected" : q.is == 3 ? "something else changed the icons of the map" : "the map has no room for more icons";
        icons_[text] = name = q.name;
        return {};
    }
    size_t Made() const { return icons_.size(); }

    /// The big map: as it is now, or as it was the last time that the game said how near it is, if that one is not there any more.
    View Last(uint64_t now) const {
        const uint64_t at = s_at.load(std::memory_order_acquire);
        if (at == 0) return {};
        View v{s_x.load(std::memory_order_relaxed), s_y.load(std::memory_order_relaxed), s_closer.load(std::memory_order_relaxed), s_most.load(std::memory_order_relaxed), true, now > at ? now - at : 0};
        Look(s_map.load(std::memory_order_relaxed), s_kind.load(std::memory_order_relaxed), v);
        return v;
    }
    /// Where a map of the game looks, and how near. False, and v as it was, if that is not a map. kind: what its first bytes have to be, or 0.
    static bool Look(const uint8_t* map, uint64_t kind, View& v) {
        float place[2]{}, near_ = 0, ends[2]{};
        uint64_t is = 0;
        __try {
            if (map == nullptr) return false;
            std::memcpy(&is, map, sizeof(is));
            std::memcpy(place, map + 0x300, sizeof(place));
            std::memcpy(&near_, map + 0x314, sizeof(near_));
            std::memcpy(ends, map + 0x3A0, sizeof(ends));
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        if ((kind != 0 && is != kind) || !(ends[1] > 0) || !(ends[0] > ends[1]) || !(near_ > 0) || !std::isfinite(near_ + ends[0]) || !(std::fabs(place[0]) < 30000) || !(std::fabs(place[1]) < 30000)) return false;
        v.x = place[0];
        v.y = place[1];
        v.closer = near_ / ends[1];
        v.most = ends[0] / ends[1];
        return true;
    }

    /// How many marks the game can still have, of all kinds.
    static size_t MarksLeft(uintptr_t base) {
        __try {
            const uintptr_t pool = base != 0 ? *reinterpret_cast<const uintptr_t*>(base + game::kMarks) : 0;
            if (pool == 0) return 0;
            const uint32_t room = *reinterpret_cast<const uint32_t*>(pool + 0x0C), full = *reinterpret_cast<const uint32_t*>(pool + 0x30);
            const uint32_t* const states = *reinterpret_cast<const uint32_t* const*>(pool + 0x28);
            size_t left = 0;
            for (uint32_t i = 0; states != nullptr && full != 0 && i < room && i < 0x10000; ++i) if ((~states[i] & full) != 0) ++left;
            return left;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

private:
    using ZoomFn = uintptr_t(__fastcall*)(uint8_t* map, float zoom, uint8_t, uint8_t, uint8_t);

    void Watch() {
        static constexpr uint8_t first[] = {0x56, 0x53, 0x48, 0x83, 0xEC, 0x48}, rest[] = {0xC5, 0xF8, 0x29, 0x74, 0x24, 0x30, 0x44, 0x89, 0xC3, 0xC5, 0xF8, 0x28, 0xF1, 0x48, 0x89, 0xCE};
        // Where it keeps how near it is, and the two ends of it.
        static constexpr uint8_t keeps[] = {0xC5, 0xFA, 0x11, 0xB6, 0x14, 0x03, 0x00, 0x00}, ends[] = {0xC5, 0xFA, 0x10, 0x8E, 0xA4, 0x03, 0x00, 0x00, 0xC5, 0xFA, 0x10, 0x86, 0xA0, 0x03, 0x00, 0x00};
        if (abi::MatchesPrologue(base_, game::kZoom + sizeof(first), rest, sizeof(rest)) && abi::MatchesPrologue(base_, 0x022C72E9, keeps, sizeof(keeps)) && abi::MatchesPrologue(base_, 0x022C72F4, ends, sizeof(ends)))
            s_hook.Install(reinterpret_cast<uint8_t*>(base_ + game::kZoom), first, sizeof(first), reinterpret_cast<void*>(&OnZoom), reinterpret_cast<void**>(&s_zoom));
    }
    static uintptr_t __fastcall OnZoom(uint8_t* map, float zoom, uint8_t a, uint8_t b, uint8_t c) {
        const uintptr_t done = s_zoom(map, zoom, a, b, c);
        View v;
        if (!Look(map, 0, v)) return done;
        s_x.store(v.x, std::memory_order_relaxed);
        s_y.store(v.y, std::memory_order_relaxed);
        s_closer.store(v.closer, std::memory_order_relaxed);
        s_most.store(v.most, std::memory_order_relaxed);
        s_kind.store(*reinterpret_cast<const uint64_t*>(map), std::memory_order_relaxed);
        s_map.store(map, std::memory_order_relaxed);
        s_at.store(GetTickCount64(), std::memory_order_release);
        return done;
    }

    static inline hook::InlineHook s_hook;
    static inline ZoomFn s_zoom = nullptr;
    static inline std::atomic<float> s_x{0}, s_y{0}, s_closer{1}, s_most{0};
    static inline std::atomic<uint64_t> s_at{0}, s_kind{0};
    static inline std::atomic<const uint8_t*> s_map{nullptr};

    std::wstring directory_;
    std::string version_, broken_;
    Tried zoomTried_, iconsTried_;  // each one is a different thing that could close the game
    uintptr_t base_ = 0;
    bool began_ = false, tried_ = false;
    game::Icon* mine_ = nullptr;
    std::unordered_map<std::string, uint32_t> icons_;
};

}  // namespace scarlett::plates
