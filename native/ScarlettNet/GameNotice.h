// SPDX-License-Identifier: Apache-2.0
// The notices of the game itself: the band across the screen, the big words in the middle, the tip, the short line and the card. Each one is a
// record that the game makes and its own queue takes. Where they are and which field is which comes from VISE (MIT, Copyright (c) 2026 letilav0);
// every function is looked at before the first call, and in another build nothing is asked.
#pragma once

#include "GameAbi.h"
#include "MapMarks.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace scarlett::notice {

struct Kind { const char* name; uint32_t type, bytes, category; float seconds; uint32_t make; uint16_t title, line; };
inline constexpr Kind kKinds[] = {
    {"band", 0, 0xD8, 0xB603BEDA, 4.0f, 0x0587B1A0, 0xD0, 0},
    {"big", 1, 0x70, 0, 4.0f, 0x0237E6E0, 0x60, 0x58},
    {"tip", 4, 0x68, 0xEDE11BCF, 7.5f, 0x0237EA50, 0x60, 0},
    {"line", 11, 0x68, 0, 5.0f, 0x05A7A130, 0x60, 0},
    {"card", 12, 0xC8, 0x33104E7C, 5.0f, 0x0237F0E0, 0x98, 0xA8},
};
inline const Kind* KindOf(const std::string& name) {
    for (const Kind& k : kKinds) if (name == k.name) return &k;
    return nullptr;
}

namespace detail {

constexpr uintptr_t kQueue = 0x01390610, kPost = 0x01CA1CD0, kRoom = 0x04F97130, kWords = 0x00C1B970;

inline bool Known(uintptr_t base) {
    static const bool known = [base] {
        static constexpr uint8_t queue[] = {0x48, 0x8B, 0x05}, room[] = {0xBA, 0x10, 0x00, 0x00, 0x00, 0xE9};
        static constexpr uint8_t post[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38, 0x4C, 0x89, 0xC6, 0x45, 0x8B, 0x40, 0x34, 0x89, 0xD3, 0x48, 0x89, 0xCF, 0xE8};
        static constexpr uint8_t words[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x89, 0xD1, 0xBA, 0xFF, 0xFF, 0xFF, 0xFF, 0xE8};
        static constexpr uint8_t make[] = {0x56, 0x48, 0x83, 0xEC, 0x20};
        bool good = base != 0 && abi::MatchesPrologue(base, kQueue, queue, sizeof(queue)) && abi::MatchesPrologue(base, kRoom, room, sizeof(room)) &&
                    abi::MatchesPrologue(base, kPost, post, sizeof(post)) && abi::MatchesPrologue(base, kWords, words, sizeof(words));
        for (const Kind& k : kKinds) {
            // The kind goes in a register in the first thing that each one does: none has the record of another.
            uint8_t there[10]{};
            good = good && abi::MatchesPrologue(base, k.make, make, sizeof(make)) && abi::SafeReadCodeBytes(base + k.make, there, sizeof(there)) &&
                   (k.type == 0 ? there[5] == 0x31 && there[6] == 0xD2 : there[5] == 0xBA && there[6] == k.type && there[7] == 0);
        }
        return good;
    }();
    return known;
}

struct Asked { uintptr_t base; const Kind* kind; const char* title; const char* line; float seconds; uint32_t number; };

inline void __fastcall Post(void* at) {
    Asked& q = *static_cast<Asked*>(at);
    void* gate = reinterpret_cast<void*>(q.base + abi::kRvaScriptEntityMutex);
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexLock)(gate);
    const uintptr_t queue = reinterpret_cast<uintptr_t(__fastcall*)()>(q.base + kQueue)();
    const uintptr_t record = queue != 0 ? reinterpret_cast<uintptr_t(__fastcall*)(uint64_t)>(q.base + kRoom)(q.kind->bytes) : 0;
    if (record != 0) {
        reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(q.base + q.kind->make)(record);
        const auto put = [record](size_t where, const auto& v) { std::memcpy(reinterpret_cast<void*>(record + where), &v, sizeof(v)); };
        const uint32_t none = 0;
        put(0x34, q.kind->category);
        for (const size_t where : {0x38, 0x3C, 0x40}) put(where, none);  // the buttons and the two sounds
        put(0x48, q.kind->type);
        put(0x4C, q.seconds);
        const auto words = reinterpret_cast<void(__fastcall*)(uintptr_t, const char*)>(q.base + kWords);
        words(record + q.kind->title, q.title);
        if (q.kind->line != 0 && *q.line) words(record + q.kind->line, q.line);
        // From here on the record belongs to the queue, which frees it if it does not want it.
        q.number = reinterpret_cast<uint32_t(__fastcall*)(uintptr_t, uint32_t, uintptr_t)>(q.base + kPost)(queue, q.kind->type, record);
    }
    reinterpret_cast<void(__fastcall*)(void*)>(q.base + abi::kRvaScriptMutexUnlock)(gate);
}

}  // namespace detail

/// @return false if the game does not take it: whoever asks has to say it another way
inline bool Show(uintptr_t base, const Kind& kind, const std::string& title, const std::string& line, double seconds) {
    const std::string first = marks::Label(title, 160), second = marks::Label(line, 160);
    if (first.empty() || !detail::Known(base)) return false;
    const float time = std::isfinite(seconds) && seconds > 0 ? float((std::min)(seconds, 30.0)) : kind.seconds;
    detail::Asked q{base, &kind, first.c_str(), second.c_str(), time, 0};
    const uint64_t args[1] = {kind.type};
    return calls::Run(detail::kPost, &detail::Post, &q, args, 1, true) && q.number != 0;
}

}  // namespace scarlett::notice
