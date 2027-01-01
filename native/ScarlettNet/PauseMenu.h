// SPDX-License-Identifier: Apache-2.0
// Puts the rows of PauseRows.h in the pause menu of the game, and tells what the player picked. The game reads the layout of
// the menu each time that it opens, so what the rows say is always true. If anything is not as expected, its menu stays as it was.
#pragma once

#include "InlineHook.h"
#include "PauseRows.h"

#include <atomic>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::menu {

class PauseMenu {
public:
    // Build 1.0.2.1. The first reads a document that is already in memory; through the second goes every piece of news of the menus.
    static constexpr uint32_t kReadRva = 0x9DF920, kNewsRva = 0x1B96760;

    static bool Install(uintptr_t base) {
        // push r14; push rsi; push rdi; push rbx; sub rsp, 0x138; cmp dword ptr [r8], "PSIN"
        static constexpr uint8_t kRead[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x38, 0x01, 0x00, 0x00, 0x41, 0x81, 0x38, 0x50, 0x53, 0x49, 0x4E};
        // The news first: a row that is seen has to work.
        return InstallNews(base) && s_readHook.Install(reinterpret_cast<uint8_t*>(base + kReadRva), kRead, sizeof(kRead), reinterpret_cast<void*>(&OnRead), reinterpret_cast<void**>(&s_read));
    }
    /// Only the news, once. The phone of the game sends its own through the same function.
    static bool InstallNews(uintptr_t base) {
        // push r15, r14, r13, r12, rsi, rdi, rbp, rbx; sub rsp, 0x178
        static constexpr uint8_t kNews[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x78, 0x01, 0x00, 0x00};
        return s_news != nullptr || s_newsHook.Install(reinterpret_cast<uint8_t*>(base + kNewsRva), kNews, sizeof(kNews), reinterpret_cast<void*>(&OnNews), reinterpret_cast<void**>(&s_news));
    }
    /// Somebody else that hears the news, with their channel and their three first words. It answers whether they stay with it.
    using Listener = bool (*)(uint32_t, const uint32_t*);
    static void Listen(Listener l) { s_listener = l; }

    static void Say(bool online, i18n::Lang language) { s_online = online; s_language = language; }
    static Pick TakePick() { return static_cast<Pick>(s_pick.exchange(0)); }

    static void TakeLines(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(s_gate);
        out.insert(out.end(), s_lines.begin(), s_lines.end());
        s_lines.clear();
    }

private:
    using ReadFn = void(__fastcall*)(void*, void*, const uint8_t*, int, const char*, void*);
    using NewsFn = uint8_t(__fastcall*)(void*, uint32_t, const uint32_t*);

    static void Log(const std::string& text) {
        std::lock_guard<std::mutex> lock(s_gate);
        if (s_said < 40) { ++s_said; s_lines.push_back("pause menu: " + text); }
    }

    /// The game may keep what it read until the next time, so the last two are kept.
    static const std::vector<uint8_t>* Build(const uint8_t* data, int size) {
        try {
            if (size <= 0 || !IsPauseMenu(data, static_cast<size_t>(size))) return nullptr;
            static std::mutex one;
            static std::vector<uint8_t> built[2];
            static int last = 0;
            std::lock_guard<std::mutex> lock(one);
            std::string why;
            std::vector<uint8_t> made;
            if (!AddRows(data, static_cast<size_t>(size), RowsFor(s_online, s_language), made, why)) {
                Log("the menu of the game stays as it is: " + why);
                return nullptr;
            }
            last ^= 1;
            built[last] = std::move(made);
            Log("our rows are in (" + std::to_string(size) + " bytes, now " + std::to_string(built[last].size()) + ")");
            return &built[last];
        } catch (...) {
            Log("the menu of the game stays as it is: no memory");
            return nullptr;
        }
    }

    static void __fastcall OnRead(void* a, void* out, const uint8_t* data, int size, const char* kind, void* b) {
        const std::vector<uint8_t>* ours = Build(data, size);
        if (ours != nullptr) s_read(a, out, ours->data(), static_cast<int>(ours->size()), kind, b);
        else s_read(a, out, data, size, kind, b);
    }

    static uint8_t __fastcall OnNews(void* menus, uint32_t channel, const uint32_t* words) {
        const Pick p = words != nullptr ? PickOf(channel, words) : Pick::None;
        if (p == Pick::None) {
            const Listener l = words != nullptr ? s_listener.load(std::memory_order_acquire) : nullptr;
            return l != nullptr && l(channel, words) ? uint8_t(1) : s_news(menus, channel, words);
        }
        s_pick = static_cast<int>(p);
        return 1;
    }

    static inline hook::InlineHook s_readHook, s_newsHook;
    static inline ReadFn s_read = nullptr;
    static inline NewsFn s_news = nullptr;
    static inline std::atomic<Listener> s_listener{nullptr};
    static inline std::atomic<bool> s_online{false};
    static inline std::atomic<i18n::Lang> s_language{i18n::Lang::En};
    static inline std::atomic<int> s_pick{0};
    static inline std::mutex s_gate;
    static inline std::vector<std::string> s_lines;
    static inline int s_said = 0;
};

}  // namespace scarlett::menu
