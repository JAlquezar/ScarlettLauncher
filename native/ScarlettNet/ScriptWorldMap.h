// SPDX-License-Identifier: Apache-2.0
// The marks of the map, for the resources of FiveM: their name, their colour, their icon, areas, and the way to one of them. MapMarks.h says
// what this game has for each number of GTA V. The marks that a resource made go away with it. Part of ScriptWorld.h.
#pragma once

#include "MapMarks.h"

namespace scarlett::script {

namespace detail {
inline int64_t FirstNumber(const Bytes& got) {
    mp::Reader a(got);
    return a.Array() != 0 ? a.Int() : 0;
}
/// Three numbers from that one on. @return the one that comes after them, or zero if they are not there
inline size_t PlaceAt(const std::vector<Given>& g, size_t i, mp::Vec& at) {
    if (g.size() < i + 3) return 0;
    at = {NumberAt(g, i), NumberAt(g, i + 1), NumberAt(g, i + 2)};
    return i + 3;
}
}  // namespace detail

/// The one that a resource made. Another resource may change it: it is a number that they can give each other.
inline World::Mark* World::MarkOf(int64_t id) {
    for (auto& r : fivem_) {
        const auto it = r.second.marks.find(id);
        if (it != r.second.marks.end()) return &it->second;
    }
    return nullptr;
}

/// What it has to wear and does not, and the other way round. Each style covers the ones before: from the first that changes, all again.
inline void World::DressMark(Resource& r, int64_t id, Mark& m) {
    std::vector<uint32_t> want;
    if (m.area) { if (m.look.colour >= 0) want.push_back(marks::AreaStyle(m.look)); if (m.look.pulse) want.push_back(marks::kPulse); if (m.look.hidden) want.push_back(marks::kHidden); }
    else want = marks::Worn(m.look);
    size_t same = 0;
    while (same < want.size() && same < m.worn.size() && want[same] == m.worn[same]) ++same;
    const auto style = [&](const char* name, uint32_t which) { Ask(r, name, mp::Writer().Array(2).Int(id).Int(int64_t(which)).Take()); };
    for (size_t i = m.worn.size(); i-- > same;) style("BlipRemoveModifier", m.worn[i]);
    for (size_t i = same; i < want.size(); ++i) style("BlipAddModifier", want[i]);
    m.worn = std::move(want);
    if (m.area) return;
    const uint32_t picture = marks::IconOf(m.look.sprite).hash;
    if (picture != 0 && picture != m.picture) Ask(r, "SetBlipSprite", mp::Writer().Array(3).Int(id).Int(int64_t(picture)).Bool(true).Take());
    m.picture = picture != 0 ? picture : m.picture;
    const uint32_t dot = marks::DotColour(m.look);
    if (dot != m.dot) Ask(r, "BlipOverrideColour", mp::Writer().Array(3).Int(id).Bool(dot != 0).Int(int64_t(dot)).Take());
    m.dot = dot;
}

/// @return its number, or zero
inline int64_t World::KeepMark(Resource& r, int64_t id, Mark m) {
    if (id == 0) return 0;
    Mark& kept = fivem_[r.instance].marks[id] = std::move(m);
    DressMark(r, id, kept);
    return id;
}

inline void World::GoTo(Resource& r, const mp::Vec& at) {
    Ask(r, "SetNewWaypointAtCoord", mp::Writer().Array(3).Number(at.x).Number(at.y).Number(at.z).Take());
}

/// The way goes to one mark at a time, as in GTA V: another one takes its place.
inline void World::RouteTo(Resource& r, int64_t id, bool on) {
    if (!on) {
        if (route_ != id || id == 0) return;
        route_ = 0;
        Ask(r, "SetWaypointOff", mp::Writer().Array(0).Take());
        return;
    }
    const Mark* m = MarkOf(id);
    if (!m) return;
    route_ = id;
    routeAt_ = WhereMark(r, id, *m);
    routeNext_ = now_ + 2000;
    GoTo(r, routeAt_);
}

inline mp::Vec World::WhereMark(Resource& r, int64_t id, const Mark& m) {
    if (!m.follows) return m.at;
    const Bytes got = Ask(r, "GetBlipCoords", mp::Writer().Array(1).Int(id).Take());
    mp::Reader a(got);
    return a.Array() != 0 && a.NextIsVector() ? a.Vector() : m.at;
}

inline void World::DefineMap() {
    static constexpr double kEnd = 20000;  // no place of the map is farther than this
    const auto place = [](const std::vector<detail::Given>& g, mp::Vec& at, size_t& next) {
        next = detail::PlaceAt(g, 0, at);
        return next != 0 && std::isfinite(at.x + at.y + at.z) && std::fabs(at.x) < kEnd && std::fabs(at.y) < kEnd;
    };
    DefineFiveM("AddBlipForCoord", [this, place](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        Mark m;
        size_t next = 0;
        int64_t id = 0;
        if (place(g, m.at, next) && fivem_[r.instance].marks.size() < kMostMarks) {
            id = detail::FirstNumber(Ask(r, "BlipAddForCoords", mp::Writer().Array(2).Int(int64_t(marks::kBase)).Vector(m.at).Take()));
            if (id == 0) id = detail::FirstNumber(Ask(r, "AddBlipForCoord", mp::Writer().Array(1).Vector(m.at).Take()));
        }
        out.Array(1).Int(KeepMark(r, id, std::move(m)));
    });
    DefineFiveM("AddBlipForEntity", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        Mark m;
        m.follows = true;
        int64_t id = 0;
        if (!g.empty() && g[0].AsInt() != 0 && fivem_[r.instance].marks.size() < kMostMarks) {
            id = detail::FirstNumber(Ask(r, "BlipAddForEntity", mp::Writer().Array(2).Int(int64_t(marks::kBase)).Int(g[0].AsInt()).Take()));
            if (id == 0) id = detail::FirstNumber(Ask(r, "AddBlipForEntity", mp::Writer().Array(1).Int(g[0].AsInt()).Take()));
        }
        out.Array(1).Int(KeepMark(r, id, std::move(m)));
    });
    // This game has round areas. One with corners is the circle that takes the same ground.
    for (const char* name : {"AddBlipForRadius", "AddBlipForArea"})
        DefineFiveM(name, [this, place, name](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            Mark m;
            m.area = true;
            m.look.colour = -1;
            size_t next = 0;
            int64_t id = 0;
            if (place(g, m.at, next)) {
                const double first = detail::NumberAt(g, next), other = detail::NumberAt(g, next + 1);
                const double metres = std::strstr(name, "Area") ? std::sqrt(std::fabs(first * other) / 3.14159265) : first;
                if (metres >= 1 && metres <= kEnd && fivem_[r.instance].marks.size() < kMostMarks)
                    id = detail::FirstNumber(Ask(r, "BlipAddForRadius", mp::Writer().Array(4).Int(int64_t(marks::AreaStyle(m.look))).Vector(m.at).Number(metres).Bool(false).Take()));
            }
            out.Array(1).Int(KeepMark(r, id, std::move(m)));
        });
    DefineFiveM("RemoveBlip", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        const int64_t id = g.empty() ? 0 : g[0].AsInt();
        if (id == 0) return;
        RouteTo(r, id, false);
        for (auto& one : fivem_) one.second.marks.erase(id);
        Ask(r, "RemoveBlip", mp::Writer().Array(1).Int(id).Take());
    });
    DefineFiveM("SetBlipCoords", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        mp::Vec at;
        if (g.empty() || detail::PlaceAt(g, 1, at) == 0) return;
        const int64_t id = g[0].AsInt();
        Ask(r, "SetBlipCoords", mp::Writer().Array(2).Int(id).Vector(at).Take());
        if (Mark* m = MarkOf(id)) m->at = at;
    });

    // What a resource says of one of its marks. All of them are shown at once.
    const auto says = [this](const char* name, std::function<void(Mark&, const std::vector<detail::Given>&)> change) {
        DefineFiveM(name, [this, change](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            out.Array(0);
            const int64_t id = g.empty() ? 0 : g[0].AsInt();
            Mark* m = MarkOf(id);
            if (!m) return;
            change(*m, g);
            DressMark(r, id, *m);
        });
    };
    const auto yes = [](const std::vector<detail::Given>& g, size_t i) { return i < g.size() && g[i].type != detail::Given::Nil && detail::NumberAt(g, i) != 0; };
    // A number of GTA V, the name of an icon of this game, or a PNG of the resource.
    DefineFiveM("SetBlipSprite", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        if (g.size() < 2 || !MarkOf(g[0].AsInt())) return;
        const bool text = g[1].type == detail::Given::Text, file = text && IsDrawing(g[1].s);
        const uint64_t drawing = file ? DrawingOf(r, g[1].s, picture::Use::Map) : 0;
        if (file && drawing == 0) return;  // it is said why, and the mark stays as it was
        Mark& m = *MarkOf(g[0].AsInt());
        if (file) { if (m.drawing == 0) m.plain = m.look.sprite; m.drawing = drawing; if (DrawingName(drawing) != 0) DrawMark(m); }
        else { m.drawing = 0; m.look.sprite = text ? int64_t(marks::HashOf(g[1].s.c_str())) : g[1].AsInt(); }
        DressMark(r, g[0].AsInt(), m);
    });
    says("SetBlipColour", [](Mark& m, const auto& g) { if (g.size() > 1) m.look.colour = (std::max)(int64_t(0), g[1].AsInt()); });
    says("SetBlipAlpha", [](Mark& m, const auto& g) { m.look.hidden = detail::NumberAt(g, 1, 255) <= 0; });
    says("SetBlipDisplay", [](Mark& m, const auto& g) { m.look.hidden = detail::NumberAt(g, 1, 2) == 0; });
    says("SetBlipAsShortRange", [yes](Mark& m, const auto& g) { m.look.onlyNear = yes(g, 1); });
    says("SetBlipFlashes", [yes](Mark& m, const auto& g) { m.look.pulse = yes(g, 1); m.until = 0; });
    says("SetBlipFlashTimer", [this](Mark& m, const auto& g) { m.look.pulse = true; m.until = now_ + uint64_t(std::clamp(detail::NumberAt(g, 1), 0.0, 600000.0)); });
    says("PulseBlip", [this](Mark& m, const auto&) { m.look.pulse = true; m.until = now_ + 3000; });
    DefineFiveM("GetBlipSprite", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const Mark* m = g.empty() ? nullptr : MarkOf(g[0].AsInt());
        out.Array(1).Int(m ? (m->area ? 9 : (std::max)(int64_t(1), m->look.sprite)) : 0);
    });
    DefineFiveM("GetBlipColour", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const Mark* m = g.empty() ? nullptr : MarkOf(g[0].AsInt());
        out.Array(1).Int(m ? (std::max)(int64_t(0), m->look.colour) : 0);
    });

    // The name: in the steps of every text, from a label, or the one of a player.
    const auto name = [this](int64_t id, const std::string& text) {
        const std::string t = marks::Label(text);
        if (id != 0 && !t.empty()) game_.NameMark(id, t);
    };
    DefineFiveM("EndTextCommandSetBlipName", [this, name](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        if (!g.empty()) name(g[0].AsInt(), Compose(fivem_[r.instance].writing));
    });
    DefineFiveM("SetBlipNameFromTextFile", [this, name](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        if (g.size() < 2 || g[1].type != detail::Given::Text) return;
        const std::string* label = LabelOf(g[1].s);
        name(g[0].AsInt(), label ? *label : g[1].s);
    });
    DefineFiveM("SetBlipNameToPlayerName", [this, name](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        if (g.size() < 2) return;
        const Bytes got = Ask(r, "GetPlayerName", mp::Writer().Array(1).Int(g[1].AsInt()).Take());
        mp::Reader who(got);
        if (who.Array() != 0 && !Absent(who)) name(g[0].AsInt(), who.Text());
    });

    // The way there.
    DefineFiveM("SetNewWaypoint", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        const mp::Vec at{detail::NumberAt(g, 0), detail::NumberAt(g, 1), 0};
        if (g.size() < 2 || std::fabs(at.x) >= kEnd || std::fabs(at.y) >= kEnd) return;
        route_ = 0;
        GoTo(r, at);
    });
    DefineFiveM("SetBlipRoute", [this, yes](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        if (!g.empty()) RouteTo(r, g[0].AsInt(), yes(g, 1));
    });
    DefineFiveM("ClearAllBlipRoutes", [this](Resource& r, mp::Reader&, mp::Writer& out) { out.Array(0); RouteTo(r, route_, false); });
    DefineFiveM("DoesBlipHaveGpsRoute", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(1).Bool(!g.empty() && route_ != 0 && g[0].AsInt() == route_);
    });
}

/// What the plugin draws goes over the picture, also through a wall. What is an object of the game does not.
///   setr scarlett_markers drawn     all of them drawn, as before
inline bool World::AsObject(Resource& r, int64_t kind, const mp::Vec& at, const mp::Vec& size, uint32_t colour, float alpha) {
    ground::Spec s;
    const double x = std::fabs(size.x), y = std::fabs(size.y);
    if (!ground::ShapeOf(kind, s.shape) || (std::max)(x, y) < 0.1 || (std::max)(x, y) > 10 || std::fabs(x - y) > 0.2 * (std::max)(x, y)) return false;
    const auto set = convars_.find("scarlett_markers");
    s.colour = ground::ColourOf(colour);
    if (s.colour == 0 || (set != convars_.end() && set->second == "drawn")) return false;
    s.owner = r.instance;
    s.at[0] = float(at.x), s.at[1] = float(at.y), s.at[2] = float(at.z);
    s.size[0] = float(x), s.size[1] = float(y), s.size[2] = float(std::clamp(std::fabs(size.z), 0.1, 10.0));
    s.alpha = alpha;
    return game_.GroundMark(s, now_);
}

inline void World::DefinePoints() {
    // ScarlettGameNotice('big', 'You won', 'in 1:23.4', 4.0): with the look of the game. False if it cannot be, and then it is said another way.
    Define("ScarlettGameNotice", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const auto text = [&](size_t i) { return i < g.size() ? detail::TextOf(g[i]) : std::string(); };
        static const std::set<std::string> kKinds = {"band", "big", "tip", "line", "card"};
        if (kKinds.count(text(0)) == 0) throw mp::Error("ScarlettGameNotice: band, big, tip, line or card");
        uint64_t& last = fivem_[r.instance].noticeAt;
        const bool soon = last != 0 && now_ - last < 500;  // they wait for each other on the screen
        if (!soon) last = now_;
        out.Array(1).Bool(!soon && !text(1).empty() && game_.GameNotice(text(0), text(1), text(2), detail::NumberAt(g, 3)));
    });
    // ScarlettPrompt('Knock'), ScarlettPrompt('Open', vector3(x, y, z)) or ScarlettPrompt('Jump', 22): a button of the game itself. False if it cannot be.
    Define("ScarlettPrompt", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const std::string words = g.empty() ? std::string() : detail::TextOf(g[0]);
        mp::Vec at;
        const bool place = detail::PlaceAt(g, 1, at) != 0;
        uint32_t control = 0;  // the one of using things; the ones that stand always have it
        if (!place && g.size() > 1 && g[1].type == detail::Given::Text) control = detail::Joaat(g[1].s);
        else if (!place && g.size() > 1 && g[1].type != detail::Given::Nil) {
            const int64_t n = g[1].AsInt();
            if (n < 0 || n >= int64_t(std::size(kControls)) || (!kControls[n].here && n != 38 && n != 46 && n != 51)) throw mp::Error("ScarlettPrompt: this game does not have that control");
            if (n != 38 && n != 46 && n != 51) control = kControls[n].name;
        }
        auto& mine = fivem_[r.instance].prompts;
        if (mine.size() >= 8) throw mp::Error("ScarlettPrompt: 8 at the same time for each resource");
        const int64_t id = words.empty() ? 0 : game_.MakePrompt(words, control, place ? &at : nullptr, now_);
        out.Array(1);
        if (id == 0) { out.Bool(false); return; }
        mine.insert(id);
        out.Int(id);
    });
    Define("ScarlettPromptPressed", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(1).Bool(!g.empty() && fivem_[r.instance].prompts.count(g[0].AsInt()) != 0 && game_.PromptPressed(g[0].AsInt()));
    });
    Define("ScarlettRemovePrompt", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        if (!g.empty() && fivem_[r.instance].prompts.erase(g[0].AsInt()) != 0) game_.TakePrompt(g[0].AsInt());
    });
    DefineFiveM("CreateCheckpoint", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        mp::Vec at;
        int64_t id = 0;
        auto& mine = fivem_[r.instance].points;
        const int64_t kind = int64_t(detail::NumberAt(g, 0));
        // In GTA V, the fifth of each five is the flag of the end.
        if (detail::PlaceAt(g, 1, at) != 0 && mine.size() < 32) id = game_.MakePoint(at, kind >= 0 && kind < 20 && kind % 5 == 4);
        if (id != 0) mine.insert(id);
        out.Array(1).Int(id);
    });
    DefineFiveM("DeleteCheckpoint", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        out.Array(0);
        if (!g.empty() && fivem_[r.instance].points.erase(g[0].AsInt()) != 0) game_.TakePoint(g[0].AsInt());
    });
}

/// @param tell whoever had it hears that it has it no more
inline void World::EndList(bool tell) {
    if (list_.owner == 0) return;
    if (tell) list_.answers[list_.owner].push_back(0);
    list_.owner = 0;
    game_.CloseList();
}

inline void World::DefineList() {
    // ScarlettGameList({'Water', 'Bread'}, 1, vector3(x, y, z)): without rows it is closed. False if it cannot be, and then the resource shows its own.
    Define("ScarlettGameList", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        std::vector<std::string> asked;
        if (!Absent(a)) for (size_t left = a.Array(); left-- > 0;) { std::string row = a.Text(); if (asked.size() <= lists::kMostRows) asked.push_back(std::move(row)); }
        const auto g = detail::Flatten(a);
        out.Array(1);
        if (asked.empty()) {
            if (list_.owner == r.instance) EndList(false);
            out.Bool(true);
            return;
        }
        const std::vector<std::string> rows = lists::Rows(asked);
        if (rows.empty()) throw mp::Error("ScarlettGameList: from 1 to 12 rows, each one with its words");
        const size_t at = size_t((std::min)((std::max)(detail::NumberAt(g, 0, 1), 1.0), double(rows.size()))) - 1;
        mp::Vec place;
        const bool stands = detail::PlaceAt(g, 1, place) != 0;
        if (list_.owner != r.instance) EndList(true);
        list_.answers.erase(r.instance);
        const bool open = game_.OpenList(rows, at, stands ? &place : nullptr);
        list_.owner = open ? r.instance : 0;
        list_.rows = rows.size();
        list_.at = at;
        out.Bool(open);
    });
    // The row that the player took, from 1. False when the list is gone: the player went back, or another resource opened its own. Nil if nothing happened.
    Define("ScarlettGameListAnswer", [this](Resource& r, mp::Reader&, mp::Writer& out) {
        const auto it = list_.answers.find(r.instance);
        out.Array(1);
        if (it == list_.answers.end() || it->second.empty()) { out.Nil(); return; }
        const int64_t what = it->second.front();
        it->second.erase(it->second.begin());
        if (what == 0) out.Bool(false); else out.Int(what);
    });
}

/// The game draws the list and says its buttons, and whoever opened it moves it.
inline void World::StepList() {
    if (list_.owner == 0 || (pages_ && !pages_->KeysForGame())) return;
    const auto down = [this](uint32_t button) {
        const Bytes got = Ask(server_side_, "IsControlJustPressed", mp::Writer().Array(2).Int(0).Int(int32_t(button)).Take());
        mp::Reader is(got);
        return is.Array() != 0 && is.Truth();
    };
    if (down(lists::kButtons[0])) game_.MoveList(list_.at = (list_.at + list_.rows - 1) % list_.rows);
    else if (down(lists::kButtons[1])) game_.MoveList(list_.at = (list_.at + 1) % list_.rows);
    else if (down(lists::kButtons[2])) { auto& mine = list_.answers[list_.owner]; if (mine.size() < 16) mine.push_back(int64_t(list_.at) + 1); }
    else if (down(lists::kButtons[3])) EndList(true);
}

/// The ones that stop pulsing by themselves, and the way to somebody that moves. When the player arrives, the game takes the way away.
inline void World::StepMap() {
    for (auto& r : fivem_) for (auto& m : r.second.marks)
        if (m.second.until != 0 && now_ >= m.second.until) {
            m.second.until = 0;
            m.second.look.pulse = false;
            DressMark(server_side_, m.first, m.second);
        }
    if (route_ == 0 || now_ < routeNext_) return;
    routeNext_ = now_ + 2000;
    const Mark* m = MarkOf(route_);
    const Bytes got = Ask(server_side_, "IsWaypointActive", mp::Writer().Array(0).Take());
    mp::Reader still(got);
    if (!m || still.Array() == 0 || !still.Truth()) { route_ = 0; return; }
    const mp::Vec at = WhereMark(server_side_, route_, *m);
    const double x = at.x - routeAt_.x, y = at.y - routeAt_.y;
    if (x * x + y * y < 30.0 * 30.0) return;
    routeAt_ = at;
    GoTo(server_side_, at);
}

inline void World::ForgetMarks(uint32_t instance) {
    const auto it = fivem_.find(instance);
    if (it == fivem_.end()) return;
    for (const int64_t p : std::exchange(it->second.points, {})) game_.TakePoint(p);
    for (const int64_t p : std::exchange(it->second.prompts, {})) game_.TakePrompt(p);
    for (const auto& m : std::exchange(it->second.marks, {})) {
        if (m.first == route_) RouteTo(server_side_, route_, false);
        Ask(server_side_, "RemoveBlip", mp::Writer().Array(1).Int(m.first).Take());
    }
}

}  // namespace scarlett::script
