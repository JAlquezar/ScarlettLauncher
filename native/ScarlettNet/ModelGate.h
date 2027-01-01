// SPDX-License-Identifier: Apache-2.0
// The models of the resources, for every part of the plugin that asks the game about one. The game says that a model is there as soon as it has
// read it, and for one of ours that is too soon: it still wears what the game had in its place. So these are not asked to the game but here, until they are ready. From any thread, and with none of ours it
// is a single look at a number.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace scarlett::ownmodel {

/// Different ones since the game was opened: their places in the lists of the game stay taken until it closes.
inline constexpr size_t kMostModels = 128;

class Gate {
public:
    /// The one that the rest of the plugin asks.
    static void Use(Gate* gate) { s_the.store(gate, std::memory_order_release); }
    /// Somebody wants it. @return whether it has to wait, and then the game is not asked for it
    static bool Ask(uint64_t key) { Gate* const g = s_the.load(std::memory_order_acquire); return g && g->Note(key); }
    /// Whether it is one of ours that is not ready.
    static bool Waits(uint64_t key) {
        const Gate* const g = s_the.load(std::memory_order_acquire);
        const size_t seat = g ? g->Find(key) : kMostModels;
        return seat < kMostModels && !g->seats_[seat].ready.load(std::memory_order_acquire);
    }

    /// The same, here.
    bool Note(uint64_t key) {
        const size_t seat = Find(key);
        if (seat == kMostModels) return false;
        seats_[seat].asked.store(true, std::memory_order_relaxed);
        return !seats_[seat].ready.load(std::memory_order_acquire);
    }
    void Set(size_t seat, uint64_t key) {
        seats_[seat].ready.store(false, std::memory_order_release);
        seats_[seat].key.store(key, std::memory_order_release);
        if (seat >= count_.load(std::memory_order_relaxed)) count_.store(seat + 1, std::memory_order_release);
    }
    void Ready(size_t seat, bool ready) { seats_[seat].ready.store(ready, std::memory_order_release); }
    bool IsReady(size_t seat) const { return seats_[seat].ready.load(std::memory_order_acquire); }
    bool TakeAsked(size_t seat) { return seats_[seat].asked.exchange(false, std::memory_order_relaxed); }
    size_t Find(uint64_t key) const {
        for (size_t i = 0, n = count_.load(std::memory_order_acquire); i < n && key != 0; ++i) if (seats_[i].key.load(std::memory_order_relaxed) == key) return i;
        return kMostModels;
    }

private:
    struct Seat { std::atomic<uint64_t> key{0}; std::atomic<bool> ready{false}, asked{false}; };
    static inline std::atomic<Gate*> s_the{nullptr};
    Seat seats_[kMostModels];
    std::atomic<size_t> count_{0};
};

}  // namespace scarlett::ownmodel
