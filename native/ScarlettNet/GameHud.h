// SPDX-License-Identifier: Apache-2.0
// The panels that the game draws over the world (the map, the money, the weapon, the stars...), hidden one by one. In each frame the game
// decides for each panel whether it is seen, by its own rules, and then it applies what it decided. Between the two, the ones that somebody
// wants out are said to be hidden. The rules of the game are not touched: when nobody wants one out any more, the game decides again.
#pragma once

#ifndef SCARLETT_FAKE_GAME
#include "InlineHook.h"
#include "Trial.h"
#endif

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace scarlett::hud {

/// The numbers that the game gives to what makes up a panel. Each one was seen on the screen by others: NOTICE.md says by whom.
struct Panel { const char* name; uint8_t nodes[4]; };
inline constexpr Panel kPanels[] = {
    {"minimap", {34, 116}}, {"compass", {88}}, {"clock", {76, 116}}, {"health", {62}}, {"stamina", {63}}, {"focus", {60}},
    {"money", {3, 4, 120, 121}}, {"weapon", {1}}, {"ammo", {2}}, {"stars", {37, 96}}, {"vehicle", {68}}, {"profile", {69}}, {"parachute", {103}},
};
inline constexpr uint32_t kPanelCount = uint32_t(sizeof(kPanels) / sizeof(kPanels[0])), kEveryPanel = (1u << kPanelCount) - 1;

/// @returns its place in the list, or -1
inline int PanelNamed(const std::string& name) {
    for (uint32_t i = 0; i < kPanelCount; ++i) if (name == kPanels[i].name) return int(i);
    return -1;
}
constexpr uint32_t PanelBit(int panel) { return panel < 0 ? 0 : 1u << panel; }

/// The component of GTA V with that number, in the panels of this game. Zero: there is none like it.
inline uint32_t OfGtaV(int64_t component) {
    static const uint32_t stars = PanelBit(PanelNamed("stars")), weapon = PanelBit(PanelNamed("weapon")) | PanelBit(PanelNamed("ammo")), money = PanelBit(PanelNamed("money")), vehicle = PanelBit(PanelNamed("vehicle"));
    switch (component) {
        case 1: return stars;
        case 2: return weapon;
        case 3: case 4: case 13: return money;
        case 6: case 8: return vehicle;
        default: return 0;
    }
}

/// The panels that are out, one bit for each. The game reads it from the thread that draws them.
inline std::atomic<uint32_t>& Out() { static std::atomic<uint32_t> out{0}; return out; }

inline constexpr uint32_t kNodes = 125, kUnseen = 0x0A, kHide = 2;

/// What is done to what the game decided for one of them.
struct Node {
    uint32_t asked = 0;  // what the game wanted when it was put out
    /// @param now what the game has decided @returns what it has to be
    uint32_t Step(uint32_t now, bool out) {
        if (out) {
            if ((now & kUnseen) != 0) return now;
            asked = now;
            return kHide;
        }
        const uint32_t before = asked;
        asked = 0;
        return before != 0 && now == kHide ? before : now;  // the game decides again in the next frame: this is for the one that does not
    }
};

#ifndef SCARLETT_FAKE_GAME

/// (the manager of 0x078AEED0): applies what was decided, from the root at +0x20 down. 0x006AEAB0 calls it in each frame. The decision of
/// each one is at +4 of it, and its place is +0x20 and eight bytes for each number.
inline constexpr uint32_t kApply = 0x006AEAE0;
inline constexpr uint8_t kApplyStart[] = {0x48, 0x89, 0xCA, 0x48, 0x8B, 0x49, 0x20, 0x48, 0x85, 0xC9};
/// The one that decides, of which the same is known. If it is not this, +4 may be another thing.
inline constexpr uint32_t kDecide = 0x0008EE80;
inline constexpr uint8_t kDecideStart[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC3, 0x48, 0x89, 0xD6, 0x48, 0x89, 0xCF, 0x80, 0xF3, 0x01, 0xE8};

class GameHud {
public:
    /// @returns what the log says about it
    static std::string Open(const std::wstring& directory, const std::string& version, uintptr_t base, ULONGLONG nowMs) {
        if (!tried_.Begin(directory, L"scarlett_hud.trial", version, nowMs)) return "the game closed twice while they were tried: with this version the panels of the game stay";
        const auto* decide = reinterpret_cast<const uint8_t*>(base + kDecide);
        on_ = hook::IsReadableExec(decide) && std::memcmp(decide, kDecideStart, sizeof(kDecideStart)) == 0
            && hook_.Install(reinterpret_cast<uint8_t*>(base + kApply), kApplyStart, sizeof(kApplyStart), reinterpret_cast<void*>(&OnApply), reinterpret_cast<void**>(&apply_));
        return on_ ? "the panels of the game can be hidden one by one" : "this build is another one: the panels of the game stay";
    }
    static bool On() { return on_; }

private:
    using ApplyFn = void(__fastcall*)(uint8_t* manager);

    static void __fastcall OnApply(uint8_t* manager) {
        const uint32_t out = Out().load(std::memory_order_relaxed);
        if ((out | was_) != 0 && manager != nullptr) Put(manager, out);
        apply_(manager);
    }
    static void Put(uint8_t* manager, uint32_t out) {
        uint64_t which[2]{};
        for (uint32_t i = 0; i < kPanelCount; ++i)
            if (((out | was_) >> i & 1) != 0) for (const uint8_t n : kPanels[i].nodes) if (n != 0) which[n >> 6] |= uint64_t(1) << (n & 63);
        uint64_t hide[2]{};
        for (uint32_t i = 0; i < kPanelCount; ++i)
            if ((out >> i & 1) != 0) for (const uint8_t n : kPanels[i].nodes) if (n != 0) hide[n >> 6] |= uint64_t(1) << (n & 63);
        was_ = out;
        __try {
            for (uint32_t n = 1; n < kNodes; ++n) {
                if ((which[n >> 6] >> (n & 63) & 1) == 0) continue;
                uint8_t* const node = *reinterpret_cast<uint8_t**>(manager + 0x20 + n * 8);
                if (node == nullptr) continue;
                uint32_t& decided = *reinterpret_cast<uint32_t*>(node + 4);
                const uint32_t now = decided, wanted = nodes_[n].Step(now, (hide[n >> 6] >> (n & 63) & 1) != 0);
                if (wanted != now) decided = wanted;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) { Out().store(0); was_ = 0; }
    }

    static inline hook::InlineHook hook_;
    static inline ApplyFn apply_ = nullptr;
    static inline Tried tried_;
    static inline std::atomic<bool> on_{false};
    static inline uint32_t was_ = 0;  // only the thread that draws them
    static inline std::array<Node, kNodes> nodes_{};
};

#endif

}  // namespace scarlett::hud
