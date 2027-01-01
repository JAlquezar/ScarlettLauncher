// SPDX-License-Identifier: Apache-2.0
// What the scripts take away or bring to this player's game: weapons, things and hidden parts of the map, fires and the radio of a vehicle.
// What is not a weapon goes back to how it was when the resource stops. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {

/// The game only hides what is loaded when it is asked, so it is asked again while the player is near.
inline constexpr uint64_t kHideAgainMs = 2000;
inline constexpr double kHideWithin = 500;
inline constexpr size_t kMostHides = 256, kMostFires = 64;
inline constexpr float kFireOut = 4;  // the metres that a fire of a script reaches

}  // namespace detail

/// Something of these that works in every resource, and that the server can turn off by its name.
inline void World::DefinePlace(const char* name, Function f) {
    Define(name, [this, name, f](Resource& r, mp::Reader& a, mp::Writer& out) {
        if (TurnedOff(name)) throw mp::Error(std::string(name) + " is turned off in this server");
        f(r, a, out);
    });
}

// ---------------------------------------------------------------- the parts of the map that are not always there

constexpr size_t kMostMapModels = 16;
inline uint64_t World::MapPartAt(const detail::Given& g) { return g.type == detail::Given::Text ? abi::ModelFromText(g.s) : uint64_t(g.AsInt()); }

inline void World::WantMapPart(Resource& r, const detail::Given& g, bool shown) {
    const uint64_t key = MapPartAt(g);
    const int now = key == 0 ? -1 : game_.MapPart(key);
    if (now < 0) {
        const std::string name = g.type == detail::Given::Text ? g.s : std::to_string(g.AsInt());
        if (r.idle.size() < 512 && r.idle.insert("map " + name).second) game_.Log(0, "script:" + r.id, "the map of this game has no part called '" + name + "'");
        return;
    }
    MapHold& hold = mapHolds_.try_emplace(key, MapHold{now == 1, {}}).first->second;
    hold.who.insert(r.instance);
    if ((now == 1) != shown) game_.ShowMapPart(key, shown);
}

// ---------------------------------------------------------------- things of the map that are hidden

inline void World::PutHide(Hide& h, bool away) {
    if (!away && !h.away) return;
    game_.HideModel(h.at, h.radius, h.model, h.scripts, away);
    h.away = away;
}

inline void World::StepHides() {
    if (hides_.empty() || now_ < hidesAt_) return;
    hidesAt_ = now_ + 16;
    Hide& h = hides_[hideTurn_++ % hides_.size()];  // one in each frame
    if (now_ < h.next) return;
    mp::Vec me;
    if (!OwnAt(me)) return;
    h.next = now_ + detail::kHideAgainMs;
    const bool close = std::hypot(me.x - h.at[0], me.y - h.at[1]) < h.radius + detail::kHideWithin && !TurnedOff(h.scripts ? "CreateModelHide" : "CreateModelHideExcludingScriptObjects");
    PutHide(h, false);
    if (close) PutHide(h, true);
}

/// What the resource changed is left as it was, unless somebody else still wants it.
inline void World::ForgetPlaces(uint32_t instance) {
    for (auto it = mapHolds_.begin(); it != mapHolds_.end();) {
        if (it->second.who.erase(instance) == 0 || !it->second.who.empty()) { ++it; continue; }
        if (const int now = game_.MapPart(it->first); now >= 0 && (now == 1) != it->second.before) game_.ShowMapPart(it->first, it->second.before);
        it = mapHolds_.erase(it);
    }
    for (auto it = hides_.begin(); it != hides_.end();) {
        if (it->instance != instance) { ++it; continue; }
        PutHide(*it, false);
        it = hides_.erase(it);
    }
    for (auto it = fires_.begin(); it != fires_.end();) {
        if (it->instance != instance) { ++it; continue; }
        PutOut(*it);
        it = fires_.erase(it);
    }
}

inline void World::PutOut(const Fire& f) { Ask(server_side_, "StopFireInRange", mp::Writer().Array(2).Vector(f.at).Number(detail::kFireOut).Take()); }

// ---------------------------------------------------------------- what the scripts call

inline void World::DefinePlaces() {
    using Given = detail::Given;
    using List = std::vector<Given>;
    const auto place = [](const List& g, const char* name, size_t least) {
        if (g.size() < least) throw mp::Error(std::string(name) + ": a place, and what goes after it, is missing");
        const mp::Vec at{g[0].AsNumber(), g[1].AsNumber(), g[2].AsNumber()};
        if (!(std::fabs(at.x) < 100000 && std::fabs(at.y) < 100000 && std::fabs(at.z) < 100000)) throw mp::Error(std::string(name) + ": that place is not in the map");
        return at;
    };

    // Only from the player and from who a script made, as when one is given.
    const auto disarm = [this](mp::Reader& a, bool all) {
        const auto g = detail::Flatten(a);
        if (g.empty() || (!all && g.size() < 2)) throw mp::Error("RemoveWeaponFromPed: somebody and a weapon");
        const abi::NativeHandle h = EntityAt(g[0].AsInt());
        const uint32_t weapon = all ? 0 : g[1].type == Given::Text ? weapons::Named(g[1].s) : weapons::Real(uint32_t(g[1].AsInt()));
        if (!all && (weapon == 0 || weapon == weapons::kEmptyHand)) return;
        if (h.IsValid() && (h == game_.LocalPed() || std::any_of(made_.begin(), made_.end(), [&](const Made& m) { return m.entity == h && m.kind == SpawnKind::Ped; }))) game_.Disarm(h, weapon);
    };
    DefinePlace("RemoveWeaponFromPed", [disarm](Resource&, mp::Reader& a, mp::Writer& out) { disarm(a, false); out.Array(0); });
    DefinePlace("RemoveAllPedWeapons", [disarm](Resource&, mp::Reader& a, mp::Writer& out) { disarm(a, true); out.Array(0); });

    for (const bool shown : {true, false})
        DefinePlace(shown ? "RequestIpl" : "RemoveIpl", [this, shown](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            if (g.empty()) throw mp::Error("the name of a part of the map is missing");
            WantMapPart(r, g[0], shown);
            out.Array(0);
        });
    DefinePlace("IsIplActive", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const uint64_t key = g.empty() ? 0 : MapPartAt(g[0]);
        out.Array(1).Bool(key != 0 && game_.MapPart(key) == 1);
    });

    // (models, metres): the first of them that is as near to this player as that, also if it is a piece of the map, or nil.
    DefinePlace("ScarlettFindMapModel", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        if (a.End()) throw mp::Error("ScarlettFindMapModel: one model or several, and how many metres");
        std::vector<detail::Given> wanted;
        std::vector<uint64_t> keys;
        for (size_t n = a.NextIsList() ? a.Array() : 1; n > 0; --n) {
            detail::Given g;
            if (a.NextIsText()) { g.type = detail::Given::Text; g.s = a.Text(); } else { g.type = detail::Given::Int; g.i = a.Int(); }
            if (const uint64_t key = ModelMeant(g).key; key != 0 && keys.size() < kMostMapModels) { keys.push_back(key); wanted.push_back(std::move(g)); }
        }
        const double reach = a.End() || a.NextIsNil() ? 2 : a.Number();
        mp::Vec me;
        int found = -1;
        if (!keys.empty() && reach >= 0.1 && reach <= 50 && OwnAt(me)) {
            const float at[3] = {float(me.x), float(me.y), float(me.z)};
            found = game_.ModelAt(at, float(reach), keys);
        }
        out.Array(1);
        if (found < 0 || size_t(found) >= wanted.size()) out.Nil();
        else if (wanted[size_t(found)].type == detail::Given::Text) out.Text(wanted[size_t(found)].s);
        else out.Int(wanted[size_t(found)].i);
    });

    for (const bool scripts : {true, false}) {
        const char* const name = scripts ? "CreateModelHide" : "CreateModelHideExcludingScriptObjects";
        DefinePlace(name, [this, scripts, name, place](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            const mp::Vec at = place(g, name, 5);
            const float radius = float(std::clamp(g[3].AsNumber(), 0.1, 1000.0));
            const Model m = ModelMeant(g[4]);
            out.Array(0);
            if (!m.here) { TellModel(r, g[4], "nothing is hidden"); return; }
            Hide h{r.instance, {float(at.x), float(at.y), float(at.z)}, radius, m.key, scripts};
            if (std::any_of(hides_.begin(), hides_.end(), [&](const Hide& o) { return o.instance == h.instance && o.Same(h) && o.scripts == h.scripts; })) return;
            if (size_t(std::count_if(hides_.begin(), hides_.end(), [&](const Hide& o) { return o.instance == r.instance; })) >= detail::kMostHides) {
                if (r.idle.insert("hides").second) game_.Log(1, "script:" + r.id, "a resource can hide " + std::to_string(detail::kMostHides) + " things of the map: the rest stay");
                return;
            }
            h.next = now_ + detail::kHideAgainMs;
            PutHide(h, true);
            hides_.push_back(h);
        });
    }
    DefinePlace("RemoveModelHide", [this, place](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec at = place(g, "RemoveModelHide", 5);
        const Model m = ModelMeant(g[4]);
        const Hide what{r.instance, {float(at.x), float(at.y), float(at.z)}, float(std::clamp(g[3].AsNumber(), 0.1, 1000.0)), m.key};
        for (auto it = hides_.begin(); it != hides_.end();) {
            if (it->instance != r.instance || !it->Same(what)) { ++it; continue; }
            PutHide(*it, false);
            it = hides_.erase(it);
        }
        out.Array(0);
    });

    DefinePlace("StartScriptFire", [this, place](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec at = place(g, "StartScriptFire", 3);
        const int reach = int(std::clamp(detail::NumberAt(g, 3, 0), 0.0, 25.0));
        const float where[3] = {float(at.x), float(at.y), float(at.z)};
        const bool room = size_t(std::count_if(fires_.begin(), fires_.end(), [&](const Fire& f) { return f.instance == r.instance; })) < detail::kMostFires;
        if (!room || !game_.Burn(where, reach, g.size() > 4 && g[4].type != Given::Nil && g[4].AsNumber() != 0)) { out.Array(1).Int(-1); return; }
        fires_.push_back(Fire{r.instance, ++fireNumber_, at});
        out.Array(1).Int(fireNumber_);
    });
    DefinePlace("RemoveScriptFire", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const int64_t number = Absent(a) ? 0 : a.Int();
        const auto it = std::find_if(fires_.begin(), fires_.end(), [number](const Fire& f) { return f.number == number; });
        if (it != fires_.end()) { PutOut(*it); fires_.erase(it); }
        out.Array(0);
    });

    // "OFF" is how FiveM writes that it is turned off. The stations of this game are called radio_ and something else.
    DefinePlace("SetVehRadioStation", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.size() < 2) throw mp::Error("SetVehRadioStation: a vehicle and a station");
        const abi::NativeHandle car = EntityAt(g[0].AsInt());
        const uint32_t station = g[1].type == Given::Text ? (Lower(g[1].s) == "off" ? 0 : detail::Joaat(g[1].s)) : g[1].type == Given::Nil ? 0 : uint32_t(g[1].AsInt());
        if (!KindOfCar(car).empty()) game_.TuneRadio(car, station);
        out.Array(0);
    });
    for (const char* const kind : {"heli", "plane"})
        DefineFiveM(*kind == 'h' ? "IsPedInAnyHeli" : "IsPedInAnyPlane", [this, kind](Resource&, mp::Reader& a, mp::Writer& out) {
            const Bytes got = Ask(server_side_, "GetVehiclePedIsIn", mp::Writer().Array(1).Int(Absent(a) ? 0 : a.Int()).Take());
            mp::Reader in(got);
            const abi::NativeHandle car = in.Array() != 0 ? EntityAt(in.Int()) : abi::NativeHandle{};
            out.Array(1).Bool(car.IsValid() && KindOfCar(car) == kind);
        });
}

}  // namespace scarlett::script
