// SPDX-License-Identifier: Apache-2.0
// What is done in the real game, build 1.0.2.1, so that it has one more model: its name in the lists of the game, with a shape of its own that is
// read from the same file as the shape of a model of the game; and the two hooks that put our corners and our faces while the game builds it.
// ModelStore.h says when. Everything here runs inside of calls::Run or in a thread of the game that reads models, and looks before it writes.
#pragma once

#include "GameAbi.h"
#include "InlineHook.h"
#include "ModelBlocks.h"
#include "ModelShelf.h"
#include "PictureStore.h"

#include <malloc.h>
#include <mutex>

namespace scarlett::ownmodel::game {

/// A small box of the game with one piece and one level. Its file is always there, and ours are built over it.
constexpr uint64_t kLender = 0x441B6C555B268EE6ull;

// The list of models: a table of cells and a list of names for each remainder.
constexpr uintptr_t kFind = 0x000BF810, kCells = 0x076D5C98, kLists = 0x076D5CD0, kUses = 0x077ACCC8, kTakeModel = 0x02677550;
constexpr uintptr_t kShapes = 0x0A92E7D0, kTakeShape = 0x00639710, kSlot = 0x0003B530, kTake = 0x0258E410, kPublish = 0x003D5CF0;
constexpr uintptr_t kInfos = 0x098F14D0, kMakeInfo = 0x05248D70, kKindOfInfo = 0x05EFEC80, kInfoTable = 0x06501DE0;
constexpr uintptr_t kModules = 0x0ABCD210, kModelModule = 0x0AB5D128, kFiles = 0x0ABCC598, kNeeds = 0x04EFC8E0, kSetNeeds = 0x055AEC40, kFileOf = 0x00E2A370, kAllocate = 0x04D9C140;
constexpr uintptr_t kIsIn = 0x04DA2360, kLetGo = 0x04F665F0;
// What hangs from a shape.
constexpr uintptr_t kPlace = 0x0054BB90, kBuffer = 0x0006DC20;
constexpr uintptr_t kMakeBody = 0x000B7520, kBodyTable = 0x06622850, kSetBound = 0x0542C750, kGroup = 0x0017D740, kGroupTable = 0x0667B360, kBox = 0x0031BD30, kBoxTable = 0x0667B090;
constexpr uintptr_t kMakeBound = 0x0017D8B0, kMeshTable = 0x0667B160, kMakeTree = 0x047C5A30;
constexpr uint8_t kMeshKind = 5;
constexpr uintptr_t kSetPicture = 0x00293E90, kEndPicture = 0x04FB0380;

constexpr uint32_t kNone = 0x3FFFFF, kPictureName = 0xC8E8C282;  // the one that a surface shows
constexpr uint32_t kHeld = 1u << 24;                             // so many have it: the game never ends one of ours
constexpr uint64_t kBodyKind = 0x10000000003Eull;                // what it is for the rest of the things: solid, and it stays
constexpr uint32_t kSpare = 256;                                 // places that are left for the game in each list

template <class T> T& At(uintptr_t p) { return *reinterpret_cast<T*>(p); }

inline uintptr_t ModelModule(uintptr_t b) { return At<uintptr_t>(At<uintptr_t>(b + kModules) + uintptr_t(At<uint32_t>(b + kModelModule)) * 8); }
inline uint32_t HandleOf(uintptr_t module, uint32_t slot) { return At<uint32_t>(module + 8) + (slot & kNone); }
/// The shape that the game has in a place of its store, or nothing.
inline uintptr_t ShapeIn(uintptr_t b, uint32_t slot) {
    const uintptr_t cell = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, uint32_t)>(b + kSlot)(b + kShapes, slot);
    return cell != 0 ? At<uintptr_t>(cell) : 0;
}
inline bool IsIn(uintptr_t b, uint32_t handle) { return reinterpret_cast<uint8_t(__fastcall*)(const uint32_t*)>(b + kIsIn)(&handle) != 0; }

/// How far it is seen, and what says where it is: the game looks at these before it has the shape.
inline void WriteSizes(uintptr_t info, const Shape& s) {
    const Vec middle{(s.low.x + s.high.x) / 2, (s.low.y + s.high.y) / 2, (s.low.z + s.high.z) / 2};
    const float radius = blocks::Size(blocks::Less(s.high, middle));
    for (int a = 0; a < 3; ++a) {
        At<float>(info + 0x20 + a * 4) = detail::Of(middle, a);
        At<float>(info + 0x30 + a * 4) = detail::Of(s.low, a);
        At<float>(info + 0x40 + a * 4) = detail::Of(s.high, a);
    }
    At<float>(info + 0x2C) = radius;
    At<float>(info + 0x3C) = (std::min)((std::max)(At<float>(info + 0x3C), 80 + 10 * radius), 500.f);
    uint8_t& kind = At<uint8_t>(info + 0x84);
    kind = uint8_t((kind & ~0x28) | (s.Stops() ? 0x20 : 0));
}

// ---------------------------------------------------------------- its name

struct ForAdd {
    uintptr_t base; uint64_t key, shapeKey; const Shape* shape;
    enum Is { In, NotYet, Taken, Other, Full, Half } is;
    uintptr_t info; uint32_t slot, shapeHandle, model, modelHandle; uint16_t uses; Vec low, high;
};
inline ForAdd::Is AddNow(ForAdd& q) {
    const uintptr_t b = q.base, shapes = b + kShapes;
    const auto find = reinterpret_cast<uintptr_t(__fastcall*)(uint64_t, uint32_t*, uint8_t)>(b + kFind);
    uint32_t tag = kNone;
    if (find(q.key, &tag, 0) != 0) return ForAdd::Taken;
    const uintptr_t from = find(kLender, &tag, 0);
    if (from == 0 || At<uintptr_t>(b + kModules) == 0) return ForAdd::NotYet;
    const uintptr_t module = ModelModule(b), infos = At<uintptr_t>(b + kInfos), files = At<uintptr_t>(b + kFiles), list = b + kLists + 8 + uintptr_t(q.key % At<uint32_t>(b + kLists + 4)) * 0x58;
    const uint32_t theirs = At<uint32_t>(from + 0x58);
    if (module == 0 || infos == 0 || files == 0 || At<uintptr_t>(from) != b + kInfoTable || (At<uint8_t>(from + 0x84) & 7) != 2 || At<uint64_t>(from + 0x60) != kLender || (theirs & kNone) == kNone ||
        At<uintptr_t>(At<uintptr_t>(shapes) + 0xE0) != b + kTakeShape || At<uintptr_t>(At<uintptr_t>(module) + 0xE0) != b + kTakeModel ||
        At<uint32_t>(b + kCells + 8) != 8 || At<uint32_t>(shapes + 0x40) != 8 || At<uint32_t>(infos + 8) != 0xC0) return ForAdd::Other;
    const auto full = [](uint32_t used, uint32_t room) { return used + kSpare >= room; };
    if (full(At<uint32_t>(b + kCells + 0x10), At<uint32_t>(b + kCells + 0xC)) || full(At<uint32_t>(shapes + 0x48), At<uint32_t>(shapes + 0x44)) || full(At<uint32_t>(infos + 0x10), At<uint32_t>(infos + 0xC)) ||
        At<uint32_t>(b + kCells + 0x20) == 0xFFFFFFFE || At<uint32_t>(shapes + 0x58) == 0xFFFFFFFE || At<uint32_t>(infos + 0x20) == 0x1FFFE) return ForAdd::Full;
    uint32_t kindsFile = kNone;
    reinterpret_cast<void(__fastcall*)(uint32_t*, uint64_t)>(b + kFileOf)(&kindsFile, kLender);
    const uint32_t theirShape = HandleOf(shapes, theirs), theirModel = HandleOf(module, tag), rows = At<uint16_t>(list + 0x50);
    if (At<uint32_t>(files + uintptr_t(theirShape) * 4) == 0xFFFFFFFF || kindsFile == kNone || rows > 60000 || At<uint16_t>(list + 0x52) < rows) return ForAdd::Other;
    for (int a = 0; a < 3; ++a) { detail::Of(q.low, a) = At<float>(from + 0x30 + a * 4); detail::Of(q.high, a) = At<float>(from + 0x40 + a * 4); }

    // From here on something of it is in the lists of the game.
    const auto take = reinterpret_cast<void(__fastcall*)(uint32_t*, uint64_t, uintptr_t)>(b + kTake);
    const auto needs = [b](uint32_t from_, uint32_t to) { reinterpret_cast<void(__fastcall*)(uint32_t, uint8_t)>(b + kSetNeeds)(to, reinterpret_cast<uint8_t(__fastcall*)(uint32_t)>(b + kNeeds)(from_)); };
    uint32_t own = kNone;
    take(&own, q.shapeKey, shapes);
    if ((own & kNone) == kNone) return ForAdd::Half;
    q.slot = own & kNone;
    q.shapeHandle = HandleOf(shapes, own);
    At<uint32_t>(files + uintptr_t(q.shapeHandle) * 4) = At<uint32_t>(files + uintptr_t(theirShape) * 4);
    needs(theirShape, q.shapeHandle);

    const uintptr_t table[2]{0, b + kKindOfInfo};
    const uintptr_t* const kind = table;
    const uintptr_t info = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, const void*)>(b + kMakeInfo)(0, &kind);
    if (info == 0 || At<uintptr_t>(info) != b + kInfoTable) return ForAdd::Half;
    // What kind of thing it is, as the lender. Not what hangs from that one: its body, its extensions and who it is.
    for (const auto& part : {std::make_pair(0x50, 0x58), std::make_pair(0x68, 0x80), std::make_pair(0x82, 0x90), std::make_pair(0x98, 0xA8)})
        std::memcpy(reinterpret_cast<void*>(info + part.first), reinterpret_cast<const void*>(from + part.first), size_t(part.second - part.first));
    At<float>(info + 0x3C) = At<float>(from + 0x3C);
    At<float>(info + 0x4C) = At<float>(from + 0x4C);
    At<uint32_t>(info + 0x58) = (theirs & ~kNone) | q.slot;
    At<uint64_t>(info + 0x60) = q.key;
    WriteSizes(info, *q.shape);
    if (reinterpret_cast<uint8_t(__fastcall*)(uintptr_t)>(b + kPublish)(info) == 0) return ForAdd::Half;
    q.info = info;
    q.model = At<uint32_t>(info + 0x5C) & kNone;
    q.modelHandle = HandleOf(module, q.model);
    At<uint32_t>(files + uintptr_t(q.modelHandle) * 4) = At<uint32_t>(files + uintptr_t(theirModel) * 4);
    needs(theirModel, q.modelHandle);

    // Which file says what it is: a list in order. Another one with one more takes its place, and the old one is not given back, because other
    // threads may be reading it.
    struct Row { uint64_t key; uint32_t file, none; };
    static_assert(sizeof(Row) == 16);
    const Row* const old = At<const Row*>(list + 0x48);
    Row* const next = reinterpret_cast<Row*(__fastcall*)(size_t, size_t)>(b + kAllocate)(8, (size_t(rows) + 16) * sizeof(Row));
    if (next == nullptr) return ForAdd::Half;
    uint32_t at = 0;
    while (at < rows && old[at].key < q.key) { next[at] = old[at]; ++at; }
    next[at] = {q.key, kindsFile, 0};
    for (uint32_t i = at; i < rows; ++i) next[i + 1] = old[i];
    _InterlockedExchange64(reinterpret_cast<volatile long long*>(list + 0x48), reinterpret_cast<long long>(next));
    At<uint16_t>(list + 0x50) = uint16_t(rows + 1);
    At<uint16_t>(list + 0x52) = uint16_t(rows + 16);
    if (find(q.key, &tag, 0) != info) return ForAdd::Half;
    q.uses = At<uint16_t>(At<uintptr_t>(b + kUses) + uintptr_t(q.model) * 2);
    return ForAdd::In;
}
inline void __fastcall Add(void* at) { ForAdd& q = *static_cast<ForAdd*>(at); q.is = ForAdd::Half; picture::game::Locked(q.base, [&q] { q.is = AddNow(q); }); }

// ---------------------------------------------------------------- how it is now

struct ForLook { uintptr_t base, info; uint32_t slot, shapeHandle, model, modelHandle; uint16_t rest; const Shape* sizes; bool in, used, go; uintptr_t shape; };
inline void __fastcall Look(void* at) {
    ForLook& q = *static_cast<ForLook*>(at);
    picture::game::Locked(q.base, [&q] {
        q.shape = ShapeIn(q.base, q.slot);
        q.in = q.shape != 0 && IsIn(q.base, q.shapeHandle) && IsIn(q.base, q.modelHandle);
        // Each thing of the world counts one in the list, and one more in its body when it is solid. One of the body is ours.
        const uint16_t bodies = At<uint16_t>(q.info + 0x80);
        q.used = At<uint16_t>(At<uintptr_t>(q.base + kUses) + uintptr_t(q.model) * 2) > q.rest || (bodies != 0xFFF0 && bodies > 1);
        if (q.sizes != nullptr && !q.used) WriteSizes(q.info, *q.sizes);
        if (!q.go || q.used) return;
        // The model first: while it is in, it keeps its shape.
        const auto go = reinterpret_cast<uint8_t(__fastcall*)(uint32_t)>(q.base + kLetGo);
        if (IsIn(q.base, q.modelHandle)) { go(q.modelHandle); return; }
        if (q.shape == 0) return;
        if (const uintptr_t surfaces = At<uintptr_t>(q.shape + 0x10)) reinterpret_cast<void(__fastcall*)(uintptr_t, uint32_t, uintptr_t)>(q.base + kSetPicture)(surfaces, kPictureName, 0);
        go(q.shapeHandle);
        q.shape = ShapeIn(q.base, q.slot);
    });
}

// ---------------------------------------------------------------- its collision and its picture

/// The faces that stop somebody, in one that the game makes: it looks for them through a tree of its own, that it makes too. Nothing when it did not.
inline uintptr_t MakeMesh(uintptr_t b, const solid::Mesh& m) {
    void* const block = _aligned_malloc(m.block.size(), 16);
    if (block == nullptr) return 0;
    std::memcpy(block, m.block.data(), m.block.size());
    const uintptr_t one = reinterpret_cast<uintptr_t(__fastcall*)(uint32_t)>(b + kMakeBound)(kMeshKind);
    if (one == 0 || At<uintptr_t>(one) != b + kMeshTable || At<uint8_t>(one + 0x10) != kMeshKind || At<uintptr_t>(one + 0x130) != 0) { _aligned_free(block); return 0; }
    solid::Fill(reinterpret_cast<uint8_t*>(one), m, reinterpret_cast<uintptr_t>(block), kHeld);
    reinterpret_cast<void(__fastcall*)(uintptr_t)>(b + kMakeTree)(one);
    const uintptr_t tree = At<uintptr_t>(one + 0x130);
    return tree != 0 && At<uintptr_t>(tree + 0x50) != 0 && At<uint32_t>(tree + 0x5C) != 0 ? one : 0;
}

/// Made by the game: one group with the boxes in it, and after them the faces. It is kept until the game closes.
struct ForBounds { uintptr_t base; const Shape* shape; const solid::Mesh* mesh; uintptr_t at; bool noFaces; };
inline void __fastcall MakeBounds(void* to) {
    ForBounds& q = *static_cast<ForBounds*>(to);
    const size_t boxed = q.shape->boxes.size(), n = boxed + (q.mesh->faces != 0 ? 1 : 0);
    const size_t list = 0xB0, now = list + ((8 * n + 15) & ~size_t(15)), before = now + 0x40 * n, boxes = before + 0x40 * n, size = boxes + 0x70 * boxed;
    q.at = 0;
    const auto at = reinterpret_cast<uintptr_t>(_aligned_malloc(size, 16));
    if (at == 0) return;
    std::memset(reinterpret_cast<void*>(at), 0, size);
    reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(q.base + kGroup)(at);
    if (At<uintptr_t>(at) != q.base + kGroupTable || At<uint8_t>(at + 0x10) != 6) return;
    Vec low = q.shape->low, high = q.shape->high;  // all that is drawn, too: what is out of this is not seen
    for (const size_t matrix : {now, before}) for (size_t i = 0; i < n; ++i) for (size_t a = 0; a < 4; ++a) At<float>(at + matrix + 0x40 * i + a * 0x14) = 1;
    for (size_t i = 0; i < boxed; ++i) {
        const Box& box = q.shape->boxes[i];
        const uintptr_t one = at + boxes + 0x70 * i;
        alignas(16) float from[4]{}, to_[4]{};
        for (int a = 0; a < 3; ++a) {
            const float half = (detail::Of(box.high, a) - detail::Of(box.low, a)) / 2, middle = detail::Of(box.low, a) + half;
            from[a] = -half;
            to_[a] = half;
            detail::Of(low, a) = (std::min)(detail::Of(low, a), detail::Of(box.low, a));
            detail::Of(high, a) = (std::max)(detail::Of(high, a), detail::Of(box.high, a));
            for (const size_t matrix : {now, before}) At<float>(at + matrix + 0x40 * i + 0x30 + size_t(a) * 4) = middle;
        }
        reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, const float*, const float*)>(q.base + kBox)(one, from, to_);
        if (At<uintptr_t>(one) != q.base + kBoxTable || At<uint8_t>(one + 0x10) != 3) return;
        At<uint32_t>(one + 0x3C) = kHeld;
        At<uintptr_t>(at + list + 8 * i) = one;
    }
    if (q.mesh->faces != 0) {
        const uintptr_t one = MakeMesh(q.base, *q.mesh);
        if (one == 0) { q.noFaces = true; return; }
        At<uintptr_t>(at + list + 8 * boxed) = one;
        for (int a = 0; a < 3; ++a) {
            detail::Of(low, a) = (std::min)(detail::Of(low, a), detail::Of(q.mesh->low, a));
            detail::Of(high, a) = (std::max)(detail::Of(high, a), detail::Of(q.mesh->high, a));
        }
    }
    for (int a = 0; a < 3; ++a) {
        const float middle = (detail::Of(low, a) + detail::Of(high, a)) / 2;
        At<float>(at + 0x20 + a * 4) = detail::Of(high, a);
        At<float>(at + 0x30 + a * 4) = detail::Of(low, a);
        At<float>(at + 0x40 + a * 4) = At<float>(at + 0x50 + a * 4) = middle;
    }
    At<float>(at + 0x14) = blocks::Size(blocks::Less(high, low)) / 2;
    At<uint32_t>(at + 0x3C) = kHeld;
    At<uintptr_t>(at + 0x70) = at + list;
    At<uintptr_t>(at + 0x78) = at + now;
    At<uintptr_t>(at + 0x80) = at + before;
    At<uint16_t>(at + 0x98) = At<uint16_t>(at + 0x9A) = uint16_t(n);
    q.at = at;
}

struct ForDress { uintptr_t base, info; uint32_t slot; uintptr_t bounds; const picture::Image* image; uintptr_t texture; const char* why; };
inline const char* DressNow(ForDress& q) {
    const uintptr_t shape = ShapeIn(q.base, q.slot);
    if (shape == 0) return Shelf::kWait;
    const uintptr_t surfaces = At<uintptr_t>(shape + 0x10);
    if (surfaces == 0) return "it has no surface for a picture";
    if (q.bounds != 0) {
        uintptr_t& on = At<uintptr_t>(shape + 0xC8);
        if (on != 0 && on != q.bounds) return "it already has a collision";
        on = q.bounds;
        uintptr_t& body = At<uintptr_t>(q.info + 8);
        if (body == 0 && (reinterpret_cast<uint8_t(__fastcall*)(uintptr_t, uint8_t)>(q.base + kMakeBody)(q.info, 1) == 0 || body == 0)) return "the game did not make its body";
        if (At<uintptr_t>(body) != q.base + kBodyTable) return "its body is not what is known";
        if (At<uintptr_t>(body + 0x20) != q.bounds) reinterpret_cast<void(__fastcall*)(uintptr_t, uintptr_t)>(q.base + kSetBound)(body, q.bounds);
        At<uint64_t>(body + 0x28) = kBodyKind;
    }
    if (q.texture == 0) q.texture = picture::game::MakeTexture(q.base, uint16_t(q.image->width), uint16_t(q.image->height), picture::game::kColours + 1, 0xFF, q.image->rgba.data(), q.image->rgba.size());
    if (q.texture == 0) return "the game made no texture";
    reinterpret_cast<void(__fastcall*)(uintptr_t, uint32_t, uintptr_t)>(q.base + kSetPicture)(surfaces, kPictureName, q.texture);
    return nullptr;
}
inline void __fastcall Dress(void* at) { ForDress& q = *static_cast<ForDress*>(at); picture::game::Locked(q.base, [&q] { q.why = DressNow(q); }); }
struct ForEnd { uintptr_t base, texture; };
inline void __fastcall EndPicture(void* at) {
    const ForEnd& q = *static_cast<const ForEnd*>(at);
    picture::game::Locked(q.base, [&q] { reinterpret_cast<void(__fastcall*)(uintptr_t)>(q.base + kEndPicture)(q.texture); });
}

// ---------------------------------------------------------------- its shape, in the threads of the game that read models

/// What those threads know of each of ours. It is written before it is counted.
struct Seat { uint32_t slot = 0; Vec low, high; std::atomic<const Content*> content{nullptr}, built{nullptr}; std::atomic<uint32_t> times{0}; std::atomic<const char*> wrong{nullptr}; };
inline Seat s_seats[kMostModels];
inline std::atomic<size_t> s_count{0};
inline std::atomic<uint32_t> s_built{0};
inline uintptr_t s_base = 0;
using PlaceFn = uintptr_t(__fastcall*)(uintptr_t, uint32_t, uintptr_t);
using BufferFn = uint8_t(__fastcall*)(uintptr_t, const uint64_t*);
inline PlaceFn s_place = nullptr;
inline BufferFn s_buffer = nullptr;
inline hook::InlineHook s_placeHook, s_bufferHook;

/// The one that this thread is building.
struct Building { const Shape* shape = nullptr; Vec low, high; int step = 0; uintptr_t corners = 0; Lent lent; Blocks blocks; std::string why; };
inline thread_local Building* t_building = nullptr;

inline bool CopyFrom(void* to, uintptr_t from, size_t n) noexcept { __try { std::memcpy(to, reinterpret_cast<const void*>(from), n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
template <class T> bool Peek(uintptr_t at, T& out) noexcept { return CopyFrom(&out, at, sizeof(T)); }
struct Patch { uintptr_t at; uint32_t value; };
inline bool Write(const Patch* p, size_t n) noexcept { __try { for (size_t i = 0; i < n; ++i) At<uint32_t>(p[i].at) = p[i].value; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }

/// The bytes of a block that the game is about to keep.
inline std::string ReadBlock(uintptr_t buffer, const uint64_t* init, std::vector<uint8_t>& out, uint32_t& each) {
    uint32_t count = 0;
    uint16_t kind = 0;
    uint64_t from = 0;
    if (!Peek(buffer + 8, count) || !Peek(buffer + 0xC, kind) || init == nullptr || !Peek(reinterpret_cast<uintptr_t>(init) + 16, from) || from == 0) return "its blocks come in another way";
    each = kind & 0xFFF;
    if (each == 0 || count == 0 || uint64_t(count) * each > (1u << 20)) return "its blocks have another size";
    out.resize(size_t(count) * each);
    return CopyFrom(out.data(), uintptr_t(from), out.size()) ? "" : "its blocks cannot be read";
}
/// Ours in its place: the game makes the room, copies it and owns it. @return the count that goes with it
inline Patch Ours(uintptr_t buffer, std::vector<uint8_t>& block, uint32_t each, uint64_t (&init)[6]) {
    block.resize((block.size() + each - 1) / each * each);
    init[0] = reinterpret_cast<uint64_t>(block.data());
    init[1] = block.size();
    return {buffer + 8, uint32_t(block.size() / each)};
}
inline std::string ChangeCorners(Building& b, uintptr_t buffer, const uint64_t* theirs, uint64_t (&init)[6]) {
    std::vector<uint8_t> block;
    uint32_t each = 0;
    uintptr_t self = 0;
    if (std::string why = ReadBlock(buffer, theirs, block, each); !why.empty()) return why;
    if (!Peek(buffer - 0x48, self) || self != buffer) return "its pieces are made in another way";
    if (std::string why = ReadLentCorners(block.data(), block.size(), b.low, b.high, b.lent); !why.empty()) return why;
    BuildCorners(*b.shape, b.lent, b.blocks);
    b.corners = buffer;
    const Patch count = Ours(buffer, b.blocks.corners, each, init);
    return Write(&count, 1) ? "" : "its blocks cannot be changed";
}
inline std::string ChangeFaces(Building& b, uintptr_t buffer, const uint64_t* theirs, uint64_t (&init)[6]) {
    std::vector<uint8_t> block;
    uint32_t each = 0, counts[3]{}, rows[4]{};
    uintptr_t table = 0, first = 0, layout = 0;
    if (std::string why = ReadBlock(buffer, theirs, block, each); !why.empty()) return why;
    if (!Peek(b.corners - 0x10, table) || table == 0 || !Peek(table, first) || first != buffer || !Peek(table + 8, counts[0]) || !Peek(table + 0xA, counts[1]) || !Peek(table + 0xC, counts[2])) return "its faces are made in another way";
    if (std::string why = ReadLentFaces(block.data(), block.size(), b.lent); !why.empty()) return why;
    const uint32_t n = uint32_t(b.lent.corners.size()), ours = b.blocks.cornerCount;
    if ((counts[0] & 0x7FFF) != b.lent.pieces || (counts[1] & 0x7FFFFF) != b.lent.faces || counts[2] >> 8 != n) return "its counts are others";
    constexpr uintptr_t at[4] = {0x10, 0x60, 0x70, 0x74};
    constexpr uint32_t row[4] = {blocks::kNormals, blocks::kSurfaces, blocks::kPictures, blocks::kPictures2};
    if (!Peek(b.corners + 0x40, layout) || layout == 0) return "its rows are said in another way";
    for (int i = 0; i < 4; ++i) if (!Peek(layout + at[i], rows[i]) || rows[i] != blocks::kHead + row[i] * n) return "its rows are said in another way";
    BuildFaces(*b.shape, b.lent, b.blocks);
    if (b.blocks.pieceCount > 0x7FFF || b.blocks.faceCount > 0x7FFFFF) return "it has too many faces";
    // The three counts share bytes, so they are put together and written once: eight bytes from the first one.
    uint8_t bytes[8];
    if (!CopyFrom(bytes, table + 8, 8)) return "its faces are made in another way";
    blocks::Set(bytes, uint16_t((blocks::Get<uint16_t>(bytes) & 0x8000) | b.blocks.pieceCount));
    blocks::Set(bytes + 2, uint16_t(b.blocks.faceCount));
    bytes[4] = uint8_t((bytes[4] & 0x80) | b.blocks.faceCount >> 16);
    bytes[5] = uint8_t(ours);
    bytes[6] = uint8_t(ours >> 8);
    bytes[7] = uint8_t(ours >> 16);
    const Patch all[7] = {Ours(buffer, b.blocks.faces, each, init), {table + 8, blocks::Get<uint32_t>(bytes)}, {table + 12, blocks::Get<uint32_t>(bytes + 4)}, {layout + at[0], uint32_t(blocks::kHead + row[0] * ours)}, {layout + at[1], uint32_t(blocks::kHead + row[1] * ours)},
        {layout + at[2], uint32_t(blocks::kHead + row[2] * ours)}, {layout + at[3], uint32_t(blocks::kHead + row[3] * ours)}};
    return Write(all, std::size(all)) ? "" : "its counts cannot be changed";
}
inline uint8_t __fastcall OnBuffer(uintptr_t buffer, const uint64_t* init) {
    Building* const b = t_building;
    if (b == nullptr || b->step > 1 || !b->why.empty()) return s_buffer(buffer, init);
    uint64_t ours[6]{};
    b->why = b->step == 0 ? ChangeCorners(*b, buffer, init, ours) : ChangeFaces(*b, buffer, init, ours);
    if (!b->why.empty()) return s_buffer(buffer, init);
    ++b->step;
    return s_buffer(buffer, ours);
}

/// Where the shape of a file is, and the box that it says: as the one of its model in the list, or nearly.
inline uintptr_t ShapeOf(uintptr_t resource, const Seat& seat, Vec& low, Vec& high) {
    uintptr_t head = 0, shape = 0;
    if (!Peek(resource, head) || head == 0 || !Peek(head + 8, shape) || shape == 0) return 0;
    for (int a = 0; a < 3; ++a)
        if (!Peek(shape + 0x30 + a * 4, detail::Of(low, a)) || !Peek(shape + 0x40 + a * 4, detail::Of(high, a)) || !(std::fabs(detail::Of(low, a) - detail::Of(seat.low, a)) < 0.5f) || !(std::fabs(detail::Of(high, a) - detail::Of(seat.high, a)) < 0.5f)) return 0;
    return shape;
}
/// A box of its own in some place of the shape, when the lender's is there.
inline bool PutBox(uintptr_t at, const Building& b, bool must) noexcept {
    const Shape& s = *b.shape;
    __try {
        for (int a = 0; a < 3; ++a)
            if (!(std::fabs(At<float>(at + a * 4) - detail::Of(b.low, a)) < 0.05f) || !(std::fabs(At<float>(at + 0x10 + a * 4) - detail::Of(b.high, a)) < 0.05f)) return !must;
        for (int a = 0; a < 3; ++a) { At<float>(at + a * 4) = detail::Of(s.low, a); At<float>(at + 0x10 + a * 4) = detail::Of(s.high, a); }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
/// Where the game looks to know whether it is on the screen. Nothing of the world has it yet.
inline const char* FitBoxes(const Building& b, uintptr_t shape) {
    uintptr_t level = 0, levels = 0, model = 0, boxes = 0;
    uint16_t count = 0, parts = 0;
    if (!PutBox(shape + 0x30, b, true)) return "its box is another";
    const Vec middle{(b.shape->low.x + b.shape->high.x) / 2, (b.shape->low.y + b.shape->high.y) / 2, (b.shape->low.z + b.shape->high.z) / 2};
    const float ball[4] = {middle.x, middle.y, middle.z, blocks::Size(blocks::Less(b.shape->high, middle))};
    Patch sphere[4];
    for (int i = 0; i < 4; ++i) { sphere[i].at = shape + 0x20 + uintptr_t(i) * 4; std::memcpy(&sphere[i].value, &ball[i], 4); }
    if (!Write(sphere, 4)) return "its box cannot be changed";
    if (!Peek(shape + 0x50, level) || level == 0 || !Peek(level, levels) || !Peek(level + 8, count) || count != 1 || !Peek(levels, model) || model == 0 || !Peek(model + 0x10, parts) || parts != 1) return "it has other pieces";
    if (Peek(model + 0x18, boxes) && boxes != 0 && !PutBox(boxes, b, true)) return "the box of its piece is another";
    return PutBox(b.corners + 0x50, b, false) ? nullptr : "the box of its corners cannot be changed";
}
inline uintptr_t __fastcall OnPlace(uintptr_t store, uint32_t slot, uintptr_t resource) {
    Seat* seat = nullptr;
    if (store == s_base + kShapes && t_building == nullptr)
        for (size_t i = 0, n = s_count.load(std::memory_order_acquire); i < n && !seat; ++i) if (s_seats[i].slot == (slot & kNone)) seat = &s_seats[i];
    const Content* const content = seat ? seat->content.load(std::memory_order_acquire) : nullptr;
    if (!content) {
        const uintptr_t is = s_place(store, slot, resource);
        if (seat) { seat->built.store(nullptr, std::memory_order_relaxed); seat->times.fetch_add(1, std::memory_order_release); }
        return is;
    }
    static std::mutex s_words;
    Building b;
    b.shape = &content->shape;
    const uintptr_t shape = ShapeOf(resource, *seat, b.low, b.high);
    if (shape == 0) b.why = "its shape is another";
    t_building = &b;
    const uintptr_t is = s_place(store, slot, resource);
    t_building = nullptr;
    const char* why = nullptr;
    if (b.why.empty() && b.step != 2) b.why = "its blocks did not come";
    if (b.why.empty() && (why = FitBoxes(b, shape)) != nullptr) b.why = why;
    if (!b.why.empty()) {
        // One reason for all of them: they have the same lender.
        static char s_why[128];
        const std::lock_guard<std::mutex> lock(s_words);
        if (s_why[0] == 0) strncpy_s(s_why, b.why.c_str(), _TRUNCATE);
        why = s_why;
    } else s_built.fetch_add(1, std::memory_order_relaxed);
    seat->wrong.store(why, std::memory_order_relaxed);
    seat->built.store(content, std::memory_order_relaxed);
    seat->times.fetch_add(1, std::memory_order_release);
    return is;
}

}  // namespace scarlett::ownmodel::game
