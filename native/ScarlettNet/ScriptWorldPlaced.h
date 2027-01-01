// SPDX-License-Identifier: Apache-2.0
// What the resources of the server put in the world and does not move by itself: objects, people who stay where they are, things that somebody or a
// vehicle carries, and fires (ScriptWorld.Placed.cs). The server only says what there is and where. Each game makes what its player has near and
// takes it away when they leave, so whoever comes later has it too. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
constexpr int kPlacedSquare = 128;  // metres, as in the server
constexpr double kPlacedFar = 250, kPlacedStays = 1.2, kWornNear = 80, kWornAbove = 12, kFireNear = 120, kFireStays = 150, kFireAround = 3;
constexpr size_t kPlacedMost = 160, kPlacedPeople = 24, kWornMost = 48, kPlacedAtOnce = 4;
constexpr size_t kHeldMost = 6;
constexpr double kHeldReach = 5;
constexpr uint64_t kPlacedMs = 100, kPlacedReadMs = 500, kPlacedAgainMs = 15000, kPlacedLostMs = 3000, kFireCheckMs = 8000, kActMs = 10000;
}  // namespace detail

/// A function of the game, asked by its name as a script does.
inline bool World::Yes(const char* name, const Bytes& args) {
    const Bytes got = Ask(server_side_, name, args);
    mp::Reader a(got);
    return a.Array() != 0 && !a.NextIsNil() && a.Truth();
}

inline bool World::WhereIs(abi::NativeHandle h, mp::Vec& at) {
    if (!h.IsValid() || !game_.Exists(h)) return false;
    const Bytes got = Ask(server_side_, "GetEntityCoords", mp::Writer().Array(1).Int(HandleOf(h)).Take());
    mp::Reader a(got);
    if (a.Array() == 0 || !a.NextIsVector()) return false;
    at = a.Vector();
    return std::isfinite(at.x + at.y + at.z);
}

/// What there has to be around this player now, by its number.
inline std::map<int64_t, World::Thing> World::ThingsNear(const mp::Vec& me) {
    std::map<int64_t, Thing> around;
    const auto read = [](const Bytes& said, size_t fields, const std::function<void(mp::Reader&, const Bytes&)>& use) {
        try {
            mp::Reader a(said);
            if (a.NextIsNil()) return;
            for (size_t n = a.Array(); n > 0; --n) {
                const Bytes one = a.Raw();
                mp::Reader in(one);
                if (in.Array() == fields) use(in, one);
            }
        } catch (const mp::Error&) {}
    };
    const auto keep = [&](int64_t id, Thing&& t, double sight) {
        const auto shown = shown_.find(id);
        if (t.away <= sight * (shown != shown_.end() ? detail::kPlacedStays : 1)) around.emplace(id, std::move(t));
    };
    const std::string squares = "scarlett:placed:" + std::to_string(Dimension()) + ":";
    const auto square = [](double v) { return int(std::floor(v / detail::kPlacedSquare)); };
    const double edge = detail::kPlacedFar * detail::kPlacedStays;
    for (int x = square(me.x - edge); x <= square(me.x + edge); ++x)
        for (int y = square(me.y - edge); y <= square(me.y + edge); ++y)
            read(BagGet(kGlobalBag, squares + std::to_string(x) + ":" + std::to_string(y)), 13, [&](mp::Reader& a, const Bytes& said) {
                Thing t;
                t.said = said;
                const int64_t id = a.Int();
                t.person = a.Truth();
                t.model = uint64_t(a.Int());
                t.at = {a.Number(), a.Number(), a.Number()};
                t.turn.x = a.Number(); t.turn.y = a.Number(); t.turn.z = a.Number();
                t.solid = a.Truth();
                const double sight = a.Number();
                t.does = a.Text();
                t.clip = a.Text();
                t.away = std::hypot(std::hypot(t.at.x - me.x, t.at.y - me.y), t.at.z - me.z);
                keep(id, std::move(t), sight);
            });
    // What the server hangs has its number. What the resources of another player hang from their own body, one below zero.
    const auto carried = [&](const std::string& bag, const char* key, abi::NativeHandle by, int64_t below) {
        const Bytes said = BagGet(bag, key);
        mp::Vec at;
        if (said.empty() || said[0] == mp::kNil || !WhereIs(by, at)) return;
        size_t many = 0;
        read(said, below != 0 ? 8 : 9, [&](mp::Reader& a, const Bytes& one) {
            if (below != 0 && ++many > detail::kHeldMost) return;
            Thing t;
            t.said = one;
            const int64_t id = below != 0 ? below - int64_t(many) : a.Int();
            t.model = uint64_t(a.Int());
            t.bone = a.Text();
            t.at = {a.Number(), a.Number(), a.Number()};
            t.turn.x = a.Number(); t.turn.y = a.Number(); t.turn.z = a.Number();
            if (below != 0 && !(std::hypot(std::hypot(t.at.x, t.at.y), t.at.z) <= detail::kHeldReach)) return;
            t.by = by;
            t.from = at;
            t.away = std::hypot(std::hypot(at.x - me.x, at.y - me.y), at.z - me.z);
            keep(id, std::move(t), detail::kWornNear);
        });
    };
    for (const auto& [number, p] : players_) {
        const abi::NativeHandle body = number == self_ ? game_.LocalPed() : game_.PedOf(p.id);
        carried(kPlayerBag + std::to_string(number), "scarlett:worn", body, 0);
        if (number != self_) carried(kPlayerBag + std::to_string(number), "scarlett:held", body, -int64_t(number) * 16);
    }
    for (auto b = bags_.lower_bound(kEntityBag); b != bags_.end() && b->first.compare(0, std::strlen(kEntityBag), kEntityBag) == 0; ++b) {
        uint32_t number = 0;
        if (b->second.count("scarlett:worn") != 0 && NumberAfter(b->first, kEntityBag, number)) carried(b->first, "scarlett:worn", game_.EntityOf(number), 0);
    }
    // The nearest ones of each kind.
    const auto cut = [&](size_t most, const std::function<bool(const Thing&)>& is) {
        std::vector<std::pair<double, int64_t>> all;
        for (const auto& [id, t] : around) if (is(t)) all.emplace_back(t.away, id);
        if (all.size() <= most) return;
        std::sort(all.begin(), all.end());
        for (size_t i = most; i < all.size(); ++i) around.erase(all[i].second);
    };
    cut(detail::kWornMost, [](const Thing& t) { return t.by.IsValid(); });
    cut(detail::kPlacedPeople, [](const Thing& t) { return t.person; });
    cut(detail::kPlacedMost, [](const Thing& t) { return !t.person && !t.by.IsValid(); });
    return around;
}

inline void World::TakeThing(const Shown& s) {
    if (s.ticket != 0) game_.DropMade(s.ticket);
    else if (s.entity.IsValid()) game_.Unmake(s.is.person ? SpawnKind::Ped : SpawnKind::Object, s.entity);
}

/// On the body or the vehicle that carries it. Again if the game let go of it, or if that body was made again.
inline void World::HangThing(Shown& s) {
    const int64_t thing = HandleOf(s.entity), by = HandleOf(s.is.by);
    if (s.on == s.is.by && Yes("IsEntityAttachedToEntity", mp::Writer().Array(2).Int(thing).Int(by).Take())) return;
    // The number of a bone, here or in GTA V; its name; or, after #, its place in the body.
    const std::string& said = s.is.bone;
    const bool place = !said.empty() && said[0] == '#';
    const bool tag = said.size() - place < 9 && said.size() > size_t(place) && said.find_first_not_of("0123456789", place) == std::string::npos;
    int64_t bone = tag && place ? std::stoll(said.substr(1)) : 0;
    const auto look = [&](const char* name, const Bytes& args) {
        const Bytes got = Ask(server_side_, name, args);
        mp::Reader a(got);
        const int64_t i = a.Array() != 0 && !a.NextIsNil() ? a.Int() : -1;
        if (i >= 0) bone = i;
        return i >= 0;
    };
    if (tag && !place && said != "0") {
        const bones::Meant meant = bones::FromGtaV(std::stoi(said));
        for (const int32_t t : {meant.first, meant.then}) if (t != 0 && look("GetPedBoneIndex", mp::Writer().Array(2).Int(by).Int(t).Take())) break;
    } else if (!tag && !place && !said.empty()) look("GetEntityBoneIndexByName", mp::Writer().Array(2).Int(by).Text(said).Take());
    s.on = s.is.by;
    Ask(server_side_, "SetEntityCollision", mp::Writer().Array(3).Int(thing).Bool(false).Bool(false).Take());
    Ask(server_side_, "AttachEntityToEntity", mp::Writer().Array(10).Int(thing).Int(by).Int(bone).Vector(s.is.at).Vector(s.is.turn).Bool(false).Bool(false).Bool(false).Bool(true).Int(2).Take());
}

inline void World::SettleThing(Shown& s) {
    if (s.is.by.IsValid()) { HangThing(s); return; }
    const int64_t h = HandleOf(s.entity);
    const auto say = [&](const char* name, bool on) { Ask(server_side_, name, mp::Writer().Array(2).Int(h).Bool(on).Take()); };
    say("FreezeEntityPosition", true);
    if (!s.is.person) {
        Ask(server_side_, "SetEntityRotation", mp::Writer().Array(3).Int(h).Vector(s.is.turn).Int(2).Take());
        if (!s.is.solid) Ask(server_side_, "SetEntityCollision", mp::Writer().Array(3).Int(h).Bool(false).Bool(false).Take());
        return;
    }
    say("SetEntityInvincible", true);
    say("SetBlockingOfNonTemporaryEvents", true);
    say("SetPedCanRagdoll", false);
    s.actUntil = s.is.does.empty() ? 0 : now_ + detail::kActMs;
}

/// What a person does. A clip waits until its dictionary is loaded.
inline void World::ActThing(Shown& s) {
    if (s.actUntil == 0) return;
    const int64_t h = HandleOf(s.entity);
    if (s.is.clip.empty()) {
        Ask(server_side_, "TaskStartScenarioInPlaceHash", mp::Writer().Array(4).Int(h).Text(s.is.does).Int(0).Bool(true).Take());
        s.actUntil = 0;
        return;
    }
    clips::Clip c;
    c.set = detail::Joaat(s.is.does);
    c.name = detail::Joaat(s.is.clip);
    c.again = true;
    Ask(server_side_, "RequestAnimDict", mp::Writer().Array(1).Text(s.is.does).Take());
    if (game_.PlayClip(s.entity, c) || now_ > s.actUntil) s.actUntil = 0;
}

inline void World::StepPlaced() {
    if (now_ < placedAt_) return;
    placedAt_ = now_ + detail::kPlacedMs;
    mp::Vec me;
    const bool here = game_.Part(live::kPartPlaced) && OwnAt(me);
    if (!here || now_ >= placedReadAt_) {
        placedReadAt_ = now_ + detail::kPlacedReadMs;
        StepFires(here, me);
        TellHeld();
        std::map<int64_t, Thing> around;
        if (here) around = ThingsNear(me);
        for (auto it = shown_.begin(); it != shown_.end();) {
            const auto want = around.find(it->first);
            // One that changed is made again, and who carries it may be another body now.
            if (want != around.end() && want->second.said == it->second.is.said && want->second.by.IsValid() == it->second.is.by.IsValid()) { it->second.is = std::move(want->second); around.erase(want); ++it; continue; }
            TakeThing(it->second);
            it = shown_.erase(it);
        }
        for (auto& [id, t] : around) { Shown s; s.is = std::move(t); shown_.emplace(id, std::move(s)); }
    }
    size_t asked = size_t(std::count_if(shown_.begin(), shown_.end(), [](const auto& s) { return s.second.ticket != 0; }));
    for (auto& [id, s] : shown_) {
        if (s.ticket != 0) {
            const SpawnAnswer got = game_.MadeNow(s.ticket);
            if (got.state == SpawnAnswer::Waiting) continue;
            s.ticket = 0;
            --asked;
            if (got.state == SpawnAnswer::Made) { s.entity = got.entity; s.on = {}; SettleThing(s); continue; }
            s.again = now_ + detail::kPlacedAgainMs;
            if (placedRefused_.size() < 64 && placedRefused_.insert(s.is.model).second) {
                char model[24];
                std::snprintf(model, sizeof(model), "%016llX", static_cast<unsigned long long>(s.is.model));
                game_.Log(1, "placed", std::string(s.is.person ? "a person" : "an object") + " of a resource, with the model " + model + ", is not made: " + got.why);
            }
        } else if (s.entity.IsValid()) {
            if (!game_.Exists(s.entity)) { s.entity = {}; s.again = now_ + detail::kPlacedLostMs; }
            else if (s.is.by.IsValid()) { if (now_ >= s.again) { s.again = now_ + detail::kPlacedReadMs; HangThing(s); } }
            else ActThing(s);
        } else if (now_ >= s.again && asked < detail::kPlacedAtOnce) {
            SpawnOrder o;
            o.kind = s.is.person ? SpawnKind::Ped : SpawnKind::Object;
            o.model = s.is.model;
            const mp::Vec at = s.is.by.IsValid() ? mp::Vec{s.is.from.x, s.is.from.y, s.is.from.z + detail::kWornAbove} : s.is.at;
            o.x = float(at.x); o.y = float(at.y); o.z = float(at.z);
            o.heading = float(s.is.turn.z * 3.14159265358979323846 / 180.0);
            s.ticket = game_.Make(o);
            if (s.ticket != 0) ++asked; else s.again = now_ + detail::kPlacedLostMs;
        }
    }
}

/// {{id, x, y, z, reach, gas}, ...}. The game lets a fire go out by itself: it is lit again while the server says that it burns.
inline void World::StepFires(bool here, const mp::Vec& me) {
    std::map<int64_t, Lit> want;
    const int64_t bucket = here ? Dimension() : 0;
    if (here) try {
        if (mp::Reader a(BagGet(kGlobalBag, "scarlett:fires" + (bucket == 0 ? std::string() : ":" + std::to_string(bucket)))); !a.NextIsNil())
            for (size_t n = a.Array(); n > 0 && a.Array() == 6; --n) {
                Lit f;
                const int64_t id = a.Int();
                f.at = {a.Number(), a.Number(), a.Number()};
                f.reach = int(std::clamp<int64_t>(a.Int(), 0, 25));
                f.gas = a.Truth();
                if (std::hypot(std::hypot(f.at.x - me.x, f.at.y - me.y), f.at.z - me.z) <= (lit_.count(id) != 0 ? detail::kFireStays : detail::kFireNear)) want.emplace(id, f);
            }
    } catch (const mp::Error&) {}
    for (auto it = lit_.begin(); it != lit_.end();) {
        if (want.count(it->first) != 0) { ++it; continue; }
        PutOut(Fire{0, 0, it->second.at});
        it = lit_.erase(it);
    }
    for (auto& [id, f] : want) {
        Lit& l = lit_.try_emplace(id, f).first->second;
        if (now_ < l.check) continue;
        const bool first = l.check == 0;
        l.check = now_ + detail::kFireCheckMs;
        if (!first) {
            const Bytes got = Ask(server_side_, "GetNumberOfFiresInRange", mp::Writer().Array(2).Vector(l.at).Number(detail::kFireAround).Take());
            mp::Reader a(got);
            if (a.Array() != 0 && !a.NextIsNil() && a.Int() > 0) continue;
        }
        const float at[3] = {float(l.at.x), float(l.at.y), float(l.at.z)};
        game_.Burn(at, l.reach, l.gas);
    }
}

/// A script hung something from the body of this player, or asked which place a bone has: the others are told which bone it is, because that place
/// is not the same in every body.
inline void World::NoteHeld(const Native& n, Resource& r, mp::Reader args, const Cells& cells, const uint64_t ret[4]) {
    const abi::NativeHandle me = game_.LocalPed(), first{cells.at[0], cells.at[1]};
    const std::vector<detail::Given> g = detail::Flatten(args);
    if (n.hash == detail::kBoneHash) {
        if (first == me && g.size() > 1 && int32_t(uint32_t(ret[0])) > 0 && boneTags_.size() < 512) boneTags_[int32_t(uint32_t(ret[0]))] = int32_t(g[1].AsInt());
        return;
    }
    const auto m = std::find_if(made_.begin(), made_.end(), [&](const Made& o) { return o.state == Made::There && o.entity == first; });
    if (m == made_.end() || m->kind != SpawnKind::Object || !m->shared) return;
    m->held.clear();
    if (!(abi::NativeHandle{cells.at[2], cells.at[3]} == me)) return;
    const int64_t place = int32_t(uint32_t(cells.at[4]));
    const auto tag = boneTags_.find(place);
    mp::Writer w;
    w.Array(8).Int(int64_t(m->model)).Text(place <= 0 ? "0" : tag != boneTags_.end() ? std::to_string(tag->second) : "#" + std::to_string(place));
    const double unit = r.dialect == Dialect::Gta6 ? 180.0 / 3.14159265358979323846 : 1.0;
    for (size_t i = 3; i < 9; ++i) w.Number(detail::NumberAt(g, i) * (i < 6 ? 1.0 : unit));
    m->held = w.Take();
    placedReadAt_ = 0;
}

inline void World::TellHeld() {
    if (!open_) return;
    std::vector<const Made*> held;
    for (Made& m : made_) {
        if (m.held.empty() || held.size() == detail::kHeldMost) continue;
        if (game_.Exists(m.entity) && Yes("IsEntityAttachedToEntity", mp::Writer().Array(2).Int(HandleOf(m.entity)).Int(HandleOf(game_.LocalPed())).Take())) held.push_back(&m);
        else m.held.clear();
    }
    mp::Writer w;
    w.Array(held.size());
    for (const Made* m : held) w.Raw(m->held);
    const Bytes now = held.empty() ? Bytes{mp::kNil} : w.Take();
    if (now == (heldTold_.empty() ? Bytes{mp::kNil} : heldTold_)) return;
    heldTold_ = now;
    BagWrite(server_side_, kPlayerBag + std::to_string(self_), "scarlett:held", now, true);
}

inline void World::ClearPlaced() {
    heldTold_.clear();
    boneTags_.clear();
    for (const auto& [id, s] : shown_) TakeThing(s);
    shown_.clear();
    for (const auto& [id, f] : lit_) PutOut(Fire{0, 0, f.at});
    lit_.clear();
    placedRefused_.clear();
    placedAt_ = placedReadAt_ = 0;
}

inline void World::DefinePlaced() {
    // The number that the server gave to something placed or carried, and what it is in this game. Zero while it is not around.
    Define("ScarlettPlacedEntity", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto s = shown_.find(Absent(a) ? 0 : a.Int());
        out.Array(1).Int(s != shown_.end() && s->second.entity.IsValid() ? HandleOf(s->second.entity) : 0);
    });
    Define("ScarlettPlacedId", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const abi::NativeHandle h = EntityAt(Absent(a) ? 0 : a.Int());
        const auto s = std::find_if(shown_.begin(), shown_.end(), [&](const auto& o) { return h.IsValid() && o.second.entity == h; });
        out.Array(1).Int(s != shown_.end() ? s->first : 0);
    });
}

}  // namespace scarlett::script
