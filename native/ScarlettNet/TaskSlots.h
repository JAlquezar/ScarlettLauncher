// SPDX-License-Identifier: Apache-2.0
// The game keeps its creation tasks in slots and uses them again. An abandoned request that still looks at its slot
// would read the answer of a newer one and delete a good entity, so every request remembers its turn in the slot.
#pragma once

#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace scarlett::abi {

class TaskSlots {
public:
    static TaskSlots& Global() { static TaskSlots slots; return slots; }

    /// A new request took this slot. Returns the same pointer.
    uint64_t Taken(uint64_t task) {
        if (task == 0) return 0;
        std::lock_guard<std::mutex> lock(mu_);
        ++turns_[task];
        return task;
    }

    uint32_t Turn(uint64_t task) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = turns_.find(task);
        return it == turns_.end() ? 0 : it->second;
    }

private:
    std::mutex mu_;
    std::unordered_map<uint64_t, uint32_t> turns_;
};

}  // namespace scarlett::abi
