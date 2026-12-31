// SPDX-License-Identifier: Apache-2.0
// The wallet and the bank of the game, so that its shops charge the money of the server. In a server the player has a profile of the game of
// their own for it (see OnlineSaveProfileService), so nothing of this touches the money of the story.
//
// The money is an object of the inventory, with its amount at +0x18, in some places: one is the wallet and two are the bank. Checked in the
// executable of 1.0.2.1; the idea of going through the inventory comes from VISE (see NOTICE.md). Before the first use the first bytes of each
// function are compared, and with another build of the game nothing is called.
#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace scarlett::game {

/// The functions of the game, by pointer, so that the checks run with invented ones.
struct WalletCalls {
    void* (*mine)() = nullptr;                                                         // the inventory of the player
    uint32_t (*ready)(uint32_t id, uint64_t store) = nullptr;                          // what is at +0x0C and at +0x10 of it
    const void* (*place)(uint32_t name) = nullptr;                                     // one of its places
    void (*each)(void* inventory, const void* place, void* use) = nullptr;             // goes through the groups of objects of a place
    void* (*find)(void* objects, uint16_t count, uint32_t name, uint32_t kind) = nullptr;
    void (*credit)(uint64_t owner, uint32_t* ticket, uint32_t name, int64_t amount, uint32_t reason, const uint8_t* flags) = nullptr;
    const uint32_t* noTicket = nullptr;
    int64_t (*cash)() = nullptr;
    int64_t (*bank)() = nullptr;
    int64_t (*stash)() = nullptr;
    int64_t (*all)() = nullptr;
    void (*tell)(int64_t all, int64_t cash, int64_t stash, int64_t bank) = nullptr;    // the counter of the game
    void *copy = nullptr, *destroy = nullptr;                                          // what "use" needs to be copied, that is nothing special
    bool Any() const { return mine != nullptr; }
};

class Wallet {
public:
    static constexpr int64_t kMost = 1000000000000;
    static constexpr uint64_t kCreditMs = 3000;  // an empty wallet has no object: the game makes it, and that takes some frames
    static constexpr uint32_t kMoney = 0x7C407083, kInHand = 0x96F2DE61, kBank = 0x545AA73A, kBankToo = 0x3CC9BCDC;

    void Use(const WalletCalls& calls) { calls_ = calls; asked_ = true; }
    /// Once for each start of the game.
    bool Resolve(uintptr_t base) {
        if (asked_ || base == 0) return calls_.Any();
        asked_ = true;
        struct Code { uintptr_t at; uint8_t first[8]; };
        static constexpr Code kCode[] = {
            {0x02EDE700, {0x48, 0x8B, 0x05, 0x31, 0x87, 0xC7, 0x07, 0x48}}, {0x00129270, {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A}},
            {0x03338D40, {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07}}, {0x02EB7360, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC}},
            {0x02EB6CA0, {0x56, 0x57, 0x66, 0x85, 0xD2, 0x74, 0x6D, 0x0F}}, {0x011FC930, {0x4D, 0x85, 0xC9, 0x0F, 0x8F, 0xA7, 0x7E, 0xCC}},
            {0x00B7C9E0, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x4D}}, {0x00B7C910, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x1D}},
            {0x00B7C990, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x9D}}, {0x00B7CA30, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0xFD}},
            {0x00B7CA60, {0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x44, 0x24}}, {0x008D04C0, {0x48, 0x85, 0xC9, 0x74, 0x08, 0xC5, 0xF8, 0x10}},
            {0x00004380, {0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}}};
        for (const Code& c : kCode) if (!Same(base + c.at, c.first)) return false;
        const auto at = [base](uintptr_t rva) { return reinterpret_cast<void*>(base + rva); };
        calls_.mine = reinterpret_cast<decltype(calls_.mine)>(at(0x02EDE700));
        calls_.ready = reinterpret_cast<decltype(calls_.ready)>(at(0x00129270));
        calls_.place = reinterpret_cast<decltype(calls_.place)>(at(0x03338D40));
        calls_.each = reinterpret_cast<decltype(calls_.each)>(at(0x02EB7360));
        calls_.find = reinterpret_cast<decltype(calls_.find)>(at(0x02EB6CA0));
        calls_.credit = reinterpret_cast<decltype(calls_.credit)>(at(0x011FC930));
        calls_.noTicket = static_cast<const uint32_t*>(at(0x0AB3CD80));
        calls_.cash = reinterpret_cast<decltype(calls_.cash)>(at(0x00B7C9E0));
        calls_.bank = reinterpret_cast<decltype(calls_.bank)>(at(0x00B7C910));
        calls_.stash = reinterpret_cast<decltype(calls_.stash)>(at(0x00B7C990));
        calls_.all = reinterpret_cast<decltype(calls_.all)>(at(0x00B7CA30));
        calls_.tell = reinterpret_cast<decltype(calls_.tell)>(at(0x00B7CA60));
        calls_.copy = at(0x008D04C0);
        calls_.destroy = at(0x00004380);
        return true;
    }

    /// Only from the thread of the scripts of the game, as the rest.
    bool Read(int64_t& cash, int64_t& bank) const { return calls_.Any() && ReadIt(calls_, cash, bank); }
    /// Leaves in them what there really is afterwards: the game may have no place for the bank yet, or need some frames for the wallet.
    bool Set(int64_t& cash, int64_t& bank, uint64_t now) {
        const int64_t wantCash = (std::min)(kMost, (std::max)(int64_t(0), cash)), wantBank = (std::min)(kMost, (std::max)(int64_t(0), bank));
        const bool mayCredit = now >= creditAt_ + kCreditMs || creditAt_ == 0;
        bool credited = false;
        if (!calls_.Any() || !SetIt(calls_, wantCash, wantBank, mayCredit, credited)) return false;
        if (credited) creditAt_ = now;
        return ReadIt(calls_, cash, bank);
    }

private:
    static constexpr int kMostPiles = 8;
    struct Piles { void* pile[kMostPiles]; int count; };
    /// As the game lays out what it goes through its inventory with: the data first, and the three functions behind.
    struct alignas(16) Visit { void* data[10]; void *call, *copy, *destroy, *none; };
    static_assert(sizeof(Visit) == 0x70 && offsetof(Visit, call) == 0x50, "the layout that the game expects");
    struct Gather { Piles* to; void* (*find)(void*, uint16_t, uint32_t, uint32_t); };

    static bool Same(uintptr_t at, const uint8_t (&first)[8]) {
        __try { return std::memcmp(reinterpret_cast<const void*>(at), first, sizeof(first)) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    template <typename T>
    static T& At(void* object, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset); }

    /// For each group of objects: the first one that is money, the same one that the game adds up. True goes on.
    static uint32_t OnGroup(void* data, void* group, uint32_t kind) {
        const auto* g = static_cast<const Gather*>(data);
        void* pile = g->find(At<void*>(group, 0x08), At<uint16_t>(group, 0x10), kMoney, kind);
        if (pile && g->to->count < kMostPiles) g->to->pile[g->to->count++] = pile;
        return 1;
    }
    static void* Inventory(const WalletCalls& c) {
        void* mine = c.mine();
        return mine && c.ready(At<uint32_t>(mine, 0x0C), At<uint64_t>(mine, 0x10)) != 0 ? mine : nullptr;
    }
    static void Collect(const WalletCalls& c, void* mine, uint32_t name, Piles& to) {
        const void* place = c.place(name);
        if (!place) return;
        Visit v{};
        const Gather g{&to, c.find};
        std::memcpy(v.data, &g, sizeof(g));
        v.call = reinterpret_cast<void*>(&OnGroup);
        v.copy = c.copy;
        v.destroy = c.destroy;
        c.each(mine, place, &v);
    }
    static int64_t Sum(const Piles& p) { int64_t s = 0; for (int i = 0; i < p.count; ++i) s += At<int64_t>(p.pile[i], 0x18); return s; }
    /// All of it in one, that the game takes from any of them.
    static bool Put(const Piles& p, int into, int64_t amount) {
        if (p.count == 0 || Sum(p) == amount) return false;
        for (int i = 0; i < p.count; ++i) At<int64_t>(p.pile[i], 0x18) = i == into ? amount : 0;
        return true;
    }

    static bool ReadIt(const WalletCalls& c, int64_t& cash, int64_t& bank) {
        __try {
            if (!Inventory(c)) return false;
            cash = c.cash();
            bank = c.bank();
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    static bool SetIt(const WalletCalls& c, int64_t cash, int64_t bank, bool mayCredit, bool& credited) {
        __try {
            void* mine = Inventory(c);
            if (!mine) return false;
            Piles hand{}, saved{};
            Collect(c, mine, kInHand, hand);
            Collect(c, mine, kBank, saved);
            const int first = saved.count;
            Collect(c, mine, kBankToo, saved);
            bool changed = Put(hand, 0, cash);
            // The bank of the game has levels, and the last pile is the one of the highest that the player has.
            changed = Put(saved, first > 0 ? first - 1 : 0, bank) || changed;
            const uint64_t owner = At<uint64_t>(mine, 0x198);
            if (hand.count == 0 && cash > 0 && mayCredit && owner > 0xFFFF) {
                uint32_t ticket = *c.noTicket;
                const uint8_t flags = 0;
                c.credit(owner, &ticket, kMoney, cash, 0xBC9403C8, &flags);
                credited = true;
            }
            if (changed) c.tell(c.all(), c.cash(), c.stash(), c.bank());
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    WalletCalls calls_;
    bool asked_ = false;
    uint64_t creditAt_ = 0;
};

}  // namespace scarlett::game
