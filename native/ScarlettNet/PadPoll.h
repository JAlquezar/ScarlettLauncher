// SPDX-License-Identifier: Apache-2.0
// Which gamepad answers. Free of XInput so selfcheck_bodies.cpp can run it.
#pragma once

#include <atomic>
#include <cstdint>

namespace scarlett::input {

/// Asking a slot without a gamepad makes Windows look for the device again, and that time is taken from the game.
/// The slot that answered is asked every time, and the empty ones only now and then.
class PadPoll {
public:
    static constexpr int kSlots = 4;
    static constexpr uint64_t kSearchMs = 3000;

    /// @param read  bool(int slot): whether there is a gamepad there. It keeps what it says.
    template <class Read>
    bool First(uint64_t nowMs, Read&& read) {
        const int known = slot_.load(std::memory_order_relaxed);
        if (known >= 0) {
            if (read(known)) return true;
            slot_.store(-1, std::memory_order_relaxed);
        } else if (searched_.load(std::memory_order_relaxed) && nowMs - searchedMs_.load(std::memory_order_relaxed) < kSearchMs) {
            return false;
        }
        searchedMs_.store(nowMs, std::memory_order_relaxed);
        searched_.store(true, std::memory_order_relaxed);
        for (int slot = 0; slot < kSlots; ++slot) {
            if (!read(slot)) continue;
            slot_.store(slot, std::memory_order_relaxed);
            return true;
        }
        return false;
    }

private:
    std::atomic<int> slot_{-1};
    std::atomic<bool> searched_{false};
    std::atomic<uint64_t> searchedMs_{0};
};

}  // namespace scarlett::input
