// SPDX-License-Identifier: Apache-2.0
// The player becomes one of the two leads of the story. They exist already: a new character with their looks would have another place in the
// game, other clothes and another name for it. Only the waiting, without the game, so that selfcheck_guards.cpp can run it.
#pragma once

#include <cstdint>

namespace scarlett::morph {

constexpr uint64_t kJasonModel = 0xFBF1DAE41545B75Dull, kLuciaModel = 0xCBBE9E407F67D2CCull;
constexpr uint32_t kJasonCharacter = 0x072B3FF4u, kLuciaCharacter = 0xD058819Fu;
constexpr bool IsLeadModel(uint64_t model) { return model == kJasonModel || model == kLuciaModel; }

class LeadSwap {
public:
    enum class Now { Nothing, Waiting, Done, Late };

    void Begin(uint64_t model, uint64_t now) { model_ = model; until_ = now + kLimitMs; }
    bool Busy() const { return model_ != 0; }
    void Forget() { model_ = 0; }
    /// @param model the one that the player has now. Done and Late are said once.
    Now Step(uint64_t model, uint64_t now) {
        if (model_ == 0) return Now::Nothing;
        if (model == model_) { model_ = 0; return Now::Done; }
        if (now < until_) return Now::Waiting;
        model_ = 0;
        return Now::Late;
    }

private:
    static constexpr uint64_t kLimitMs = 8000;
    uint64_t model_ = 0, until_ = 0;
};

}  // namespace scarlett::morph
