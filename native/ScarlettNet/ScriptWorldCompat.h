// SPDX-License-Identifier: Apache-2.0
// Functions of FiveM and VI-MP that are not one of the game: what is around, things made by a script, the clothes of the player, what is
// drawn, the voice by channels and Discord. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// Whether the next argument was left out. A nil is read too.
inline bool Absent(mp::Reader& a) {
    if (a.End()) return true;
    if (!a.NextIsNil()) return false;
    a.Skip();
    return true;
}

// ---------------------------------------------------------------- what is around

inline void World::DefineAround() {
    Define("ScarlettDialect", [](Resource& r, mp::Reader&, mp::Writer& out) { out.Array(1).Text(r.dialect == Dialect::Gta6 ? "gta6" : "fivem"); });
    Define("ScarlettWatchConvars", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        if (a.Truth()) convarWatchers_.insert(r.instance); else convarWatchers_.erase(r.instance);
        out.Array(0);
    });
    // One flat list: number, type and place of each one. 11 is a player, 6 somebody else, 0 a vehicle.
    Define("ScarlettEntitiesNow", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const std::vector<Seen> seen = game_.Around(false);
        out.Array(1).Array(seen.size() * 5);
        for (const Seen& s : seen) out.Int(HandleOf(s.entity)).Int(s.type).Number(s.x).Number(s.y).Number(s.z);
    });
    Define("ScarlettObjectsNow", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const std::vector<Seen> seen = game_.Around(true);
        out.Array(1).Array(seen.size());
        for (const Seen& s : seen) out.Int(HandleOf(s.entity));
    });
    Define("IsPauseMenuActive", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(game_.MenuOpen()); });
    Define("GetPlayerLanguage", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const std::string l = game_.Language();
        out.Array(1);
        if (l.empty()) out.Nil(); else out.Text(l);
    });
    Define("GetCurrentServerEndpoint", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1); if (server_.empty()) out.Nil(); else out.Text(server_); });
    Define("GetGameBuildNumber", [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Int(1021); });
    Define("GetModelKey", [](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Int(int64_t(ModelAt(a))); });
    // Left and right stick, from -1 to 1. Nothing without a pad, or while something else has the keys.
    Define("GetGamepadAxes", [this](Resource&, mp::Reader&, mp::Writer& out) {
        double axes[4]{};
        if (!pages_ || !pages_->KeysForGame() || !game_.Sticks(axes)) { out.Array(0); return; }
        out.Array(4);
        for (const double v : axes) out.Number(v);
    });
    Define("NetworkIsInSpectatorMode", [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(false); });
    Define("NetworkIsPlayerConnected", [this](Resource&, mp::Reader& a, mp::Writer& out) { uint32_t n = 0; out.Array(1).Bool(PlayerAt(a, n)); });
    // The name that FiveM gives to one that this game writes in another way.
    const auto it = functionIds_.find("GetGroundZFor_3dCoord");
    if (it != functionIds_.end()) { const size_t same = size_t(it->second); Define("GetGroundZFor3dCoord", [this, same](Resource& r, mp::Reader& a, mp::Writer& out) { functions_[same](r, a, out); }); }
}

// ---------------------------------------------------------------- what a script makes

/// A model of this game: its number of 64 bits, that number written, or its name.
inline uint64_t World::ModelAt(mp::Reader& a) {
    const uint64_t m = PlayerModelOf(a.NextIsText() ? abi::ModelFromText(a.Text()) : uint64_t(a.Int()));
    if (m <= UINT32_MAX || m >= UINT64_MAX - UINT32_MAX) throw mp::Error(kNotAModel);
    return m;
}

inline void World::DefineMade() {
    Define("ScarlettModelName", [this](Resource&, mp::Reader& a, mp::Writer& out) { LearnModel(a.Text()); out.Array(0); });
    // (kind, model, x, y, z, heading, shared). The heading comes in the units of the resource, but the one of a vehicle is always in degrees.
    Define("ScarlettMake", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        SpawnOrder o;
        o.kind = SpawnKind(a.Int());
        const Bytes said = a.Raw();
        mp::Reader model(said);
        if (r.dialect == Dialect::FiveM) {
            const detail::Given g = detail::Flatten(model).at(0);
            const Model m = ModelMeant(g);
            o.model = m.key;
            if (!m.here && o.kind == SpawnKind::Ped) {
                o.model = abi::kPeopleOfTheStreet[(g.type == detail::Given::Text ? detail::Joaat(g.s) : uint32_t(g.AsInt())) % std::size(abi::kPeopleOfTheStreet)];
                TellModel(r, g, "a person of the street takes its place");
            } else if (!m.here) { TellModel(r, g, "it is not made"); out.Array(1).Int(0); return; }
        } else o.model = ModelAt(model);
        o.x = float(a.Number()); o.y = float(a.Number()); o.z = float(a.Number());
        const double heading = a.Number();
        o.heading = float(r.dialect == Dialect::Gta6 && o.kind != SpawnKind::Vehicle ? heading : heading * 3.14159265358979323846 / 180.0);
        o.shared = a.Truth();
        if (o.kind > SpawnKind::Object || !std::isfinite(o.x + o.y + o.z + o.heading)) throw mp::Error("the place must be made of numbers");
        const size_t most = o.kind == SpawnKind::Object ? kMadeObjects : o.kind == SpawnKind::Ped ? kMadePeds : kMadeVehicles;
        size_t mine = 0;
        for (auto it = made_.begin(); it != made_.end();) {
            if (it->state == Made::There && !game_.Exists(it->entity)) { it = made_.erase(it); continue; }
            mine += it->instance == r.instance && it->kind == o.kind;
            ++it;
        }
        if (mine >= most) {
            const std::string why = "a resource has up to " + std::to_string(most) + " of these at once";
            if (r.dialect != Dialect::FiveM) throw mp::Error(why);
            // As in FiveM when there is no room: the script goes on without it.
            if (r.idle.insert("made " + std::to_string(int(o.kind))).second) Say(r, 1, why + ": the rest are not made");
            out.Array(1).Int(0);
            return;
        }
        const uint64_t ticket = game_.Make(o);
        if (ticket != 0) made_.push_back(Made{ticket, r.instance, o.kind, Made::Asked, {}, o.shared, o.model, {}});
        out.Array(1).Int(int64_t(ticket));
    });
    // nil while it is on its way, then its number, or zero and why.
    Define("ScarlettMade", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const uint64_t ticket = uint64_t(a.Int());
        const auto it = std::find_if(made_.begin(), made_.end(), [&](const Made& m) { return m.ticket == ticket && m.instance == r.instance && m.state == Made::Asked; });
        if (it == made_.end()) { out.Array(2).Int(0).Text("too many at once"); return; }
        const SpawnAnswer got = game_.MadeNow(ticket);
        if (got.state == SpawnAnswer::Waiting) { out.Array(1).Nil(); return; }
        if (got.state == SpawnAnswer::Failed) { made_.erase(it); out.Array(2).Int(0).Text(got.why); return; }
        it->state = Made::There;
        it->entity = got.entity;
        out.Array(1).Int(HandleOf(got.entity));
    });
    // A weapon for the player of this computer, or for somebody that a script made.
    Define("GiveWeaponToPed", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const abi::NativeHandle h = EntityAt(a.Int());
        const uint32_t weapon = a.NextIsText() ? weapons::Named(a.Text()) : weapons::Real(uint32_t(a.Int()));
        const int64_t rounds = Absent(a) ? 120 : a.Int();
        Absent(a) || (a.Skip(), true);  // whether it is hidden: here it is not
        const bool inHand = !Absent(a) && a.Truth();
        const bool ours = h.IsValid() && (h == game_.LocalPed() || std::any_of(made_.begin(), made_.end(), [&](const Made& m) { return m.entity == h && m.kind == SpawnKind::Ped; }));
        const bool ok = ours && weapon != 0 && game_.Arm(h, weapon, int32_t((std::max)(int64_t(0), (std::min)(rounds, int64_t(9999)))), inHand);
        out.Array(ok ? 1 : 2).Bool(ok);
        if (!ok) out.Text(ours ? "refused" : "not allowed");
    });
}

/// What the resource made goes with it, except the vehicle where the player sits.
inline void World::ForgetMade(uint32_t instance) {
    for (auto it = made_.begin(); it != made_.end();) {
        if (it->instance != instance) { ++it; continue; }
        if (it->state == Made::Asked) game_.DropMade(it->ticket); else game_.Unmake(it->kind, it->entity);
        it = made_.erase(it);
    }
}

// ---------------------------------------------------------------- the body and the clothes of the player

inline void World::DefineLooks() {
    Define("SetPlayerModel", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        uint32_t n = 0;
        const bool me = PlayerAt(a, n) && n == self_;
        const Bytes said = a.Raw();
        mp::Reader text(said);
        uint64_t model = 0;
        if (r.dialect == Dialect::FiveM) {
            const detail::Given g = detail::Flatten(text).at(0);
            const Model m = ModelMeant(g);
            if (!m.here) { TellModel(r, g, "the player keeps the body that they have"); out.Array(1).Bool(false); return; }
            model = m.key;
        } else model = ModelAt(text);
        // The one that they already have is not made again: that would take the player out of their body for nothing.
        const Bytes got = Ask(r, "GetEntityModel", mp::Writer().Array(1).Int(HandleOf(game_.LocalPed())).Take());
        mp::Reader now(got);
        const bool same = me && now.Array() != 0 && ModelMeant(detail::Flatten(now).at(0)).key == model;
        out.Array(1).Bool(same || (me && game_.ChangeModel(model)));
    });
    Define("GetPlayerModelChangeState", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Int(game_.ModelState()); });
    // Piece and style. The place of the body where each one goes is not something that this client can read.
    for (const char* name : {"GetPlayerOutfit", "GetPlayerOutfitNow"}) Define(name, [this](Resource&, mp::Reader&, mp::Writer& out) {
        const std::vector<uint64_t> worn = game_.Worn();
        out.Array(1).Array(worn.size());
        for (const uint64_t k : worn) out.Map(2).Text("hash").Int(int64_t(uint32_t(k))).Text("variant").Int(int64_t(k >> 32));
    });
    const auto item = [](mp::Reader& a) -> uint32_t { return a.NextIsText() ? uint32_t(std::strtoull(a.Text().c_str(), nullptr, 0)) : uint32_t(a.Int()); };
    const auto dressed = [this](mp::Writer& out, const std::vector<uint64_t>& keys, bool whole) {
        const char* why = keys.empty() ? "invalid" : now_ < dressAt_ ? "busy" : nullptr;
        if (!why && !game_.Wear(keys, whole)) why = "refused";
        if (!why) { dressAt_ = now_ + (whole ? 1000 : 250); wornAt_ = 0; }
        out.Array(why ? 2 : 1).Bool(!why);
        if (why) out.Text(why);
        return why == nullptr;
    };
    Define("SetPlayerOutfit", [this, dressed, item](Resource&, mp::Reader& a, mp::Writer& out) {
        std::vector<uint64_t> keys;
        if (!a.NextIsList()) throw mp::Error("argument 1 must be a list of clothes");
        for (size_t n = a.Array(); n > 0; --n) keys.push_back(item(a));
        if (keys.size() > 64) throw mp::Error("up to 64 clothes");
        if (!Absent(a) && a.NextIsList()) { const size_t n = a.Array(); for (size_t i = 0; i < n; ++i) { const uint64_t style = Absent(a) ? 0 : item(a); if (i < keys.size()) keys[i] |= style << 32; } }
        keys.erase(std::remove_if(keys.begin(), keys.end(), [](uint64_t k) { return uint32_t(k) == 0; }), keys.end());
        if (dressed(out, keys, true)) clothesAsked_.clear();  // the last one that says what is worn
    });
    for (const char* name : {"SetPlayerOutfitPiece", "SetPlayerOutfitItem"})
        Define(name, [this, dressed, item](Resource&, mp::Reader& a, mp::Writer& out) {
            const uint32_t hash = item(a);
            const uint64_t style = Absent(a) ? 0 : item(a);
            if (hash == 0) throw mp::Error("argument 1 must be the number of a piece");
            if (Absent(a) || !a.Truth()) { dressed(out, {style << 32 | hash}, false); return; }
            std::vector<uint64_t> rest = game_.Worn();
            const size_t before = rest.size();
            rest.erase(std::remove_if(rest.begin(), rest.end(), [&](uint64_t k) { return uint32_t(k) == hash; }), rest.end());
            if (rest.size() + 1 != before) { out.Array(2).Bool(false).Text("not worn"); return; }
            dressed(out, rest, true);
        });
}

// ---------------------------------------------------------------- what is drawn

inline void World::DefineDrawing() {
    const auto number = [](mp::Reader& a, double from, double to) { const double v = a.Number(); if (!(v >= from && v <= to)) throw mp::Error("a number is out of the screen"); return float(v); };
    const auto text = [](mp::Reader& a) { std::string t = a.Text(); if (t.size() > kMaxShapeText || t.find('\0') != std::string::npos) throw mp::Error("a text has up to 256 bytes"); return t; };
    const auto font = [](mp::Reader& a) { if (a.Text() != "plain") throw mp::Error("the only font is \"plain\""); };
    const auto add = [this](Shape&& s) {
        if (drawing_.size() >= kMaxShapes) throw mp::Error("up to 256 things are drawn in a frame");
        drawing_.push_back(std::move(s));
    };
    Define("DrawVimpText", [=](Resource&, mp::Reader& a, mp::Writer& out) {
        Shape s;
        s.kind = Shape::Text;
        s.text = text(a);
        s.x = number(a, -8192, 8192); s.y = number(a, -8192, 8192); s.h = number(a, 6, 200);
        font(a);
        s.colour = uint32_t(a.Int()) & 0xFFFFFF;
        s.alpha = Absent(a) ? 1.0f : number(a, 0, 1);
        s.align = Absent(a) ? 0 : int(a.Int());
        if (s.align < 0 || s.align > 2) throw mp::Error("the alignment is 0, 1 or 2");
        if (!s.text.empty()) add(std::move(s));
        out.Array(0);
    });
    Define("MeasureVimpText", [=](Resource&, mp::Reader& a, mp::Writer& out) { const std::string t = text(a); const float size = number(a, 6, 200); font(a); out.Array(1).Number(TextWidth(t, size)); });
    for (const auto& kind : {std::pair<const char*, Shape::Kind>{"DrawVimpRect", Shape::Box}, {"DrawVimpPlate", Shape::Slanted}})
        Define(kind.first, [=](Resource&, mp::Reader& a, mp::Writer& out) {
            Shape s;
            s.kind = kind.second;
            s.x = number(a, -8192, 8192); s.y = number(a, -8192, 8192); s.w = number(a, 0, 8192); s.h = number(a, 0, 8192);
            s.colour = uint32_t(a.Int()) & 0xFFFFFF;
            s.alpha = Absent(a) ? 1.0f : number(a, 0, 1);
            if (s.w > 0 && s.h > 0) add(std::move(s));
            out.Array(0);
        });
}

/// A picture of ours in the screen of an object of the game. For now, only a card to test it: one screen, for one resource.
inline void World::DefineScreen() {
    Define("ScarlettScreenCard", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const int64_t width = a.Int(), height = a.Int();
        const std::string line = Absent(a) ? std::string() : a.Text();
        if (width < 0 || width > 65535 || height < 0 || height > 65535 || line.size() > 64) throw mp::Error("the measures go in pixels, and the line has up to 64 bytes");
        const std::string why = screenOf_ != 0 && screenOf_ != r.instance ? "another resource has the screen" : game_.ScreenCard(uint32_t(width), uint32_t(height), line);
        if (why.empty()) screenOf_ = r.instance;
        out.Array(why.empty() ? 1 : 2).Bool(why.empty());
        if (!why.empty()) out.Text(why);
    });
    // Before the texture is given back to the game.
    Define("ScarlettScreenOff", [this](Resource& r, mp::Reader&, mp::Writer& out) { if (screenOf_ == r.instance) { screenOf_ = 0; game_.ScreenOff(); } out.Array(0); });
    Define("ScarlettScreenState", [this](Resource&, mp::Reader&, mp::Writer& out) {
        std::string text;
        const bool there = game_.ScreenState(text);
        out.Array(2).Bool(there).Text(text);
    });
    Define("ScarlettCarried", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        std::string how;
        const abi::NativeHandle h = game_.Carried(ModelAt(a), how);
        out.Array(2).Int(h.IsValid() ? HandleOf(h) : 0).Text(how);
    });
}

/// At the end of a frame. An empty list is said once.
inline void World::ShowDrawing() {
    ShowNotices();
    ShowFade();
    StepWeather();
    StepMap();
    StepList();
    game_.EndGround(now_);
    StepCars();
    StepPopulation();
    StepPolice();
    StepShops();
    StepDoors();
    StepPlaced();
    StepTies();
    StepClothes();
    StepArms();
    StepTasks();
    StepSeat();
    StepSight();
    if (drawing_.empty() && !drew_) return;
    drew_ = !drawing_.empty();
    game_.Draw(std::exchange(drawing_, {}));
}

// ---------------------------------------------------------------- Discord

inline void World::DefineDiscord() {
    // Each resource writes its own, and only the last one that said something is seen.
    // Cut where a letter begins, not in the middle of one.
    const auto keep = [](std::string s, size_t most) {
        if (s.size() <= most) return s;
        while (most > 0 && (s[most] & 0xC0) == 0x80) --most;
        return s.substr(0, most);
    };
    const auto edit = [this](Resource& r, const std::function<void(Presence&)>& change) {
        change(presence_[r.instance]);
        if (presence_[r.instance].Shown()) presenceOf_ = r.instance;
        ShowPresence();
    };
    Define("SetDiscordAppId", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string id = a.NextIsText() ? a.Text() : std::to_string(a.Int());
        if (id.size() > 24 || id.find_first_not_of("0123456789") != std::string::npos) throw mp::Error("the application of Discord is a number, written as a text");
        edit(r, [&](Presence& p) { p.app = id; });
        out.Array(0);
    });
    Define("SetRichPresence", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string text = Absent(a) ? std::string() : keep(a.Text(), 128), state = Absent(a) ? std::string() : keep(a.Text(), 128);
        edit(r, [&](Presence& p) { p.text = text; p.state = state; });
        out.Array(0);
    });
    static constexpr std::pair<const char*, std::string Presence::*> kFields[] = {{"SetDiscordRichPresenceAsset", &Presence::large}, {"SetDiscordRichPresenceAssetText", &Presence::largeText},
        {"SetDiscordRichPresenceAssetSmall", &Presence::little}, {"SetDiscordRichPresenceAssetSmallText", &Presence::littleText}};
    for (const auto& f : kFields)
        Define(f.first, [=](Resource& r, mp::Reader& a, mp::Writer& out) {
            const std::string value = Absent(a) ? std::string() : keep(a.Text(), 128);
            edit(r, [&](Presence& p) { p.*f.second = value; });
            out.Array(0);
        });
    Define("SetDiscordRichPresenceAction", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        const int64_t i = a.Int();
        const std::string label = keep(a.Text(), 32), url = a.Text();
        if (i < 0 || i > 1) throw mp::Error("there are two buttons: 0 and 1");
        if (!url.empty() && (url.compare(0, 8, "https://") != 0 || url.size() > 512)) throw mp::Error("the address of a button begins with https://");
        edit(r, [&](Presence& p) { p.buttons[i].label = label; p.buttons[i].url = url; });
        out.Array(0);
    });
}

inline void World::ShowPresence() {
    auto it = presence_.find(presenceOf_);
    if (it == presence_.end() || !it->second.Shown())
        it = std::find_if(presence_.begin(), presence_.end(), [](const auto& kv) { return kv.second.Shown(); });
    if (it != presence_.end()) presenceOf_ = it->first;
    game_.ShowPresence(it == presence_.end() ? Presence{} : it->second);
}

/// What a resource that stops had here.
inline void World::ForgetCompat(uint32_t instance) {
    convarWatchers_.erase(instance);
    ForgetMade(instance);
    ForgetFires(instance);
    ForgetSight(instance);
    ForgetAreas(instance);
    ForgetFiveM(instance);
    if (screenOf_ == instance) { screenOf_ = 0; game_.ScreenOff(); }
    ForgetPhone(instance);
    if (presence_.erase(instance) != 0) ShowPresence();
    if (lines_.owner == instance) { lines_ = {}; linesChanged_ = true; game_.VoiceGate(true); }
}

inline void World::DefineCompat() {
    DefineAround();
    DefineMade();
    DefineLooks();
    DefineDrawing();
    DefineScreen();
    DefinePhone();
    DefineMoney();
    DefineDiscord();
    DefineVoice();
    DefineFiveMGame();
}

}  // namespace scarlett::script
