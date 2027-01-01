// SPDX-License-Identifier: Apache-2.0
// The pieces of the city itself, for the scripts: hiding them, showing the parts that the game keeps out of sight, and saying which piece is in
// front of the player. The names are the ones of FiveM, and whatever a resource does is undone when it stops. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
inline std::string ModelHex(uint64_t model) { char t[24]; std::snprintf(t, sizeof(t), "0x%016llX", static_cast<unsigned long long>(model)); return t; }
}  // namespace detail

inline constexpr double kPieceMetres = 40, kMostPieceMetres = 200;

/// "/piece": the line that hides what is in front of the player. "/piece <name>": whether the game has a part of the city with that name.
inline bool World::PieceOrders(const std::string& line) {
    const std::vector<std::string> words = Words(line);
    if (words.empty() || Lower(words[0]) != "piece") return false;
    if (words.size() > 1) {
        uint64_t key = 0;
        const bool is = places::detail::Model(words[1], key);
        const places::PartIs now = is ? game_.CityPart(key) : places::PartIs::Unknown;
        SayInChat("", words[1].substr(0, 64) + ": " + (now == places::PartIs::Unknown ? i18n::Tr("the game has no part of the city with that name", "el juego no tiene ninguna parte de la ciudad con ese nombre")
            : now == places::PartIs::Shown ? i18n::Tr("the game has it, and it is in sight", "el juego la tiene, y esta a la vista")
            : i18n::Tr("the game has it, and it is hidden. In a map: show ", "el juego la tiene, y esta oculta. En un mapa: show ") + words[1].substr(0, 64)));
        return true;
    }
    places::Ahead p;
    if (!game_.PieceInFront(kPieceMetres, p)) {
        SayInChat("", i18n::Tr("There is no piece of the city in front of you, up to 40 metres", "No hay ninguna pieza de la ciudad delante de ti, hasta 40 metros"));
        return true;
    }
    char said[200];
    std::snprintf(said, sizeof(said), "hide %s %.2f %.2f %.2f radius 0.5", detail::ModelHex(p.model).c_str(), p.middle.x, p.middle.y, p.middle.z);
    char size[80];
    std::snprintf(size, sizeof(size), "%.1f x %.1f x %.1f m, %.1f m", p.size.x, p.size.y, p.size.z, p.metres);
    SayInChat("", std::string(i18n::Tr("In front of you: ", "Delante de ti: ")) + size + i18n::Tr(". To hide it, in a map: ", ". Para ocultarla, en un mapa: ") + said
        + (p.screens == 0 ? "" : p.screens == 1 ? i18n::Tr(". Its model has a screen: an object with that model can have a page", ". Su modelo tiene pantalla: un objeto con ese modelo puede llevar una p\xC3\xA1gina")
            : i18n::Tr(". Its model has several screens: an object with that model can have pages", ". Su modelo tiene varias pantallas: un objeto con ese modelo puede llevar p\xC3\xA1ginas")));
    game_.Log(0, "piece", std::string(said) + "  # " + size + ", kind " + std::to_string(p.kind) + ", screens " + std::to_string(p.screens));  // from there it can be copied
    return true;
}

inline void World::DefineCity() {
    // (x, y, z, radius, model, _). The pieces with that model that touch the sphere, until the resource gives them back or stops.
    const auto hide = [this](bool on) {
        return [this, on](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            if (g.size() < 5) throw mp::Error("a place, a radius and a model");
            places::Hide h;
            h.at = {float(g[0].AsNumber()), float(g[1].AsNumber()), float(g[2].AsNumber())};
            h.radius = float(std::clamp(g[3].AsNumber(), 0.1, 50.0));
            h.model = ModelMeant(g[4]).key;
            out.Array(0);
            if (h.model == 0 || !(std::fabs(h.at.x) <= places::kFarthest) || !(std::fabs(h.at.y) <= places::kFarthest) || !(std::fabs(h.at.z) <= places::kFarthest)) return;
            if (!on) { city_.Drop(r.instance, "", h); return; }
            const std::string why = city_.Add(r.instance, "", h);
            if (!why.empty()) throw mp::Error(why.c_str());
        };
    };
    DefinePlace("CreateModelHide", hide(true));
    DefinePlace("CreateModelHideExcludingScriptObjects", hide(true));  // the things of the scripts stay in both
    DefinePlace("RemoveModelHide", hide(false));

    const auto part = [](mp::Reader& a) { uint64_t key = 0; if (a.NextIsText()) places::detail::Model(a.Text(), key); else key = uint64_t(a.Int()); return key; };
    const auto want = [this, part](bool show) {
        return [this, part, show](Resource& r, mp::Reader& a, mp::Writer& out) {
            const uint64_t key = part(a);
            out.Array(0);
            if (key == 0) return;
            const std::string why = city_.Want(r.instance, "", key, show);
            if (!why.empty()) throw mp::Error(why.c_str());
        };
    };
    DefinePlace("RequestIpl", want(true));
    DefinePlace("RemoveIpl", want(false));
    DefinePlace("IsIplActive", [this, part](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Bool(game_.CityPart(part(a)) == places::PartIs::Shown); });

    // (metres). What is in the middle of the view: its model as a map writes it, its centre, how big it is, and how far. Nothing if there is nothing.
    Define("ScarlettPieceInFront", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const double metres = !a.NextIsNil() ? a.Number() : kPieceMetres;
        places::Ahead p;
        if (!(metres > 0) || !game_.PieceInFront((std::min)(metres, kMostPieceMetres), p)) { out.Array(1).Nil(); return; }
        out.Array(5).Text(detail::ModelHex(p.model)).Vector(mp::Vec{p.middle.x, p.middle.y, p.middle.z}).Vector(mp::Vec{p.size.x, p.size.y, p.size.z}).Number(p.metres).Int(p.screens);
    });
}

}  // namespace scarlett::script
