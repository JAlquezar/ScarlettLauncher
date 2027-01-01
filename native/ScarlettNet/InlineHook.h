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
    /// @param over     also if somebody else is there already, as the port: ours goes first, and its original is the other one. Only after
    ///                 asking IsFunction, because of a jump alone it is not known what function that was
    bool Install(uint8_t* target, const uint8_t* first, size_t bytes, void* ours, void** original, bool over = false) {
        if (page_ != nullptr || bytes < 5 || bytes > kMostBytes || (reinterpret_cast<uintptr_t>(target) & 7) != 0) return false;
        if (!IsReadableExec(target)) return false;
        uintptr_t other = 0;
        if (!Same(target, first, bytes)) {
            uint8_t now[16]{};
            size_t taken = 0;
            if (!over || !abi::SafeReadCodeBytes(reinterpret_cast<uintptr_t>(target), now, sizeof(now))) return false;
            other = abi::JumpOf(reinterpret_cast<uintptr_t>(target), now, sizeof(now), &taken);
            if (other == 0 || !abi::CanRun(other)) return false;
        }
        page_ = Near(target);
        if (page_ == nullptr) return false;
        if (other != 0) Jump(page_, reinterpret_cast<const void*>(other));
        else {
            std::memcpy(page_, first, bytes);
            Jump(page_ + bytes, target + bytes);
        }
        uint8_t* step = page_ + 64;  // the short jump does not reach our code, so it goes through here
        Jump(step, ours);
        if (!Seal(page_)) { Drop(); return false; }
        *original = page_;  // before the first call can arrive

        if (!PutJump(target, step)) { Drop(); return false; }
        return true;
    }

    /// Whether that many bytes, the five of a jump, fit there in a single write: in eight bytes of the processor, or in sixteen.
    static bool OneWrite(const uint8_t* target, size_t bytes = 5) { const auto at = reinterpret_cast<uintptr_t>(target); return (at & 7) + bytes <= 8 || (at & 15) + bytes <= 16; }
    /// @param step where it goes, less than 2 GB away
    static bool PutJump(uint8_t* target, const uint8_t* step) { return Put(target, step, 0xE9, 5); }
    /// The same with a call, that comes back. What is left of the instruction that was there does nothing.
    static bool PutCall(uint8_t* target, const uint8_t* step, size_t bytes) { return bytes >= 5 && Put(target, step, 0xE8, bytes); }
    static void Jump(uint8_t* at, const void* to) {
        const uint8_t code[6] = {0xFF, 0x25, 0, 0, 0, 0};
        std::memcpy(at, code, 6);
        std::memcpy(at + 6, &to, 8);
    }
    /// From here on it can be run and not written.
    static bool Seal(uint8_t* page) {
        DWORD old = 0;
        if (!VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old)) return false;
        FlushInstructionCache(GetCurrentProcess(), page, 4096);
        return true;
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

    static bool Same(const uint8_t* at, const uint8_t* want, size_t n) {
        __try { return std::memcmp(at, want, n) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

private:
    static bool Put(uint8_t* target, const uint8_t* step, uint8_t code, size_t bytes) {
        if (!OneWrite(target, bytes)) return false;
        const auto at = reinterpret_cast<uintptr_t>(target);
        const size_t wide = (at & 7) + bytes <= 8 ? 8 : 16, in = at & (wide - 1);
        uint8_t* block = target - in;
        const auto away = static_cast<int32_t>(step - (target + 5));
        alignas(16) uint8_t patch[16];
        std::memcpy(patch, block, wide);
        patch[in] = code;
        std::memcpy(patch + in + 1, &away, 4);
        for (size_t i = 5; i < bytes; ++i) patch[in + i] = 0x90;
        LONG64 half[2]{};
        std::memcpy(half, patch, wide);
        DWORD old = 0, none = 0;
        if (!VirtualProtect(block, wide, PAGE_EXECUTE_READWRITE, &old)) return false;
        if (wide == 8) InterlockedExchange64(reinterpret_cast<volatile LONG64*>(block), half[0]);
        else {
            alignas(16) LONG64 was[2];
            std::memcpy(was, block, 16);
            while (!InterlockedCompareExchange128(reinterpret_cast<volatile LONG64*>(block), half[1], half[0], was)) {}
        }
        VirtualProtect(block, wide, old, &none);
        FlushInstructionCache(GetCurrentProcess(), block, wide);
        return true;
    }
    void Drop() { VirtualFree(page_, 0, MEM_RELEASE); page_ = nullptr; }

    uint8_t* page_ = nullptr;
};

/// The same for a single call of the game: it goes to ours, with what it was going to give to the other.
class CallHook {
public:
    static constexpr size_t kMostBefore = 16;

    /// @param first  the whole instruction of the call
    /// @param before what is done on the way, if ours wants something more than what the other received
    bool Install(uint8_t* target, const uint8_t* first, size_t bytes, void* ours, const uint8_t* before = nullptr, size_t beforeBytes = 0) {
        if (page_ != nullptr || beforeBytes > kMostBefore || !IsReadableExec(target) || !InlineHook::Same(target, first, bytes)) return false;
        page_ = InlineHook::Near(target);
        if (page_ == nullptr) return false;
        if (beforeBytes > 0) std::memcpy(page_, before, beforeBytes);
        InlineHook::Jump(page_ + beforeBytes, ours);
        if (InlineHook::Seal(page_) && InlineHook::PutCall(target, page_, bytes)) return true;
        VirtualFree(page_, 0, MEM_RELEASE);
        page_ = nullptr;
        return false;
    }

private:
    uint8_t* page_ = nullptr;
};

}  // namespace scarlett::hook
