// SPDX-License-Identifier: Apache-2.0
// The functions of plugin.txt, one typed C++ function for each. Before the first call it is checked that the function still
// carries its own hash where the table says; one that is not there, or that fails, is never called again.
#pragma once

#ifdef SCARLETT_FAKE_GAME
#include "fake_game.h"
#else
#include "GameAbi.h"
#include "NativeInvoker.h"
#endif

#include <atomic>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace scarlett::game {

enum class Fn : uint16_t;
struct Row { const char* name; uint64_t hash; uint32_t rva; uint16_t mark; };

/// The cells of 64 bits that a function of the game reads. An entity and a place take two.
struct Args {
    uint64_t at[16]{};
    int count = 0;

    void E(const abi::NativeHandle& h) { M(h.lo); M(h.hi); }
    void V(const abi::Vec3& v) { M(Bits(v.x) | static_cast<uint64_t>(Bits(v.y)) << 32); M(Bits(v.z)); }
    void F(float v) { M(Bits(v)); }
    void I(int32_t v) { M(static_cast<uint32_t>(v)); }
    void B(bool v) { M(v ? 1u : 0u); }
    void H(uint32_t v) { M(v); }
    void P(const void* p) { M(reinterpret_cast<uint64_t>(p)); }
    void Skip() { M(0); }
    void M(uint64_t v) { if (count < 16) at[count++] = v; }
    static uint32_t Bits(float v) { uint32_t b = 0; std::memcpy(&b, &v, 4); return b; }
};

struct Ret {
    uint64_t at[4]{};

    abi::NativeHandle E() const { abi::NativeHandle h{}; h.lo = at[0]; h.hi = at[1]; return h; }
    abi::Vec3 V() const { abi::Vec3 v{}; v.x = Num(at[0]); v.y = Num(at[0] >> 32); v.z = Num(at[1]); return v; }
    float F() const { return Num(at[0]); }
    int32_t I() const { return static_cast<int32_t>(static_cast<uint32_t>(at[0])); }
    bool B() const { return static_cast<uint32_t>(at[0]) != 0; }
    uint32_t H() const { return static_cast<uint32_t>(at[0]); }
    uint64_t M() const { return at[0]; }
    static float Num(uint64_t cell) { const uint32_t b = static_cast<uint32_t>(cell); float v = 0; std::memcpy(&v, &b, 4); return v; }
};

/// All zeros when the function cannot be called.
Ret Ask(uintptr_t base, Fn fn, const Args& a);

}  // namespace scarlett::game

#include "PluginNatives.gen.h"

namespace scarlett::game {

/// 0 not looked at yet, 1 good, 2 not where it should be, 3 failed inside the game.
inline std::atomic<uint8_t>& StateOf(Fn fn) {
    static std::atomic<uint8_t> states[std::size(kRows)]{};
    return states[static_cast<size_t>(fn)];
}

/// Names of the functions that cannot be used, to write them in the log once.
inline const char* TakeBroken() {
    static std::atomic<bool> told[std::size(kRows)]{};
    for (size_t i = 0; i < std::size(kRows); ++i)
        if (StateOf(static_cast<Fn>(i)).load(std::memory_order_relaxed) >= 2 && !told[i].exchange(true)) return kRows[i].name;
    return nullptr;
}

inline Ret Ask(uintptr_t base, Fn fn, const Args& a) {
    Ret r;
#ifdef SCARLETT_FAKE_GAME
    abi::W(base).Answer(kRows[static_cast<size_t>(fn)].name, a.at, a.count, r.at);
#else
    const Row& row = kRows[static_cast<size_t>(fn)];
    std::atomic<uint8_t>& state = StateOf(fn);
    uint8_t known = state.load(std::memory_order_relaxed);
    if (known == 0) {
        uint64_t there = 0;
        known = abi::SafeReadCodeBytes(base + row.rva + row.mark, &there, sizeof(there)) && there == row.hash ? 1 : 2;
        state.store(known, std::memory_order_relaxed);
    }
    if (known != 1) return r;
    if (!backend::detail::InvokeNativeAddressPod(base + row.rva, a.at, a.count, r.at)) {
        state.store(3, std::memory_order_relaxed);
        r = Ret{};
    }
#endif
    return r;
}

}  // namespace scarlett::game
