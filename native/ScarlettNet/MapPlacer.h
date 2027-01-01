// SPDX-License-Identifier: Apache-2.0
// Which things of the maps exist now. A map may have thousands and the game has room for some hundreds, so only the nearest ones are
// there: they are made one after another, the nearest first, and they go away when the player leaves. What the game does is behind Hands.
#pragma once

#ifndef SCARLETT_FAKE_GAME
#include "GameAbi.h"
#endif
#include "PlacedMap.h"

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

#pragma warning(push)
#pragma warning(disable : 4324)  // the number of an entity is aligned

namespace scarlett::places {

inline constexpr size_t kMostThere = 300, kMostShining = 32, kMostComing = 4, kMostKept = 16384, kMostKeptLights = 4096, kMostSheets = 64;
inline constexpr size_t kLeavesPerFrame = 8, kAsksPerFrame = 8, kLooksPerTurn = 32;
inline constexpr uint64_t kLookMs = 200, kAgainMs = 4000, kFirstAgainMs = 15000, kNotHereMs = 60000;
inline constexpr float kStays = 1.15f;  // one that is there goes a little farther than where it came, or it would blink at the edge

/// What is asked of the game. Everything in its thread.
struct Hands {
    virtual ~Hands() = default;
    /// Whether that model is a thing of this game: not a car, not a person and not a name that nobody has.
    virtual bool IsThing(uint64_t model) = 0;
    virtual bool Room() = 0;
    virtual uint64_t Begin(const Object&) = 0;                       // zero: not now
    virtual int Made(uint64_t ticket, abi::NativeHandle& out) = 0;  // 0 on its way, 1 done, -1 it was not possible
    virtual void Dress(abi::NativeHandle, const Object&) = 0;
    virtual bool There(abi::NativeHandle) = 0;
    virtual void Take(abi::NativeHandle) = 0;
    virtual void Drop(uint64_t ticket) = 0;
    virtual void Shine(const Light&) = 0;
    /// The lines of a map whose model does not exist, once for each map.
    virtual void NotHere(uint32_t owner, const std::string& name, const std::vector<int>& lines) = 0;
};

class Placer {
public:
    struct Counts { size_t maps = 0, objects = 0, there = 0, coming = 0, lights = 0, shining = 0; };

    /// Puts a map, or another one in its place: what is the same in both stays where it is. Says why not, or nothing.
    std::string Put(uint32_t owner, const std::string& name, Map&& map) {
        const auto it = std::find_if(sheets_.begin(), sheets_.end(), [&](const Sheet& s) { return s.owner == owner && s.name == name; });
        size_t objects = map.objects.size(), lights = map.lights.size();
        for (const Sheet& s : sheets_) if (it == sheets_.end() || &s != &*it) { objects += s.pieces.size(); lights += s.lights.size(); }
        if (objects > kMostKept || lights > kMostKeptLights) return "all the maps together have up to " + std::to_string(kMostKept) + " objects and " + std::to_string(kMostKeptLights) + " lights";
        if (it == sheets_.end() && sheets_.size() >= kMostSheets) return "there are up to " + std::to_string(kMostSheets) + " maps at once";
        Sheet next;
        next.owner = owner;
        next.name = name;
        next.lights = std::move(map.lights);
        next.pieces.reserve(map.objects.size());
        for (Object& o : map.objects) next.pieces.push_back(Piece{o});
        if (it != sheets_.end()) {
            Move(*it, next);
            *it = std::move(next);
        } else sheets_.push_back(std::move(next));
        Changed();
        return {};
    }

    void Forget(uint32_t owner) { Erase([&](const Sheet& s) { return s.owner == owner; }); }
    bool Remove(uint32_t owner, const std::string& name) { return Erase([&](const Sheet& s) { return s.owner == owner && s.name == name; }); }

    /// A model that a resource brings came, or went away: the game does not say it.
    void Tell(uint64_t model, bool is) {
        if (sheets_.empty()) { models_.erase(model); return; }
        models_[model] = is;
        for (Sheet& s : sheets_)
            for (Piece& p : s.pieces) {
                if (p.what.model != model) continue;
                if (!is) Leave(p);
                p.again = 0;
                p.failed = 0;
            }
        Changed();
    }

    /// Off: nothing is there, and the maps are kept for when they come back.
    void Turn(bool on) { if (on_ != on) { on_ = on; lookAt_ = 0; } }
    bool On() const { return on_; }

    /// Everything goes now: there may not be another frame.
    void Clear(Hands& h) {
        for (Sheet& s : sheets_) for (Piece& p : s.pieces) Leave(p);
        sheets_.clear();
        Changed();
        for (const Gone& g : leaving_) End(h, g);
        leaving_.clear();
        models_.clear();
    }

    /// @param known  whether it is known where the player is
    void Step(Hands& h, uint64_t now, bool known, const Spot& eye) {
        for (size_t i = 0; i < kLeavesPerFrame && !leaving_.empty(); ++i) { End(h, leaving_.back()); leaving_.pop_back(); }
        if (sheets_.empty()) return;
        AskModels(h);
        if (now >= lookAt_ && (known || !on_)) { lookAt_ = now + kLookMs; Look(h, now, eye); }
        Advance(h, now);
        if (on_) for (const auto& at : shining_) h.Shine(sheets_[at.first].lights[at.second]);
    }

    Counts Now() const {
        Counts c;
        c.maps = sheets_.size();
        for (const Sheet& s : sheets_) {
            c.objects += s.pieces.size();
            c.lights += s.lights.size();
            for (const Piece& p : s.pieces) { c.there += p.state == Piece::There; c.coming += p.state == Piece::Coming; }
        }
        c.shining = on_ ? shining_.size() : 0;
        return c;
    }

private:
    struct Piece {
        Object what;
        enum State : uint8_t { Out, Coming, There } state = Out;
        uint8_t failed = 0;
        uint64_t ticket = 0, again = 0;
        abi::NativeHandle entity{};
    };
    struct Sheet { uint32_t owner = 0; std::string name; std::vector<Piece> pieces; std::vector<Light> lights; size_t asked = 0; std::vector<int> missing; bool told = false; };
    struct Gone { abi::NativeHandle entity{}; uint64_t ticket = 0; };
    using At = std::pair<size_t, size_t>;  // which map, and which one of it
    struct Near { float far2 = 0; At at; };

    static float Far2(const Spot& a, const Spot& b) { const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return x * x + y * y + z * z; }
    static void End(Hands& h, const Gone& g) { if (g.ticket != 0) h.Drop(g.ticket); else h.Take(g.entity); }

    template <class Which>
    bool Erase(Which&& which) {
        bool any = false;
        for (auto it = sheets_.begin(); it != sheets_.end();) {
            if (!which(*it)) { ++it; continue; }
            any = true;
            for (Piece& p : it->pieces) Leave(p);
            it = sheets_.erase(it);
        }
        if (any) Changed();
        return any;
    }

    /// The places in the lists are numbers of order: with other maps they are others.
    void Changed() {
        lookAt_ = 0;
        queue_.clear();
        shining_.clear();
        coming_.clear();
        for (size_t s = 0; s < sheets_.size(); ++s)
            for (size_t i = 0; i < sheets_[s].pieces.size(); ++i) if (sheets_[s].pieces[i].state == Piece::Coming) coming_.push_back({s, i});
    }

    void Leave(Piece& p) {
        if (p.state == Piece::There) leaving_.push_back({p.entity, 0});
        else if (p.state == Piece::Coming) leaving_.push_back({{}, p.ticket});
        p.state = Piece::Out;
        p.ticket = 0;
        p.entity = {};
    }

    /// The things that both maps have go from the old one to the new one, so that changing one chair does not take the house away.
    void Move(Sheet& old, Sheet& next) {
        std::multimap<std::pair<uint64_t, float>, Piece*> free;
        for (Piece& p : old.pieces) if (p.state != Piece::Out) free.emplace(std::make_pair(p.what.model, p.what.at.x), &p);
        for (Piece& p : next.pieces) {
            const auto same = free.equal_range({p.what.model, p.what.at.x});
            for (auto it = same.first; it != same.second; ++it) {
                if (!it->second->what.Same(p.what)) continue;
                const int line = p.what.line;
                p = *it->second;
                p.what.line = line;
                it->second->state = Piece::Out;
                free.erase(it);
                break;
            }
        }
        for (Piece& p : old.pieces) Leave(p);
    }

    void AskModels(Hands& h) {
        size_t asked = 0;
        for (Sheet& s : sheets_) {
            for (; s.asked < s.pieces.size(); ++s.asked) {
                const Object& o = s.pieces[s.asked].what;
                auto it = models_.find(o.model);
                if (it == models_.end()) {
                    if (++asked > kAsksPerFrame) return;
                    it = models_.emplace(o.model, h.IsThing(o.model)).first;
                }
                if (!it->second && s.missing.size() < kMostWrong) s.missing.push_back(o.line);
            }
            if (!std::exchange(s.told, true) && !s.missing.empty()) h.NotHere(s.owner, s.name, s.missing);
        }
    }

    void Look(Hands& h, uint64_t now, const Spot& eye) {
        std::vector<Near> wanted, lights;
        std::vector<At> there;
        for (size_t s = 0; s < sheets_.size(); ++s) {
            std::vector<Piece>& pieces = sheets_[s].pieces;
            for (size_t i = 0; i < pieces.size(); ++i) {
                Piece& p = pieces[i];
                const bool is = p.state != Piece::Out;
                if (is) there.push_back({s, i});
                if (!on_ || (!is && now < p.again)) continue;
                const float far2 = Far2(p.what.at, eye), most = p.what.sight * (is ? kStays : 1.0f);
                if (far2 <= most * most) wanted.push_back({is ? far2 / (kStays * kStays) : far2, {s, i}});
            }
            const std::vector<Light>& of = sheets_[s].lights;
            for (size_t i = 0; on_ && i < of.size(); ++i) { const float far2 = Far2(of[i].at, eye); if (far2 <= of[i].sight * of[i].sight) lights.push_back({far2, {s, i}}); }
        }
        const auto nearest = [](std::vector<Near>& v, size_t most) {
            if (v.size() > most) { std::nth_element(v.begin(), v.begin() + ptrdiff_t(most), v.end(), [](const Near& a, const Near& b) { return a.far2 < b.far2; }); v.resize(most); }
        };
        nearest(wanted, kMostThere);
        nearest(lights, kMostShining);
        shining_.clear();
        for (const Near& l : lights) shining_.push_back(l.at);

        std::vector<At> keep;
        queue_.clear();
        std::vector<Near> coming;
        for (const Near& n : wanted) if (PieceAt(n.at).state == Piece::Out) coming.push_back(n); else keep.push_back(n.at);
        std::sort(keep.begin(), keep.end());
        for (const At& at : there) if (!std::binary_search(keep.begin(), keep.end(), at)) Leave(PieceAt(at));
        coming_.erase(std::remove_if(coming_.begin(), coming_.end(), [this](const At& at) { return PieceAt(at).state != Piece::Coming; }), coming_.end());
        std::sort(coming.begin(), coming.end(), [](const Near& a, const Near& b) { return a.far2 > b.far2; });  // the nearest at the end
        for (const Near& n : coming) queue_.push_back(n.at);

        // The game takes things away by itself sometimes. Some are looked at in each turn.
        for (size_t i = 0; i < kLooksPerTurn && !keep.empty() && i < keep.size(); ++i) {
            Piece& p = PieceAt(keep[(looked_ + i) % keep.size()]);
            if (p.state != Piece::There || h.There(p.entity)) continue;
            p.state = Piece::Out;
            p.entity = {};
            Later(p, now);
        }
        looked_ += kLooksPerTurn;
    }

    Piece& PieceAt(const At& at) { return sheets_[at.first].pieces[at.second]; }
    static void Later(Piece& p, uint64_t now) { p.again = now + (kAgainMs << (std::min)(p.failed, uint8_t(4))); if (p.failed < 255) ++p.failed; }

    void Advance(Hands& h, uint64_t now) {
        for (auto it = coming_.begin(); it != coming_.end();) {
            Piece& p = PieceAt(*it);
            abi::NativeHandle made{};
            const int is = h.Made(p.ticket, made);
            if (is == 0) { ++it; continue; }
            it = coming_.erase(it);
            p.ticket = 0;
            p.state = is > 0 ? Piece::There : Piece::Out;
            p.entity = is > 0 ? made : abi::NativeHandle{};
            if (is > 0) h.Dress(made, p.what); else Later(p, now);
        }
        size_t again = 0;
        while (on_ && coming_.size() < kMostComing && !queue_.empty() && h.Room()) {
            const At at = queue_.back();
            Piece& p = PieceAt(at);
            queue_.pop_back();
            const auto known = models_.find(p.what.model);
            if (known == models_.end()) continue;  // its model was not asked for yet: in the next look
            // The game may not know a model until that part of the city is there, so it is asked again, only near it and seldom.
            if (!known->second && p.again == 0) { p.again = now + kFirstAgainMs; continue; }
            if (!known->second) {
                if (again == kAsksPerFrame) return;
                ++again;
                if (!(known->second = h.IsThing(p.what.model))) { p.again = now + kNotHereMs; continue; }
            }
            const uint64_t ticket = h.Begin(p.what);
            if (ticket == 0) return;  // the scripts have asked for many things: it waits for them
            p.ticket = ticket;
            p.state = Piece::Coming;
            coming_.push_back(at);
        }
    }

    std::vector<Sheet> sheets_;
    std::map<uint64_t, bool> models_;
    std::vector<At> queue_, coming_, shining_;
    std::vector<Gone> leaving_;
    uint64_t lookAt_ = 0;
    size_t looked_ = 0;
    bool on_ = true;
};

}  // namespace scarlett::places

#pragma warning(pop)
