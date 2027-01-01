// SPDX-License-Identifier: Apache-2.0
// The clothes of this game with the numbers of FiveM: a place of the body, which piece and which look of that piece. The game has its
// clothes by category and every player has the same ones, so the numbers are made here: the pieces that a shop can sell to that body, in
// the order of their hash. This file has the rules and reads the tables of the game. ScriptWorldClothes.h has the functions.
#pragma once

#include "WardrobeCatalog.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace scarlett::clothes {

enum Body : uint8_t { kMale = 1, kFemale = 2 };
enum Cover : uint8_t { kTorso = 1, kLegs = 2, kFeet = 4 };

/// The places of FiveM one after another: the twelve components and then the eight props.
inline constexpr size_t kComponents = 12, kProps = 8, kPlaces = kComponents + kProps, kNowhere = kPlaces;
inline constexpr uint32_t kBase = 0x44E21C90;  // "base": how every piece is worn when nobody says another thing

inline constexpr uint32_t HashOf(const char* text) {
    uint32_t h = 0;
    for (; *text != 0; ++text) { h += uint8_t(*text >= 'A' && *text <= 'Z' ? *text + 32 : *text); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; return h + (h << 15);
}
inline constexpr uint64_t KeyOf(uint32_t item, uint32_t look) { return uint64_t(look) << 32 | item; }
inline constexpr uint32_t LookOf(uint64_t key) { return uint32_t(key >> 32) == 0 ? kBase : uint32_t(key >> 32); }
inline constexpr bool SameKey(uint64_t a, uint64_t b) { return uint32_t(a) == uint32_t(b) && LookOf(a) == LookOf(b); }

// ---------------------------------------------------------------- where each category goes

struct Kind { const char* name; size_t place; uint8_t covers; };
inline constexpr size_t Prop(size_t n) { return kComponents + n; }

/// The categories of the game whose name is known. The ones that FiveM has no place for are here so that the log can say their name.
/// The face, the hair and the arms (0, 2 and 3) are not clothes in this game.
inline constexpr Kind kKinds[] = {
    {"masks", 1, 0}, {"bandanas", 1, 0},
    {"pants", 4, kLegs}, {"shorts", 4, kLegs}, {"skirts", 4, kLegs},
    {"backpacks", 5, 0}, {"handbags", 5, 0}, {"dufflebags", 5, 0}, {"parachutes", 5, 0},
    {"shoes", 6, kFeet}, {"boots", 6, kFeet},
    {"neckwear", 7, 0}, {"necklaces", 7, 0},
    {"tshirts", 8, kTorso}, {"tanktops", 8, kTorso},
    {"armortorso", 9, 0},
    {"badges", 10, 0}, {"patches", 10, 0}, {"pins", 10, 0},
    {"shirts", 11, kTorso}, {"sweatshirts", 11, kTorso}, {"hoodies", 11, kTorso}, {"jackets", 11, kTorso}, {"coats", 11, kTorso}, {"dress", 11, kTorso | kLegs},
    {"vests", 11, 0}, {"gilets", 11, 0},
    {"hats", Prop(0), 0}, {"helmets", Prop(0), 0}, {"shades", Prop(1), 0}, {"goggles", Prop(1), 0}, {"headphones", Prop(2), 0}, {"watches", Prop(6), 0}, {"bracelets", Prop(7), 0},
    {"costume", kNowhere, kTorso | kLegs},
    {"socks", kNowhere, 0}, {"gloves", kNowhere, 0}, {"armorarm", kNowhere, 0}, {"armorleg", kNowhere, 0}, {"haircaps", kNowhere, 0}, {"hairaccessories", kNowhere, 0}, {"rings", kNowhere, 0},
    {"piercings", kNowhere, 0}, {"beltbuckles", kNowhere, 0}, {"suspenders", kNowhere, 0}, {"aprons", kNowhere, 0}, {"holstersshoulder", kNowhere, 0}, {"holstersleg", kNowhere, 0},
    {"holstersarm", kNowhere, 0}, {"slings", kNowhere, 0}, {"cycling", kNowhere, 0}, {"undies", kNowhere, 0}, {"bras", kNowhere, 0}, {"basetops", kNowhere, 0}, {"basebottoms", kNowhere, 0},
    {"bodyuppers", kNowhere, 0}, {"bodylowers", kNowhere, 0},
};
inline constexpr size_t kUnknownKind = std::size(kKinds);

/// Which one of kKinds it is. The game also has an "alt" and a "proxy" of most of them: they go in the same place, but they have no number.
struct KindIs { size_t kind = kUnknownKind; bool plain = false; };
inline KindIs KindOf(uint32_t category) {
    static const std::map<uint32_t, KindIs> all = [] {
        std::map<uint32_t, KindIs> out;
        for (size_t i = 0; i < std::size(kKinds); ++i)
            for (const char* before : {"", "alt", "proxy"}) out[HashOf((std::string(before) + kKinds[i].name).c_str())] = {i, *before == 0};
        return out;
    }();
    const auto it = all.find(category);
    return it == all.end() ? KindIs{} : it->second;
}
inline size_t PlaceOf(uint32_t category) { const KindIs k = KindOf(category); return k.kind == kUnknownKind ? kNowhere : kKinds[k.kind].place; }
inline uint8_t CoversOf(uint32_t category) { const KindIs k = KindOf(category); return k.kind == kUnknownKind ? uint8_t(0) : kKinds[k.kind].covers; }

// ---------------------------------------------------------------- what the game has

struct Piece { uint32_t item = 0, category = 0; uint8_t bodies = 0; std::vector<uint32_t> looks; };
/// The pieces that a body can buy, by their hash, and what has to be said of them in the log.
struct Found {
    std::vector<Piece> pieces;
    std::map<uint32_t, uint32_t> homeless;  // category -> how many pieces have no place in FiveM
    uint32_t rows = 0, locked = 0, families = 0;
    bool brief = false;      // the list that the plugin carries, and not the tables of the game
    std::string why;         // and why
    double ms = 0;           // what it took, in all of its frames
    int frames = 0;
};

/// A few pieces of each kind that the plugin knows by heart, for when the tables of the game cannot be read.
inline Found Brief(const std::string& why) {
    struct Same { uint8_t cat; const char* name; };
    static constexpr Same kSame[] = {{9, "tshirts"}, {10, "shirts"}, {11, "hoodies"}, {12, "jackets"}, {14, "pants"}, {15, "shorts"}, {16, "shoes"}, {18, "hats"}, {19, "masks"}, {20, "shades"}, {21, "necklaces"}, {24, "armortorso"}};
    std::map<uint32_t, Piece> all;
    for (const auto& e : wardrobe::kEntries)
        for (const Same& s : kSame)
            if (s.cat == e.cat) { Piece& p = all[e.hash]; p.item = e.hash; p.category = HashOf(s.name); p.bodies |= e.gender; p.looks = {kBase}; }
    Found out;
    out.brief = true;
    out.why = why;
    for (auto& p : all) out.pieces.push_back(std::move(p.second));
    return out;
}

/// The tables of the game, as its own code reads them: 0x65FB0 (a piece of the catalogue by its hash, in one of its lists), 0x3E47940 (whether
/// a piece has that look, in itself or in the one that it comes from) and 0x3E9F290 (whether a thing of the shops has that mark).
struct Look { uint32_t name; uint8_t a[0x2C]; uintptr_t parts; uint16_t partCount; uint8_t b[0x7E]; };
struct Row { uint32_t item, parent, room, lookCount; uintptr_t looks; uint32_t category; uint8_t rest[0x3C]; };
struct List { uintptr_t code; uint32_t room, count; uintptr_t rows; uint8_t index[0x10]; uint8_t ready, rest[7]; };
struct Thing { uint32_t item, a[13]; uintptr_t marks; uint16_t markCount; uint8_t b[0x26]; };
static_assert(sizeof(Look) == 0xB8 && offsetof(Look, parts) == 0x30 && offsetof(Look, partCount) == 0x38, "the layout of the game");
static_assert(sizeof(Row) == 0x58 && offsetof(Row, looks) == 0x10 && offsetof(Row, category) == 0x18, "the layout of the game");
static_assert(sizeof(List) == 0x30 && offsetof(List, rows) == 0x10 && offsetof(List, ready) == 0x28, "the layout of the game");
static_assert(sizeof(Thing) == 0x68 && offsetof(Thing, marks) == 0x38 && offsetof(Thing, markCount) == 0x40, "the layout of the game");
inline constexpr uint32_t kForMale = 0xBA83522E, kForFemale = 0x207EC4AF;  // marks: the game looks for one or the other by what 0x2144BF0 (IS_PED_MALE) reads
inline constexpr uint32_t kLockedPart = 0x92F4B557;                        // a look with it is not put on until the story gives it

struct Tables { uintptr_t list = 0, things = 0; uint32_t thingCount = 0; };
inline constexpr uint32_t kLists = 0x0AB566C0, kThings = 0x0ABB75A0, kThingsAt = 0x58, kLeastRows = 1000;

inline bool Copy(void* to, uintptr_t from, size_t size) noexcept {
    if (from < 0x10000) return false;
    __try { std::memcpy(to, reinterpret_cast<const void*>(from), size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

/// Whether the code of the game that reads those tables is the one that was studied.
inline bool SameCode(uintptr_t base) {
    struct Sign { uint32_t at; uint8_t size; uint8_t code[20]; };
    static constexpr Sign kSigns[] = {
        {0x00065FB0, 17, {0x0F, 0xB6, 0xC1, 0x48, 0x8D, 0x0C, 0x40, 0xC1, 0xE1, 0x04, 0x48, 0x03, 0x0D, 0xFF, 0x06, 0xAF, 0x0A}},
        {0x03E24460, 9, {0x56, 0x57, 0x53, 0x80, 0x79, 0x28, 0x01, 0x0F, 0x85}},
        {0x03E2452C, 8, {0x48, 0x6B, 0xC0, 0x58, 0x48, 0x03, 0x41, 0x10}},
        {0x03E47955, 20, {0x48, 0x63, 0x50, 0x0C, 0x48, 0x85, 0xD2, 0x7E, 0x20, 0x48, 0x8B, 0x48, 0x10, 0x48, 0x69, 0xD2, 0xB8, 0x00, 0x00, 0x00}},
        {0x01AAA8B4, 7, {0x81, 0x78, 0x18, 0x67, 0xC0, 0x25, 0x99}},
        {0x03E49A1C, 8, {0x42, 0x81, 0x3C, 0x09, 0x57, 0xB5, 0xF4, 0x92}},
        {0x03E9F2A9, 7, {0x48, 0x8B, 0x0D, 0xF0, 0x82, 0xD1, 0x06}},
        {0x00B1EDA7, 18, {0x48, 0x85, 0xFF, 0x74, 0x4C, 0x0F, 0xB7, 0x4F, 0x60, 0x48, 0x85, 0xC9, 0x74, 0x43, 0x48, 0x8B, 0x57, 0x58}},
        {0x02F7FD07, 7, {0x81, 0x3C, 0xD1, 0x2E, 0x52, 0x83, 0xBA}},
        {0x02F7FD25, 7, {0x81, 0x3C, 0xD1, 0xAF, 0xC4, 0x7E, 0x20}},
    };
    for (const Sign& s : kSigns) { uint8_t there[20]{}; if (!Copy(there, base + s.at, s.size) || std::memcmp(there, s.code, s.size) != 0) return false; }
    return true;
}
/// Nothing while the game has not filled them.
inline bool TablesOf(uintptr_t base, Tables& out) {
    uintptr_t shop = 0;
    uint16_t count = 0;
    if (!Copy(&out.list, base + kLists, 8) || !Copy(&shop, base + kThings, 8) || !Copy(&out.things, shop + kThingsAt, 8) || !Copy(&count, shop + kThingsAt + 8, 2)) return false;
    out.thingCount = count;
    return out.list != 0 && out.things != 0 && count >= kLeastRows;
}

// ---------------------------------------------------------------- the walk

/// Goes over the whole catalogue a little each time. First where each piece is, then the things of the shops in the order of their hash,
/// which are the same in every computer (the catalogue also has what the models that are loaded now bring), and then the looks of each one.
class Walk {
public:
    static constexpr uint32_t kMostRows = 200000, kPart = 256;
    static constexpr int kMostAgain = 3, kMostParents = 8, kMostLooks = 32, kMostParts = 64, kMostMarks = 64;
    uint32_t leastRows = kLeastRows, leastPieces = 50;

    enum class State : uint8_t { Idle, Rows, Things, Looks, Done, Failed };
    State Now() const { return state_; }
    bool Over() const { return state_ == State::Done || state_ == State::Failed; }
    Found& Result() { return found_; }

    /// @param ms how long it may take. Without it, until the end. True when it is over.
    bool Step(const Tables& t, double ms) {
        using Clock = std::chrono::steady_clock;
        const auto from = Clock::now();
        const auto spent = [&] { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
        if (!Over()) ++found_.frames;
        while (!Over() && Part(t)) if (ms > 0 && spent() >= ms) break;
        found_.ms += spent();
        return Over();
    }

    /// The category of each one, zero if it is not in the catalogue. What came after the walk is looked for once.
    std::vector<uint32_t> KindsOf(const Tables& t, const std::vector<uint64_t>& keys) {
        std::vector<uint32_t> out;
        std::set<uint32_t> lacks;
        for (const uint64_t k : keys) if (const uint32_t item = uint32_t(k); SpotOf(item) == nullptr && late_.count(item) == 0) lacks.insert(item);
        List list;
        if (!lacks.empty() && Copy(&list, t.list, sizeof(list)) && list.count <= kMostRows) {
            for (const uint32_t item : lacks) late_[item] = 0;
            for (uint32_t i = 0; i < list.count; i += kPart) {
                const uint32_t n = (std::min)(kPart, list.count - i);
                if (!Copy(part_.data(), list.rows + i * sizeof(Row), n * sizeof(Row))) break;
                for (uint32_t k = 0; k < n; ++k) if (lacks.count(part_[k].item) != 0) late_[part_[k].item] = part_[k].category;
            }
            if (late_.size() > 4096) late_.clear();
        }
        for (const uint64_t k : keys) {
            const Spot* s = SpotOf(uint32_t(k));
            const auto l = late_.find(uint32_t(k));
            out.push_back(s != nullptr ? s->category : l != late_.end() ? l->second : 0);
        }
        return out;
    }

private:
    struct Spot { uint32_t item = 0, at = 0, category = 0; };

    const Spot* SpotOf(uint32_t item) const {
        if (spots_.empty() || item == 0) return nullptr;
        for (size_t i = item & (spots_.size() - 1);; i = (i + 1) & (spots_.size() - 1)) {
            if (spots_[i].item == item) return &spots_[i];
            if (spots_[i].item == 0) return nullptr;
        }
    }
    bool Fail(const char* why) { state_ = State::Failed; found_.why = why; spots_.clear(); return false; }

    /// One part of the work. False when there is no more.
    bool Part(const Tables& t) {
        switch (state_) {
            case State::Idle: return Begin(t);
            case State::Rows: return Rows(t);
            case State::Things: return Things(t);
            case State::Looks: return Looks(t);
            default: return false;
        }
    }
    bool Begin(const Tables& t) {
        if (!Copy(&list_, t.list, sizeof(list_)) || list_.ready != 1) return Fail("the catalogue of the game is not ready");
        if (list_.count < leastRows || list_.count > kMostRows || list_.room < list_.count) return Fail("the catalogue of the game does not have a size that makes sense");
        size_t room = 1024;
        while (room < size_t(list_.count) * 2) room *= 2;
        spots_.assign(room, Spot{});
        at_ = 0;
        state_ = State::Rows;
        return true;
    }
    bool Rows(const Tables& t) {
        const uint32_t n = (std::min)(kPart, list_.count - at_);
        if (!Copy(part_.data(), list_.rows + at_ * sizeof(Row), n * sizeof(Row))) return Fail("the catalogue of the game could not be read");
        for (uint32_t i = 0; i < n; ++i) {
            const Row& r = part_[i];
            if (r.item == 0) continue;
            size_t k = r.item & (spots_.size() - 1);
            while (spots_[k].item != 0 && spots_[k].item != r.item) k = (k + 1) & (spots_.size() - 1);
            if (spots_[k].item == 0) spots_[k] = {r.item, at_ + i, r.category};
        }
        if ((at_ += n) < list_.count) return true;
        // A model that came or went in the middle can have moved some of them.
        List now;
        if (!Copy(&now, t.list, sizeof(now))) return Fail("the catalogue of the game could not be read");
        if ((now.rows != list_.rows || now.count != list_.count) && ++again_ <= kMostAgain) { state_ = State::Idle; return true; }
        found_.rows = list_.count;
        at_ = 0;
        state_ = State::Things;
        return true;
    }
    bool Things(const Tables& t) {
        const uint32_t n = (std::min)(kPart, t.thingCount - at_);
        std::array<Thing, kPart>& things = things_;
        if (!Copy(things.data(), t.things + at_ * sizeof(Thing), n * sizeof(Thing))) return Fail("the things of the shops could not be read");
        for (uint32_t i = 0; i < n; ++i) {
            const Spot* const s = SpotOf(things[i].item);
            if (s == nullptr || (last_ != 0 && things[i].item <= last_)) continue;
            uint32_t marks[kMostMarks][2]{};
            const uint32_t count = (std::min)(uint32_t(things[i].markCount), uint32_t(kMostMarks));
            if (count == 0 || !Copy(marks, things[i].marks, count * sizeof(marks[0]))) continue;
            Piece p;
            for (uint32_t m = 0; m < count; ++m) p.bodies |= marks[m][0] == kForMale ? uint8_t(kMale) : marks[m][0] == kForFemale ? uint8_t(kFemale) : uint8_t(0);
            if (p.bodies == 0) continue;
            last_ = things[i].item;
            const KindIs kind = KindOf(s->category);
            if (kind.kind == kUnknownKind || !kind.plain || kKinds[kind.kind].place == kNowhere) { ++found_.homeless[s->category]; continue; }
            p.item = s->item;
            p.category = s->category;
            found_.pieces.push_back(std::move(p));
        }
        if ((at_ += n) < t.thingCount) return true;
        if (found_.pieces.size() < leastPieces) return Fail("the clothes of the shops were not where they should be");
        at_ = kept_ = 0;
        state_ = State::Looks;
        return true;
    }
    /// The looks of some pieces, of their own and of the ones that they come from, without the ones that the story has not given yet.
    bool Looks(const Tables&) {
        for (int n = 0; n < 16 && at_ < found_.pieces.size(); ++n, ++at_) {
            Piece p = std::move(found_.pieces[at_]);
            std::map<uint32_t, bool> looks;  // and whether it is locked
            uint32_t item = p.item;
            for (int up = 0; item != 0 && up < kMostParents; ++up) {
                const Spot* const s = SpotOf(item);
                Row r;
                if (s == nullptr || !Copy(&r, list_.rows + s->at * sizeof(Row), sizeof(r)) || r.item != item) break;
                if (up == 0 && r.parent != 0) parents_.insert(r.parent);
                item = r.parent;
                Look own[kMostLooks];
                const uint32_t count = (std::min)(r.lookCount, uint32_t(kMostLooks));
                if (count == 0 || !Copy(own, r.looks, count * sizeof(Look))) continue;
                for (uint32_t i = 0; i < count; ++i) { bool& shut = looks[own[i].name]; shut = shut || Locked(own[i]); }
            }
            for (const auto& l : looks) if (l.first != 0 && !l.second) p.looks.push_back(l.first);
            if (const auto base = std::find(p.looks.begin(), p.looks.end(), kBase); base != p.looks.end()) std::rotate(p.looks.begin(), base, base + 1);
            if (p.looks.empty()) { ++found_.locked; continue; }
            found_.pieces[kept_++] = std::move(p);
        }
        if (at_ < found_.pieces.size()) return true;
        found_.pieces.resize(kept_);
        found_.families = uint32_t(parents_.size());
        if (kept_ < leastPieces) return Fail("the pieces of the game did not say how they are worn");
        state_ = State::Done;
        return false;
    }
    static bool Locked(const Look& l) {
        uint32_t parts[kMostParts][4];
        const uint32_t count = (std::min)(uint32_t(l.partCount), uint32_t(kMostParts));
        if (count == 0 || !Copy(parts, l.parts, count * sizeof(parts[0]))) return false;
        for (uint32_t i = 0; i < count; ++i) if (parts[i][0] == kLockedPart) return true;
        return false;
    }

    State state_ = State::Idle;
    List list_{};
    uint32_t at_ = 0, kept_ = 0, last_ = 0;
    int again_ = 0;
    std::vector<Spot> spots_;
    std::vector<Row> part_ = std::vector<Row>(kPart);
    std::array<Thing, kPart> things_{};
    std::set<uint32_t> parents_;
    std::map<uint32_t, uint32_t> late_;
    Found found_;
};

/// The walk in the real game: nothing until its tables are there. What cannot be read is replaced by the list that the plugin carries.
class Reader {
public:
    static constexpr uint64_t kPatienceMs = 20000, kLookMs = 250;
    static constexpr double kFrameMs = 0.4;
    /// @param all now, and not a little in this frame
    const Found* Step(uintptr_t base, uint64_t now, bool all) {
        if (ready_) return &*ready_;
        if (base == 0) return nullptr;
        if (since_ == 0) {
            since_ = now;
            if (!SameCode(base)) return Settle(Brief("this game does not keep its clothes where they were studied"));
        }
        if (walk_.Now() == Walk::State::Idle && !walking_) {
            if (!all && now < next_) return nullptr;
            next_ = now + kLookMs;
            List list{};
            if (!TablesOf(base, tables_) || !Copy(&list, tables_.list, sizeof(list)) || list.ready != 1 || list.count < walk_.leastRows)
                return now - since_ > kPatienceMs ? Settle(Brief("the game did not fill its tables")) : nullptr;
            walking_ = true;
        }
        if (!walk_.Step(tables_, all ? 0 : kFrameMs)) return nullptr;
        return Settle(walk_.Now() == Walk::State::Done ? std::move(walk_.Result()) : Brief(walk_.Result().why));
    }
    std::vector<uint32_t> KindsOf(const std::vector<uint64_t>& keys) {
        if (ready_ && !ready_->brief) return walk_.KindsOf(tables_, keys);
        return std::vector<uint32_t>(keys.size());
    }

private:
    const Found* Settle(Found f) { ready_.emplace(std::move(f)); return &*ready_; }

    Walk walk_;
    Tables tables_;
    std::optional<Found> ready_;
    bool walking_ = false;
    uint64_t since_ = 0, next_ = 0;
};

// ---------------------------------------------------------------- the numbers

/// What the owner of the server says that some numbers are. It counts more than what is made here.
class Chosen {
public:
    static constexpr size_t kMost = 8192;
    static constexpr int kMostNumber = 9999, kMostTexture = 255;
    /// @param key zero: nothing in that place
    void Put(size_t place, uint8_t bodies, int drawable, int texture, uint64_t key) {
        for (const uint8_t body : {uint8_t(kMale), uint8_t(kFemale)}) if ((bodies & body) != 0) all_[{place, body}][drawable][texture] = key;
        ++size_;
    }
    size_t Size() const { return size_; }
    int Count(size_t place, uint8_t body) const { const auto* in = In(place, body); return in == nullptr || in->empty() ? 0 : in->rbegin()->first + 1; }
    int Textures(size_t place, uint8_t body, int drawable) const { const auto* one = One(place, body, drawable); return one == nullptr ? 0 : one->rbegin()->first + 1; }
    std::optional<uint64_t> At(size_t place, uint8_t body, int drawable, int texture) const {
        const auto* one = One(place, body, drawable);
        if (one == nullptr) return std::nullopt;
        const auto it = one->find(texture);
        return it == one->end() ? std::nullopt : std::optional<uint64_t>(it->second);
    }
    /// The first number that is that piece.
    bool Find(uint64_t key, size_t place, uint8_t body, int& drawable, int& texture) const {
        const auto it = numbers_.find({place, body, uint32_t(key), LookOf(key)});
        if (it == numbers_.end()) return false;
        drawable = it->second.first;
        texture = it->second.second;
        return true;
    }
    /// The place where the owner puts that piece, whatever its look is.
    size_t PlaceOf(uint32_t item, uint8_t body) const { const auto it = places_.find({body, item}); return it == places_.end() ? kNowhere : it->second; }
    std::set<uint32_t> Items() const { std::set<uint32_t> out; for (const auto& p : places_) out.insert(p.first.second); return out; }
    /// After the last Put: each piece with its first number.
    void Index() {
        numbers_.clear();
        places_.clear();
        for (const auto& p : all_)
            for (const auto& d : p.second)
                for (const auto& t : d.second)
                    if (t.second != 0) {
                        numbers_.emplace(std::tuple(p.first.first, p.first.second, uint32_t(t.second), LookOf(t.second)), std::pair(d.first, t.first));
                        places_.emplace(std::pair(p.first.second, uint32_t(t.second)), p.first.first);
                    }
    }

private:
    using Drawables = std::map<int, std::map<int, uint64_t>>;
    const Drawables* In(size_t place, uint8_t body) const { const auto it = all_.find({place, body}); return it == all_.end() ? nullptr : &it->second; }
    const std::map<int, uint64_t>* One(size_t place, uint8_t body, int drawable) const {
        const auto* in = In(place, body);
        if (in == nullptr) return nullptr;
        const auto it = in->find(drawable);
        return it == in->end() ? nullptr : &it->second;
    }
    std::map<std::pair<size_t, uint8_t>, Drawables> all_;
    std::map<std::tuple<size_t, uint8_t, uint32_t, uint32_t>, std::pair<int, int>> numbers_;  // place, body, piece and look
    std::map<std::pair<uint8_t, uint32_t>, size_t> places_;
    size_t size_ = 0;
};

/// Number 0 of a component is nothing and its pieces begin in 1. In a prop nothing is -1 and they begin in 0, except the glasses: number 0
/// of the ones of FiveM is no glasses, and the resources count on it.
class Wardrobe {
public:
    void Fill(const Found& found) {
        for (auto& b : by_) for (auto& p : b) p.clear();
        brief_.clear();
        for (const Piece& p : found.pieces)
            if (const size_t place = clothes::PlaceOf(p.category); place != kNowhere)
                for (const int b : {0, 1}) if ((p.bodies & (1 << b)) != 0) by_[b][place].push_back(&p);
        if (found.brief) for (const Piece& p : found.pieces) brief_[p.item] = p.category;
        full_ = true;
    }
    bool Full() const { return full_; }
    void Choose(Chosen chosen) { chosen_ = std::move(chosen); chosen_.Index(); }
    const Chosen& Choice() const { return chosen_; }

    static int First(size_t place) { return place < kComponents || place == Prop(1) ? 1 : 0; }
    const std::vector<const Piece*>& Of(size_t place, uint8_t body) const { return by_[body == kFemale ? 1 : 0][place]; }
    int Count(size_t place, uint8_t body) const {
        const size_t own = Of(place, body).size();
        return (std::max)(own == 0 ? 0 : int(own) + First(place), chosen_.Count(place, body));
    }
    int Textures(size_t place, uint8_t body, int drawable) const {
        if (const int said = chosen_.Textures(place, body, drawable); said > 0) return said;
        if (const Piece* p = PieceAt(place, body, drawable)) return int(p->looks.size());
        return drawable == 0 && First(place) == 1 && Count(place, body) > 0 ? 1 : 0;
    }
    /// Zero is nothing in that place. Without a value, that number does not exist. A look that is not there is the usual one.
    std::optional<uint64_t> At(size_t place, uint8_t body, int drawable, int texture) const {
        if (chosen_.Textures(place, body, drawable) > 0) { const auto said = chosen_.At(place, body, drawable, texture); return said ? said : chosen_.At(place, body, drawable, 0); }
        if (drawable < First(place)) return drawable == 0 || (drawable == -1 && place >= kComponents) ? std::optional<uint64_t>(0) : std::nullopt;
        const Piece* p = PieceAt(place, body, drawable);
        if (p == nullptr) return std::nullopt;
        return KeyOf(p->item, p->looks[texture >= 0 && size_t(texture) < p->looks.size() ? size_t(texture) : 0]);
    }
    bool Find(uint64_t key, size_t place, uint8_t body, int& drawable, int& texture) const {
        if (chosen_.Find(key, place, body, drawable, texture)) return true;
        const auto& in = Of(place, body);
        const auto it = std::lower_bound(in.begin(), in.end(), uint32_t(key), [](const Piece* p, uint32_t item) { return p->item < item; });
        if (it == in.end() || (*it)->item != uint32_t(key)) return false;
        const auto l = std::find((*it)->looks.begin(), (*it)->looks.end(), LookOf(key));
        drawable = int(it - in.begin()) + First(place);
        texture = l == (*it)->looks.end() ? 0 : int(l - (*it)->looks.begin());
        return true;
    }
    /// Only the ones of the short list.
    uint32_t KindOfPiece(uint32_t item) const { const auto it = brief_.find(item); return it == brief_.end() ? 0 : it->second; }
    size_t PlaceOf(uint32_t item, uint32_t category, uint8_t body) const { const size_t said = chosen_.PlaceOf(item, body); return said != kNowhere ? said : clothes::PlaceOf(category); }

private:
    const Piece* PieceAt(size_t place, uint8_t body, int drawable) const {
        const auto& in = Of(place, body);
        const int i = drawable - First(place);
        return i >= 0 && size_t(i) < in.size() ? in[size_t(i)] : nullptr;
    }
    std::array<std::array<std::vector<const Piece*>, kPlaces>, 2> by_;
    std::map<uint32_t, uint32_t> brief_;
    Chosen chosen_;
    bool full_ = false;
};

// ---------------------------------------------------------------- one change of clothes

struct Change {
    std::vector<uint64_t> keys;  // everything that is worn afterwards, or only what is put on
    bool whole = false, nothing = false;
    std::set<size_t> kept;       // where something stays because without it the torso, the legs or the feet would have nothing
};

/// All that was asked for in different places, at once. Nobody is left without anything on the torso, the legs or the feet.
/// @param all `worn` is not on yet, and it goes on too
inline Change Plan(const Wardrobe& w, uint8_t body, const std::vector<uint64_t>& worn, const std::vector<uint32_t>& kinds, const std::map<size_t, uint64_t>& want, const std::map<uint64_t, uint32_t>& kindsOfNew, bool all = false) {
    Change out;
    const auto newKind = [&](uint64_t k) { const auto it = kindsOfNew.find(k); return it == kindsOfNew.end() ? 0u : it->second; };
    struct One { uint64_t key; uint32_t kind; size_t place; bool stays; };
    std::vector<One> has;
    std::set<size_t> there;  // what was asked for and is already on
    for (size_t i = 0; i < worn.size(); ++i) {
        One o{worn[i], i < kinds.size() ? kinds[i] : 0, 0, true};
        o.place = w.PlaceOf(uint32_t(o.key), o.kind, body);
        if (const auto it = want.find(o.place); it != want.end()) { o.stays = it->second != 0 && SameKey(it->second, o.key); if (o.stays) there.insert(o.place); }
        for (const auto& n : want) if (n.second != 0 && uint32_t(n.second) == uint32_t(o.key) && !SameKey(n.second, o.key)) o.stays = false;
        has.push_back(o);
    }
    uint8_t before = 0, after = 0;
    for (const One& o : has) { before |= CoversOf(o.kind); if (o.stays) after |= CoversOf(o.kind); }
    for (const auto& n : want) if (n.second != 0) after |= CoversOf(newKind(n.second));
    for (One& o : has)
        if (!o.stays && (CoversOf(o.kind) & before & ~after) != 0 && (want.count(o.place) == 0 || uint32_t(want.at(o.place)) != uint32_t(o.key))) { o.stays = true; after |= CoversOf(o.kind); out.kept.insert(o.place); }
    std::vector<uint64_t> fresh;
    for (const auto& n : want) if (n.second != 0 && there.count(n.first) == 0) fresh.push_back(n.second);
    bool off = false;
    for (const One& o : has) {
        if (o.stays) { out.keys.push_back(o.key); continue; }
        // The game takes off by itself the one of the same category.
        const auto it = want.find(o.place);
        off = off || it == want.end() || it->second == 0 || o.kind == 0 || newKind(it->second) != o.kind;
    }
    out.nothing = !off && !all && fresh.empty();
    out.whole = off || all;
    if (out.whole) out.keys.insert(out.keys.end(), fresh.begin(), fresh.end()); else out.keys = fresh;
    return out;
}

/// A line of the log for each thing that is worth knowing of the walk. Two computers with the same game say the same numbers.
inline std::vector<std::string> Told(const Found& f, const Wardrobe& w) {
    char line[256];
    uint32_t sum = 2166136261u;
    for (const Piece& p : f.pieces) { for (const uint32_t v : {p.item, p.category, uint32_t(p.bodies)}) sum = (sum ^ v) * 16777619u; for (const uint32_t l : p.looks) sum = (sum ^ l) * 16777619u; }
    std::vector<std::string> out;
    std::snprintf(line, sizeof(line), "%zu pieces with a number, sign %08X; %u rows, %u locked, %u families; %.1f ms in %d frames", f.pieces.size(), sum, f.rows, f.locked, f.families, f.ms, f.frames);
    out.push_back(f.brief ? "the short list of the plugin, because " + f.why + ": " + std::to_string(f.pieces.size()) + " pieces" : line);
    std::string places;
    for (size_t p = 0; p < kPlaces; ++p) {
        const size_t he = w.Of(p, kMale).size(), she = w.Of(p, kFemale).size();
        if (he + she == 0) continue;
        std::snprintf(line, sizeof(line), "%s%s %zu: %zu/%zu", places.empty() ? "" : ", ", p < kComponents ? "component" : "prop", p < kComponents ? p : p - kComponents, he, she);
        places += line;
    }
    out.push_back("for the male and the female body, " + places);
    std::string named, unknown;
    for (const auto& h : f.homeless) {
        const KindIs k = KindOf(h.first);
        if (k.kind != kUnknownKind) { named += (named.empty() ? "" : ", ") + std::string(k.plain ? "" : "other ") + kKinds[k.kind].name + " " + std::to_string(h.second); continue; }
        std::snprintf(line, sizeof(line), "%s0x%08X %u", unknown.empty() ? "" : ", ", h.first, h.second);
        unknown += line;
    }
    if (!named.empty()) out.push_back("without a place in FiveM: " + named);
    if (!unknown.empty()) out.push_back("categories whose name is not known, left out: " + unknown);
    return out;
}

}  // namespace scarlett::clothes
