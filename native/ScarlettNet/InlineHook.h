// SPDX-License-Identifier: Apache-2.0
// Puts a function of ours in front of one of the game. Only when its first bytes are the ones that we know, and with a single
// write of eight bytes, so that no other thread ever sees half of it.
#pragma once

#include "TickHook.h"

namespace scarlett::hook {

class InlineHook {
public:
    static constexpr size_t kMostBytes = 32;

    /// @param first whole instructions, at least five bytes, that do not depend on where they are
    /// @param original receives what to call to do what the game did
    bool Install(uint8_t* target, const uint8_t* first, size_t bytes, void* ours, void** original) {
        if (page_ != nullptr || bytes < 5 || bytes > kMostBytes || (reinterpret_cast<uintptr_t>(target) & 7) != 0) return false;
        if (!IsReadableExec(target) || !Same(target, first, bytes)) return false;
        page_ = Near(target);
        if (page_ == nullptr) return false;
        std::memcpy(page_, first, bytes);
        Jump(page_ + bytes, target + bytes);
        uint8_t* step = page_ + 64;  // the short jump does not reach our code, so it goes through here
        Jump(step, ours);
        DWORD old = 0;
        if (!VirtualProtect(page_, 4096, PAGE_EXECUTE_READ, &old)) { Drop(); return false; }
        FlushInstructionCache(GetCurrentProcess(), page_, 4096);
        *original = page_;  // before the first call can arrive

        const auto away = static_cast<int32_t>(step - (target + 5));
        uint8_t patch[8];
        std::memcpy(patch, target, 8);
        patch[0] = 0xE9;
        std::memcpy(patch + 1, &away, 4);
        LONG64 whole = 0;
        std::memcpy(&whole, patch, 8);
        if (!VirtualProtect(target, 8, PAGE_EXECUTE_READWRITE, &old)) { Drop(); return false; }
        InterlockedExchange64(reinterpret_cast<volatile LONG64*>(target), whole);
        DWORD none = 0;
        VirtualProtect(target, 8, old, &none);
        FlushInstructionCache(GetCurrentProcess(), target, 8);
        return true;
    }

private:
    static bool Same(const uint8_t* at, const uint8_t* want, size_t n) {
        __try { return std::memcmp(at, want, n) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    static void Jump(uint8_t* at, const void* to) {
        const uint8_t code[6] = {0xFF, 0x25, 0, 0, 0, 0};
        std::memcpy(at, code, 6);
        std::memcpy(at + 6, &to, 8);
    }
    /// Memory that a short jump reaches from there: less than 2 GB away.
    static uint8_t* Near(const uint8_t* target) {
        const auto from = reinterpret_cast<uintptr_t>(target);
        constexpr uintptr_t kReach = 0x70000000, kStep = 0x10000;
        for (const bool up : {false, true}) {
            uintptr_t at = from & ~(kStep - 1);
            while (up ? at < from + kReach : at > kStep && at > from - (std::min)(from, kReach)) {
                MEMORY_BASIC_INFORMATION m{};
                if (VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof(m)) != sizeof(m)) break;
                const auto begin = reinterpret_cast<uintptr_t>(m.BaseAddress);
                if (m.State == MEM_FREE && begin + m.RegionSize >= at + kStep)
                    if (void* got = VirtualAlloc(reinterpret_cast<void*>(at), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) return static_cast<uint8_t*>(got);
                if (up) at = (std::max)(at + kStep, (begin + m.RegionSize + kStep - 1) & ~(kStep - 1));
                else at = m.State == MEM_FREE ? at - kStep : (reinterpret_cast<uintptr_t>(m.AllocationBase) & ~(kStep - 1)) - kStep;
            }
        }
        return nullptr;
    }
    void Drop() { VirtualFree(page_, 0, MEM_RELEASE); page_ = nullptr; }

    uint8_t* page_ = nullptr;
};

}  // namespace scarlett::hook
