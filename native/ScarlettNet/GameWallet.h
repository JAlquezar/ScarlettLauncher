// SPDX-License-Identifier: Apache-2.0
// The wallet and the bank of the game, so that its shops charge the money of the server. In a server the player has a profile of the game of
// their own for it (see OnlineSaveProfileService), so nothing of this touches the money of the story; without that profile it is not opened.
//
// The money is an object of the inventory, with its amount at +0x18 and its number at +0x20, in some places: the wallet, the bank (two of them)
// and what is hidden at home. In each place there may be many piles: a finished game has hundreds of them in the bank, its counter shows them
// all and its shops charge from any, but the function of the game that adds up only looks at the first of each group. So here they are gone
// through one by one.
//
// An amount is never written by hand: the game would show it, and go on charging from what it has noted. It is asked to put in or to take out,
// with its own transactions, and it does it some frames later. Meanwhile nothing is told: what changes then is ours, and not a purchase.
//
// Checked in the executable of 1.0.2.1: a deposit follows step by step what the game does to pay the player (0x02EC47E0). The ideas come from
// VISE, Kerosene and FasterMP (see NOTICE.md). Before the first use the first bytes of each function are compared, and with another build of
// the game nothing is called.
#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <cwctype>

namespace scarlett::game {

/// The functions of the game, by pointer, so that the checks run with invented ones.
struct WalletCalls {
    void* (*mine)() = nullptr;                                                         // the inventory of the player
    uint32_t (*ready)(uint32_t id, uint64_t store) = nullptr;                          // what is at +0x0C and at +0x10 of it
    const void* (*place)(uint32_t name) = nullptr;                                     // one of its places
    void (*each)(void* inventory, const void* place, void* use) = nullptr;             // goes through the groups of objects of a place
    void* (*find)(void* objects, uint16_t count, uint32_t name, uint32_t kind) = nullptr;
    // What the game does to give and to take. The owner is at +0x198 of the inventory, and the ticket says if it was noted.
    void (*credit)(uint64_t owner, uint32_t* ticket, uint32_t name, int64_t amount, uint32_t reason, const uint8_t* flags) = nullptr;
    void (*remove)(uint64_t owner, uint32_t* ticket, const uint8_t* object, int64_t amount, uint32_t reason) = nullptr;
    // And to put it in a given place, step by step.
    void* (*begin)(uint64_t owner, uint32_t reason, uint8_t flags, uint32_t none) = nullptr;
    uint8_t (*rooms)(uint64_t owner, uint32_t name, int64_t amount, void* rooms, const void* place, const void* none) = nullptr;
    void* (*change)(void* change, uint32_t name, int64_t amount, const void* room, uint32_t slot, uint8_t none, uint32_t reason, const void* object, uint64_t zero, uint8_t one) = nullptr;
    uint8_t (*add)(void* order, void* change, uint8_t flags) = nullptr;
    void (*drop)(void* change) = nullptr;
    void (*commit)(uint64_t owner, uint32_t* ticket, void** order) = nullptr;
    void (*release)(void* memory) = nullptr;
    const uint32_t* noTicket = nullptr;
    const void* newObject = nullptr;
    int64_t (*cash)() = nullptr;
    int64_t (*bank)() = nullptr;
    int64_t (*stash)() = nullptr;
    int64_t (*all)() = nullptr;
    void (*tell)(int64_t all, int64_t cash, int64_t stash, int64_t bank) = nullptr;    // the counter of the game
    void *copy = nullptr, *destroy = nullptr;                                          // what "use" needs to be copied, that is nothing special
    bool Any() const { return mine != nullptr; }
};

/// Whether this game plays with a profile of its own for the server: the launcher gives each port its folder in a variable with the name of the port.
inline bool HasOwnProfile() {
    wchar_t* const all = GetEnvironmentStringsW();
    if (!all) return false;
    static constexpr wchar_t kFolder[] = L"data-online";
    bool found = false;
    for (const wchar_t* one = all; *one != 0 && !found; one += std::wcslen(one) + 1) {
        for (const wchar_t* at = one; *at != 0 && !found; ++at) {
            size_t i = 0;
            while (kFolder[i] != 0 && std::towlower(at[i]) == kFolder[i]) ++i;
            found = kFolder[i] == 0;
        }
    }
    FreeEnvironmentStringsW(all);
    return found;
}

class Wallet {
public:
    static constexpr int64_t kMost = 1000000000000;
    static constexpr uint64_t kLandMs = 3000;    // how long the game may take to do what it was asked
    static constexpr uint64_t kCalmMs = 1500;    // another body, or the game that has just loaded: its inventory is still coming
    static constexpr uint64_t kAgainMs = 30000;  // what the game did not take is not asked again before
    static constexpr int kTakes = 32;            // piles in one go: hundreds of them at once are too many for the memory of the game
    static constexpr uint32_t kMoney = 0x7C407083, kInHand = 0x96F2DE61, kStash = 0xA1768710, kBank = 0x545AA73A, kBankToo = 0x3CC9BCDC;
    static constexpr uint32_t kReason = 0xBC9403C8;

    void Use(const WalletCalls& calls) { calls_ = calls; asked_ = true; }
    bool Asked() const { return asked_; }
    /// The function that is not the one of this build, or zero.
    uintptr_t Other() const { return other_; }
    /// Once for each start of the game.
    bool Resolve(uintptr_t base) {
        if (asked_ || base == 0) return calls_.Any();
        asked_ = true;
        struct Code { uintptr_t at; uint8_t first[12]; };
        static constexpr Code kCode[] = {
            {0x02EDE700, {0x48, 0x8B, 0x05, 0x31, 0x87, 0xC7, 0x07, 0x48, 0x85, 0xC0, 0x74, 0x0B}},
            {0x00129270, {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A, 0x89, 0xCA, 0x48, 0x89}},
            {0x03338D40, {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07, 0x48, 0x85, 0xC0, 0x74}},
            {0x02EB7360, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00}},
            {0x02EB6CA0, {0x56, 0x57, 0x66, 0x85, 0xD2, 0x74, 0x6D, 0x0F, 0xB7, 0xD2, 0xC1, 0xE2}},
            {0x011FC930, {0x4D, 0x85, 0xC9, 0x0F, 0x8F, 0xA7, 0x7E, 0xCC, 0x01, 0x8B, 0x05, 0x41}},
            {0x0114A4C0, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x89, 0xCF}},
            {0x02EC2410, {0x48, 0x83, 0xEC, 0x28, 0x89, 0xD0, 0x48, 0x8D, 0x54, 0x24, 0x27, 0x44}},
            {0x008F8C70, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81}},
            {0x02EBA520, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x48}},
            {0x015A4F20, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x18, 0x02, 0x00, 0x00}},
            {0x00BFE920, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48}},
            {0x00DAABA0, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xD6, 0x49, 0x8B}},
            {0x04D9C130, {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
            {0x00B7C9E0, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x4D, 0xA4, 0xFD, 0x09, 0x48}},
            {0x00B7C910, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x1D, 0xA5, 0xFD, 0x09, 0x48}},
            {0x00B7C990, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x9D, 0xA4, 0xFD, 0x09, 0x48}},
            {0x00B7CA30, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0xFD, 0xA3, 0xFD, 0x09, 0x48}},
            {0x00B7CA60, {0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x44, 0x24, 0x40, 0x4C, 0x8D, 0x5C}},
            {0x008D04C0, {0x48, 0x85, 0xC9, 0x74, 0x08, 0xC5, 0xF8, 0x10, 0x02, 0xC5, 0xF8, 0x11}},
            {0x00004380, {0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}}};
        for (const Code& c : kCode) if (!Same(base + c.at, c.first)) { other_ = c.at; return false; }
        const auto to = [base](auto& call, uintptr_t rva) { call = reinterpret_cast<std::remove_reference_t<decltype(call)>>(base + rva); };
        to(calls_.mine, 0x02EDE700); to(calls_.ready, 0x00129270); to(calls_.place, 0x03338D40); to(calls_.each, 0x02EB7360); to(calls_.find, 0x02EB6CA0);
        to(calls_.credit, 0x011FC930); to(calls_.remove, 0x0114A4C0);
        to(calls_.begin, 0x02EC2410); to(calls_.rooms, 0x008F8C70); to(calls_.change, 0x02EBA520); to(calls_.add, 0x015A4F20);
        to(calls_.drop, 0x00BFE920); to(calls_.commit, 0x00DAABA0); to(calls_.release, 0x04D9C130);
        to(calls_.noTicket, 0x0AB3CD80); to(calls_.newObject, 0x0ABB6900);
        to(calls_.cash, 0x00B7C9E0); to(calls_.bank, 0x00B7C910); to(calls_.stash, 0x00B7C990); to(calls_.all, 0x00B7CA30); to(calls_.tell, 0x00B7CA60);
        to(calls_.copy, 0x008D04C0); to(calls_.destroy, 0x00004380);
        return true;
    }

    /// What the player has, with what is hidden at home as cash. False while it cannot be known: the game is loading, or it has not done yet what
    /// it was asked. Only from the thread of the scripts of the game, as the rest.
    bool Read(int64_t& cash, int64_t& bank, uint64_t now) {
        if (!calls_.Any() || !Look(calls_, found_)) { asking_ = false; return false; }
        if (found_.whose != whose_) {
            whose_ = found_.whose;
            calmAt_ = now + kCalmMs;
            refusedUntil_ = 0;
            asking_ = false;
        }
        if (now < calmAt_ || (asking_ && !Done(now))) return false;
        cash = found_.Cash();
        bank = found_.bank.sum;
        return true;
    }
    /// Asks for it to be that much. True when there is nothing else to wait for, and then they say what there is: the game may have no place for
    /// all of it. False while it is being done, so that whoever asks looks again later.
    bool Set(int64_t& cash, int64_t& bank, uint64_t now) {
        const Money want{(std::min)(kMost, (std::max)(int64_t(0), cash)), (std::min)(kMost, (std::max)(int64_t(0), bank))};
        Money has;
        if (!Read(has.cash, has.bank, now)) return false;
        cash = has.cash;
        bank = has.bank;
        if (has == want || (now < refusedUntil_ && want == refused_)) return true;
        Money to = has;
        Ask(calls_, found_, want, to);
        if (to == has) { Refuse(want, now); return true; }
        asking_ = true;
        from_ = has; to_ = to; want_ = want;
        until_ = now + kLandMs;
        return false;
    }

private:
    static constexpr int kMostPiles = 1024, kRoom = 0x38, kOwnRooms = 4;
    struct Money { int64_t cash = 0, bank = 0; bool operator==(const Money& o) const { return cash == o.cash && bank == o.bank; } };
    struct Piles { void* pile[kMostPiles]; int count; int64_t sum; };
    struct Found {
        Piles hand, stash, bank;
        uint64_t owner, whose;
        int64_t Cash() const { return hand.sum + stash.sum; }
    };
    /// As the game lays out what it goes through its inventory with: the data first, and the three functions behind.
    struct alignas(16) Visit { void* data[10]; void *call, *copy, *destroy, *none; };
    static_assert(sizeof(Visit) == 0x70 && offsetof(Visit, call) == 0x50, "the layout that the game expects");
    struct Gather { Piles* to; void* (*find)(void*, uint16_t, uint32_t, uint32_t); };
    /// Where the money fits: the game fills it, and asks for memory when there are more than four.
    struct alignas(16) Rooms { uint32_t capacity, count; uint8_t* data; uint8_t own[kOwnRooms * kRoom]; };
    static_assert(offsetof(Rooms, data) == 0x08 && offsetof(Rooms, own) == 0x10, "the layout that the game expects");

    static bool Same(uintptr_t at, const uint8_t (&first)[12]) {
        __try { return std::memcmp(reinterpret_cast<const void*>(at), first, sizeof(first)) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    template <typename T>
    static T& At(const void* object, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(const_cast<void*>(object)) + offset); }

    /// For each group of objects: all the ones that are money. True goes on.
    static uint32_t OnGroup(void* data, void* group, uint32_t kind) {
        const auto* g = static_cast<const Gather*>(data);
        void** const objects = At<void**>(group, 0x08);
        const uint16_t count = At<uint16_t>(group, 0x10);
        for (uint16_t i = 0; i < count; ++i) {
            void* const pile = g->find(&objects[i], 1, kMoney, kind);
            if (!pile) continue;
            g->to->sum += (std::max)(int64_t(0), At<int64_t>(pile, 0x18));
            if (g->to->count < kMostPiles) g->to->pile[g->to->count++] = pile;
        }
        return 1;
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
    static bool Look(const WalletCalls& c, Found& f) {
        __try {
            f.hand.count = f.stash.count = f.bank.count = 0;
            f.hand.sum = f.stash.sum = f.bank.sum = 0;
            void* const mine = c.mine();
            if (!mine) return false;
            const uint64_t store = At<uint64_t>(mine, 0x10);
            if (c.ready(At<uint32_t>(mine, 0x0C), store) == 0) return false;
            f.owner = At<uint64_t>(mine, 0x198);
            f.whose = reinterpret_cast<uint64_t>(mine) * 31 + store * 7 + f.owner;
            Collect(c, mine, kInHand, f.hand);
            Collect(c, mine, kStash, f.stash);
            Collect(c, mine, kBank, f.bank);
            Collect(c, mine, kBankToo, f.bank);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    /// Says in "to" how far each one was asked to go: that is where it has to arrive.
    static void Ask(const WalletCalls& c, const Found& f, const Money& want, Money& to) {
        if (f.owner <= 0xFFFF) return;
        __try {
            int takes = kTakes;
            if (want.cash > to.cash) Credit(c, f, want.cash - to.cash, to.cash);
            else if (want.cash < to.cash) {
                Take(c, f, f.hand, to.cash - want.cash, to.cash, takes);
                Take(c, f, f.stash, to.cash - want.cash, to.cash, takes);
            }
            if (want.bank > to.bank) Deposit(c, f, want.bank - to.bank, to.bank);
            else if (want.bank < to.bank) Take(c, f, f.bank, to.bank - want.bank, to.bank, takes);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    static void Credit(const WalletCalls& c, const Found& f, int64_t amount, int64_t& to) {
        uint32_t ticket = *c.noTicket;
        const uint8_t flags = 0;
        c.credit(f.owner, &ticket, kMoney, amount, kReason, &flags);
        if (ticket != *c.noTicket) to += amount;
    }
    /// From the last piles first: the savings are behind the account, that is the one that the game pays into.
    static void Take(const WalletCalls& c, const Found& f, const Piles& from, int64_t amount, int64_t& to, int& takes) {
        struct One { uint8_t object[16]; int64_t amount; } out[kTakes];
        int n = 0;
        for (int i = from.count - 1; i >= 0 && amount > 0 && n < takes; --i) {
            const int64_t part = (std::min)(amount, At<int64_t>(from.pile[i], 0x18));
            if (part <= 0) continue;
            std::memcpy(out[n].object, &At<uint8_t>(from.pile[i], 0x20), sizeof(out[n].object));
            out[n++].amount = part;
            amount -= part;
        }
        takes -= n;
        for (int i = 0; i < n; ++i) {
            uint32_t ticket = *c.noTicket;
            c.remove(f.owner, &ticket, out[i].object, out[i].amount, kReason);
            if (ticket == *c.noTicket) return;
            to -= out[i].amount;
        }
    }
    static void Deposit(const WalletCalls& c, const Found& f, int64_t amount, int64_t& to) {
        const void* const place = c.place(kBank);
        if (!place) return;
        Rooms rooms{};
        rooms.capacity = kOwnRooms;
        rooms.data = rooms.own;
        int64_t put = 0;
        void* order = nullptr;
        if (c.rooms(f.owner, kMoney, amount, &rooms, place, nullptr) != 0 && rooms.count != 0) order = c.begin(f.owner, kReason, 0, 0);
        for (uint32_t i = 0; order && i < rooms.count && put < amount; ++i) {
            const uint8_t* const room = rooms.data + size_t(i) * kRoom;
            const uint32_t slot = At<uint32_t>(room, 0x30);
            const int64_t part = (std::min)(amount - put, At<int64_t>(room, 0x20));
            if (slot == 0 || At<uint64_t>(room, 0) == 0 || At<uint64_t>(room, 8) == 0 || part <= 0) continue;
            alignas(16) uint8_t change[0x200]{};
            c.change(change, kMoney, part, room, slot, 0, kReason, c.newObject, 0, 1);
            c.add(order, change, 0);
            c.drop(change);
            put += part;
        }
        if (order) {
            uint32_t ticket = *c.noTicket;
            if (At<uint32_t>(order, 0x16C) != 0) c.commit(f.owner, &ticket, &order);
            else reinterpret_cast<void (*)(void*, uint32_t)>(At<void**>(order, 0)[3])(order, 1);  // with nothing in it, the game destroys it
            if (ticket != *c.noTicket) to += put;
        }
        if (rooms.data && rooms.data != rooms.own) c.release(rooms.data);
    }

    /// Whether what was asked for is already there, or will not come any more.
    bool Done(uint64_t now) {
        const Money has{found_.Cash(), found_.bank.sum};
        if (!(has == to_) && now < until_) return false;
        asking_ = false;
        if (has == from_) Refuse(want_, now);
        Tell(calls_);
        return true;
    }
    void Refuse(const Money& want, uint64_t now) { refused_ = want; refusedUntil_ = now + kAgainMs; }
    static void Tell(const WalletCalls& c) {
        __try { c.tell(c.all(), c.cash(), c.stash(), c.bank()); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    WalletCalls calls_;
    Found found_{};
    Money from_, to_, want_, refused_;
    uintptr_t other_ = 0;
    uint64_t whose_ = 0, calmAt_ = 0, until_ = 0, refusedUntil_ = 0;
    bool asked_ = false, asking_ = false;
};

}  // namespace scarlett::game
