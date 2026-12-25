// SPDX-License-Identifier: Apache-2.0
// What the copy of a player has in its hand. When there is time for it the copy takes the weapon out or puts it away as its player
// does; whoever aims or shoots has it at once. What the game does not do in time is done the short way.
#pragma once

#include "GameReads.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::live {

class HandWeapon {
public:
    static constexpr uint32_t kNothing = 0xA2719263u;
    static constexpr uint64_t kDrawMs = 1500, kAskMs = 300, kSlowAskMs = 2000, kGiveMs = 600, kLookMs = 150;
    static constexpr int kRounds = 120, kFastAsks = 5, kMostMisses = 3;

    /// The same for every copy: whether this game shows how a weapon is taken out when it is asked to.
    struct Habits { int shown = 0, missed = 0; bool Shows() const { return shown > 0 || missed < kMostMisses; } };

    static uint32_t Plain(uint32_t weapon) { return weapon == 0 || weapon == 0x5595784Fu ? kNothing : weapon; }

    /// A new body: it has nothing yet.
    void Forget() { ped_ = {}; wanted_ = kNothing; way_ = Way::Done; asks_ = 0; hidden_ = given_ = false; giveMs_ = askMs_ = lookMs_ = sinceMs_ = 0; }
    /// Giving needs the script whose type table is known.
    bool WantsToGive(uint32_t weapon) const { return Plain(weapon) != kNothing && !(Plain(weapon) == wanted_ && (given_ || way_ == Way::Done)); }

    /// @param hurried it aims, shoots or sits: no time to take it out slowly
    void Step(uintptr_t base, uint64_t now, abi::NativeHandle ped, uint32_t weapon, bool hurried, int32_t taskType, Habits& habits, const std::string& who, std::vector<std::string>& log) {
        if (!ped.IsValid()) return;
        if (ped != ped_) {
            Forget();
            ped_ = ped;
            game::SetPedEndlessAmmo(base, ped, true);
            wanted_ = 0;  // nothing was asked of this body
        }
        const uint32_t want = Plain(weapon);
        if (want != wanted_) {
            const bool first = wanted_ == 0;
            wanted_ = want;
            sinceMs_ = now;
            asks_ = 0;
            askMs_ = lookMs_ = giveMs_ = 0;
            given_ = false;
            // A body that was just made has it from the beginning, like its player.
            way_ = first || hurried || !habits.Shows() ? Way::AtOnce : Way::Shown;
            if (want != kNothing && !abi::IsWeaponValid(base, want)) { way_ = Way::Done; bad_ = want; return; }
        }
        if (want == bad_ && want != kNothing) return;
        if (now - lookMs_ < kLookMs && !(hurried && way_ == Way::Shown)) return;
        lookMs_ = now;

        const uint32_t held = Plain(abi::GetCurrentPedWeapon(base, ped));
        if (held == want) {
            if (way_ != Way::Done) Took(habits, now, who, log);
            return;
        }
        if (way_ == Way::Done) { way_ = Way::AtOnce; sinceMs_ = now; asks_ = 0; }  // the game changed it
        if (want != kNothing && !abi::HasPedGotWeapon(base, ped, want)) { Give(base, now, taskType); return; }
        if (hidden_ && want != kNothing) { game::HidePedWeapons(base, ped, false); hidden_ = false; }

        if (way_ == Way::Shown) {
            if (asks_ == 0) { abi::SetCurrentPedWeapon(base, ped, want, false); asks_ = 1; askMs_ = now; return; }
            if (!hurried && now - askMs_ < kDrawMs) return;
            if (!hurried) ++habits.missed;
            way_ = Way::AtOnce;
            asks_ = 0;
        }
        if (asks_ != 0 && now - askMs_ < (asks_ < kFastAsks ? kAskMs : kSlowAskMs)) return;
        abi::SetCurrentPedWeapon(base, ped, want, true);
        // Without that item the game does not empty the hand, so the weapons are put away.
        if (want == kNothing && asks_ > 0) { game::HidePedWeapons(base, ped, true); hidden_ = true; }
        // It has it and does not take it: it is given again, this time straight to the hand.
        if (want != kNothing && asks_ == 2 && taskType >= 0) abi::GiveWeaponToPedAsync(base, ped, want, kRounds, taskType);
        askMs_ = now;
        if (++asks_ == kFastAsks) Tell("still holds", held, now, who, log);
    }

private:
    enum class Way : uint8_t { Done, Shown, AtOnce };

    void Give(uintptr_t base, uint64_t now, int32_t taskType) {
        if (taskType < 0 || (giveMs_ != 0 && now - giveMs_ < kGiveMs)) return;
        const bool toHand = way_ != Way::Shown;
        if (abi::GiveWeaponToPedAsync(base, ped_, wanted_, kRounds, taskType, toHand) != 0) given_ = true;
        giveMs_ = now;
    }
    void Took(Habits& habits, uint64_t now, const std::string& who, std::vector<std::string>& log) {
        if (way_ == Way::Shown && asks_ > 0) { ++habits.shown; Tell("took out slowly", wanted_, now, who, log); }
        else Tell("has", wanted_, now, who, log);
        way_ = Way::Done;
        asks_ = 0;
    }
    void Tell(const char* what, uint32_t held, uint64_t now, const std::string& who, std::vector<std::string>& log) {
        if (++told_ > 25) return;
        char t[176];
        std::snprintf(t, sizeof(t), "[peer-weapon] %s %s %08X, wanted %08X, after %llu ms, %d asks%s%s", who.c_str(), what, held, wanted_,
            static_cast<unsigned long long>(now - sinceMs_), asks_, given_ ? ", given" : "", hidden_ ? ", put away" : "");
        log.push_back(t);
    }

    abi::NativeHandle ped_{};
    uint32_t wanted_ = 0, bad_ = 0;
    Way way_ = Way::Done;
    int asks_ = 0, told_ = 0;
    bool hidden_ = false, given_ = false;
    uint64_t sinceMs_ = 0, askMs_ = 0, giveMs_ = 0, lookMs_ = 0;
};

}  // namespace scarlett::live
