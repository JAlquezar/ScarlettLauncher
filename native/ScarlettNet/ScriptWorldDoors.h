// SPDX-License-Identifier: Apache-2.0
// What the resources say about the doors of the buildings, and the ones that the players open. The server writes which ones are shut with a
// key and which ones somebody has open; this game puts them that way and tells the server of the ones that its player opens. The functions of
// FiveM for doors are also here: a door of theirs is the one of this game that is next to that place. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
inline std::string DoorText(uint64_t id) { char out[17]; std::snprintf(out, sizeof(out), "%016llx", static_cast<unsigned long long>(id)); return out; }
constexpr double kDoorReach = 1.5;
}  // namespace detail

inline void World::StepDoors() {
    for (doors::Move m; game_.TakeDoor(m);) {
        if (!open_) continue;
        Message out;
        out.kind = MessageKind::ClientEvent;
        out.name = "scarlett:doorMoved";
        out.data = mp::Writer().Array(6).Int(int64_t(m.door.id)).Number(m.door.x).Number(m.door.y).Number(m.door.z).Number(m.door.ratio).Bool(m.forced).Take();
        Send(out);
    }
    if (now_ < doorsAt_) return;
    doorsAt_ = now_ + 250;
    const std::string mine = kPlayerBag + std::to_string(self_);
    const auto read = [](const Bytes& said, const std::function<void(mp::Reader&)>& use) {
        try { if (mp::Reader a(said); !a.NextIsNil()) use(a); } catch (const mp::Error&) {}
    };
    std::vector<doors::Rule> rules;
    // {{x, y, z, metres, locked}, ...}. What is said of one player counts more, and what a resource of this game says, still more.
    for (const std::string& bag : {std::string(kGlobalBag), mine}) read(BagGet(bag, "scarlett:doorRules"), [&](mp::Reader& a) {
        for (size_t n = a.Array(); n > 0; --n) {
            if (a.Array() != 5) break;
            doors::Rule r;
            r.x = float(a.Number()); r.y = float(a.Number()); r.z = float(a.Number()); r.metres = float(a.Number());
            r.locked = a.Truth();
            rules.push_back(r);
        }
    });
    for (const auto& [hash, d] : doors_) if (d.state >= 0) rules.push_back({float(d.at.x), float(d.at.y), float(d.at.z), float(detail::kDoorReach), d.Locked()});
    int64_t bucket = 0;
    read(BagGet(mine, "scarlett:bucket"), [&](mp::Reader& a) { bucket = a.Int(); });
    std::vector<doors::Shared> open;
    // {door, player, how open in hundredths, whether it was forced, ...}
    read(BagGet(kGlobalBag, "scarlett:openDoors" + (bucket == 0 ? std::string() : ":" + std::to_string(bucket))), [&](mp::Reader& a) {
        for (size_t n = a.Array() / 4; n > 0; --n) {
            doors::Shared s;
            s.id = uint64_t(a.Int());
            s.by = uint32_t(a.Int());
            s.ratio = float(std::clamp<int64_t>(a.Int(), -100, 100)) / 100.0f;
            s.forced = a.Truth();
            open.push_back(s);
        }
    });
    game_.Doors(std::move(rules), std::move(open), self_);
}

inline void World::DefineDoors() {
    using detail::NumberAt;
    const auto hash = [](const std::vector<detail::Given>& g, size_t i) { return i < g.size() ? g[i].type == detail::Given::Text ? detail::Joaat(g[i].s) : uint32_t(g[i].AsInt()) : 0u; };
    const auto nearest = [this](const mp::Vec& at, double metres) {
        std::optional<doors::Door> best;
        for (const doors::Door& d : game_.DoorsNear())
            if (const float m = doors::Apart(d, float(at.x), float(at.y), float(at.z)); m <= metres && (!best || m < doors::Apart(*best, float(at.x), float(at.y), float(at.z)))) best = d;
        return best;
    };
    // The doors around the player, the nearest first: {{id, x, y, z, distance, locked, open}, ...}
    Define("ScarlettGetDoors", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const double metres = std::clamp(NumberAt(g, 0, 10), 0.0, 60.0);
        mp::Vec me{};
        std::vector<std::pair<float, doors::Door>> found;
        if (OwnAt(me)) for (const doors::Door& d : game_.DoorsNear()) if (const float m = doors::Apart(d, float(me.x), float(me.y), float(me.z)); m <= metres) found.emplace_back(m, d);
        std::sort(found.begin(), found.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
        if (found.size() > 32) found.resize(32);
        out.Array(1).Array(found.size());
        for (const auto& [m, d] : found)
            out.Map(7).Text("id").Text(detail::DoorText(d.id)).Text("x").Number(d.x).Text("y").Number(d.y).Text("z").Number(d.z).Text("distance").Number(m).Text("locked").Bool(d.Locked()).Text("open").Bool(d.Open());
    });
    // (number of the door, model, x, y, z). The model is one of the other game.
    DefineFiveM("AddDoorToSystem", [this, hash](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.size() >= 5 && doors_.size() < 512) doors_[hash(g, 0)] = {r.instance, mp::Vec{NumberAt(g, 2), NumberAt(g, 3), NumberAt(g, 4)}, -1};
        out.Array(0);
    });
    DefineFiveM("RemoveDoorFromSystem", [this, hash](Resource&, mp::Reader& a, mp::Writer& out) { doors_.erase(hash(detail::Flatten(a), 0)); doorsAt_ = 0; out.Array(0); });
    DefineFiveM("IsDoorRegisteredWithSystem", [this, hash](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Bool(doors_.count(hash(detail::Flatten(a), 0)) != 0); });
    DefineFiveM("DoorSystemSetDoorState", [this, hash](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (const auto d = doors_.find(hash(g, 0)); d != doors_.end()) { d->second.state = int(std::clamp(NumberAt(g, 1), 0.0, 6.0)); doorsAt_ = 0; }
        out.Array(0);
    });
    DefineFiveM("DoorSystemGetDoorState", [this, hash](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto d = doors_.find(hash(detail::Flatten(a), 0));
        out.Array(1).Int(d == doors_.end() ? -1 : (std::max)(0, d->second.state));
    });
    DefineFiveM("DoorSystemSetOpenRatio", [this, hash, nearest](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (const auto d = doors_.find(hash(g, 0)); d != doors_.end()) if (const auto door = nearest(d->second.at, detail::kDoorReach)) game_.TurnDoor(door->id, float(std::clamp(NumberAt(g, 1), -1.0, 1.0)));
        out.Array(0);
    });
    // (x, y, z, model). Whether there is one, and the number that it is known by from now on.
    DefineFiveM("DoorSystemFindExistingDoor", [this, nearest](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const auto door = g.size() >= 3 ? nearest(mp::Vec{NumberAt(g, 0), NumberAt(g, 1), NumberAt(g, 2)}, detail::kDoorReach) : std::nullopt;
        if (!door) { out.Array(2).Bool(false).Int(0); return; }
        const uint32_t number = uint32_t(door->id);
        if (doors_.size() < 512) doors_.emplace(number, FoundDoor{r.instance, mp::Vec{door->x, door->y, door->z}, -1});
        out.Array(2).Bool(true).Int(int32_t(number));
    });
}

inline void World::ForgetDoors(uint32_t instance) {
    for (auto d = doors_.begin(); d != doors_.end();) d = d->second.owner == instance ? doors_.erase(d) : std::next(d);
}

}  // namespace scarlett::script
