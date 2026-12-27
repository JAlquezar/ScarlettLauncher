// SPDX-License-Identifier: Apache-2.0
// The clothes of the pedestrians. The model is only the body: what makes one different from the next is the outfit that its game
// chose for it, and each game chooses another one. Its owner tells which one it was, and the copies put on that same one.
#pragma once

#include "EntityRules.h"
#ifdef SCARLETT_FAKE_GAME
#include "fake_game.h"
#else
#include "GameAbi.h"
#include "GameCalls.h"
#endif

#include <algorithm>
#include <cstdint>
#include <vector>

#ifndef SCARLETT_FAKE_GAME
namespace scarlett::abi {
inline bool IsOutfitAssetLoaded(uintptr_t base, const OutfitAsset& a) { return game::IsOutfitAssetLoaded(base, a.w[0] | (static_cast<uint64_t>(a.w[1]) << 32), a.w[2]); }
inline bool WearOutfitAsset(uintptr_t base, NativeHandle ped, const OutfitAsset& a) { return game::WearOutfitAsset(base, ped, a.w[0] | (static_cast<uint64_t>(a.w[1]) << 32), a.w[2], false); }
}  // namespace scarlett::abi
#endif

namespace scarlett::ent {

/// What somebody wears: the pieces, 8 bytes each, and the outfits of the game that they came from, 12 bytes each.
struct PedLook {
    std::vector<uint64_t> pieces;
    std::vector<scarlett::abi::OutfitAsset> assets;
    bool Empty() const { return pieces.empty() && assets.empty(); }
};

constexpr uint8_t kLookMark = 0x52;
constexpr size_t kMostLookAssets = 8;

/// The pieces, the outfits, how many outfits and a mark. Never a multiple of 8, so a version that only knows of pieces lets it be.
inline Bytes Encode(const PedLook& look) {
    detail::Writer w;
    if (look.Empty()) return {};
    for (uint64_t p : look.pieces) w.U64(p);
    if (look.assets.empty()) return std::move(w.b);
    const size_t n = (std::min)(look.assets.size(), kMostLookAssets);
    for (size_t i = 0; i < n; ++i) for (uint32_t v : look.assets[i].w) w.U32(v);
    w.U8(static_cast<uint8_t>(n));
    w.U8(kLookMark);
    return std::move(w.b);
}

inline bool Decode(const Bytes& b, PedLook& out) {
    out = PedLook{};
    size_t pieces = b.size(), assets = 0;
    if (b.size() % 8 != 0) {
        if (b.size() < 2 || b.back() != kLookMark) return false;
        assets = b[b.size() - 2];
        if (assets == 0 || assets > kMostLookAssets || b.size() < assets * 12 + 2) return false;
        pieces = b.size() - assets * 12 - 2;
        if (pieces % 8 != 0) return false;
    }
    detail::Reader r(b.data(), b.size());
    for (size_t i = 0; i < pieces; i += 8) out.pieces.push_back(r.U64());
    for (size_t i = 0; i < assets; ++i) {
        scarlett::abi::OutfitAsset a;
        for (uint32_t& v : a.w) v = r.U32();
        if (a.Plausible()) out.assets.push_back(a);
    }
    return true;
}

inline PedLook ReadPedLook(uintptr_t base, scarlett::abi::NativeHandle ped) {
    PedLook look;
    if (!scarlett::abi::IsPedHuman(base, ped) || !scarlett::abi::CapturePedOutfitItems(base, ped, look.pieces, &look.assets)) return PedLook{};
    if (look.pieces.size() * 8 + kMostLookAssets * 12 + 2 > kMaxMetadata) look.pieces.clear();
    return look;
}

/// Dresses one copy, a step at a time: the outfit has to be loaded first, and the body has to be there for a moment.
class PedDresser {
public:
    enum class State : uint8_t { Waiting, Loading, Checking, Done };
    static constexpr uint64_t kSettleMs = 400, kGiveUpMs = 15000, kCheckMs = 1500, kAgainMs = 500;
    static constexpr int kMostLoading = 4, kMostTries = 3;

    /// What came of it, for the log.
    struct Result { const char* how = ""; uint64_t ms = 0; int same = 0, of = 0, tries = 0; bool exact = false; };

    State Now() const { return state_; }
    bool Loading() const { return state_ == State::Loading; }

    /// "version" changes when its owner says something else. True once, when it is known how it ended.
    bool Step(uintptr_t base, scarlett::abi::NativeHandle ped, const Bytes& told, uint32_t version, uint64_t bornMs, uint64_t now, int loading, Result& out) {
        namespace abi = scarlett::abi;
        if (version != version_) { *this = PedDresser{}; version_ = version; }
        if (state_ == State::Done || now < nextMs_) return false;
        if (state_ == State::Waiting) {
            if (now - bornMs < kSettleMs) return false;
            if (sinceMs_ == 0) {
                sinceMs_ = now;
                // Without news of what it wears it stays as it is. They may come later.
                if (!Decode(told, look_) || look_.Empty()) { state_ = State::Done; return false; }
            }
            if (!pieces_ && !look_.assets.empty()) {
                if (loading >= kMostLoading) return false;
                if (abi::StreamOutfitAsset(base, look_.assets.front())) {
                    state_ = State::Loading;
                    askedMs_ = now;
                    return false;
                }
                pieces_ = true;
            }
            nextMs_ = now + kAgainMs;
            ++tries_;
            const bool worn = !look_.pieces.empty() && abi::ApplyPedOutfitItems(base, ped, look_.pieces);
            if (worn) { state_ = State::Checking; nextMs_ = now + kCheckMs; }
            else if (tries_ >= kMostTries || look_.pieces.empty()) return End(out, "nothing", now);
            return false;
        }
        if (state_ == State::Loading) {
            if (!abi::IsOutfitAssetLoaded(base, look_.assets.front())) {
                nextMs_ = now + 50;
                if (now - askedMs_ < kGiveUpMs) return false;
                pieces_ = true;
                state_ = State::Waiting;
                return false;
            }
            ++tries_;
            const bool worn = abi::WearOutfitAsset(base, ped, look_.assets.front());
            nextMs_ = now + (worn ? kCheckMs : kAgainMs);
            if (worn) state_ = State::Checking;
            else if (tries_ >= kMostTries) { pieces_ = true; tries_ = 0; state_ = State::Waiting; }
            return false;
        }
        // The game may dress a body that it has just made after somebody else did.
        const PedLook has = ReadPedLook(base, ped);
        out.of = static_cast<int>(look_.pieces.size());
        out.same = static_cast<int>(std::count_if(look_.pieces.begin(), look_.pieces.end(), [&](uint64_t p) { return std::find(has.pieces.begin(), has.pieces.end(), p) != has.pieces.end(); }));
        out.exact = !look_.assets.empty() && !has.assets.empty() ? look_.assets.front() == has.assets.front() : out.same == out.of;
        if (!out.exact && !pieces_ && !has.Empty() && tries_ < kMostTries) { state_ = State::Loading; return false; }
        return End(out, pieces_ ? "pieces" : "outfit", now);
    }

private:
    bool End(Result& out, const char* how, uint64_t now) {
        out.how = how;
        out.ms = now - sinceMs_;
        out.tries = tries_;
        state_ = State::Done;
        return true;
    }

    State state_ = State::Waiting;
    PedLook look_;
    bool pieces_ = false;           // the outfit could not be had: piece by piece, which only gets near
    int tries_ = 0;
    uint32_t version_ = 0;
    uint64_t sinceMs_ = 0, askedMs_ = 0, nextMs_ = 0;
};

}  // namespace scarlett::ent
