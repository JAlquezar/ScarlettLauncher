// SPDX-License-Identifier: Apache-2.0
// Gives an object of the world a screen of its own. Some models have one (a television, a cash machine, a phone), and the game can be
// asked for a texture of any measures for it: it draws on that texture in every frame, which is when our picture goes in
// (GameScreen.h). Build 1.0.2.1. There is no known way to take it off: the object has it until it is deleted.
#pragma once

#include "GameAbi.h"
#include "GameCalls.h"
#include "Trial.h"

#include <cstdint>
#include <string>

namespace scarlett::game {

/// A list as the scripts of the game hand it to its functions. Only what the function of the screens reads: what each one measures, and them.
struct ScriptList {
    uint64_t before[2]{};
    uint32_t each = 4;
    uint32_t between[5]{};
    uint32_t first[4]{};
    explicit ScriptList(uint32_t v) { first[0] = v; }
};
static_assert(offsetof(ScriptList, each) == 0x10 && offsetof(ScriptList, first) == 0x28);

class ObjectScreens {
public:
    static constexpr const wchar_t* kFile = L"scarlett_screens.trial";
    static constexpr int kFalls = 2, kMostOfOne = 4;
    static constexpr int kMostSide = 1022;      // in some computers the game does not make them larger
    static constexpr uint64_t kProof = 15000;  // the game goes on for this long after the first one: it can do it

    static ObjectScreens& The() { static ObjectScreens& one = *new ObjectScreens(); return one; }

    void Open(const std::wstring& directory, const std::string& version) {
        trial_.Open(directory + L"\\" + kFile, version);
        if (trial_.Falls() >= kFalls) broken_ = "the game closed twice just after the first one, so with this version no object has a page";
    }
    const std::string& Broken() const { return broken_; }

    /// Why an object cannot have a page, or nothing if it can.
    std::string No(uintptr_t base, abi::NativeHandle object, int which) const {
        if (!broken_.empty()) return broken_;
        if (base == 0 || !object.IsValid() || which < 0 || which >= kMostOfOne) return "that object does not have so many screens";
        if (!IsEntityAnObject(base, object)) return "only an object can have a page";
        return RenderTargetHashOf(base, object, which) != 0 ? "" : which == 0 ? "that object has no screen, or it is not loaded yet" : "that object does not have so many screens";
    }
    /// The same thing twice does nothing. Why not, or nothing if it was asked for.
    std::string Give(uintptr_t base, abi::NativeHandle object, int which, int wide, int high, uint64_t now) {
        std::string why = No(base, object, which);
        if (why.empty() && (wide < 64 || high < 64 || wide > kMostSide || high > kMostSide)) why = "it cannot have a screen of those measures";
        if (!why.empty()) return why;
        const uint32_t name = RenderTargetHashOf(base, object, which);
        if (!tried_) { tried_ = true; trying_ = now + 1; trial_.Begin(); }
        const ScriptList names(name), highs(static_cast<uint32_t>(high)), wides(static_cast<uint32_t>(wide));
        SetEntityRenderTargets(base, object, &names, &highs, &wides, 1);
        return {};
    }
    void Step(uint64_t now) { if (trying_ != 0 && now > trying_ + kProof) { trying_ = 0; trial_.Good(); } }
    /// The game closes in order: that is not a fall.
    void OnExit() { if (trying_ != 0) trial_.Good(); }

private:
    std::string broken_;
    bool tried_ = false;
    uint64_t trying_ = 0;
    Trial trial_;
};

}  // namespace scarlett::game
