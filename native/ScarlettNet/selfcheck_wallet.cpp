// SPDX-License-Identifier: Apache-2.0
// The money of the game, with an inventory that is laid out as the real one.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "GameWallet.h"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

using namespace scarlett::game;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

struct Object { uint8_t raw[0x18]; int64_t amount; uint32_t name; };
struct Group { void* none; Object** list; uint16_t count; };
static std::map<uint32_t, std::vector<std::vector<Object>>> g_places;  // a place has groups, and a group objects
static uint8_t g_inventory[0x200];
static bool g_there = true, g_ready = true, g_fault = false;
static int g_credits = 0, g_told = 0;
static int64_t g_creditedNow = 0, g_toldAll = 0;
static const uint32_t kNoTicket = 77;

static void* Mine() { return g_there ? g_inventory : nullptr; }
static uint32_t Ready(uint32_t id, uint64_t store) { return g_ready && id == 5 && store == 0x1234 ? 1u : 0u; }
static const void* Place(uint32_t name) { const auto it = g_places.find(name); return it == g_places.end() ? nullptr : &it->second; }
static void Each(void*, const void* place, void* use) {
    using Call = uint32_t (*)(void*, void*, uint32_t);
    void* call = *reinterpret_cast<void**>(static_cast<uint8_t*>(use) + 0x50);
    // The game copies it before it uses it, as its functions of copy and destroy tell.
    alignas(16) uint8_t mine[0x50];
    std::memcpy(mine, use, sizeof(mine));
    for (auto& objects : *static_cast<std::vector<std::vector<Object>>*>(const_cast<void*>(place))) {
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
static int64_t In(uint32_t place) { int64_t s = 0; for (auto& g : g_places[place]) for (Object& o : g) if (o.name == Wallet::kMoney) { s += o.amount; break; } return s; }
static int64_t Cash() { return In(Wallet::kInHand); }
static int64_t Bank() { return In(Wallet::kBank) + In(Wallet::kBankToo); }
static int64_t Stash() { return 40; }
static int64_t All() { return Cash() + Bank() + Stash(); }
static void Tell(int64_t all, int64_t cash, int64_t stash, int64_t bank) { ++g_told; g_toldAll = all == cash + stash + bank ? all : -1; }
static void Credit(uint64_t owner, uint32_t* ticket, uint32_t name, int64_t amount, uint32_t, const uint8_t* flags) {
    if (owner != 0x7FFF12345678ull || *ticket != kNoTicket || name != Wallet::kMoney || *flags != 0) return;
    ++g_credits;
    g_creditedNow = amount;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const auto object = [](uint32_t name, int64_t amount) { Object o{}; o.name = name; o.amount = amount; return o; };
    const uint32_t id = 5;
    const uint64_t store = 0x1234, owner = 0x7FFF12345678ull;
    std::memcpy(g_inventory + 0x0C, &id, 4);
    std::memcpy(g_inventory + 0x10, &store, 8);
    std::memcpy(g_inventory + 0x198, &owner, 8);

    Wallet wallet;
    int64_t cash = 1, bank = 2;
    Check(!wallet.Read(cash, bank) && !wallet.Set(cash, bank, 10), "without the game there is no wallet");
    {
        std::vector<uint8_t> other(4096, 0x90);  // another build: not the same code
        Wallet wrong;
        Check(!wrong.Resolve(reinterpret_cast<uintptr_t>(other.data())) && !wrong.Read(cash, bank), "with another build nothing is called");
    }
    WalletCalls c;
    c.mine = Mine; c.ready = Ready; c.place = Place; c.each = Each; c.find = Find; c.credit = Credit; c.noTicket = &kNoTicket;
    c.cash = Cash; c.bank = Bank; c.stash = Stash; c.all = All; c.tell = Tell;
    wallet.Use(c);

    // The wallet with money and something else, and a bank of three levels in two places.
    g_places[Wallet::kInHand] = {{object(9, 3), object(Wallet::kMoney, 250)}, {object(9, 1)}};
    g_places[Wallet::kBank] = {{object(Wallet::kMoney, 15000)}, {object(8, 2), object(Wallet::kMoney, 500)}};
    g_places[Wallet::kBankToo] = {{object(Wallet::kMoney, 7)}};
    Check(wallet.Read(cash, bank) && cash == 250 && bank == 15507, "what there is");
    cash = 1234; bank = 98000;
    Check(wallet.Set(cash, bank, 1000) && cash == 1234 && bank == 98000 && Cash() == 1234 && Bank() == 98000 && g_places[Wallet::kBank][1][1].amount == 98000 && g_places[Wallet::kBank][0][0].amount == 0, "what the server says, with the bank in its highest level");
    Check(g_places[Wallet::kInHand][0][0].amount == 3 && g_places[Wallet::kBank][1][0].amount == 2 && g_told == 1 && g_toldAll == 1234 + 98000 + 40, "nothing else is touched, and the counter of the game knows");
    Check(wallet.Set(cash, bank, 1100) && g_told == 1 && g_credits == 0, "the same again: nothing is done");
    cash = -5; bank = Wallet::kMost * 3;
    Check(wallet.Set(cash, bank, 1200) && cash == 0 && bank == Wallet::kMost, "neither debts nor an amount that does not fit");

    // Without money the game takes the object away, and it has to make it.
    g_places[Wallet::kInHand] = {{object(9, 3)}};
    cash = 80; bank = 10;
    Check(wallet.Set(cash, bank, 2000) && cash == 0 && bank == 10 && g_credits == 1 && g_creditedNow == 80, "an empty wallet: the game is asked for the money, and it says that it is not there yet");
    cash = 80;
    Check(wallet.Set(cash, bank, 2100) && g_credits == 1, "it is not asked twice while it comes");
    g_places[Wallet::kInHand] = {{object(9, 3), object(Wallet::kMoney, 80)}};
    cash = 95;
    Check(wallet.Set(cash, bank, 2200) && cash == 95 && g_credits == 1, "it came, and it is as any other");
    g_places[Wallet::kInHand].clear();
    cash = 60;
    wallet.Set(cash, bank, 2000 + Wallet::kCreditMs);
    Check(g_credits == 2, "if it does not come, it is asked for again after a while");
    g_places.erase(Wallet::kBank);
    g_places.erase(Wallet::kBankToo);
    cash = 0; bank = 500;
    Check(wallet.Set(cash, bank, 9000) && bank == 0, "a player without a bank in the game: it says that there is nothing");

    g_places[Wallet::kInHand] = {{object(Wallet::kMoney, 5)}};
    g_ready = false;
    Check(!wallet.Read(cash, bank) && !wallet.Set(cash, bank, 9100), "while the game loads the inventory");
    g_ready = true;
    g_there = false;
    Check(!wallet.Read(cash, bank), "without a player");
    g_there = true;
    g_fault = true;
    cash = 9;
    Check(!wallet.Set(cash, bank, 9200) && Cash() == 5, "a fault in the game does not close it");
    std::printf(g_failed ? "FAILED: %d\n" : "all right\n", g_failed);
    return g_failed ? 1 : 0;
}
