// SPDX-License-Identifier: Apache-2.0
// Which functions of the game give or take away tasks, and where the lock of its list of tasks is. Why the order of the locks matters
// is in CallGuard.h. "/taskorder off" in the chat leaves them as they were.
#pragma once

#include "CallGuard.h"
#include "GameAbi.h"
#include "GameCalls.h"
#include "ScriptNatives.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace scarlett::tasks {

/// Two places of the code that take this lock: the one that looks for a task, and the one that goes through all of them in each
/// frame and takes the lock of a character meanwhile.
inline constexpr uintptr_t kRvaRegistry = 0x07612D90, kRvaLooksFor = 0x01F7D1B9, kRvaGoesThrough = 0x01EC8503;

inline bool IsTask(std::string_view name) {
    for (const char* part : {"PedTasks", "PedSecondaryTask", "VehicleTasks", "SequenceTask", "SequenceToRepeat", "SequenceProgress", "ScriptTask", "IsTaskActive", "DriveTask", "TaskVehicleChase",
                             "KeepTask", "StopAnimTask", "UpdateTask", "TaskCombatReady", "RunningTask", "RunningMeleeTask", "RunningMobilePhoneTask", "ScenarioTask", "FleeTarget"})
        if (name.find(part) != name.npos) return true;
    return name.substr(0, 4) == "Task";
}

/// In order and without repeating any.
inline const std::vector<uint32_t>& List() {
    static const std::vector<uint32_t> list = [] {
        std::vector<uint32_t> out;
        for (const auto& n : script::kNatives) if (IsTask(n.name)) out.push_back(n.rva);
        for (const auto& n : game::kRows) if (IsTask(n.name)) out.push_back(n.rva);
        for (const uintptr_t rva : {abi::kNatTaskEnterVehicle, abi::kNatTaskWarpPedIntoVeh, abi::kNatTaskForceShootCoord, abi::kNatClearPedTasksImmed, abi::kNatClearPedTasks, abi::kNatTaskStartScenario,
                                    abi::kNatTaskFleePed, abi::kNatTaskGoStraightToCoord}) out.push_back(static_cast<uint32_t>(rva));
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }();
    return list;
}

/// After UseGameLock. Without the lock of the functions this one is of no use.
inline bool Install(uintptr_t base) {
    static constexpr uint8_t kLooksFor[] = {0x48, 0x8D, 0x0D, 0xD0, 0x5B, 0x69, 0x05}, kGoesThrough[] = {0x48, 0x8D, 0x0D, 0x86, 0xA8, 0x74, 0x05};  // lea rcx, [registry]
    if (!abi::MatchesPrologue(base, kRvaLooksFor, kLooksFor, sizeof(kLooksFor)) || !abi::MatchesPrologue(base, kRvaGoesThrough, kGoesThrough, sizeof(kGoesThrough))) return false;
    calls::UseTaskOrder(reinterpret_cast<void*>(base + kRvaRegistry), List().data(), List().size());
    return true;
}

}  // namespace scarlett::tasks
