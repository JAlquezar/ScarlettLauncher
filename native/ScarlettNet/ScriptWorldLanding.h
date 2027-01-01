// SPDX-License-Identifier: Apache-2.0
// Where a resource of FiveM puts the player. The places of its configuration are the ones of the map of GTA V: here they can be ten metres
// up, under the ground or in the sea, and whoever makes a character falls. After one of those jumps the player waits still until the ground
// of that place is there, and is put on it. Where there is none, it goes back to where it stood, and is told.
// Only for the resources of that dialect: the ones made for this game know its map. The server turns it off with setr scarlett_landing off.
// Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// A question about the character of this player that is answered with yes or no.
inline bool World::OwnIs(const char* question) {
    const Bytes got = Ask(server_side_, question, mp::Writer().Array(1).Int(HandleOf(game_.LocalPed())).Take());
    mp::Reader a(got);
    return a.Array() != 0 && a.Truth();
}

inline bool World::OwnAt(mp::Vec& at) {
    const Bytes got = Ask(server_side_, "GetEntityCoords", mp::Writer().Array(1).Int(HandleOf(game_.LocalPed())).Take());
    mp::Reader a(got);
    if (a.Array() == 0 || !a.NextIsVector()) return false;
    at = a.Vector();
    return std::isfinite(at.x + at.y + at.z);
}

inline void World::HoldOwn(bool still) {
    landing_.held = still;
    Ask(server_side_, "FreezeEntityPosition", mp::Writer().Array(2).Int(HandleOf(game_.LocalPed())).Bool(still).Take());
}

/// The resource that kept it still is not there any more. While it waits for the ground, it is the landing that lets it go.
inline void World::FreeOwn() {
    if (std::exchange(holder_, -1) >= 0 && !landing_.on && game_.LocalPed().IsValid()) HoldOwn(false);
}

inline void World::StopFilming() {
    if (std::exchange(filming_, -1) >= 0) Ask(server_side_, "RenderScriptCams", mp::Writer().Array(5).Bool(false).Bool(false).Int(0).Bool(true).Bool(true).Take());
}

inline void World::PutOwn(const mp::Vec& at) {
    Ask(server_side_, "SetEntityCoordsNoOffset", mp::Writer().Array(2).Int(HandleOf(game_.LocalPed())).Vector(at).Take());
}

/// The ground under that place, or the first one over it when the place is under the ground.
inline bool World::GroundAt(const mp::Vec& at, double& ground) {
    for (const double up : {1.0, 6.0, 25.0, 80.0, 250.0, 900.0}) {
        const Bytes got = Ask(server_side_, "GetGroundZFor_3dCoord", mp::Writer().Array(4).Number(at.x).Number(at.y).Number(at.z + up).Bool(false).Take());
        mp::Reader a(got);
        if (a.Array() < 2 || !a.Truth()) continue;
        ground = a.Number();
        if (std::isfinite(ground)) return true;
    }
    return false;
}

/// Whether that thing has no ground close under it.
inline bool World::OverNothing(int64_t thing) {
    const Bytes got = Ask(server_side_, "GetEntityCoords", mp::Writer().Array(1).Int(thing).Take());
    mp::Reader a(got);
    if (a.Array() == 0 || !a.NextIsVector()) return false;
    const mp::Vec at = a.Vector();
    const Bytes under = Ask(server_side_, "GetGroundZFor_3dCoord", mp::Writer().Array(4).Number(at.x).Number(at.y).Number(at.z + 1).Bool(false).Take());
    mp::Reader b(under);
    return b.Array() < 2 || !b.Truth() || at.z - b.Number() > 4;
}

inline void World::EndLanding() {
    if (landing_.held) HoldOwn(false);
    landing_ = {};
}

/// Back to the last place where it stood before the resources moved it.
inline void World::GoBack(const char* why) {
    Landing& l = landing_;
    Resource* r = Find(l.owner);
    char text[200];
    std::snprintf(text, sizeof(text), "it put the player at %.1f %.1f %.1f, a place of the map of GTA V: here %s.", l.to.x, l.to.y, l.to.z, why);
    Say(r ? *r : server_side_, 1, std::string(text) + (stood_.known ? " The player is back where it was. Change that place in its configuration" : ""));
    if (!stood_.known) { EndLanding(); return; }
    if (toldBack_.insert(l.owner).second)
        SayInChat("", (r ? r->id : std::string(i18n::TrIn(i18n::LangOf(game_.Language()), "The server", "El servidor")))
            + i18n::TrIn(i18n::LangOf(game_.Language()), " put you at a place of the map of GTA V that has no ground here. You are back where you were. The place is changed in its configuration.",
                " te ha puesto en un sitio del mapa de GTA V que aqu\xC3\xAD no tiene suelo. Has vuelto a donde estabas. El sitio se cambia en su configuraci\xC3\xB3n."));
    PutOwn(stood_.at);
    l.to = stood_.at;
    l.back = true;
    l.step = 0;
}

inline void World::StepLanding() {
    Landing& l = landing_;
    if (!l.on || !game_.LocalPed().IsValid()) return;
    const auto setting = convars_.find(kLandingConvar);
    if ((setting != convars_.end() && Lower(setting->second) == "off") || OwnIs("IsPedInAnyVehicle")) { EndLanding(); return; }
    // A scene, as the one to choose the character: the resource keeps it still, or shows it with its own camera and expects it where it
    // put it. It counts when that ends.
    if (holder_ >= 0) { l.held = false; if (l.step != 2) l.step = 0; l.at = now_; return; }
    if (filming_ >= 0 && l.step != 2) { if (!l.held) HoldOwn(true); l.step = 0; return; }
    if (!(l.ped == game_.LocalPed())) { l.ped = game_.LocalPed(); l.step = 0; }  // another model is another character
    switch (l.step) {
        case 0:
            HoldOwn(true);
            Ask(server_side_, "RequestCollisionAtCoord", mp::Writer().Array(1).Vector(l.to).Take());
            l.at = l.asked = now_;
            l.step = 1;
            return;
        case 1: {
            if (now_ - l.asked < kLandingAskMs) return;
            l.asked = now_;
            double ground = 0;
            const uint64_t waited = now_ - l.at;
            const bool here = OwnIs("HasCollisionLoadedAroundEntity");
            const bool found = (here || waited > kLandingMs) && GroundAt(l.to, ground);
            if (!found) {
                if (waited < (here ? kLandingMs : 2 * kLandingMs)) return;
                if (l.back) EndLanding(); else GoBack("there is no ground");
                return;
            }
            // A character is held by its middle, about a metre over its feet. The studio of characters puts it the same way.
            const double gap = l.to.z - (ground + kFeet);
            if (std::fabs(gap) > kLandingGap) {
                PutOwn(mp::Vec{l.to.x, l.to.y, ground + kFeet});
                if (Resource* r = Find(l.owner); r != nullptr && !l.back) {
                    char text[160];
                    std::snprintf(text, sizeof(text), "it put the player %.0f metres %s the ground, at %.1f %.1f %.1f: it was put on it", std::fabs(gap), gap > 0 ? "over" : "under", l.to.x, l.to.y, l.to.z);
                    Say(*r, 0, text);
                }
                l.moved = true;
            }
            HoldOwn(false);
            l.at = now_;
            l.step = 2;
            return;
        }
        default:
            // The ground may be the one of the bottom of the sea. A place that is in the water on purpose was already at its height.
            if (now_ - l.at < kLandingWetMs) return;
            if (l.moved && !l.back && OwnIs("IsEntityInWater")) GoBack("there is water"); else EndLanding();
    }
}

inline void World::DefineLanding() {
    const auto plain = [this](const char* name, Resource& r, mp::Reader& a, mp::Writer& out) { functions_[size_t(functionIds_.at(name))](r, a, out); };
    // What moved: from where it was to where the resource wants it.
    const auto jumped = [this](Resource& r, const mp::Vec& from, bool known, const mp::Vec& to) {
        const auto apart = [](const mp::Vec& p, const mp::Vec& q, double metres) { return (p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z) > metres * metres; };
        if (landing_.on ? !apart(landing_.to, to, 1) : !known || !apart(from, to, kLandingJump)) return;
        const bool held = landing_.held;
        landing_ = {};
        landing_.on = true;
        landing_.held = held;
        landing_.to = to;
        landing_.at = now_;
        landing_.owner = r.instance;
        landing_.ped = game_.LocalPed();
    };
    const auto before = [this](mp::Vec& from) {
        const bool known = OwnAt(from);
        if (known && !landing_.on && holder_ < 0 && !OwnIs("IsEntityInAir") && !OwnIs("IsEntityInWater")) stood_ = Stood{from, true};
        return known;
    };
    const auto own = [this](const std::vector<detail::Given>& g) { return !g.empty() && g[0].type == detail::Given::Int && g[0].i != 0 && EntityAt(g[0].i) == game_.LocalPed(); };
    const auto yes = [](const std::vector<detail::Given>& g, size_t i) { return i < g.size() && (g[i].type == detail::Given::Bool || g[i].type == detail::Given::Int) && g[i].i != 0; };
    for (const char* name : {"SetEntityCoords", "SetEntityCoordsNoOffset"})
        DefineFiveM(name, [=](Resource& r, mp::Reader& a, mp::Writer& out) {
            mp::Reader copy = a;
            const auto g = detail::Flatten(copy);
            if (g.size() < 4 || !own(g)) { plain(name, r, a, out); return; }
            mp::Vec from;
            const bool known = before(from);
            plain(name, r, a, out);
            jumped(r, from, known, mp::Vec{g[1].AsNumber(), g[2].AsNumber(), g[3].AsNumber()});
        });
    DefineFiveM("NetworkResurrectLocalPlayer", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        mp::Reader copy = a;
        const auto g = detail::Flatten(copy);
        mp::Vec from;
        const bool known = before(from);
        plain("NetworkResurrectLocalPlayer", r, a, out);
        if (g.size() >= 3) jumped(r, from, known, mp::Vec{g[0].AsNumber(), g[1].AsNumber(), g[2].AsNumber()});
    });
    DefineFiveM("FreezeEntityPosition", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        mp::Reader copy = a;
        const auto g = detail::Flatten(copy);
        const bool still = yes(g, 1);
        if (own(g)) {
            holder_ = still ? int64_t(r.instance) : -1;
            if (!still && landing_.on && landing_.held) { out.Array(0); return; }  // it is let go when there is ground
        } else if (!still && filming_ >= 0 && !g.empty() && g[0].type == detail::Given::Int && g[0].i != 0 && OverNothing(g[0].i)) {
            // Somebody who poses for the camera of a scene in a flat of GTA V: without its floor they would fall out of the picture.
            Ask(r, "FreezeEntityPosition", mp::Writer().Array(2).Int(g[0].i).Bool(true).Take());
            out.Array(0);
            return;
        }
        plain("FreezeEntityPosition", r, a, out);
    });
    DefineFiveM("RenderScriptCams", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        mp::Reader copy = a;
        filming_ = yes(detail::Flatten(copy), 0) ? int64_t(r.instance) : -1;
        plain("RenderScriptCams", r, a, out);
    });
}

}  // namespace scarlett::script
