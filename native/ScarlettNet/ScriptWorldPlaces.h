// SPDX-License-Identifier: Apache-2.0
// The maps of objects of the resources: the ones of their files, that need no script, and the ones that a script writes while it runs.
// See PlacedMap.h and MapPlacer.h. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// What the maps ask of the game, with the same functions as the scripts.
struct World::PlaceHands final : places::Hands, places::CityHands {
    World& w;
    explicit PlaceHands(World& world) : w(world) {}

    Bytes Do(const char* name, const mp::Writer& args) { return w.Ask(w.server_side_, name, args.Data()); }
    bool Says(const char* name, uint64_t model) {
        mp::Writer about;
        about.Array(1).Int(int64_t(model));
        const Bytes got = Do(name, about);
        mp::Reader a(got);
        return a.Array() != 0 && a.Truth();
    }
    static mp::Writer About(int64_t entity, size_t more) { mp::Writer a; a.Array(1 + more).Int(entity); return a; }

    bool IsThing(uint64_t model) override { return w.ModelIsHere(model) && !Says("IsModelAVehicle", model) && !Says("IsModelAPed", model); }
    bool Room() override { return room::TheRoom().ForThing(room::For::Script); }
    uint64_t Begin(const places::Object& o) override {
        SpawnOrder order;
        order.kind = SpawnKind::Object;
        order.model = o.model;
        order.x = o.at.x; order.y = o.at.y; order.z = o.at.z;
        return w.game_.Make(order);
    }
    int Made(uint64_t ticket, abi::NativeHandle& out) override {
        const SpawnAnswer a = w.game_.MadeNow(ticket);
        out = a.entity;
        return a.state == SpawnAnswer::Waiting ? 0 : a.state == SpawnAnswer::Made ? 1 : -1;
    }
    /// It stays where the map says: the game puts a new thing by its foot, and lets it fall.
    void Dress(abi::NativeHandle h, const places::Object& o) override {
        const int64_t e = w.HandleOf(h);
        Do("FreezeEntityPosition", About(e, 1).Bool(true));
        Do("SetEntityCoordsNoOffset", About(e, 1).Vector(mp::Vec{o.at.x, o.at.y, o.at.z}));
        Do("SetEntityRotation", About(e, 1).Vector(mp::Vec{o.turn.x, o.turn.y, o.turn.z}));
        if (!o.solid) Do("SetEntityCollision", About(e, 2).Bool(false).Bool(false));
        if (o.chosen) Do("SetEntityLodDist", About(e, 1).Int(int64_t(o.sight)));
        mp::Writer model;
        model.Array(1).Int(int64_t(o.model));
        Do("SetModelAsNoLongerNeeded", model);
    }
    bool There(abi::NativeHandle h) override { return w.game_.Exists(h); }
    void Take(abi::NativeHandle h) override { w.game_.Unmake(SpawnKind::Object, h); }
    void Drop(uint64_t ticket) override { w.game_.DropMade(ticket); }
    void Shine(const places::Light& l) override {
        mp::Writer a;
        a.Array(6).Vector(mp::Vec{l.at.x, l.at.y, l.at.z}).Int(l.red).Int(l.green).Int(l.blue).Number(l.range).Number(l.power);
        Do("DrawLightWithRange", a);
    }
    bool HidePiece(const places::Hide& h, bool hide) override { return w.game_.HidePiece(h, hide); }
    places::PartIs IsPart(uint64_t key) override { return w.game_.CityPart(key); }
    void ShowPart(uint64_t key, bool show) override { w.game_.ShowCityPart(key, show); }
    void NoPart(uint32_t owner, const std::string& name, int line) override {
        Resource* const r = w.Find(owner);
        if (!r) return;
        if (name.empty()) return w.Say(*r, 1, "RequestIpl: this game has no part of the city with that name. It is the only time that it is told");
        const std::string why = name + ": the game has no part of the city with the name of line " + std::to_string(line);
        w.Say(*r, 1, why);
        w.Report(r->id, 1, why);
    }
    void NotHere(uint32_t owner, const std::string& name, const std::vector<int>& lines) override {
        Resource* const r = w.Find(owner);
        if (!r) return;
        std::string all;
        for (const int line : lines) all += (all.empty() ? "" : ", ") + std::to_string(line);
        const std::string why = name + ": the game does not find the object of line " + all + ". Is its name right?";
        w.Say(*r, 1, why);
        w.Report(r->id, 1, why);
    }
};

/// Reads the text of a map and puts it. What was wrong goes in `why`, also when the rest of the map was put.
inline bool World::PutPlaces(Resource& r, const std::string& name, std::string_view text, std::string& why) {
    places::Map map;
    std::vector<places::Wrong> wrong;
    const bool is = places::Read(text, map, wrong);
    for (const places::Wrong& w : wrong) why += (why.empty() ? "" : "\n") + (w.line > 0 ? "line " + std::to_string(w.line) + ": " : std::string()) + w.why;
    if (!is) return false;
    const std::vector<places::Hide> hides = std::move(map.hides);
    const std::vector<places::Part> parts = std::move(map.parts);
    std::string full = placer_.Put(r.instance, name, std::move(map));
    if (full.empty()) full = city_.Put(r.instance, name, hides, parts);
    if (full.empty()) return true;
    why = full;
    return false;
}

/// The maps that its manifest names. The server has already read them and told its owner what is wrong: here it goes to the log of this player.
inline void World::OpenPlaces(Resource& r) {
    for (int64_t i = 0; i < r.package->MetaCount("scarlett_map") && i < int64_t(places::kMostSheets); ++i) {
        const std::string* const path = r.package->Meta("scarlett_map", i);
        const PackageFile* const f = path ? r.package->Find(*path) : nullptr;
        Bytes text;
        if (!f || f->bytes > places::kMostBytes || !store_.ReadCached(f->sha, f->bytes, text)) { Say(r, 1, (path ? *path : "a map") + ": it did not come, or it is too big"); continue; }
        std::string why;
        PutPlaces(r, f->path, std::string_view(reinterpret_cast<const char*>(text.data()), text.size()), why);
        if (!why.empty()) Say(r, 1, f->path + ": " + why);
    }
}

inline void World::StepPlaces() {
    const auto said = convars_.find("scarlett_maps");
    const bool on = !placesOff_ && (said == convars_.end() || Lower(said->second) != "off");
    placer_.Turn(on);
    city_.Turn(on);
    if (now_ >= placesAt_ && (placer_.Now().maps != 0 || city_.Now().hides != 0)) {
        placesAt_ = now_ + places::kLookMs;
        mp::Vec at;
        placesSeen_ = OwnAt(at);
        placesEye_ = {float(at.x), float(at.y), float(at.z)};
    }
    PlaceHands hands(*this);
    placer_.Step(hands, now_, placesSeen_, placesEye_);
    city_.Step(hands, now_, placesSeen_, placesEye_);
}

inline void World::ForgetPlaces(uint32_t instance) {
    placer_.Forget(instance);
    city_.Forget(instance);
}

inline void World::ClearPlaces() {
    PlaceHands hands(*this);
    placer_.Clear(hands);
    city_.Clear(hands);
    placesSeen_ = false;
    placesAt_ = 0;
}

/// "/maps", and "/maps off" for who wants the city as it is or looks for what makes the game slow.
inline bool World::PlaceOrders(const std::string& line) {
    const std::vector<std::string> words = Words(line);
    if (words.empty() || Lower(words[0]) != "maps") return PieceOrders(line);
    const std::string what = words.size() > 1 ? Lower(words[1]) : "";
    if (what == "on" || what == "off") placesOff_ = what == "off";
    const places::Placer::Counts c = placer_.Now();
    const places::CityKeeper::Counts city = city_.Now();
    SayInChat("", std::string(placesOff_ ? i18n::Tr("The maps of this server are off for you. ", "Los mapas de este servidor estan apagados para ti. ") : "")
        + i18n::Tr("Objects near: ", "Objetos cerca: ") + std::to_string(c.there) + i18n::Tr(" of ", " de ") + std::to_string(c.objects)
        + i18n::Tr(". Lights: ", ". Luces: ") + std::to_string(c.shining) + i18n::Tr(" of ", " de ") + std::to_string(c.lights)
        + i18n::Tr(". Pieces of the city hidden: ", ". Piezas de la ciudad ocultas: ") + std::to_string(city.hidden) + i18n::Tr(" of ", " de ") + std::to_string(city.hides)
        + i18n::Tr(". Parts shown: ", ". Partes a la vista: ") + std::to_string(city.shown) + i18n::Tr(" of ", " de ") + std::to_string(city.parts) + ". /maps on, /maps off");
    return true;
}

inline void World::DefinePlaces() {
    // (name, text). The same name again is another map in its place: what is the same in both does not move. true, or false and why; with lines
    // that are wrong, the rest is put and they come after the true.
    Define("ScarlettMapPut", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string name = a.Text();
        if (name.empty() || name.size() > 120) throw mp::Error("a map needs a name of up to 120 letters");
        std::string why;
        const bool ok = PutPlaces(r, name, a.Text(), why);
        out.Array(why.empty() ? 1 : 2).Bool(ok);
        if (!why.empty()) out.Text(why);
    });
    Define("ScarlettMapRemove", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string name = a.Text();
        const bool things = placer_.Remove(r.instance, name), city = !name.empty() && city_.Remove(r.instance, name);
        out.Array(1).Bool(things || city);
    });
    // How many objects are there now and how many there are in all the maps, and the same for the lights.
    Define("ScarlettMapState", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const places::Placer::Counts c = placer_.Now();
        out.Array(4).Int(int64_t(c.there)).Int(int64_t(c.objects)).Int(int64_t(c.shining)).Int(int64_t(c.lights));
    });
}

}  // namespace scarlett::script
