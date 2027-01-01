// SPDX-License-Identifier: Apache-2.0
// The buttons of the game itself, with the words of a resource: in the corner of the screen, or standing at a place. That a button of the corner is
// of the types 7 and 17, which definition is the one of a plain press, and which functions write the words, come from VISE (MIT, Copyright (c) 2026
// letilav0), seen through FasterMP (GPL-3.0); every function is looked at before the first call, and in another build nothing is asked.
#pragma once

#include "GameCalls.h"
#include "MapMarks.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>

namespace scarlett::prompts {

/// The button that the game uses for the things that are in front.
inline constexpr uint32_t kUse = 0x5181713D;
inline constexpr size_t kWords = 60;

/// What the game does with a button. 0 is none. It is apart so that the rest can be looked at without the game.
struct Hands {
    std::function<int32_t(const std::string& words, uint32_t control)> corner;
    std::function<int32_t(const std::string& words, const abi::Vec3& at)> stand;
    std::function<bool(int32_t)> cornerPressed, standing, standPressed;
    std::function<void(int32_t, bool /*stands*/)> drop;
};

/// The ones that the resources want. The game takes away the ones that stand when it likes, and they are put again.
class Desk {
public:
    /// @return its number, or 0 if the game does not show it
    int64_t Want(const Hands& game, const std::string& words, uint32_t control, const abi::Vec3* at, uint64_t now) {
        One one;
        one.words = marks::Label(words, kWords);
        one.control = control != 0 ? control : kUse;
        if (at != nullptr) { one.stands = true; one.at = *at; }
        if (one.words.empty() || !Put(game, one, now)) return 0;
        all_[++last_] = std::move(one);
        return last_;
    }

    void Drop(const Hands& game, int64_t id) {
        const auto it = all_.find(id);
        if (it == all_.end()) return;
        if (it->second.handle != 0) game.drop(it->second.handle, it->second.stands);
        all_.erase(it);
    }

    /// Whether it went down since the last time that it was asked.
    bool Pressed(int64_t id) {
        const auto it = all_.find(id);
        return it != all_.end() && std::exchange(it->second.pressed, false);
    }

    void Step(const Hands& game, uint64_t now) {
        for (auto& entry : all_) {
            One& one = entry.second;
            if (!one.stands) { one.pressed |= one.handle != 0 && game.cornerPressed(one.handle); continue; }
            if (one.handle != 0 && !game.standing(one.handle)) { one.handle = 0; one.next = now + 500; }
            if (one.handle == 0) { if (now >= one.next) Put(game, one, now); continue; }
            // It reads as pressed for a while: only the change counts.
            const bool down = game.standPressed(one.handle);
            one.pressed |= down && !std::exchange(one.down, down);
            one.down = down;
        }
    }

    bool Empty() const { return all_.empty(); }

private:
    struct One { std::string words; uint32_t control = 0; bool stands = false, down = true, pressed = false; abi::Vec3 at{}; int32_t handle = 0; uint64_t next = 0; };

    static bool Put(const Hands& game, One& one, uint64_t now) {
        one.handle = one.stands ? game.stand(one.words, one.at) : game.corner(one.words, one.control);
        one.down = true;
        one.next = now + 5000;
        return one.handle != 0;
    }

    std::map<int64_t, One> all_;
    int64_t last_ = 0;
};

#ifndef SCARLETT_FAKE_GAME
namespace detail {

constexpr uintptr_t kFind = 0x029E8D30, kCorner = 0x00508D30, kStand = 0x020F48D0;
constexpr int32_t kPlainPress = static_cast<int32_t>(0x86466347u);

inline bool Known(uintptr_t base) {
    static const bool known = [base] {
        static constexpr uint8_t find[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x36, 0x38, 0xED, 0xFD, 0x48, 0x85, 0xC0, 0x74, 0x1B, 0x4C, 0x8B, 0x00, 0x48, 0x89, 0xC1, 0xBA, 0x17, 0xF0, 0x8A, 0x65};
        static constexpr uint8_t corner[] = {0x48, 0x85, 0xC9, 0x74, 0x12, 0x4D, 0x85, 0xC0, 0x75, 0x05, 0xE9, 0x81, 0x01, 0x00, 0x00, 0x4C, 0x89, 0xC2, 0xE9};
        static constexpr uint8_t stand[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0xD3, 0xE8, 0x4F, 0x03, 0x8F, 0xFE, 0x48, 0x85, 0xDB, 0x0F, 0x84, 0xA3, 0x00, 0x00, 0x00, 0x48, 0x89, 0xC6};
        return base != 0 && abi::MatchesPrologue(base, kFind, find, sizeof(find)) && abi::MatchesPrologue(base, kCorner, corner, sizeof(corner)) &&
               abi::MatchesPrologue(base, kStand, stand, sizeof(stand));
    }();
    return known;
}

struct Asked { uintptr_t base; int32_t handle; const char* words; bool stands, done; };

/// Both functions copy the words.
inline void __fastcall Write(void* at) {
    Asked& q = *static_cast<Asked*>(at);
    void* gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexLock)(gate);
    if (q.stands) {
        reinterpret_cast<void(__fastcall*)(int32_t, const char*)>(q.base + kStand)(q.handle, q.words);
        q.done = true;
    } else if (const uintptr_t it = reinterpret_cast<uintptr_t(__fastcall*)(int32_t)>(q.base + kFind)(q.handle); it != 0) {
        reinterpret_cast<void(__fastcall*)(uintptr_t, uint32_t, const char*)>(q.base + kCorner)(it, 0, q.words);
        q.done = true;
    }
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}

inline bool Words(uintptr_t base, int32_t handle, const std::string& words, bool stands) {
    Asked q{base, handle, words.c_str(), stands, false};
    const uint64_t args[1] = {static_cast<uint32_t>(handle)};
    return calls::Run(stands ? kStand : kCorner, &Write, &q, args, 1, true) && q.done;
}

inline void Drop(uintptr_t base, int32_t handle, bool stands) {
    if (!stands) game::PromptDelete(base, handle);
    else if (game::InteractionIsThere(base, handle)) game::RemoveInteraction(base, handle);
}

}  // namespace detail

inline Hands OfTheGame(uintptr_t base) {
    Hands h;
    h.corner = [base](const std::string& words, uint32_t control) -> int32_t {
        if (!detail::Known(base)) return 0;
        const int32_t it = game::PromptBegin(base);
        if (it == 0) return 0;
        game::PromptSetType(base, it, 7);
        game::PromptSetType(base, it, 17);
        game::PromptSetControl(base, it, control);
        game::PromptSetStandardMode(base, it, 0);
        const bool good = detail::Words(base, it, words, false);
        game::PromptEnd(base, it);
        if (good) return it;
        detail::Drop(base, it, false);
        return 0;
    };
    h.stand = [base](const std::string& words, const abi::Vec3& at) -> int32_t {
        if (!detail::Known(base)) return 0;
        const int32_t it = game::AddInteraction(base, detail::kPlainPress, at, {}, {}, false, false, 0, false);
        if (it == 0) return 0;
        if (!detail::Words(base, it, words, true)) { detail::Drop(base, it, true); return 0; }
        game::GrantInteraction(base, it);
        return it;
    };
    h.cornerPressed = [base](int32_t it) { return game::PromptIsJustPressed(base, it); };
    h.standing = [base](int32_t it) { return game::InteractionIsThere(base, it); };
    h.standPressed = [base](int32_t it) { return game::InteractionIsDone(base, it); };
    h.drop = [base](int32_t it, bool stands) { detail::Drop(base, it, stands); };
    return h;
}
#endif

}  // namespace scarlett::prompts
