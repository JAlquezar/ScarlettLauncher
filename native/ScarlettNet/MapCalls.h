// SPDX-License-Identifier: Apache-2.0
// What the map of the game wants in its own way: the name of a mark inside an object, and the destination with no script running.
#pragma once

#include "GameAbi.h"
#include "GroundMarks.h"
#include "MapMarks.h"
#include "ScriptTurn.h"

#include <intrin.h>

#include <cstring>
#include <string>

namespace scarlett::game {

inline void NameMark(uintptr_t base, int32_t mark, const std::string& text) {
    if (base == 0 || mark == 0 || text.empty()) return;
    const marks::MarkText t(text);
    SetBlipLabel(base, mark, t.Object());
}

/// @return its number, or zero if the game does not want it
inline int32_t MakeMarker(uintptr_t base, ground::Object object) { return base == 0 ? 0 : CreateMarker(base, object.Get()); }

}  // namespace scarlett::game

namespace scarlett::turn {

constexpr uintptr_t kRvaWhereItIsKept = 0x03DE2035;  // where the game itself puts the script that is going to run
constexpr uint32_t kScriptSlot = 0x1478;             // in the memory that the executable has for each thread

/// The script that the game says that is running in this thread. Null in another build.
inline void** Slot(uintptr_t base) {
    static constexpr uint8_t kCode[] = {0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00, 0x4C, 0x8B, 0x30, 0x4D, 0x8B, 0xA6, 0x78, 0x14, 0x00, 0x00, 0x49, 0x89, 0xB6, 0x78, 0x14, 0x00, 0x00};
    static const bool known = [base] {
        uint8_t there[sizeof(kCode)]{};
        return base != 0 && abi::SafeReadCodeBytes(base + kRvaWhereItIsKept, there, sizeof(there)) && std::memcmp(there, kCode, sizeof(kCode)) == 0;
    }();
    if (!known) return nullptr;
    auto* const* blocks = reinterpret_cast<uint8_t* const*>(__readgsqword(0x58));
    return blocks && blocks[0] ? reinterpret_cast<void**>(blocks[0] + kScriptSlot) : nullptr;
}

}  // namespace scarlett::turn
