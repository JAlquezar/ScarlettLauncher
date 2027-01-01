// SPDX-License-Identifier: Apache-2.0
// The scripts of the game itself: which ones may begin, and which of the systems that the story turns on stay off. The rules are apart
// from the game, so that selfcheck_guards.cpp can run them.
#pragma once

#ifndef SCARLETT_FAKE_GAME
#include "GameCalls.h"
#include "InlineHook.h"
#include "Trial.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::story {

/// Names of scripts and of systems, as the game keeps them: the hash of the name in lower case.
inline constexpr uint32_t kShopScript = 0x9866AF61;  // "worldshops": every shop, and the pumps of the petrol stations
/// What serves at each kind of counter. Their names are not known.
inline constexpr std::array<uint32_t, 6> kCounters{0x2163727E, 0xE236ABC5, 0x3E6DA6FD, 0x2F44071A, 0x0C5EAB74, 0xF7CAB3C1};
inline constexpr uint32_t kShopSystem = 0x3BCF3E4C;  // "Shops"
inline constexpr uint32_t kStory = 0x5B5EEFFE;       // "story000": it begins the rest, and if it ends the game loads the story again
inline constexpr uint32_t kOpening = 0x72E73A29;     // the first mission of a new game, that also puts the player in the world
inline constexpr uint32_t kPhotoMode = 0xE1B6886F;   // "photomode", from the menu of pause

inline bool IsShop(uint32_t script) { return script == kShopScript || std::find(kCounters.begin(), kCounters.end(), script) != kCounters.end(); }

/// Which scripts have their turn, and how often. This plugin works in those turns and creates people with what some of them have, so the
/// story is only stopped while there is another script that gives both things.
class Turns {
public:
    static constexpr uint64_t kWindowMs = 1000, kKeepMs = 3000, kTasksMs = 10000;

    /// @param groups of types that it has loaded: with others it is worth looking at again
    bool Knows(uint32_t id, uint32_t groups) const { const auto it = all_.find(id); return it != all_.end() && (it->second.tasks || it->second.groups == groups); }
    void Meet(uint32_t id, uint32_t script, uint32_t groups, bool tasks) { Script& s = all_[id]; s.script = script; s.groups = groups; s.tasks = tasks; }
    void Seen(uint32_t id, uint64_t now) {
        if (const auto it = all_.find(id); it != all_.end()) { ++it->second.turns; it->second.lastMs = now; }
        if (sinceMs_ == 0) sinceMs_ = now;
        if (now < sinceMs_ + kWindowMs) return;
        int most = 0;
        for (const auto& [n, s] : all_) most = (std::max)(most, s.turns);
        std::string said;
        for (auto i = all_.begin(); i != all_.end();) {
            Script& s = i->second;
            const bool stays = s.script != kOpening && !IsShop(s.script);
            if (stays && s.turns >= 5 && s.turns * 2 >= most) framesMs_ = now;
            if (stays && s.tasks && s.turns > 0) tasksMs_ = now;
            char one[48];
            std::snprintf(one, sizeof(one), "%s%08X%s%s", said.empty() ? "" : ", ", s.script, s.turns * 2 >= most ? "" : " now and then", s.tasks ? " with tasks" : "");
            said += one;
            s.turns = 0;
            if (now > s.lastMs + kTasksMs) i = all_.erase(i); else ++i;
        }
        sinceMs_ = now;
        // One that is at the limit would fill the log.
        if (said != said_ && now >= toldMs_) { said_ = said; toldMs_ = now + 30000; const std::lock_guard<std::mutex> lock(mu_); told_ = said; }
    }
    bool Steady(uint64_t now) const { return framesMs_ != 0 && tasksMs_ != 0 && now < framesMs_ + kKeepMs && now < tasksMs_ + kTasksMs; }
    /// From any thread: the scripts that are running, when they are others.
    std::string Told() { const std::lock_guard<std::mutex> lock(mu_); return std::exchange(told_, {}); }

private:
    struct Script { uint32_t script = 0, groups = 0; bool tasks = false; int turns = 0; uint64_t lastMs = 0; };
    std::map<uint32_t, Script> all_;
    uint64_t sinceMs_ = 0, framesMs_ = 0, tasksMs_ = 0, toldMs_ = 0;
    std::string said_, told_;
    std::mutex mu_;
};

inline Turns& TheTurns() { static Turns t; return t; }

/// Which scripts may begin.
class Gate {
public:
    /// What the story begins when the player comes in stays. The first mission of a new game does not need so long.
    static constexpr uint64_t kSettleMs = 5000, kOpeningMs = 1000;

    void CloseShops(bool closed) { shops_.store(closed, std::memory_order_release); }
    bool ShopsClosed() const { return shops_.load(std::memory_order_acquire); }

    /// In the turn of any script. @param up the player is in the world of a server, and the story has to leave them alone
    /// @param steady without the missions there would still be turns for this plugin
    void Look(bool up, bool steady, uint64_t now) {
        if (!up) upMs_ = 0;
        else if (upMs_ == 0) upMs_ = now;
        missions_.store(up && steady && now >= upMs_ + kSettleMs, std::memory_order_release);
        opening_.store(up && steady && now >= upMs_ + kOpeningMs, std::memory_order_release);
    }
    bool MissionsClosed() const { return missions_.load(std::memory_order_acquire); }

    /// From the game, before it begins one.
    bool May(uint32_t script) {
        const bool may = IsShop(script) ? !ShopsClosed()
            : script == kOpening ? !opening_.load(std::memory_order_acquire)
            : script == kStory || script == kPhotoMode || !MissionsClosed();
        if (!may) { last_.store(script, std::memory_order_relaxed); refused_.fetch_add(1, std::memory_order_release); }
        return may;
    }
    /// Whether one that is already running has to end.
    bool Goes(uint32_t script) const { return IsShop(script) ? ShopsClosed() : script == kOpening && opening_.load(std::memory_order_acquire); }
    bool Busy() const { return ShopsClosed() || opening_.load(std::memory_order_acquire); }

    uint32_t Refused() const { return refused_.load(std::memory_order_acquire); }
    uint32_t LastRefused() const { return last_.load(std::memory_order_relaxed); }

private:
    std::atomic<bool> shops_{false}, missions_{false}, opening_{false};
    std::atomic<uint32_t> refused_{0}, last_{0};
    uint64_t upMs_ = 0;
};

inline Gate& TheGate() { static Gate g; return g; }

/// The systems with a name that the story turns on: shops, cash machines, hired cars... The game keeps which script asked for each one, and
/// one is off when no script asks for it. So what has to be off is taken from each script in its own turn, and given back in it as well.
class Systems {
public:
    struct Game {
        virtual ~Game() = default;
        virtual bool Asked(uint32_t script, uint32_t system) = 0;
        virtual bool On(uint32_t system) = 0;
        /// As if the script that has its turn did it.
        virtual void Switch(uint32_t system, bool on) = 0;
    };
    static constexpr uint64_t kEveryMs = 500, kGiveBackMs = 20000;

    /// system -> on or off. The ones that are not there are as the game wants.
    void Want(std::map<uint32_t, bool> rules) {
        if (rules == rules_) return;
        rules_ = std::move(rules);
        next_.clear();
        endMs_ = 0;
    }
    bool Idle() const { return rules_.empty() && ours_.empty(); }

    /// In the turn of that script.
    void Turn(Game& g, uint32_t script, uint64_t now) {
        if (Idle()) return;
        if (next_.size() > 256) next_.clear();
        uint64_t& next = next_[script];
        if (now < next) return;
        next = now + kEveryMs;
        for (auto it = ours_.begin(); it != ours_.end();) {
            const auto rule = rules_.find(it->first.second);
            if (it->first.first != script || (rule != rules_.end() && rule->second == it->second)) { ++it; continue; }
            g.Switch(it->first.second, !it->second);
            it = ours_.erase(it);
        }
        for (const auto& [system, on] : rules_) {
            if (on ? g.On(system) : !g.Asked(script, system)) continue;
            g.Switch(system, on);
            ours_[{script, system}] = on;
        }
        // A script that ended has nothing to get back: the game forgot what it asked for.
        if (!rules_.empty()) return;
        if (endMs_ == 0) endMs_ = now + kGiveBackMs;
        if (now >= endMs_) ours_.clear();
    }

private:
    std::map<uint32_t, bool> rules_;
    std::map<std::pair<uint32_t, uint32_t>, bool> ours_;  // (script, system) -> what was done
    std::map<uint32_t, uint64_t> next_;
    uint64_t endMs_ = 0;
};

inline Systems& TheSystems() { static Systems s; return s; }

#ifndef SCARLETT_FAKE_GAME

/// The function behind StartNewScriptWithNameHash, and nothing else begins a script. It reads the name from the first value, and what it
/// writes in the answer is the number of the script: zero if there is none.
inline constexpr uint32_t kStart = 0x03DDF420;
inline constexpr uint8_t kStartCode[] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00};
/// (script, system, ?), twelve bytes each, and how many: what 0x03CDDA00 goes through.
inline constexpr uint32_t kAsked = 0x092DFAF0, kAskedCount = 0x092DFAEC;

class StoryScripts {
public:
    /// @returns what the log says about it
    static std::string Open(const std::wstring& directory, const std::string& version, uintptr_t base, ULONGLONG nowMs) {
        if (!tried_.Begin(directory, L"scarlett_story.trial", version, nowMs)) return "the game closed twice while it was tried: with this version its scripts begin as always";
        return hook_.Install(reinterpret_cast<uint8_t*>(base + kStart), kStartCode, sizeof(kStartCode), reinterpret_cast<void*>(&OnStart), reinterpret_cast<void**>(&start_))
            ? "the scripts of the game ask before they begin" : "this build is another one: its scripts begin as always";
    }

    /// In the turn of each script. @param up the player is in the world of a server that wants no missions
    static void Turn(uintptr_t base, void* context, bool up, uint64_t now) {
        const uint32_t script = ScriptOf(context);
        if (script == 0) return;
        if (up) {
            Turns& turns = TheTurns();
            void* program = abi::GetScriptProgram(context);
            const uint32_t groups = program != nullptr ? abi::TypeGroupsOf(program) : 0;
            if (!turns.Knows(script, groups)) {
                abi::PedTaskTypeInfo info{};
                turns.Meet(script, game::GetHashOfThread(base, int32_t(script)), groups, program != nullptr && abi::FindPedTaskTypeId(base, program, info) >= 0);
            }
            turns.Seen(script, now);
        }
        TheGate().Look(up && start_ != nullptr, TheTurns().Steady(now), now);
        if (TheSystems().Idle()) return;
        Live live(base);
        TheSystems().Turn(live, script, now);
    }

    /// Once in a frame: the ones that were running when they were closed are asked to end, and they do it by themselves.
    static void Frame(uintptr_t base, uint64_t now) {
        if (!TheGate().Busy()) { asked_.clear(); return; }
        if (now < lookMs_) return;
        lookMs_ = now + 1000;
        game::ScriptThreadIteratorReset(base);
        for (int i = 0; i < 1024; ++i) {
            const int32_t id = game::ScriptThreadIteratorGetNextThreadId(base);
            if (id == 0) break;
            if (!TheGate().Goes(game::GetHashOfThread(base, id)) || std::find(asked_.begin(), asked_.end(), id) != asked_.end()) continue;
            game::RequestThreadExit(base, id);
            asked_.push_back(id);
            ++ended_;
        }
    }
    static uint32_t Ended() { return ended_; }

private:
    struct Live final : Systems::Game {
        explicit Live(uintptr_t b) : base(b) {}
        bool Asked(uint32_t script, uint32_t system) override {
            __try {
                const uint32_t count = *reinterpret_cast<const uint32_t*>(base + kAskedCount);
                const auto* at = *reinterpret_cast<const uint32_t* const*>(base + kAsked);
                for (uint32_t i = 0; at != nullptr && i < count && i < 4096; ++i, at += 3) if (at[0] == script && at[1] == system) return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
            return false;
        }
        bool On(uint32_t system) override { return game::IsWorldSystemEnabled(base, system); }
        void Switch(uint32_t system, bool on) override { game::SetWorldSystemEnabled(base, system, on); }
        uintptr_t base;
    };

    /// The number of the script whose turn it is, where 0x03CDD8A0 reads it.
    static uint32_t ScriptOf(void* context) {
        __try { return *reinterpret_cast<const uint32_t*>(*reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(context) + 8) + 0x348); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    using StartFn = void(__fastcall*)(uintptr_t* call);
    static void __fastcall OnStart(uintptr_t* call) {
        // With a count below zero the game only asks which function this is.
        if (reinterpret_cast<const int32_t*>(call)[4] >= 0 && !TheGate().May(*reinterpret_cast<const uint32_t*>(call[0]))) { *reinterpret_cast<uint64_t*>(call[1]) = 0; return; }
        start_(call);
    }

    static inline hook::InlineHook hook_;
    static inline StartFn start_ = nullptr;
    static inline Tried tried_;
    static inline std::vector<int32_t> asked_;
    static inline uint64_t lookMs_ = 0;
    static inline uint32_t ended_ = 0;
};

#endif

}  // namespace scarlett::story
