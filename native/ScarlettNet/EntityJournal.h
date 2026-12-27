// SPDX-License-Identifier: Apache-2.0
// Writes down the life of the traffic and the pedestrians: what the game makes and removes on its own, what the server asks for and
// what this plugin does with it. Always with the distance to this player, and whether it was ahead of them.
#pragma once

#include "EntityRules.h"
#include "WorldLog.h"
#ifdef SCARLETT_FAKE_GAME
#include "fake_game.h"
#else
#include "GameAbi.h"
#endif

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace scarlett::ent {

inline const char* Named(Permit p) {
    static const char* const kNames[] = {"granted", "no room", "not my cell", "model", "place", "too many requests"};
    return static_cast<size_t>(p) < 6 ? kNames[static_cast<size_t>(p)] : "?";
}
inline const char* NamedDespawn(uint8_t reason) {
    static const char* const kNames[] = {"the server forgot it", "out of scope", "nobody has it near", "destroyed", "script"};
    return reason < 5 ? kNames[reason] : "?";
}
inline const char* NamedTransfer(uint8_t reason) {
    static const char* const kNames[] = {"?", "claim", "owner left", "out of range", "spawn", "script", "denied", "adopted", "owner silent", "stolen"};
    return reason < 10 ? kNames[reason] : "?";
}

class Journal {
public:
    using Handle = scarlett::abi::NativeHandle;
    using Key = std::pair<uint64_t, uint64_t>;
    using Line = scarlett::trace::JsonLine;
    using WorldLog = scarlett::trace::WorldLog;

    void SetLog(WorldLog* log) { log_ = log; }
    bool On() const { return log_->On(); }

    /// Where this player is and how it moves.
    void Here(const abi::Vec3& at, const abi::Vec3& velocity) { at_ = at; v_ = velocity; }

    /// "more" adds what is particular to the event.
    template <class More>
    void Tell(const char* ev, Kind kind, uint32_t netId, uint64_t model, float x, float y, float z, More more) const {
        if (!On()) return;
        Line l = WorldLog::Event(kind == Kind::Vehicle ? "car" : "npc", ev);
        if (netId != 0) l.Hex("net", netId);
        if (model != 0) l.Hex("m", model);
        Place(l, x, y, z);
        more(l);
        log_->Write(l);
    }

    void Place(Line& l, float x, float y, float z) const {
        const float dx = x - at_.x, dy = y - at_.y, dz = z - at_.z, speed = std::hypot(v_.x, v_.y);
        l.Num("x", x).Num("y", y).Num("z", z).Num("d", std::sqrt(dx * dx + dy * dy + dz * dz));
        // Meters ahead of this player, negative behind. Standing still there is no ahead.
        if (speed > 2.0f) l.Num("ahead", (dx * v_.x + dy * v_.y) / speed, 0).Num("v", speed);
    }

    void Write(const Line& l) const { log_->Write(l); }

    static void Handled(Line& l, const Key& h) { l.Hex("h", h.first ^ (h.second << 20)); }

    // ---- What this game makes and removes on its own

    struct Local { Kind kind = Kind::Vehicle; uint64_t model = 0, sinceMs = 0; float x = 0, y = 0, z = 0; bool ours = false, seen = false; };

    /// It is there and nobody else knows of it.
    void Seen(const Key& h, Kind kind, uint64_t model, const abi::Vec3& at, bool ownCell, uint64_t now) {
        if (!On()) return;
        const auto found = locals_.find(h);
        const bool fresh = found == locals_.end() || found->second.model != model;
        Local& l = locals_[h];
        if (fresh) {
            l = Local{};
            l.kind = kind;
            l.model = model;
            l.sinceMs = now;
        }
        l.x = at.x; l.y = at.y; l.z = at.z;
        l.seen = true;
        if (fresh) Tell("game+", kind, 0, model, at.x, at.y, at.z, [&](Line& s) { Handled(s, h); s.Int("cell", ownCell ? 1 : 0); });
    }
    /// It is going to be removed from here, and its removal is written down there.
    void Ours(const Key& h) { const auto it = locals_.find(h); if (it != locals_.end()) it->second.ours = true; }
    /// From now on it has a number.
    void Numbered(const Key& h) { locals_.erase(h); }

    /// After looking around: what is not there any more. "exists" asks the game.
    template <class Exists>
    void Sweep(uint64_t now, Exists exists) {
        for (auto it = locals_.begin(); it != locals_.end();) {
            Local& l = it->second;
            if (std::exchange(l.seen, false) || exists(it->first, l)) { ++it; continue; }
            if (!l.ours) Tell("game-", l.kind, 0, l.model, l.x, l.y, l.z, [&](Line& s) { Handled(s, it->first); s.Int("age", static_cast<long long>(now - l.sinceMs)); });
            it = locals_.erase(it);
        }
    }

    const std::map<Key, Local>& Locals() const { return locals_; }
    void Clear() { locals_.clear(); }

private:
    WorldLog* log_ = &WorldLog::Global();
    abi::Vec3 at_{}, v_{};
    std::map<Key, Local> locals_;
};

}  // namespace scarlett::ent
