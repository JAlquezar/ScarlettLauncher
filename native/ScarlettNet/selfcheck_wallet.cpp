// SPDX-License-Identifier: Apache-2.0
// The money of the game, with an inventory that is laid out as the real one and that does what it is asked some frames later.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "GameWallet.h"

#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

using namespace scarlett::game;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

struct Object { uint8_t raw[0x18]; int64_t amount; uint8_t id[16]; uint32_t name; };
static_assert(offsetof(Object, amount) == 0x18 && offsetof(Object, id) == 0x20);
struct Group { void* none; Object** list; uint16_t count; };
using Objects = std::vector<std::vector<Object>>;  // a place has groups, and a group objects
static std::map<uint32_t, Objects> g_places;
static uint8_t g_inventory[0x200];
static bool g_there = true, g_ready = true, g_fault = false, g_deaf = false, g_wrong = false;
static int g_credits = 0, g_removes = 0, g_told = 0, g_orders = 0, g_destroyed = 0, g_released = 0, g_dropped = 0;
static int64_t g_toldBank = 0;
static const uint32_t kNoTicket = 77;
static const uint8_t kNewObject[16] = {1, 2, 3};
static const uint64_t kOwner = 0x7FFF12345678ull;
static std::vector<int64_t> g_rooms;                  // what fits in each place of the account
static std::vector<std::function<void()>> g_waiting;  // what the game has noted and not done yet

static Object Made(uint32_t name, int64_t amount) {
    static uint64_t next = 1;
    Object o{};
    o.name = name; o.amount = amount;
    std::memcpy(o.id, &++next, 8);
    return o;
}
static Object Cash(int64_t amount) { return Made(Wallet::kMoney, amount); }
static void Land() { const auto now = std::move(g_waiting); g_waiting.clear(); for (const auto& one : now) one(); }

static void* Mine() { return g_there ? g_inventory : nullptr; }
static uint32_t Ready(uint32_t id, uint64_t store) { return g_ready && id == 5 && store != 0 ? 1u : 0u; }
static const void* Place(uint32_t name) { const auto it = g_places.find(name); return it == g_places.end() ? nullptr : &it->second; }
static void Each(void*, const void* place, void* use) {
    using Call = uint32_t (*)(void*, void*, uint32_t);
    void* call = *reinterpret_cast<void**>(static_cast<uint8_t*>(use) + 0x50);
    // The game copies it before it uses it, as its functions of copy and destroy tell.
    alignas(16) uint8_t mine[0x50];
    std::memcpy(mine, use, sizeof(mine));
    for (auto& objects : *static_cast<Objects*>(const_cast<void*>(place))) {
        std::vector<Object*> list;
        for (Object& o : objects) list.push_back(&o);
        Group g{nullptr, list.data(), uint16_t(list.size())};
        if (reinterpret_cast<Call>(call)(mine, &g, 0xA1212100) == 0) return;
    }
}
static void* Find(void* objects, uint16_t count, uint32_t name, uint32_t) {
    if (g_fault) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    for (uint16_t i = 0; i < count; ++i) if (static_cast<Object**>(objects)[i]->name == name) return static_cast<Object**>(objects)[i];
    return nullptr;
}
/// As the game adds up: only the first of each group.
static int64_t In(uint32_t place) { int64_t s = 0; for (auto& g : g_places[place]) for (Object& o : g) if (o.name == Wallet::kMoney) { s += o.amount; break; } return s; }
static int64_t InHand() { return In(Wallet::kInHand); }
static int64_t Bank() { return In(Wallet::kBank) + In(Wallet::kBankToo); }
static int64_t Stash() { return In(Wallet::kStash); }
static int64_t All() { return InHand() + Bank() + Stash(); }
static void Tell(int64_t, int64_t, int64_t, int64_t bank) { ++g_told; g_toldBank = bank; }

static void Credit(uint64_t owner, uint32_t* ticket, uint32_t name, int64_t amount, uint32_t reason, const uint8_t* flags) {
    if (owner != kOwner || *ticket != kNoTicket || name != Wallet::kMoney || reason != Wallet::kReason || *flags != 0 || amount <= 0) { g_wrong = true; return; }
    ++g_credits;
    *ticket = 1000 + g_credits;
    if (g_deaf) return;
    g_waiting.push_back([amount] {
        auto& hand = g_places[Wallet::kInHand];
        if (hand.empty()) hand.push_back({});
        for (Object& o : hand[0]) if (o.name == Wallet::kMoney) { o.amount += amount; return; }
        hand[0].push_back(Cash(amount));
    });
}
static void Remove(uint64_t owner, uint32_t* ticket, const uint8_t* id, int64_t amount, uint32_t reason) {
    if (owner != kOwner || *ticket != kNoTicket || reason != Wallet::kReason || amount <= 0) { g_wrong = true; return; }
    std::string which(reinterpret_cast<const char*>(id), 16);
    for (auto& [place, groups] : g_places) for (auto& objects : groups) for (Object& o : objects) {
        if (std::memcmp(o.id, which.data(), 16) != 0) continue;
        if (amount > o.amount) { g_wrong = true; return; }
        ++g_removes;
        *ticket = 5000 + g_removes;
        if (g_deaf) return;
        g_waiting.push_back([which, amount] {
            for (auto& [p, all] : g_places) for (auto& list : all) for (size_t i = 0; i < list.size(); ++i) {
                if (std::memcmp(list[i].id, which.data(), 16) != 0) continue;
                if ((list[i].amount -= amount) == 0) list.erase(list.begin() + i);  // without money the game takes the object away
                return;
            }
        });
        return;
    }
}

// A deposit, step by step.
struct Room { uint64_t a, b; uint8_t none[0x10]; int64_t fits; uint8_t none2[8]; uint32_t slot, none3; };
static_assert(sizeof(Room) == 0x38 && offsetof(Room, fits) == 0x20 && offsetof(Room, slot) == 0x30);
struct Order { void** table; uint8_t none[0x164]; uint32_t changes; uint8_t none2[0x20]; int64_t amount; };
static_assert(offsetof(Order, changes) == 0x16C);
struct Change { int64_t amount; uint32_t slot; };
static void Destroy(void* order, uint32_t one) { if (one == 1) ++g_destroyed; delete static_cast<Order*>(order); }
static void* g_table[4] = {nullptr, nullptr, nullptr, reinterpret_cast<void*>(&Destroy)};
static void* Begin(uint64_t owner, uint32_t reason, uint8_t flags, uint32_t none) {
    if (owner != kOwner || reason != Wallet::kReason || flags != 0 || none != 0) g_wrong = true;
    Order* o = new Order{};
    o->table = g_table;
    return o;
}
static uint8_t RoomsFor(uint64_t owner, uint32_t name, int64_t amount, void* rooms, const void* place, const void* none) {
    struct List { uint32_t capacity, count; Room* data; Room own[4]; };
    List& l = *static_cast<List*>(rooms);
    if (owner != kOwner || name != Wallet::kMoney || none != nullptr || place != Place(Wallet::kBank) || l.capacity != 4 || l.data != l.own) { g_wrong = true; return 0; }
    if (g_rooms.size() > 4) l.data = new Room[g_rooms.size()];
    int64_t left = amount;
    for (const int64_t fits : g_rooms) {
        Room r{};
        r.a = 1; r.b = 2; r.slot = 0x10 + l.count;
        r.fits = (std::min)(left, fits);
        left -= r.fits;
        l.data[l.count++] = r;
    }
    return l.count != 0;
}
static void* MakeChange(void* change, uint32_t name, int64_t amount, const void* room, uint32_t slot, uint8_t none, uint32_t reason, const void* object, uint64_t zero, uint8_t one) {
    if (name != Wallet::kMoney || static_cast<const Room*>(room)->slot != slot || none != 0 || reason != Wallet::kReason || object != kNewObject || zero != 0 || one != 1 || amount <= 0) g_wrong = true;
    *static_cast<Change*>(change) = Change{amount, slot};
    return change;
}
static uint8_t Add(void* order, void* change, uint8_t) { auto* o = static_cast<Order*>(order); ++o->changes; o->amount += static_cast<Change*>(change)->amount; return 1; }
static void Drop(void*) { ++g_dropped; }
static void Commit(uint64_t owner, uint32_t* ticket, void** order) {
    if (owner != kOwner || *ticket != kNoTicket) g_wrong = true;
    auto* o = static_cast<Order*>(*order);
    const int64_t amount = o->amount;
    *ticket = 9000 + ++g_orders;
    delete o;
    if (g_deaf) return;
    g_waiting.push_back([amount] {
        auto& bank = g_places[Wallet::kBank];
        if (bank.empty()) bank.push_back({});
        for (Object& o2 : bank[0]) if (o2.name == Wallet::kMoney) { o2.amount += amount; return; }
        bank[0].push_back(Cash(amount));
    });
}
static void Release(void* memory) { ++g_released; delete[] static_cast<Room*>(memory); }

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const uint32_t id = 5;
    const auto store = [](uint64_t which) { std::memcpy(g_inventory + 0x10, &which, 8); };
    std::memcpy(g_inventory + 0x0C, &id, 4);
    std::memcpy(g_inventory + 0x198, &kOwner, 8);
    store(0x1234);

    static Wallet wallet;
    int64_t cash = 1, bank = 2;
    uint64_t now = 1000;
    Check(!wallet.Read(cash, bank, now) && !wallet.Set(cash, bank, now), "without the game there is no wallet");
    {
        std::vector<uint8_t> other(4096, 0x90);  // another build: not the same code
        static Wallet wrong;
        Check(!wrong.Resolve(reinterpret_cast<uintptr_t>(other.data())) && !wrong.Read(cash, bank, now) && wrong.Other() == 0x02EDE700, "with another build nothing is called, and it says which function is not the one");
    }
    WalletCalls c;
    c.mine = Mine; c.ready = Ready; c.place = Place; c.each = Each; c.find = Find; c.credit = Credit; c.remove = Remove; c.noTicket = &kNoTicket; c.newObject = kNewObject;
    c.begin = Begin; c.rooms = RoomsFor; c.change = MakeChange; c.add = Add; c.drop = Drop; c.commit = Commit; c.release = Release;
    c.cash = InHand; c.bank = Bank; c.stash = Stash; c.all = All; c.tell = Tell;
    wallet.Use(c);

    const auto is = [&](int64_t wantCash, int64_t wantBank) { return wallet.Read(cash, bank, now) && cash == wantCash && bank == wantBank; };
    const auto set = [&](int64_t toCash, int64_t toBank) { cash = toCash; bank = toBank; return wallet.Set(cash, bank, now); };
    const auto said = [&] { return " (" + std::to_string(cash) + ", " + std::to_string(bank) + ")"; };

    // The wallet with money and something else, something hidden at home, and a bank of many piles in two places.
    g_places[Wallet::kInHand] = {{Made(9, 3), Cash(250)}, {Made(9, 1)}};
    g_places[Wallet::kStash] = {{Cash(50)}};
    g_places[Wallet::kBank] = {{Cash(15000)}, {Made(8, 2), Cash(500)}};
    g_places[Wallet::kBankToo] = {{Cash(7), Cash(1500000), Cash(1500000)}};
    g_rooms = {Wallet::kMost};
    Check(!wallet.Read(cash, bank, now), "a player that has just come: their things are still on their way");
    now += Wallet::kCalmMs;
    Check(is(300, 3015507), "all the piles, also the ones that the game does not add up, and what is hidden at home" + said());

    // Less: it is taken out, and until the game has done it there is nothing to say.
    Check(!set(300, 15000) && g_removes == 4 && !wallet.Read(cash, bank, now + 200), "the rest of the bank is asked out, pile by pile, and meanwhile nothing is told");
    Check(!set(300, 15000) && g_removes == 4, "it is not asked twice while it comes");
    Land();
    Check(is(300, 15000) && Bank() == 15000 && g_places[Wallet::kBank][0][0].amount == 15000 && g_toldBank == 15000, "the savings go first, the account stays, and the counter of the game knows" + said());
    Check(set(300, 15000) && g_removes == 4, "the same again: nothing is done");
    Check(g_places[Wallet::kInHand][0][0].amount == 3 && g_places[Wallet::kBank][1][0].amount == 2, "nothing else is touched");

    // What its shops charge is what the game itself has noted.
    g_places[Wallet::kBank][0][0].amount -= 600;
    Check(is(300, 14400), "a shop charged: it is seen" + said());

    // More: the game pays it.
    Check(!set(1000, 20000) && g_credits == 1 && g_orders == 1, "money that comes is asked in, in the wallet and in the bank");
    Land();
    Check(is(1000, 20000) && g_dropped == 1, "and it is there" + said());
    // Less than what there is in the hand: also what is hidden at home goes.
    Check(!set(20, 20000), "almost all the cash goes");
    Land();
    Check(is(20, 20000) && InHand() == 0 && Stash() == 20, "first what is in the hand, and then what is hidden" + said());
    Check(!set(-5, 20000), "no debts");
    Land();
    Check(is(0, 20000) && g_places[Wallet::kInHand][0].size() == 1, "an empty wallet has no object" + said());
    Check(!set(80, 20000), "and the game makes it again");
    Land();
    Check(is(80, 20000) && InHand() == 80, "with what there has to be");

    // A finished game has hundreds of piles, and they go some at a time.
    std::vector<Object> savings;
    for (int i = 0; i < 666; ++i) savings.push_back(Cash(1500000));
    g_places[Wallet::kBankToo] = {savings};
    g_removes = 0;
    int rounds = 0, most = 0;
    while (rounds < 60) {
        const int before = g_removes;
        if (set(80, 5000)) break;
        most = (std::max)(most, g_removes - before);
        Land();
        ++rounds;
        now += 16;
    }
    Check(is(80, 5000) && rounds == 21 && most == Wallet::kTakes, "the 999 millions of a finished game go in " + std::to_string(rounds) + " rounds of " + std::to_string(most) + " piles" + said());

    // An account with several places, one of them full, and more of them than what fits in the first list.
    g_rooms = {1000, 0, 500, 200, 300, 9000};
    g_dropped = 0;
    Check(!set(80, 8000) && g_released == 1 && g_dropped == 5, "a deposit goes in all the places where it fits");
    Land();
    Check(is(80, 8000), "and all of it is there" + said());
    g_rooms = {1500};
    Check(!set(80, 99000), "an account with a limit takes what fits");
    Land();
    g_rooms = {0};
    Check(set(80, 99000) && bank == 9500 && g_destroyed == 1, "and then it says how much there is, and nothing is left half done" + said());
    const int orders = g_orders;
    Check(set(80, 99000) && g_orders == orders && g_destroyed == 1, "what does not fit is not asked again at once");
    Check(!set(50, 99000), "but something else is");
    Land();
    Check(is(50, 9500), "and it is done" + said());
    g_rooms.clear();
    now += Wallet::kAgainMs;
    Check(set(50, 99000) && bank == 9500 && g_destroyed == 2, "without an account there is nothing to ask for" + said());

    // A game that says yes and does nothing.
    g_deaf = true;
    now += Wallet::kAgainMs;
    Check(!set(70, 9500) && !wallet.Read(cash, bank, now + Wallet::kLandMs - 1), "a game that does not do it is waited for");
    now += Wallet::kLandMs;
    Check(is(50, 9500), "but not for ever" + said());
    const int credits = g_credits;
    Check(set(70, 9500) && cash == 50 && g_credits == credits, "nor is it asked all the time");
    now += Wallet::kAgainMs;
    Check(!set(70, 9500) && g_credits == credits + 1, "only now and then");
    g_deaf = false;

    // Another body, or the same player after the game loads again.
    store(0x5678);
    Check(!wallet.Read(cash, bank, now), "another inventory: its money is not known yet");
    now += Wallet::kCalmMs;
    Check(is(50, 9500), "and after a moment it is" + said());

    g_ready = false;
    Check(!wallet.Read(cash, bank, now) && !set(1, 1), "while the game loads the inventory");
    g_ready = true;
    g_there = false;
    Check(!wallet.Read(cash, bank, now), "without a player");
    g_there = true;
    g_fault = true;
    Check(!set(9, 9500) && InHand() + Stash() == 50, "a fault in the game does not close it");
    g_fault = false;
    Check(!g_wrong, "and each function of the game was called as it expects");

    SetEnvironmentVariableW(L"ANYPORT_DATA_DIR", nullptr);
    const bool story = HasOwnProfile();
    SetEnvironmentVariableW(L"ANYPORT_DATA_DIR", L"D:\\Ports\\Any\\Data-Online\\10_0_0_1_27020");
    Check(!story && HasOwnProfile(), "the profile of a server is told from the save of the story by its folder");
    std::printf(g_failed ? "FAILED: %d\n" : "all right\n", g_failed);
    return g_failed ? 1 : 0;
}
