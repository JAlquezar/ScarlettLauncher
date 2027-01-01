// SPDX-License-Identifier: Apache-2.0
// The list of the game itself: the column with a button beside the row that is chosen, as the one of a shelf. Which functions open it, and that the
// script is the one that moves it, come from VISE and vise-skate (MIT, Copyright (c) 2026 letilav0 and xdyujx), seen through FasterMP (GPL-3.0), which
// lends texts of the game for the rows. Here nothing of the game is changed: 0x044F4860 asks the text to whoever gives it and keeps a copy, as with the
// name of a mark of the map, so each row is an object of ours.
#pragma once

#include "GameCalls.h"
#include "MapMarks.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace scarlett::lists {

inline constexpr size_t kMostRows = 12, kWords = 70;
/// Its four buttons, as the game calls them: up, down, take and back.
inline constexpr uint32_t kButtons[4] = {0x911CB09E, 0x4403F97F, 0x43DBF61F, 0x308588E6};

/// The rows with words that can be shown. None if there are too many, or none left.
inline std::vector<std::string> Rows(const std::vector<std::string>& asked) {
    std::vector<std::string> out;
    for (const std::string& row : asked) out.push_back(marks::Label(row, kWords));
    const bool good = !out.empty() && out.size() <= kMostRows && std::none_of(out.begin(), out.end(), [](const std::string& r) { return r.empty(); });
    return good ? out : std::vector<std::string>{};
}

#ifndef SCARLETT_FAKE_GAME
namespace detail {
constexpr uintptr_t kRow = 0x044F4860, kGive = 0x0100B8B0;

inline bool Known(uintptr_t base) {
    static const bool known = [base] {
        static constexpr uint8_t row[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x8B, 0xAC, 0x24, 0x80, 0x00, 0x00, 0x00, 0x44, 0x89, 0xCF, 0x44, 0x89, 0xC3, 0x89, 0xD6, 0x48, 0x85, 0xC9, 0x74, 0x0E, 0x48, 0x8B, 0x49, 0x18, 0xE8};
        static constexpr uint8_t give[] = {0x48, 0x85, 0xC9, 0x74, 0x0C, 0x48, 0x8B, 0x01, 0xB2, 0x01, 0x48, 0x8B, 0x40, 0x18, 0x48, 0xFF, 0xE0};
        return base != 0 && abi::MatchesPrologue(base, kRow, row, sizeof(row)) && abi::MatchesPrologue(base, kGive, give, sizeof(give));
    }();
    return known;
}
}  // namespace detail

inline void Close(uintptr_t base) {
    game::ListClose(base);
    game::ListClear(base);
}

/// @return false if this is another build: whoever asks has to show it another way
inline bool Open(uintptr_t base, const std::vector<std::string>& rows, size_t at, const abi::Vec3& place) {
    if (rows.empty() || !detail::Known(base)) return false;
    Close(base);
    for (const std::string& row : rows) {
        const marks::MarkText text(row);
        game::ListAdd(base, text.Object(), true, true, true, -1);
    }
    game::ListMove(base, int32_t((std::min)(at, rows.size() - 1)));
    game::ListOpen(base, place, 0, 0);
    return true;
}
#endif

}  // namespace scarlett::lists
