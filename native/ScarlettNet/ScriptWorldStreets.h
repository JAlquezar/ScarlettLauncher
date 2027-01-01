// SPDX-License-Identifier: Apache-2.0
// The streets for the scripts: the nearest point of one, which way its traffic goes, what it is called, and a good place on it to put a
// car. Also the places with less traffic or fewer people that a script of the player says. See StreetMap.h. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {

inline constexpr double kStreetMetres = 300, kMostStreetMetres = 1000;
inline constexpr size_t kMostStreets = 64, kSpotsTried = 48;
inline constexpr double kSpotLeast = 55, kSpotMost = 115, kSpotRoom = 6.5;

/// A place at the beginning of what the script gives, or from the one of that number.
inline mp::Vec PlaceIn(const std::vector<Given>& g, size_t from = 0) {
    if (g.size() < from + 3) throw mp::Error("a place was expected: x, y and z");
    const mp::Vec at{g[from].AsNumber(), g[from + 1].AsNumber(), g[from + 2].AsNumber()};
    if (!(std::fabs(at.x) <= 1e5) || !(std::fabs(at.y) <= 1e5) || !(std::fabs(at.z) <= 1e5)) throw mp::Error("that place is not of this map");
    return at;
}
inline double OneOr(const std::vector<Given>& g, size_t i, double otherwise) { return i < g.size() && g[i].type != Given::Nil ? g[i].AsNumber() : otherwise; }

}  // namespace detail

/// The point number n of a street, from the nearest, which is the 1. As in FiveM, where many scripts begin at zero.
inline bool World::StreetAt(const mp::Vec& at, double number, streets::Point& out) {
    const size_t n = size_t(std::clamp(number, 1.0, double(detail::kMostStreets)));
    const auto all = game_.StreetsNear(at, detail::kStreetMetres, n);
    if (all.size() < n) return false;
    out = all[n - 1];
    return true;
}

inline void World::DefineStreets() {
    using detail::PlaceIn;
    using detail::OneOr;
    const auto there = [](const streets::Point& p) { return mp::Vec{p.x, p.y, p.z}; };
    const auto away = [this](const streets::Point& p, const mp::Vec& from) { return game_.StreetWay(p.id, float(p.x - from.x), float(p.y - from.y)); };

    DefinePlace("GetClosestVehicleNode", [this, there](Resource&, mp::Reader& a, mp::Writer& out) {
        streets::Point p;
        const bool found = StreetAt(PlaceIn(detail::Flatten(a)), 1, p);
        out.Array(2).Bool(found).Vector(there(p));
    });
    DefinePlace("GetNthClosestVehicleNode", [this, there](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        streets::Point p;
        const bool found = StreetAt(PlaceIn(g), OneOr(g, 3, 1), p);
        out.Array(2).Bool(found).Vector(there(p));
    });
    DefinePlace("GetClosestVehicleNodeWithHeading", [this, there, away](Resource&, mp::Reader& a, mp::Writer& out) {
        const mp::Vec at = PlaceIn(detail::Flatten(a));
        streets::Point p;
        const bool found = StreetAt(at, 1, p);
        out.Array(3).Bool(found).Vector(there(p)).Number(found ? away(p, at).heading : 0);
    });
    DefinePlace("GetNthClosestVehicleNodeWithHeading", [this, there, away](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec at = PlaceIn(g);
        streets::Point p;
        const bool found = StreetAt(at, OneOr(g, 3, 1), p);
        const streets::Way way = found ? away(p, at) : streets::Way{};
        out.Array(4).Bool(found).Vector(there(p)).Number(way.heading).Int(way.lanes);
    });
    // The way is the one that goes towards the second place.
    DefinePlace("GetNthClosestVehicleNodeFavourDirection", [this, there](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec at = PlaceIn(g), to = PlaceIn(g, 3);
        streets::Point p;
        const bool found = StreetAt(at, OneOr(g, 6, 1), p);
        out.Array(3).Bool(found).Vector(there(p)).Number(found ? game_.StreetWay(p.id, float(to.x - p.x), float(to.y - p.y)).heading : 0);
    });
    DefinePlace("GetNthClosestVehicleNodeId", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        streets::Point p;
        out.Array(1).Int(StreetAt(PlaceIn(g), OneOr(g, 3, 1), p) ? int64_t(p.id) : 0);
    });
    DefinePlace("GetVehicleNodePosition", [this, there](Resource&, mp::Reader& a, mp::Writer& out) {
        streets::Point p;
        game_.StreetPoint(uint32_t(Absent(a) ? 0xFFFFFFFF : a.Int()), p);
        out.Array(1).Vector(there(p));
    });
    DefinePlace("GetRandomVehicleNode", [this, there](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const auto all = game_.StreetsNear(PlaceIn(g), std::clamp(OneOr(g, 3, 100), 1.0, detail::kMostStreetMetres), 4096);
        const streets::Point p = all.empty() ? streets::Point{} : all[size_t(random_()) % all.size()];
        out.Array(3).Bool(!all.empty()).Vector(there(p)).Int(all.empty() ? 0 : int64_t(p.id));
    });
    DefineFiveM("GetStreetNameFromHashKey", [this](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Text(Absent(a) ? std::string() : game_.GameWords(uint32_t(a.Int()))); });
    // (x, y, z). The street and the one that crosses it there, as the game of this player writes them. Nothing for the one that there is not.
    Define("ScarlettGetStreet", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const mp::Vec at = PlaceIn(detail::Flatten(a));
        std::string names[2];
        const Bytes got = Ask(server_side_, "GetStreetNameAtCoord", mp::Writer().Array(3).Number(at.x).Number(at.y).Number(at.z).Take());
        mp::Reader labels(got);
        const size_t count = labels.Array();
        for (size_t i = 0; i < 2 && i < count; ++i) names[i] = game_.GameWords(uint32_t(labels.Int()));
        out.Array(2);
        for (const std::string& n : names) { if (n.empty()) out.Nil(); else out.Text(n); }
    });

    // (x, y, cell, across, down). One letter for each cell of a grid, by rows from its corner of the south west: '1' a street for cars goes through
    // it, '0' its square of 512 metres has none, '.' its square does but not that cell, '?' its square does and is not loaded here. Which ones are
    // '0' is the same for every player. Nothing when this game does not say it.
    Define("ScarlettGetStreetGrid", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const double x = OneOr(g, 0, 0), y = OneOr(g, 1, 0), cell = OneOr(g, 2, 0), across = OneOr(g, 3, 0), down = OneOr(g, 4, 0);
        if (!(cell >= 16) || !(across >= 1) || !(down >= 1) || !(across * down <= 16384) || !(std::fabs(x) <= 1e5) || !(std::fabs(y) <= 1e5)) throw mp::Error("ScarlettGetStreetGrid: x, y, the metres of a cell, from 16 on, and how many there are across and down, up to 16384 in all");
        const std::string cells = game_.StreetGrid(x, y, cell, uint32_t(across), uint32_t(down));
        out.Array(1);
        if (cells.empty()) out.Nil(); else out.Text(cells);
    });

    // (x, y, z, least, most). A free place on a street at that distance, better if this player does not see it: where, which way the traffic
    // goes there, and whether it is out of sight. Nothing when there is none.
    DefinePlace("ScarlettFindStreetSpot", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec at = PlaceIn(g);
        const double least = (std::max)(OneOr(g, 3, detail::kSpotLeast), 0.0), most = std::clamp(OneOr(g, 4, (std::max)(detail::kSpotMost, least + 60)), 1.0, detail::kMostStreetMetres);
        if (!(least < most)) throw mp::Error("the nearest distance has to be less than the farthest one");
        auto all = game_.StreetsNear(at, most, 4096);
        all.erase(std::remove_if(all.begin(), all.end(), [&](const streets::Point& p) { return p.metres < least; }), all.end());
        const auto yes = [this](const char* name, const mp::Writer& args) { const Bytes got = Ask(server_side_, name, args.Data()); mp::Reader r(got); return r.Array() != 0 && r.Truth(); };
        streets::Point seen;
        bool any = false;
        const auto say = [&](const streets::Point& p, bool hidden) { out.Array(3).Vector(mp::Vec{p.x, p.y, p.z}).Number(game_.StreetWay(p.id, float(at.x - p.x), float(at.y - p.y)).heading).Bool(hidden); };
        for (size_t tried = 0; !all.empty() && tried < detail::kSpotsTried; ++tried) {
            const size_t i = size_t(random_()) % all.size();
            const streets::Point p = all[i];
            all[i] = all.back();
            all.pop_back();
            if (!game_.StreetWay(p.id, 0, 1).known) continue;
            if (yes("IsPositionOccupied", mp::Writer().Array(9).Vector(mp::Vec{p.x, p.y, p.z}).Number(detail::kSpotRoom).Bool(false).Bool(true).Bool(true).Bool(false).Bool(false).Int(0).Bool(false))) continue;
            if (!yes("IsSphereVisible", mp::Writer().Array(2).Vector(mp::Vec{p.x, p.y, p.z + 1}).Number(detail::kSpotRoom))) { say(p, true); return; }
            if (!any) { seen = p; any = true; }
        }
        if (any) say(seen, false); else out.Array(1).Nil();
    });

    // ---- Places with less traffic or fewer people, until the script takes them back or stops. The server has its own for everybody.
    const auto add = [this](Resource& r, const streets::Area& area, mp::Writer& out) {
        const size_t mine = size_t(std::count_if(ownAreas_.begin(), ownAreas_.end(), [&](const auto& o) { return o.second.first == r.instance; }));
        if (mine >= 64 || !(area.metres > 0)) { out.Array(1).Int(-1); return; }
        ownAreas_[++lastArea_] = {r.instance, area};
        populationAt_ = 0;
        out.Array(1).Int(lastArea_);
    };
    const auto amount = [](const std::vector<detail::Given>& g, size_t i) { return float(std::clamp(OneOr(g, i, 1), 0.0, 1.5)); };
    DefinePlace("AddPopMultiplierSphere", [add, amount](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec at = PlaceIn(g);
        add(r, {float(at.x), float(at.y), float(at.z), float(std::clamp(OneOr(g, 3, 0), 0.0, 5000.0)), amount(g, 5), amount(g, 4)}, out);
    });
    // Between two corners: here it is the ball that holds them.
    DefinePlace("AddPopMultiplierArea", [add, amount](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec one = PlaceIn(g), two = PlaceIn(g, 3);
        const double x = (two.x - one.x) / 2, y = (two.y - one.y) / 2, z = (two.z - one.z) / 2;
        add(r, {float(one.x + x), float(one.y + y), float(one.z + z), float((std::min)(std::sqrt(x * x + y * y + z * z), 5000.0)), amount(g, 7), amount(g, 6)}, out);
    });
    const auto mine = [this](Resource& r, mp::Reader& a) { const auto it = ownAreas_.find(Absent(a) ? 0 : a.Int()); return it != ownAreas_.end() && it->second.first == r.instance ? it : ownAreas_.end(); };
    for (const char* name : {"RemovePopMultiplierSphere", "RemovePopMultiplierArea"}) DefinePlace(name, [this, mine](Resource& r, mp::Reader& a, mp::Writer& out) {
        if (const auto it = mine(r, a); it != ownAreas_.end()) { ownAreas_.erase(it); populationAt_ = 0; }
        out.Array(0);
    });
    for (const char* name : {"DoesPopMultiplierSphereExist", "DoesPopMultiplierAreaExist"}) DefinePlace(name, [this, mine](Resource& r, mp::Reader& a, mp::Writer& out) { out.Array(1).Bool(mine(r, a) != ownAreas_.end()); });
}

inline void World::ForgetAreas(uint32_t instance) {
    for (auto it = ownAreas_.begin(); it != ownAreas_.end();) it = it->second.first == instance ? ownAreas_.erase(it) : std::next(it);
    populationAt_ = 0;
}

}  // namespace scarlett::script
