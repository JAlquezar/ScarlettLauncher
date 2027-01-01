// SPDX-License-Identifier: Apache-2.0
// Puts the drawings of the resources in the real game, build 1.0.2.1: as pictures of its own store, that its phone can draw, and in the place
// of icons of its map that it does not use. If a single byte is not the expected one nothing is done, and the phone and the map go on as they
// were. Nothing is touched until a resource asks for its first drawing.
//
// For the phone, a picture in the store is not enough: what draws the phone asks three functions about each one (to draw it, whether it is
// ready, and how big it is), and they only look at the pictures of the files of the game. Ours go in front of those three, and answer for ours.
#pragma once

#include "CallGuard.h"
#include "GameAbi.h"
#include "InlineHook.h"
#include "ModelKey.h"
#include "PictureShelf.h"
#include "Trial.h"

#include <atomic>
#include <intrin.h>

namespace scarlett::picture {

namespace game {

constexpr uintptr_t kStore = 0x0AB42E88, kStoreTable = 0x061CF7C0;
constexpr uintptr_t kMakeTexture = 0x0034BEB0, kAllocate = 0x04F97130, kMakeBook = 0x01D5A370, kAdd = 0x05C061F0, kRegister = 0x01D5A3E0, kExists = 0x01D5A310;
constexpr uintptr_t kDraw = 0x04037A10, kReady = 0x013B8A20, kSize = 0x015BE960, kFromStore = 0x01A2FED0, kWrap = 0x01A2FFF8, kSlot = 0x0003B530;
constexpr uint32_t kNoSlot = 0x3FFFFF;
constexpr size_t kReferences = 0x46;  // how many have a texture, in two bytes

/// The icons of the map that the game has and that nobody sees while playing in a group.
inline constexpr const char* kUnused[kMostOnMap] = {
    "blip_emoji_temperament_01", "blip_emoji_temperament_02", "blip_emoji_temperament_03", "blip_emoji_temperament_04", "blip_emoji_temperament_05",
    "blip_emoji_temperament_irredeemable", "blip_emoji_temperament_crack_01", "blip_emoji_temperament_crack_02", "blip_overlay_debug", "blip_arcade_survivor_player_arrow"};
inline uint32_t UnusedName(size_t place) {
    uint32_t h = 0;
    for (const char* s = kUnused[place]; *s; ++s) { h += uint8_t(*s); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15;
    return h;
}

struct Kind { uint16_t width, height, levels; uint8_t flat, format, use, a, one, b, flags[4]; };
static_assert(sizeof(Kind) == 16);
struct Points { const void* data; uint64_t size, rest[3]; };
inline constexpr uint8_t kColours = 0x1C, kPacked = 0x62;  // the numbers of DXGI

/// Where the store has a book of pictures, as its own search does it. With the lock of the game. Nothing if it does not have it.
inline uintptr_t Book(uintptr_t store, uint64_t key) {
    const auto at = [](uintptr_t p) { return *reinterpret_cast<const uintptr_t*>(p); };
    const auto word = [](uintptr_t p) { return *reinterpret_cast<const uint32_t*>(p); };
    const uint32_t rows = word(store + 0x98);
    if (rows == 0) return 0;
    uint32_t i = word(at(store + 0x90) + key % rows * 4);
    for (int n = 0; i != 0xFFFFFFFFu && n < 4096; ++n) {
        const uintptr_t entry = at(store + 0x80) + uintptr_t(i) * 16;
        if (at(entry) != key) { i = word(entry + 12); continue; }
        const uint32_t slot = word(entry + 8) & kNoSlot;
        if (slot == kNoSlot || (*reinterpret_cast<const uint8_t*>(at(store + 0x60) + slot / 8) >> slot % 8 & 1) == 0) return 0;
        return at(at(store + 0x38) + uintptr_t(slot) * word(store + 0x40));
    }
    return 0;
}
/// Where a book has the pointer to one of its pictures.
inline uintptr_t* Page(uintptr_t book, uint32_t name) {
    const uint32_t n = *reinterpret_cast<const uint16_t*>(book + 0x28);
    const auto* const names = *reinterpret_cast<const uint32_t* const*>(book + 0x20);
    auto* const pictures = *reinterpret_cast<uintptr_t* const*>(book + 0x30);
    if (n == 0 || n > 8192 || *reinterpret_cast<const uint16_t*>(book + 0x38) != n) return nullptr;
    for (uint32_t i = 0; i < n; ++i) if (names[i] == name) return pictures + i;
    return nullptr;
}

/// With the lock of the game: what draws its phone and its map looks at the store with it.
template <typename Fn> void Locked(uintptr_t base, Fn fn) {
    void* const gate = reinterpret_cast<void*>(base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<void(__fastcall*)(void*)>(base + abi::kRvaScriptMutexLock)(gate);
    fn();
    reinterpret_cast<void(__fastcall*)(void*)>(base + abi::kRvaScriptMutexUnlock)(gate);
}
inline uintptr_t MakeTexture(uintptr_t base, uint16_t side, uint16_t high, uint8_t format, uint8_t use, const void* data, size_t size) {
    const Kind kind{side, high, 1, 1, format, use, 0, 1, 0, {0, 0, 0, 0}};
    const Points points{data, size, {0, 0, 0}};
    uint8_t more[0x30]{};
    using Make = uintptr_t(__fastcall*)(const char*, const Kind*, uint32_t, uint32_t, const Points*, uint32_t, uint8_t, void*, const uint32_t*, uintptr_t);
    return reinterpret_cast<Make>(base + kMakeTexture)(nullptr, &kind, 0, 2, &points, 8, 0, more, nullptr, 0);
}

/// 0 it is in, 1 no texture, 2 no memory, 3 no place.
struct ForPhone { uintptr_t base; uint64_t key; uint32_t name; const Image* image; int is; };
inline void __fastcall PutForPhone(void* at) {
    ForPhone& q = *static_cast<ForPhone*>(at);
    Locked(q.base, [&q] {
        const uintptr_t store = q.base + kStore;
        q.is = 0;
        if (reinterpret_cast<uint8_t(__fastcall*)(uintptr_t, uint64_t)>(q.base + kExists)(store, q.key) != 0) return;
        q.is = 1;
        const uintptr_t texture = MakeTexture(q.base, uint16_t(q.image->width), uint16_t(q.image->height), kColours, 0xFF, q.image->rgba.data(), q.image->rgba.size());
        if (texture == 0) return;
        q.is = 2;
        const uintptr_t book = reinterpret_cast<uintptr_t(__fastcall*)(uint64_t)>(q.base + kAllocate)(0x40);
        if (book == 0) return;
        reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(q.base + kMakeBook)(book);
        q.is = 3;
        if (reinterpret_cast<uint8_t(__fastcall*)(uintptr_t, uint32_t, uintptr_t)>(q.base + kAdd)(book, q.name, texture) == 0) return;
        uintptr_t whose = store;
        uint32_t slot = kNoSlot;
        reinterpret_cast<void(__fastcall*)(uintptr_t*, uint32_t*, uint64_t, uintptr_t)>(q.base + kRegister)(&whose, &slot, q.key, book);
        if ((slot & kNoSlot) != kNoSlot) q.is = 0;
    });
}

/// An icon of the map and what is in its place. 0 ours is in, 1 the map is not there yet, 2 there is no such icon, 3 no texture, 4 it cannot be written.
struct ForMap { uintptr_t base; uint32_t name; const std::vector<uint8_t>* packed; uintptr_t ours, theirs; int is; };
inline void __fastcall PutForMap(void* at) {
    ForMap& q = *static_cast<ForMap*>(at);
    Locked(q.base, [&q] {
        q.is = 1;
        const uintptr_t book = Book(q.base + kStore, abi::ModelFromText("blips"));
        if (book == 0) return;
        q.is = 2;
        uintptr_t* const page = Page(book, q.name);
        if (page == nullptr || *page == 0) return;
        q.is = 0;
        if (*page == q.ours) return;
        q.is = 4;
        MEMORY_BASIC_INFORMATION m{};
        if (VirtualQuery(page, &m, sizeof(m)) == 0 || m.State != MEM_COMMIT || (m.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE)) == 0) return;
        q.is = 3;
        if (q.ours == 0) q.ours = MakeTexture(q.base, kMapSide, kMapSide, kPacked, 5, q.packed->data(), q.packed->size());
        if (q.ours == 0) return;
        // One more has it: when the game takes its icons out of the memory it lets ours go too, and it must not be the last.
        _InterlockedIncrement16(reinterpret_cast<volatile short*>(q.ours + kReferences));
        q.theirs = uintptr_t(_InterlockedExchange64(reinterpret_cast<volatile long long*>(page), static_cast<long long>(q.ours)));
        q.is = 0;
    });
}
inline void __fastcall IsOnMap(void* at) {
    ForMap& q = *static_cast<ForMap*>(at);
    Locked(q.base, [&q] {
        const uintptr_t book = Book(q.base + kStore, abi::ModelFromText("blips"));
        const uintptr_t* const page = book != 0 ? Page(book, q.name) : nullptr;
        q.is = page != nullptr && *page == q.ours ? 0 : 1;
    });
}
inline void __fastcall BackForMap(void* at) {
    ForMap& q = *static_cast<ForMap*>(at);
    Locked(q.base, [&q] {
        q.is = 1;
        const uintptr_t book = Book(q.base + kStore, abi::ModelFromText("blips"));
        uintptr_t* const page = book != 0 ? Page(book, q.name) : nullptr;
        if (page == nullptr || *page != q.ours || q.theirs == 0) return;  // the game already read its own again
        _InterlockedExchange64(reinterpret_cast<volatile long long*>(page), static_cast<long long>(q.theirs));
        _InterlockedDecrement16(reinterpret_cast<volatile short*>(q.ours + kReferences));
        q.is = 0;
    });
}

}  // namespace game

/// One for the process: what goes in front of the functions of the game stays there.
class PictureStore final : public Store {
public:
    static constexpr int kFalls = 2;  // in a row, just after the first drawing, before this version does not put any
    static constexpr uint64_t kProof = 30000;
    static constexpr const wchar_t* kFile = L"scarlett_pictures.trial";

    static PictureStore& The() { static PictureStore& one = *new PictureStore(); return one; }

    void Open(const std::wstring& directory, const std::string& version) {
        trial_.Open((directory.empty() || directory.back() == L'\\' ? directory : directory + L"\\") + kFile, version);
        if (trial_.Falls() >= kFalls) broken_ = "the game closed twice just after the first one, so with this version there are none";
    }
    /// Once per frame, in the thread of the scripts.
    void Step(uintptr_t base, uint64_t now) {
        now_ = now;
        base_ = base;
        if (trying_ != 0 && now > trying_ + kProof) { trying_ = 0; trial_.Good(); }
    }
    /// The game closes in order.
    void OnExit() { if (trying_ != 0) trial_.Good(); }

    std::string PutInPhone(const Image& p, uint64_t& name) override {
        if (std::string why = Ready(); !why.empty()) return why;
        char text[40];
        std::snprintf(text, sizeof(text), "scarlett/drawing/%016llx", static_cast<unsigned long long>(p.id));
        game::ForPhone q{base_, abi::ModelFromText(text), uint32_t(p.id ^ p.id >> 32) | 1, &p, 1};
        const uint64_t args[3]{q.key};
        if (!calls::Run(game::kMakeTexture, &game::PutForPhone, &q, args, 1, false)) return Broken("the game failed while it took it");
        if (q.is != 0) return q.is == 1 ? "the game made no texture" : q.is == 2 ? "the game has no memory for it" : "the game has no place for it";
        const uint32_t n = s_count.load(std::memory_order_relaxed);
        if (n >= kMostInPhone) return "there are already 32";
        s_shown[n] = {q.key, q.name, float(p.width), float(p.height)};
        s_count.store(n + 1, std::memory_order_release);
        if (std::string why = Hook(); !why.empty()) return Broken(why);
        name = q.key;
        return {};
    }
    std::string PutOnMap(size_t place, const Image& p, uint32_t& name) override {
        if (std::string why = Ready(); !why.empty()) return why;
        const std::vector<uint8_t> packed = Pack(Shape(p));
        game::ForMap q{base_, game::UnusedName(place), &packed, 0, 0, 1};
        const auto made = textures_.find(p.id);
        if (made != textures_.end()) q.ours = made->second;
        else if (textures_.size() >= kMostKept) return "the map already had too many different ones since the game was opened";
        const uint64_t args[3]{q.name, p.id};
        if (!calls::Run(game::kMakeTexture, &game::PutForMap, &q, args, 2, false)) return Broken("the game failed while it took it");
        if (q.ours != 0) textures_[p.id] = q.ours;  // it stays for the next time: the card may still be drawing it
        if (q.is == 1) return Shelf::kWait;
        if (q.is != 0) return q.is == 2 ? "this game has no icon to take the place of" : q.is == 3 ? "the game made no texture" : "the icons of the map cannot be changed";
        on_[place] = {q.ours, q.theirs};
        name = q.name;
        return {};
    }
    bool StillOnMap(size_t place) override {
        game::ForMap q{base_, game::UnusedName(place), nullptr, on_[place].ours, 0, 0};
        const uint64_t args[3]{q.name};
        return !calls::Run(game::kSlot, &game::IsOnMap, &q, args, 1, false) || q.is == 0;
    }
    void BackOnMap(size_t place) override {
        game::ForMap q{base_, game::UnusedName(place), nullptr, on_[place].ours, on_[place].theirs, 1};
        const uint64_t args[3]{q.name};
        if (q.ours != 0) calls::Run(game::kSlot, &game::BackForMap, &q, args, 1, false);
        on_[place] = {};
    }
    /// One that is of no resource, for whoever draws it by its name. It stays. It is not of the trial of the others. @return why not, or nothing
    std::string Keep(const std::string& called, const Image& p, uint64_t& key, uint32_t& texture) {
        if (std::string why = Known(); !why.empty()) return why;
        game::ForPhone q{base_, abi::ModelFromText(called.c_str()), 0, &p, 1};
        q.name = uint32_t(q.key ^ q.key >> 32) | 1;
        const uint64_t args[3]{q.key};
        if (!calls::Run(game::kMakeTexture, &game::PutForPhone, &q, args, 1, false)) return "the game failed while it took a picture";
        if (q.is != 0) return q.is == 1 ? "the game made no texture" : q.is == 2 ? "the game has no memory for a picture" : "the game has no place for a picture";
        key = q.key;
        texture = q.name;
        return {};
    }
    /// For the log: how many times the phone asked for one of ours.
    static uint32_t Drawn() { return s_drawn.load(std::memory_order_relaxed); }

private:
    static constexpr size_t kMostKept = 64;
    struct Shown { uint64_t key; uint32_t name; float width, height; };
    struct On { uintptr_t ours = 0, theirs = 0; };
    using DrawFn = uintptr_t(__fastcall*)(uintptr_t, uintptr_t, uint64_t, const float*);
    using ReadyFn = uint8_t(__fastcall*)(uintptr_t);
    using SizeFn = float*(__fastcall*)(float*, uint64_t);

    std::string Broken(const std::string& why) { broken_ = why; return why; }
    std::string Ready() {
        if (!broken_.empty()) return broken_;
        if (const std::string why = Known(); !why.empty()) return why == Shelf::kWait ? why : Broken(why);
        if (!tried_) { tried_ = true; trying_ = now_ + 1; trial_.Begin(); }
        return {};
    }
    /// Whether the game is the one that is known, and its store is made.
    std::string Known() const {
        if (base_ == 0) return Shelf::kWait;
        if (!known_) {
            struct Code { uintptr_t rva; const char* bytes; size_t n; };
            static constexpr Code all[] = {
                {game::kMakeTexture, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53\x48\x83\xEC\x68\x49\x89\xCC\x48\x89\xD1", 22},
                {game::kAllocate, "\xBA\x10\x00\x00\x00\xE9", 6},
                {game::kMakeBook, "\x56\x48\x83\xEC\x20\x48\x89\xCE\xE8", 9},
                {game::kAdd, "\x56\x57\x53\x48\x83\xEC\x30\x48\x89\xCF\x89\x54\x24\x24", 14},
                {game::kRegister, "\x41\x57\x41\x56\x56\x57\x55\x53\x48\x83\xEC\x28\x48\x89\xCF\x48\x8B\x09", 18},
                {game::kExists, "\x44\x8B\x91\x98\x00\x00\x00\x49\x89\xD0\x48\x89\xD0\x31\xD2", 15},
                {game::kSlot, "\x81\xE2\xFF\xFF\x3F\x00\x41\xB8\xFF\xFF\xFF\xFF\x48\x8B\x41\x60", 16},
                {game::kFromStore, "\x41\x56\x56\x57\x55\x53\x48\x83\xEC\x60", 10},
                {game::kWrap, "\xE8\x23\x6F\x60\x02", 5},
            };
            for (const Code& k : all) if (!abi::IsFunction(base_, k.rva, reinterpret_cast<const uint8_t*>(k.bytes), k.n)) return "this is another build of the game: " + abi::Begins(base_, k.rva);
            if (!abi::UseGameLock(base_)) return "the lock of the game is not known: " + abi::Begins(base_, abi::kRvaScriptMutexLock);
            known_ = true;
        }
        return Made() ? std::string() : Shelf::kWait;
    }
    bool Made() const noexcept {
        __try { return *reinterpret_cast<const uintptr_t*>(base_ + game::kStore) == base_ + game::kStoreTable; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    /// With one of ours already in the store, so that the first question has an answer.
    std::string Hook() {
        if (hooked_) return {};
        s_base = base_;
        static constexpr uint8_t size[] = {0x56, 0x48, 0x83, 0xEC, 0x20}, ready[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53}, draw[] = {0x41, 0x56, 0x56, 0x57, 0x53};
        static constexpr uint8_t sizeRest[] = {0x48, 0xC7, 0x01, 0, 0, 0, 0, 0x48, 0x85, 0xD2}, readyRest[] = {0x48, 0x83, 0xEC, 0x30, 0x4C, 0x8B, 0x79, 0x08}, drawRest[] = {0x48, 0x83, 0xEC, 0x58, 0x48, 0x89, 0xCF, 0x4C, 0x89, 0xC1};
        if (!abi::MatchesPrologue(base_, game::kSize + sizeof(size), sizeRest, sizeof(sizeRest)) || !abi::MatchesPrologue(base_, game::kReady + sizeof(ready), readyRest, sizeof(readyRest)) ||
            !abi::MatchesPrologue(base_, game::kDraw + sizeof(draw), drawRest, sizeof(drawRest))) return "what draws the phone is not what is known";
        // In this order: until it can be drawn, nobody is told that it is ready.
        if (!s_sizeHook.Install(reinterpret_cast<uint8_t*>(base_ + game::kSize), size, sizeof(size), reinterpret_cast<void*>(&OnSize), reinterpret_cast<void**>(&s_size))) return "what draws the phone is taken";
        if (!s_drawHook.Install(reinterpret_cast<uint8_t*>(base_ + game::kDraw), draw, sizeof(draw), reinterpret_cast<void*>(&OnDraw), reinterpret_cast<void**>(&s_draw))) return "what draws the phone is taken";
        if (!s_readyHook.Install(reinterpret_cast<uint8_t*>(base_ + game::kReady), ready, sizeof(ready), reinterpret_cast<void*>(&OnReady), reinterpret_cast<void**>(&s_ready))) return "what draws the phone is taken";
        hooked_ = true;
        return {};
    }

    // ---- in the threads that draw the phone: they only read

    static const Shown* Ours(uint64_t key) {
        if (key == 0) return nullptr;
        for (uint32_t i = 0, n = s_count.load(std::memory_order_acquire); i < n; ++i) if (s_shown[i].key == key) return &s_shown[i];
        return nullptr;
    }
    /// (who draws, how, which one, where)
    static uintptr_t __fastcall OnDraw(uintptr_t who, uintptr_t how, uint64_t key, const float* where) {
        if (const Shown* const p = Ours(key)) {
            alignas(16) float place[4];
            std::memcpy(place, where, sizeof(place));
            using Find = uintptr_t(__fastcall*)(uintptr_t, uint32_t, uint64_t, uint32_t, const float*);
            const uintptr_t screen = *reinterpret_cast<const uintptr_t*>(who + 0x18);
            s_drawn.fetch_add(1, std::memory_order_relaxed);
            return screen == 0 ? 0 : reinterpret_cast<Find>(s_base + game::kFromStore)(screen, *reinterpret_cast<const uint32_t*>(how + 0x10), key, p->name, place);
        }
        return s_draw(who, how, key, where);
    }
    static uint8_t __fastcall OnReady(uintptr_t picture) { return Ours(*reinterpret_cast<const uint64_t*>(picture + 8)) ? uint8_t(1) : s_ready(picture); }
    static float* __fastcall OnSize(float* out, uint64_t key) {
        const Shown* const p = Ours(key);
        if (!p) return s_size(out, key);
        out[0] = p->width;
        out[1] = p->height;
        return out;
    }

    static inline Shown s_shown[kMostInPhone]{};  // each one is written before it is counted, and never again
    static inline std::atomic<uint32_t> s_count{0}, s_drawn{0};
    static inline uintptr_t s_base = 0;
    static inline DrawFn s_draw = nullptr;
    static inline ReadyFn s_ready = nullptr;
    static inline SizeFn s_size = nullptr;
    static inline hook::InlineHook s_drawHook, s_readyHook, s_sizeHook;

    uintptr_t base_ = 0;
    uint64_t now_ = 0, trying_ = 0;
    mutable bool known_ = false;
    bool tried_ = false, hooked_ = false;
    std::string broken_;
    std::map<uint64_t, uintptr_t> textures_;  // of the map, by drawing
    On on_[kMostOnMap]{};
    Trial trial_;
};

}  // namespace scarlett::picture
