// SPDX-License-Identifier: Apache-2.0
// Which pieces of the city the resources hide and which hidden parts of it they show. Who asked for each thing is kept, so that stopping a
// resource leaves the city as it was. The game only hides the pieces that are there in that moment, so the ones near the player are hidden
// again now and then, and the ones far away are let go. What the game does is behind CityHands. See CityParts.h.
#pragma once

#include "PlacedMap.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace scarlett::places {

inline constexpr size_t kMostHidesKept = 1024, kMostPartsKept = 256, kHidesPerFrame = 4, kPartsPerTurn = 16;
inline constexpr uint64_t kHideAgainMs = 2000, kPartAgainMs = 2000;
inline constexpr float kHideNear = 400, kHideFar = 450;

/// What the game says of a part of the city.
enum class PartIs : uint8_t { Unknown, Hidden, Shown };

/// The piece that is in front of the camera.
struct Ahead { uint64_t model = 0; uint32_t kind = 0; Spot middle, size; float metres = 0; int screens = 0; };
inline constexpr uint32_t kPieceOfMap = 12, kPieceThing = 5;

struct CityHands {
    virtual ~CityHands() = default;
    virtual bool HidePiece(const Hide&, bool hide) = 0;
    virtual PartIs IsPart(uint64_t key) = 0;
    virtual void ShowPart(uint64_t key, bool show) = 0;
    /// A part that the game does not have, once for each one that asks.
    virtual void NoPart(uint32_t owner, const std::string& name, int line) = 0;
};

class CityKeeper {
public:
    struct Counts { size_t hides = 0, hidden = 0, parts = 0, shown = 0; };

    /// Everything that a map says, in the place of what it said before.
    std::string Put(uint32_t owner, const std::string& name, const std::vector<Hide>& hides, const std::vector<Part>& parts) {
        const auto mine = [&](const Who& w) { return w.owner == owner && w.name == name; };
        // First the new ones: what is the same in both does not come back for a moment.
        ++turn_;
        std::string why;
        for (const Hide& h : hides) if (why.empty()) why = Add(owner, name, h);
        for (const Part& p : parts) if (why.empty()) why = Want(owner, name, p.key, true, p.line);
        Leave([&](const Who& w) { return mine(w) && (w.turn != turn_ || !why.empty()); });
        return why;
    }

    std::string Add(uint32_t owner, const std::string& name, const Hide& h) {
        const Key key{h.model, h.at.x, h.at.y, h.at.z, h.radius};
        auto it = hides_.find(key);
        if (it == hides_.end()) {
            if (hides_.size() >= kMostHidesKept) return "all the resources together hide up to " + std::to_string(kMostHidesKept) + " pieces";
            it = hides_.emplace(key, Hidden{h, {}, 0, false}).first;
        }
        Note(it->second.who, {owner, name, true, 0, turn_});
        return {};
    }
    bool Drop(uint32_t owner, const std::string& name, const Hide& h) {
        const auto it = hides_.find(Key{h.model, h.at.x, h.at.y, h.at.z, h.radius});
        if (it == hides_.end()) return false;
        const size_t before = it->second.who.size();
        Without(it->second.who, [&](const Who& w) { return w.owner == owner && w.name == name; });
        return it->second.who.size() != before;
    }
    /// The last one that asks is the one that counts.
    std::string Want(uint32_t owner, const std::string& name, uint64_t key, bool show, int line = 0) {
        auto it = parts_.find(key);
        if (it == parts_.end()) {
            if (parts_.size() >= kMostPartsKept) return "all the resources together change up to " + std::to_string(kMostPartsKept) + " parts of the city";
            it = parts_.emplace(key, Shown{}).first;
        }
        it->second.again = 0;
        Note(it->second.who, {owner, name, show, line, turn_});
        return {};
    }
    bool Remove(uint32_t owner, const std::string& name) { return Leave([&](const Who& w) { return w.owner == owner && w.name == name; }); }
    void Forget(uint32_t owner) { told_.erase(owner); Leave([&](const Who& w) { return w.owner == owner; }); }

    void Turn(bool on) { if (on_ != on) { on_ = on; for (auto& p : parts_) p.second.again = 0; for (auto& h : hides_) h.second.again = 0; } }

    /// Everything as it was, now: there may not be another frame.
    void Clear(CityHands& h) {
        for (auto& one : hides_) if (one.second.made) h.HidePiece(one.second.what, false);
        for (auto& one : parts_) if (one.second.changed) h.ShowPart(one.first, one.second.before == PartIs::Shown);
        hides_.clear();
        parts_.clear();
    }

    void Step(CityHands& h, uint64_t now, bool known, const Spot& eye) {
        if (!hides_.empty()) StepHides(h, now, known, eye);
        if (!parts_.empty()) StepParts(h, now);
    }

    Counts Now() const {
        Counts c;
        for (const auto& h : hides_) { c.hides += !h.second.who.empty(); c.hidden += h.second.made; }
        for (const auto& p : parts_) { c.parts += !p.second.who.empty(); c.shown += p.second.changed; }
        return c;
    }

private:
    struct Who { uint32_t owner; std::string name; bool show; int line; uint64_t turn; bool told = false; };
    using Key = std::tuple<uint64_t, float, float, float, float>;
    struct Hidden { Hide what; std::vector<Who> who; uint64_t again = 0; bool made = false; };
    struct Shown { std::vector<Who> who; uint64_t again = 0; PartIs before = PartIs::Unknown; bool changed = false; };

    static void Note(std::vector<Who>& who, Who&& one) {
        const auto it = std::find_if(who.begin(), who.end(), [&](const Who& w) { return w.owner == one.owner && w.name == one.name; });
        if (it != who.end()) { one.told = it->told && it->line == one.line; who.erase(it); }
        who.push_back(std::move(one));
    }
    template <class Which> static bool Without(std::vector<Who>& who, Which&& which) {
        const size_t before = who.size();
        who.erase(std::remove_if(who.begin(), who.end(), which), who.end());
        return who.size() != before;
    }
    template <class Which> bool Leave(Which&& which) {
        bool any = false;
        for (auto& h : hides_) if (Without(h.second.who, which)) { any = true; h.second.again = 0; }
        for (auto& p : parts_) if (Without(p.second.who, which)) { any = true; p.second.again = 0; }
        return any;
    }

    void StepHides(CityHands& h, uint64_t now, bool known, const Spot& eye) {
        size_t did = 0;
        // Each time from where the last one ended, or the first ones would take the place of the others.
        auto it = hides_.upper_bound(at_);
        for (size_t left = hides_.size(); left > 0 && did < kHidesPerFrame && !hides_.empty(); --left) {
            if (it == hides_.end()) it = hides_.begin();
            Hidden& one = it->second;
            const bool wanted = on_ && !one.who.empty();
            const float x = one.what.at.x - eye.x, y = one.what.at.y - eye.y, far2 = x * x + y * y;
            const bool close = known ? far2 <= (one.made ? kHideFar * kHideFar : kHideNear * kHideNear) : one.made;
            if (one.made && (!wanted || !close)) {
                h.HidePiece(one.what, false);
                one.made = false;
                ++did;
            } else if (wanted && close && now >= one.again) {
                // The same one twice does nothing, so it goes and comes: nothing is drawn between both.
                if (one.made) h.HidePiece(one.what, false);
                one.made = h.HidePiece(one.what, true);
                one.again = now + kHideAgainMs;
                ++did;
            }
            at_ = it->first;
            if (one.who.empty() && !one.made) it = hides_.erase(it); else ++it;
        }
    }

    void StepParts(CityHands& h, uint64_t now) {
        size_t did = 0;
        for (auto it = parts_.begin(); it != parts_.end() && did < kPartsPerTurn;) {
            Shown& one = it->second;
            if (now < one.again) { ++it; continue; }
            ++did;
            one.again = now + kPartAgainMs;
            const bool wanted = on_ && !one.who.empty();
            if (!wanted) {
                if (one.changed) h.ShowPart(it->first, one.before == PartIs::Shown);
                one.changed = false;
                if (one.who.empty()) { it = parts_.erase(it); continue; }
                ++it;
                continue;
            }
            const PartIs is = h.IsPart(it->first);
            if (is == PartIs::Unknown) {
                // A script may ask for hundreds that are of another game: of those, one is told.
                for (Who& w : one.who) if (!std::exchange(w.told, true) && (!w.name.empty() || told_.insert(w.owner).second)) h.NoPart(w.owner, w.name, w.line);
            } else if (const bool show = one.who.back().show; (is == PartIs::Shown) != show) {
                if (!one.changed) one.before = is;
                one.changed = true;
                h.ShowPart(it->first, show);
            }
            ++it;
        }
    }

    std::map<Key, Hidden> hides_;
    std::map<uint64_t, Shown> parts_;
    std::set<uint32_t> told_;
    Key at_{};
    uint64_t turn_ = 0;
    bool on_ = true;
};

}  // namespace scarlett::places
