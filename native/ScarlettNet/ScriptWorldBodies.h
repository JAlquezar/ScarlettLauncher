// SPDX-License-Identifier: Apache-2.0
// What is done to the body of somebody: to hang it from another one or from a vehicle, as when they are carried; to make it fall; and the weapons
// that it has put away, which the others see on it. The server says who hangs from whom (ScriptWorld.Ties.cs), and each game does it with the
// bodies that it has. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
constexpr uint64_t kTiesMs = 100, kTieCheckMs = 400, kArmsMs = 1000, kFallGapMs = 500;
constexpr int64_t kFallLeastMs = 100, kFallMostMs = 10000;
constexpr size_t kArmsMost = 16;
constexpr int kArmsTries = 3, kArmsExtra = 3;
}  // namespace detail

// ---------------------------------------------------------------- who hangs from whom

/// {0 a player or 1 a thing, its number, bone, x, y, z, pitch, roll, yaw}, or nothing.
inline bool World::ReadTie(const Bytes& said, abi::NativeHandle& by, std::string& bone, mp::Vec& at, mp::Vec& turn) {
    try {
        mp::Reader a(said);
        if (a.NextIsNil() || a.Array() != 9) return false;
        const bool thing = a.Int() != 0;
        const uint32_t number = uint32_t(a.Int());
        bone = a.Text();
        at.x = a.Number(); at.y = a.Number(); at.z = a.Number();
        turn.x = a.Number(); turn.y = a.Number(); turn.z = a.Number();
        const auto p = players_.find(number);
        by = thing ? game_.EntityOf(number) : number == self_ ? game_.LocalPed() : p != players_.end() ? game_.PedOf(p->second.id) : abi::NativeHandle{};
        return std::hypot(std::hypot(at.x, at.y), at.z) <= detail::kHeldReach && std::isfinite(turn.x + turn.y + turn.z);
    } catch (const mp::Error&) { return false; }
}

inline void World::Untie(Tie& t) {
    if (t.by.IsValid() && game_.Exists(t.body)) Ask(server_side_, "DetachEntity", mp::Writer().Array(3).Int(HandleOf(t.body)).Bool(true).Bool(true).Take());
    t = {};
}

inline void World::StepTies() {
    if (now_ < tiesAt_) return;
    tiesAt_ = now_ + detail::kTiesMs;
    const bool on = game_.Part(live::kPartTies);
    for (auto it = ties_.begin(); it != ties_.end();) {
        if (on && players_.count(it->first) != 0) { ++it; continue; }
        Untie(it->second);
        it = ties_.erase(it);
    }
    std::set<std::string> held;
    if (on) for (const auto& [number, p] : players_) {
        const std::string bag = kPlayerBag + std::to_string(number);
        Bytes said = BagGet(bag, "scarlett:tied");
        // What a resource does in the game of that player. In this one it is already done.
        if (said.empty() || said[0] == mp::kNil) said = number == self_ ? Bytes{} : BagGet(bag, "scarlett:tiedOwn");
        const auto had = ties_.find(number);
        if (said.empty() || said[0] == mp::kNil) { if (had != ties_.end()) { Untie(had->second); ties_.erase(had); } continue; }
        Tie& t = ties_[number];
        const abi::NativeHandle body = number == self_ ? game_.LocalPed() : game_.PedOf(p.id);
        abi::NativeHandle by{};
        std::string bone;
        mp::Vec at, turn;
        const auto handle = [&](abi::NativeHandle h) { return mp::Writer().Array(1).Int(HandleOf(h)).Take(); };
        const bool can = ReadTie(said, by, bone, at, turn) && game_.Exists(body) && game_.Exists(by) && !(body == by);
        if (!can) { Untie(t); continue; }
        if (now_ >= t.check || !(t.body == body) || !(t.by == by) || t.said != said) {
            t.check = now_ + detail::kTieCheckMs;
            if (Yes("IsPedInAnyVehicle", handle(body))) { Untie(t); t.check = now_ + detail::kTieCheckMs; continue; }
            const bool same = t.body == body && t.by == by && t.said == said;
            if (!same || !Yes("IsEntityAttachedToEntity", mp::Writer().Array(2).Int(HandleOf(body)).Int(HandleOf(by)).Take())) {
                // Whoever appears again in a hospital is not brought back from there: the server sees them apart, and ends it.
                if (Apart(body, by)) { Untie(t); t.check = now_ + detail::kTieCheckMs; continue; }
                Hang(body, by, bone, at, turn);
            }
            t.body = body;
            t.by = by;
            t.said = said;
        }
        if (t.by.IsValid() && number != self_) held.insert(p.id);
    }
    if (held == tiedIds_) return;
    tiedIds_ = held;
    game_.Tied(held);
}

// ---------------------------------------------------------------- to fall

/// The body of this player, or somebody that a script made. The game ends the fall by itself.
inline bool World::MakeFall(int64_t who, int64_t least, int64_t most) {
    const abi::NativeHandle h = EntityAt(who);
    if (!h.IsValid() || !(h == game_.LocalPed() || std::any_of(made_.begin(), made_.end(), [&](const Made& m) { return m.entity == h && m.kind == SpawnKind::Ped; }))) return false;
    const Bytes one = mp::Writer().Array(1).Int(who).Take();
    if (Yes("IsEntityDead", one) || Yes("IsPedInAnyVehicle", one)) return false;
    // Some scripts ask for it in every frame.
    if (fell_.size() > 64) fell_.clear();
    uint64_t& last = fell_[who];
    if (last != 0 && now_ - last < detail::kFallGapMs) return true;
    last = now_;
    least = std::clamp(least, detail::kFallLeastMs, detail::kFallMostMs);
    return game_.Fall(h, int32_t(least), int32_t(std::clamp(most, least, detail::kFallMostMs)));
}

/// A body that lies limp is let go by other threads of the game: if falling is forbidden to it at that moment, the game can close. It waits.
inline bool World::WaitsLimp(const Cells& cells) {
    const abi::NativeHandle h{cells.at[0], cells.at[1]};
    const int64_t who = HandleOf(h);
    if (uint32_t(cells.at[2]) != 0) { limp_.erase(who); return false; }
    if (!Yes("IsPedRagdoll", mp::Writer().Array(1).Int(who).Take())) return false;
    if (limp_.size() < 64) limp_.insert(who);
    return true;
}

inline void World::StepLimp() {
    for (auto it = limp_.begin(); it != limp_.end();) {
        const int64_t who = *it;
        const bool gone = !game_.Exists(EntityAt(who));
        if (!gone && Yes("IsPedRagdoll", mp::Writer().Array(1).Int(who).Take())) { ++it; continue; }
        it = limp_.erase(it);
        if (!gone) Ask(server_side_, "SetPedCanRagdoll", mp::Writer().Array(2).Int(who).Bool(false).Take());
    }
}

// ---------------------------------------------------------------- the weapons that are put away

/// This game tells the weapons of its player, and the copies of the others get theirs, one each time. The one in the hand is not touched here.
inline void World::StepArms() {
    if (now_ < armsAt_) return;
    armsAt_ = now_ + detail::kArmsMs;
    StepLimp();
    const bool on = open_ && game_.Part(live::kPartArms);
    const std::string mine = kPlayerBag + std::to_string(self_);
    if (open_) {
        std::vector<uint32_t> all = on ? game_.WeaponsOf(game_.LocalPed()) : std::vector<uint32_t>{};
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        if (all.size() > detail::kArmsMost) all.resize(detail::kArmsMost);
        mp::Writer w;
        w.Array(all.size());
        for (const uint32_t one : all) w.Int(one);
        const Bytes now = all.empty() ? Bytes{mp::kNil} : w.Take();
        if (now != (armsTold_.empty() ? Bytes{mp::kNil} : armsTold_)) { armsTold_ = now; BagWrite(server_side_, mine, "scarlett:weapons", now, true); }
    }
    for (auto it = arms_.begin(); it != arms_.end();) if (players_.count(it->first) == 0) it = arms_.erase(it); else ++it;
    if (!on) { TakeArms(); return; }
    for (const auto& [number, p] : players_) {
        if (number == self_) continue;
        const abi::NativeHandle body = game_.PedOf(p.id);
        std::set<uint32_t> want;
        try {
            const Bytes bag = BagGet(kPlayerBag + std::to_string(number), "scarlett:weapons"); mp::Reader a(bag);
            if (!body.IsValid() || !game_.Exists(body) || a.NextIsNil()) continue;
            for (size_t n = (std::min)(a.Array(), detail::kArmsMost); n > 0; --n) want.insert(uint32_t(a.Int()));
        } catch (const mp::Error&) { continue; }
        Arms& s = arms_[number];
        if (!(s.body == body)) { s = {}; s.body = body; }
        const std::vector<uint32_t> has = game_.WeaponsOf(body);
        const uint32_t hand = game_.WeaponInHand(body);
        // What its player does not have any more. In the hand, what the game of its player says at each moment counts.
        for (const uint32_t one : has) if (one != hand && want.count(one) == 0 && ++s.extra[one] >= detail::kArmsExtra) { game_.Disarm(body, one); s.extra.erase(one); }
        for (const uint32_t one : want) {
            s.extra.erase(one);
            if (one == hand || std::find(has.begin(), has.end(), one) != has.end() || s.tries[one] >= detail::kArmsTries) continue;
            ++s.tries[one];
            game_.Arm(body, one, 1, false);
            s.given.insert(one);
            break;
        }
    }
}

/// The ones that were given to the copies only so that they are seen on them.
inline void World::TakeArms() {
    for (auto& [number, s] : arms_) {
        if (!game_.Exists(s.body)) continue;
        const uint32_t hand = game_.WeaponInHand(s.body);
        for (const uint32_t one : s.given) if (one != hand) game_.Disarm(s.body, one);
    }
    arms_.clear();
}

inline void World::ClearBodies() {
    for (auto& [number, t] : ties_) Untie(t);
    ties_.clear();
    if (!tiedIds_.empty()) { tiedIds_.clear(); game_.Tied({}); }
    tiedOwn_.clear();
    tiedOwnTold_.clear();
    fell_.clear();
    limp_.clear();
    arms_.clear();
    armsTold_.clear();
    tiesAt_ = armsAt_ = 0;
}

inline void World::DefineBodies() {
    // (who, least, most, ...) and (who, how long, ...): what comes after is of the falls of GTA V.
    for (const char* const name : {"SetPedToRagdoll", "SetPedToRagdollWithFall"})
        DefinePlace(name, [this](Resource&, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            if (g.empty()) throw mp::Error("who falls is missing");
            const int64_t least = g.size() > 1 ? int64_t(detail::NumberAt(g, 1)) : 1000;
            out.Array(1).Bool(MakeFall(g[0].AsInt(), least, g.size() > 2 ? int64_t(detail::NumberAt(g, 2)) : least));
        });
}

}  // namespace scarlett::script
