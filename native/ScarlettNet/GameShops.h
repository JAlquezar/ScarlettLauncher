// SPDX-License-Identifier: Apache-2.0
// The shops of the game: what each thing costs in them, and what the player eats and drinks.
#pragma once

#ifndef SCARLETT_FAKE_GAME
#include "InlineHook.h"
#include "Trial.h"
#endif

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace scarlett::shops {

// ---------------------------------------------------------------- what things cost

/// The table of costs, as 0x01907320 reads it: things in order of their number, each with its ways of paying, each with its coins.
inline constexpr uint32_t kCosts = 0x0ABB9AA8, kReadCost = 0x01907320;
inline constexpr uint8_t kReadCostCode[] = {0x56, 0x57, 0x53, 0x85, 0xD2, 0x0F, 0x88, 0xCE, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x05};
inline constexpr uint32_t kDollars = 0x7C407083;  // the coin that is money

struct Coin { uint32_t what, much; };
struct Way { uint32_t id, pad[3]; Coin* coins; uint16_t count; uint8_t rest[0x16]; };
struct Thing { uint32_t item, pad[5]; Way* ways; uint16_t count; uint8_t rest[6]; };
static_assert(sizeof(Coin) == 8 && sizeof(Way) == 0x30 && sizeof(Thing) == 0x28 && offsetof(Way, coins) == 0x10 && offsetof(Thing, ways) == 0x18, "the layout of the game");

class Prices {
public:
    static constexpr uint32_t kMost = 1000000000;
    static constexpr uint64_t kEveryMs = 1000;  // the game can make its table again

    /// thing -> dollars. The ones that are not there cost what the game says.
    void Want(std::map<uint32_t, uint32_t> prices) {
        if (prices == want_) return;
        want_ = std::move(prices);
        nextMs_ = 0;
    }
    /// @param table what is at kCosts
    void Step(const uint8_t* table, uint64_t now) {
        if ((want_.empty() && were_.empty()) || now < nextMs_ || table == nullptr) return;
        nextMs_ = now + kEveryMs;
        for (auto it = were_.begin(); it != were_.end();) {
            const auto wanted = want_.find(it->first.item);
            if (wanted != want_.end() && wanted->second == it->second.ours) { ++it; continue; }
            if (Coin* c = CoinAt(table, it->first); c != nullptr) Put(c, it->second.ours, it->second.was);
            it = were_.erase(it);
        }
        for (const auto& [item, dollars] : want_) {
            const Thing* t = Find(table, item);
            if (t == nullptr) continue;
            Key k{item, 0, 0};
            for (; k.way < 16; ++k.way)
                for (k.coin = 0; k.coin < 8; ++k.coin) {
                    Coin* c = CoinOf(t, k);
                    if (c == nullptr) break;
                    uint32_t was = 0;
                    if (!Dollars(c, was) || was == dollars) continue;
                    if (Put(c, was, dollars)) were_[k] = {was, dollars};
                }
        }
    }
    bool Idle() const { return want_.empty() && were_.empty(); }
    size_t Changed() const { return were_.size(); }

    /// The lowest price in dollars that it has now. Below zero, none.
    static int64_t Of(const uint8_t* table, uint32_t item) { const Thing* t = table == nullptr ? nullptr : Find(table, item); return t == nullptr ? -1 : Lowest(t); }
    /// The things that cost that, so that whoever sees a price in a shop finds which one it is.
    static std::vector<uint32_t> Costing(const uint8_t* table, uint32_t dollars, size_t most) {
        std::vector<uint32_t> out;
        if (table == nullptr) return out;
        const Thing* first = nullptr;
        size_t count = 0;
        if (!List(table, 0x30, first, count)) return out;
        for (size_t i = 0; i < count && out.size() < most; ++i) if (uint32_t item = 0; Lowest(first + i, &item) == int64_t(dollars)) out.push_back(item);
        return out;
    }
    static const uint8_t* Table(uintptr_t base) {
        __try { return std::memcmp(reinterpret_cast<const void*>(base + kReadCost), kReadCostCode, sizeof(kReadCostCode)) == 0 ? *reinterpret_cast<const uint8_t* const*>(base + kCosts) : nullptr; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }

private:
    struct Key { uint32_t item; int way, coin; bool operator<(const Key& o) const { return std::tie(item, way, coin) < std::tie(o.item, o.way, o.coin); } };
    struct Was { uint32_t was, ours; };

    static bool List(const uint8_t* table, size_t at, const Thing*& first, size_t& count) {
        __try { first = *reinterpret_cast<const Thing* const*>(table + at); count = *reinterpret_cast<const uint16_t*>(table + at + 8); return first != nullptr && count != 0; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    /// The game looks in two lists.
    static const Thing* Find(const uint8_t* table, uint32_t item) {
        for (const size_t at : {size_t(0x30), size_t(0x48)}) {
            const Thing* first = nullptr;
            size_t count = 0;
            if (!List(table, at, first, count)) continue;
            __try {
                size_t low = 0, high = count;
                while (low < high) { const size_t mid = (low + high) / 2; if (first[mid].item < item) low = mid + 1; else high = mid; }
                if (low < count && first[low].item == item) return first + low;
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return nullptr;
    }
    static Coin* CoinOf(const Thing* t, const Key& k) {
        __try { return k.way < t->count && k.coin < t->ways[k.way].count ? t->ways[k.way].coins + k.coin : nullptr; } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }
    static Coin* CoinAt(const uint8_t* table, const Key& k) { const Thing* t = Find(table, k.item); return t == nullptr ? nullptr : CoinOf(t, k); }
    static bool Dollars(const Coin* c, uint32_t& much) {
        __try { much = c->much; return c->what == kDollars; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    /// Only if it is still what it was: otherwise the game wrote another one.
    static bool Put(Coin* c, uint32_t was, uint32_t now) {
        __try { if (c->what != kDollars || c->much != was) return false; c->much = now; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    static int64_t Lowest(const Thing* t, uint32_t* item = nullptr) {
        int64_t low = -1;
        __try {
            if (item != nullptr) *item = t->item;
            for (int w = 0; w < t->count && w < 16; ++w)
                for (int c = 0; c < t->ways[w].count && c < 8; ++c)
                    if (const Coin& k = t->ways[w].coins[c]; k.what == kDollars && (low < 0 || int64_t(k.much) < low)) low = k.much;
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        return low;
    }

    std::map<uint32_t, uint32_t> want_;
    std::map<Key, Was> were_;
    uint64_t nextMs_ = 0;
};

inline Prices& ThePrices() { static Prices p; return p; }

// ---------------------------------------------------------------- what is eaten

struct Eaten { uint32_t item = 0, kind = 0; };
inline constexpr uint32_t kFood = 0xA34B1939, kDrink = 0x543652CE, kAlcohol = 0x003BDF3C;  // "food", "drink" and "alcoholicdrink"

inline const char* KindName(uint32_t kind) { return kind == kFood ? "food" : kind == kDrink ? "drink" : kind == kAlcohol ? "alcohol" : ""; }

/// From the thread of the game that writes its statistics to the one of the scripts.
class Table {
public:
    void Put(uint32_t item, uint32_t kind) {
        if (*KindName(kind) == 0) return;
        slots_[in_.fetch_add(1, std::memory_order_relaxed) % slots_.size()].store(uint64_t(item) << 32 | kind, std::memory_order_release);
    }
    /// One at a time. Each bite and each sip is one.
    bool Take(Eaten& out) {
        for (auto& s : slots_)
            if (const uint64_t v = s.exchange(0, std::memory_order_acq_rel); v != 0) { out = {uint32_t(v >> 32), uint32_t(v)}; return true; }
        return false;
    }

private:
    std::array<std::atomic<uint64_t>, 8> slots_{};
    std::atomic<uint32_t> in_{0};
};

inline Table& TheTable() { static Table t; return t; }

#ifndef SCARLETT_FAKE_GAME

/// (what was eaten, its number, whether it is food or drink). Two places call it, 0x01A85EB0 when an interaction ends, that first looks
/// whether the one who eats is the player, and the function 0x75799611F6C92911 of the scripts of the story.
inline constexpr uint32_t kEaten = 0x03332580;
inline constexpr uint8_t kEatenCode[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCB};

class Meals {
public:
    /// @returns what the log says about it
    static std::string Open(const std::wstring& directory, const std::string& version, uintptr_t base, ULONGLONG nowMs) {
        if (!tried_.Begin(directory, L"scarlett_meals.trial", version, nowMs)) return "the game closed twice while it was tried: with this version the resources do not know what is eaten";
        return hook_.Install(reinterpret_cast<uint8_t*>(base + kEaten), kEatenCode, sizeof(kEatenCode), reinterpret_cast<void*>(&OnEaten), reinterpret_cast<void**>(&eaten_))
            ? "the resources know what the player eats" : "this build is another one: the resources do not know what is eaten";
    }

private:
    using EatenFn = void(__fastcall*)(void* thing, uint32_t item, uint32_t kind);
    static void __fastcall OnEaten(void* thing, uint32_t item, uint32_t kind) { TheTable().Put(item, kind); eaten_(thing, item, kind); }

    static inline hook::InlineHook hook_;
    static inline EatenFn eaten_ = nullptr;
    static inline Tried tried_;
};

#endif

}  // namespace scarlett::shops
