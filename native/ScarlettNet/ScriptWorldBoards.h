// SPDX-License-Identifier: Apache-2.0
// The pages that a resource puts on the objects of the world, with the names that FiveM gives them (DUI). See NuiBoards.h for how they are
// drawn and ObjectScreen.h for how an object gets its screen. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// Why no object can have a page now, or nothing if it can.
inline std::string World::BoardsOff() {
    if (!PagesAllowed()) return "the pages are off";
    if (!game_.ScreensWanted()) return "the player has the screens off";
    const auto said = convars_.find("scarlett_screens");
    return said != convars_.end() && Lower(said->second) == "off" ? "this server has the screens off" : std::string();
}

/// A page of the resource, without what goes before its file, or an address of outside. Empty, and why, if it is none of them.
inline std::string World::BoardPage(Resource& r, std::string page, std::string& why) {
    const std::string low = Lower(page), id = Lower(r.id);
    bool own = low.find(':') == std::string::npos;
    for (const std::string& before : {"nui://" + id + "/", "https://cfx-nui-" + id + "/", "http://cfx-nui-" + id + "/"})
        if (!own && low.compare(0, before.size(), before) == 0) { page.erase(0, before.size()); own = true; }
    if (!own) {
        if (page.size() <= 2048 && low.compare(0, 8, "https://") == 0 && low.compare(0, 16, "https://cfx-nui-") != 0) return page;
        if (low.compare(0, 17, "http://localhost:") == 0 || low.compare(0, 17, "http://127.0.0.1:") == 0) return page;
        why = "a page on an object is a file of the resource or an https address";
        return {};
    }
    std::replace(page.begin(), page.end(), '\\', '/');
    while (page.compare(0, 2, "./") == 0 || (!page.empty() && page[0] == '/')) page.erase(0, page[0] == '/' ? 1 : 2);
    const std::string file = page.substr(0, page.find_first_of("?#"));
    if (!file.empty() && r.package->Find(file)) return page;
    why = "'" + file.substr(0, 200) + "' is not in the files of its fxmanifest.lua";
    return {};
}

inline World::Dui* World::DuiOf(Resource& r, int64_t number) {
    const auto it = duis_.find(number);
    return it != duis_.end() && it->second.instance == r.instance ? &it->second : nullptr;
}

/// Opens its page in the place that it has.
inline void World::OpenDui(Resource& r, Dui& d) {
    std::string why;
    const std::string page = BoardPage(r, d.address, why);
    if (page.empty() || d.slot < 0) return;
    std::tie(d.textureWide, d.textureHigh) = pages_->OpenBoard(d.slot, r.id, page, r.package, d.wide, d.high);
    d.open = true;
    d.shown = false;
    d.copies = 0;
    d.askAt = 0;
    d.asks = 0;
    for (const std::string& json : std::exchange(d.early, {})) pages_->SayToBoard(d.slot, json);
}
inline void World::CloseDui(Dui& d) {
    if (d.open) pages_->CloseBoard(d.slot);
    d.open = d.shown = false;
}

/// A place for its page: a free one, or that of a page that is on nothing. Better one whose measures no object keeps from before.
inline bool World::SeatDui(Dui& d, int wanted) {
    if (d.slot >= 0) return true;
    int best = -1, mark = 0;
    Dui* out = nullptr;
    for (int slot = 0; slot < kBoards; ++slot) {
        Dui* there = nullptr;
        for (auto& kv : duis_) if (kv.second.slot == slot) there = &kv.second;
        if (there && !there->on.empty()) continue;
        const bool kept = std::any_of(screens_.begin(), screens_.end(), [&](const auto& kv) { return kv.second.slot == slot; });
        const int good = slot == wanted ? 9 : (there ? 1 : 3) - (kept ? 1 : 0) + 1;
        if (good > mark) { mark = good; best = slot; out = there; }
    }
    if (best < 0) return false;
    if (out) { CloseDui(*out); out->slot = -1; }
    d.slot = best;
    return true;
}

/// Puts a page on one of the screens of an object. Why not, or nothing.
inline std::string World::PutDui(Resource& r, Dui& d, int64_t object, int which) {
    std::string why = BoardsOff();
    if (!why.empty()) return why;
    if (which < 0 || which >= kBoardsOfOne) return "an object has up to " + std::to_string(kBoardsOfOne) + " screens, from 0";
    const abi::NativeHandle h = EntityAt(object);
    if (!h.IsValid() || !game_.Exists(h)) return "that object does not exist";
    if (BoardPage(r, d.address, why).empty()) return why;
    why = game_.NoScreen(h, which);
    if (!why.empty()) return why;
    for (const auto& kv : duis_)
        if (&kv.second != &d && std::any_of(kv.second.on.begin(), kv.second.on.end(), [&](const Dui::On& o) { return o.object == object && o.which == which; })) return "that screen already has another page: ScarlettDuiOffObject takes it off";
    const auto had = screens_.find({object, which});
    if (had == screens_.end() && screens_.size() >= kMostScreens) return "there are already " + std::to_string(kMostScreens) + " objects with a screen: delete one";
    if (!SeatDui(d, had == screens_.end() ? -1 : had->second.slot)) return "there are already " + std::to_string(kBoards) + " pages on objects. DestroyDui takes one away";
    if (!d.open) OpenDui(r, d);
    if (had != screens_.end() && (had->second.slot != d.slot || had->second.wide != d.textureWide || had->second.high != d.textureHigh))
        return "that object keeps the screen of the page that it had before: delete it and make it again";
    why = game_.ScreenOn(h, which, d.textureWide, d.textureHigh);
    if (!why.empty()) return why;
    screens_[{object, which}] = {d.slot, d.textureWide, d.textureHigh};
    if (std::none_of(d.on.begin(), d.on.end(), [&](const Dui::On& o) { return o.object == object && o.which == which; })) d.on.push_back({object, which});
    d.askAt = now_ + kAskAgainMs;
    d.asks = 0;
    boardsAt_ = 0;
    return {};
}

inline void World::DefineBoards() {
    Define("CreateDui", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        Dui d;
        d.instance = r.instance;
        d.address = a.Text();
        const double wide = a.Number(), high = a.Number();
        if (!(wide >= 16 && wide <= 4096 && high >= 16 && high <= 4096)) throw mp::Error("CreateDui: each side goes from 16 to 4096");
        d.wide = int(wide);
        d.high = int(high);
        out.Array(1);
        std::string why;
        if (size_t(std::count_if(duis_.begin(), duis_.end(), [&](const auto& kv) { return kv.second.instance == r.instance; })) >= kMostDuis) why = "there are already " + std::to_string(kMostDuis) + " of this resource";
        else if (BoardPage(r, d.address, why); why.empty()) why = BoardsOff();
        if (!why.empty() && !r.warnedDui) { r.warnedDui = true; Say(r, 1, "CreateDui: " + why); }
        if (size_t(std::count_if(duis_.begin(), duis_.end(), [&](const auto& kv) { return kv.second.instance == r.instance; })) >= kMostDuis) { out.Int(0); return; }
        duis_[++lastDui_] = std::move(d);
        out.Int(lastDui_);
    });
    Define("DestroyDui", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const int64_t number = a.Int();
        out.Array(0);
        if (Dui* const d = DuiOf(r, number)) { CloseDui(*d); duis_.erase(number); }
    });
    // It takes its messages from the beginning, and its page waits for its object: there is nothing else to wait for.
    Define("IsDuiAvailable", [this](Resource& r, mp::Reader& a, mp::Writer& out) { out.Array(1).Bool(DuiOf(r, a.Int()) != nullptr); });
    Define("GetDuiHandle", [this](Resource& r, mp::Reader& a, mp::Writer& out) { const int64_t n = a.Int(); out.Array(1).Text(DuiOf(r, n) ? "scarlett-dui-" + std::to_string(n) : std::string()); });
    Define("SetDuiUrl", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        Dui* const d = DuiOf(r, a.Int());
        std::string address = a.Text(), why;
        out.Array(0);
        if (!d) return;
        if (BoardPage(r, address, why).empty()) { Say(r, 1, "SetDuiUrl: " + why); return; }
        d->address = std::move(address);
        if (d->open) OpenDui(r, *d);
    });
    Define("SendDuiMessage", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        Dui* const d = DuiOf(r, a.Int());
        std::string json = a.Text();
        if (json.size() > kMaxPageMessage) throw mp::Error("a message for the page may have up to " + std::to_string(kMaxPageMessage >> 20) + " MB");
        out.Array(0);
        if (!d) return;
        if (d->open) { pages_->SayToBoard(d->slot, json); return; }
        if (d->early.size() >= kMostEarly) d->early.erase(d->early.begin());
        size_t all = json.size();
        for (const std::string& s : d->early) all += s.size();
        if (all <= kMaxPageMessage) d->early.push_back(std::move(json));
    });
    // The mouse of these pages is not the one of the player.
    Define("SendDuiMouseMove", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        Dui* const d = DuiOf(r, a.Int());
        const double x = a.Number(), y = a.Number();
        out.Array(0);
        if (!d || !std::isfinite(x) || !std::isfinite(y)) return;
        d->x = (std::max)(0.0, (std::min)(double(d->wide - 1), x));
        d->y = (std::max)(0.0, (std::min)(double(d->high - 1), y));
        if (d->open) pages_->TouchBoard(d->slot, WM_MOUSEMOVE, d->buttons, 0, d->x, d->y);
    });
    for (const bool down : {true, false})
        Define(down ? "SendDuiMouseDown" : "SendDuiMouseUp", [this, down](Resource& r, mp::Reader& a, mp::Writer& out) {
            Dui* const d = DuiOf(r, a.Int());
            const std::string button = a.NextIsText() ? Lower(a.Text()) : "left";
            out.Array(0);
            if (!d) return;
            const bool right = button == "right", middle = button == "middle";
            const uint32_t bit = right ? MK_RBUTTON : middle ? MK_MBUTTON : MK_LBUTTON;
            d->buttons = down ? d->buttons | bit : d->buttons & ~bit;
            const uint32_t message = right ? (down ? WM_RBUTTONDOWN : WM_RBUTTONUP) : middle ? (down ? WM_MBUTTONDOWN : WM_MBUTTONUP) : down ? WM_LBUTTONDOWN : WM_LBUTTONUP;
            if (!d->open) return;
            pages_->TouchBoard(d->slot, WM_MOUSEMOVE, down ? d->buttons & ~bit : d->buttons | bit, 0, d->x, d->y);  // another page may have had the mouse
            pages_->TouchBoard(d->slot, message, d->buttons, 0, d->x, d->y);
        });
    Define("SendDuiMouseWheel", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        Dui* const d = DuiOf(r, a.Int());
        const double down = a.Number(), across = a.End() || a.NextIsNil() ? 0.0 : a.Number();
        out.Array(0);
        if (!d || !d->open) return;
        const auto step = [](double v) { return uint32_t(int32_t((std::max)(-1200.0, (std::min)(1200.0, std::isfinite(v) ? v : 0.0)))); };
        if (step(down) != 0) pages_->TouchBoard(d->slot, WM_MOUSEWHEEL, d->buttons, step(down), d->x, d->y);
        if (step(across) != 0) pages_->TouchBoard(d->slot, WM_MOUSEHWHEEL, d->buttons, step(across), d->x, d->y);
    });
    // (dui, object, which). true, or false and why. The same page can be on several.
    for (const char* name : {"ScarlettDuiOnObject", "SetVimpDuiOnEntity"})
        Define(name, [this](Resource& r, mp::Reader& a, mp::Writer& out) {
            Dui* const d = DuiOf(r, a.Int());
            const int64_t object = a.Int(), which = a.End() || a.NextIsNil() ? 0 : a.Int();
            const std::string why = d ? PutDui(r, *d, object, which >= 0 && which < 100 ? int(which) : 100) : "there is no page with that number";
            if (why.empty()) out.Array(1).Bool(true); else out.Array(2).Bool(false).Text(why);
        });
    // (dui, object). Without an object, of all. The object keeps its screen, black.
    Define("ScarlettDuiOffObject", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        Dui* const d = DuiOf(r, a.Int());
        const int64_t object = a.End() || a.NextIsNil() ? 0 : a.Int();
        size_t gone = 0;
        if (d) {
            gone = d->on.size();
            d->on.erase(std::remove_if(d->on.begin(), d->on.end(), [&](const Dui::On& o) { return object == 0 || o.object == object; }), d->on.end());
            gone -= d->on.size();
            boardsAt_ = 0;
        }
        out.Array(1).Bool(gone != 0);
    });
    // (dui): { on, near, loaded, drawn }. How many objects have it, whether somebody is near, and how many times the game has drawn it.
    Define("ScarlettDuiState", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const Dui* const d = DuiOf(r, a.Int());
        out.Array(1);
        if (!d) { out.Nil(); return; }
        const PageLink::BoardNow now = d->open ? pages_->Board(d->slot) : PageLink::BoardNow{};
        out.Map(4).Text("on").Int(int64_t(d->on.size())).Text("near").Bool(d->shown).Text("loaded").Bool(now.loaded).Text("drawn").Int(now.copies);
    });
}

/// How far the nearest of its objects is, or below zero. The ones that are not there any more go.
inline double World::NearestOf(Dui& d, const mp::Vec& me) {
    double best = -1;
    for (auto it = d.on.begin(); it != d.on.end();) {
        const abi::NativeHandle h = EntityAt(it->object);
        if (!h.IsValid() || !game_.Exists(h)) { it = d.on.erase(it); continue; }
        const Bytes got = Ask(server_side_, "GetEntityCoords", mp::Writer().Array(1).Int(it->object).Take());
        mp::Reader a(got);
        if (a.Array() != 0 && a.NextIsVector()) {
            const mp::Vec at = a.Vector();
            const double away = std::sqrt((at.x - me.x) * (at.x - me.x) + (at.y - me.y) * (at.y - me.y) + (at.z - me.z) * (at.z - me.z));
            if (std::isfinite(away) && (best < 0 || away < best)) best = away;
        }
        ++it;
    }
    return best;
}

inline void World::StepBoards() {
    if (!pages_ || now_ < boardsAt_ || (duis_.empty() && screens_.empty())) return;
    boardsAt_ = now_ + 250;
    for (auto it = screens_.begin(); it != screens_.end();) {
        const abi::NativeHandle h = EntityAt(it->first.first);
        it = h.IsValid() && game_.Exists(h) ? std::next(it) : screens_.erase(it);
    }
    const bool allowed = PagesAllowed(), off = !BoardsOff().empty();
    mp::Vec me;
    const Bytes got = Ask(server_side_, "GetEntityCoords", mp::Writer().Array(1).Int(HandleOf(game_.LocalPed())).Take());
    mp::Reader a(got);
    const bool here = a.Array() != 0 && a.NextIsVector();
    if (here) me = a.Vector();
    for (auto& kv : duis_) {
        Dui& d = kv.second;
        if (d.slot < 0) continue;
        Resource* const r = Find(d.instance);
        if (!allowed || !r) { CloseDui(d); continue; }
        if (!d.open) { if (d.on.empty()) continue; OpenDui(*r, d); }
        const double away = NearestOf(d, me);
        const bool show = here && !off && away >= 0 && away < (d.shown ? kBoardFar + 20 : kBoardFar);
        if (show != d.shown) { d.shown = show; d.askAt = now_ + kAskAgainMs; pages_->ShowBoard(d.slot, show); }
        if (!show) continue;
        const PageLink::BoardNow now = pages_->Board(d.slot);
        if (!now.loaded) { d.askAt = now_ + kAskAgainMs; continue; }
        if (now.copies != d.copies) { d.copies = now.copies; d.asks = 0; d.drawn = true; d.askAt = now_ + kAskAgainMs; continue; }
        if (now_ < d.askAt || d.asks > kMostAsks) continue;
        // Nobody draws on it: the player looks elsewhere, or the game made the object again and it lost its screen.
        if (++d.asks > kMostAsks) {
            if (!d.drawn && !d.told) { d.told = true; const std::string why = "the game does not draw on the screen of its object: " + now.state; Say(*r, 1, "ScarlettDuiOnObject: " + why); Report(r->id, 1, why); }
            continue;
        }
        d.askAt = now_ + kAskAgainMs;
        for (const Dui::On& o : d.on) game_.ScreenOn(EntityAt(o.object), o.which, d.textureWide, d.textureHigh);
    }
}

inline void World::ForgetBoards(uint32_t instance) {
    for (auto it = duis_.begin(); it != duis_.end();) {
        if (it->second.instance != instance) { ++it; continue; }
        CloseDui(it->second);
        it = duis_.erase(it);
    }
}

inline bool World::HasBoard(uint32_t instance) const { return std::any_of(duis_.begin(), duis_.end(), [&](const auto& kv) { return kv.second.instance == instance && kv.second.open; }); }

/// "/screens", "/screens off", "/screens on". It stays for the next day.
inline bool World::BoardOrders(const std::string& line) {
    const std::vector<std::string> words = Words(line);
    if (!pages_ || words.empty() || Lower(words[0]) != "screens") return false;
    const std::string what = words.size() > 1 ? Lower(words[1]) : std::string();
    if (what == "on" || what == "off") { game_.KeepScreens(what == "on"); boardsAt_ = 0; }
    std::string who;
    for (const auto& kv : duis_) {
        const Dui& d = kv.second;
        const Resource* const r = Find(d.instance);
        if (!r || d.on.empty()) continue;
        const PageLink::BoardNow now = d.open ? pages_->Board(d.slot) : PageLink::BoardNow{};
        who += (who.empty() ? "" : ", ") + r->id + " (" + std::to_string(d.on.size()) + (d.on.size() == 1 ? i18n::Tr(" object", " objeto") : i18n::Tr(" objects", " objetos")) + ", "
            + (!d.shown ? i18n::Tr("far", "lejos") : !now.loaded ? i18n::Tr("loading", "cargando") : now.copies == 0 ? i18n::Tr("the game does not draw it", "el juego no la dibuja") : i18n::Tr("drawn", "se dibuja")) + ")";
        if (d.open) game_.Log(0, "screens", r->id + ": " + now.state);
    }
    const auto said = convars_.find("scarlett_screens");
    SayInChat("", (game_.ScreensWanted() ? i18n::Tr("The objects can have pages", "Los objetos pueden tener p\xC3\xA1ginas") : i18n::Tr("No object has a page", "Ning\xC3\xBAn objeto tiene p\xC3\xA1gina"))
        + std::string(said != convars_.end() && Lower(said->second) == "off" ? i18n::Tr(", and this server has them off", ", y este servidor las tiene apagadas") : "")
        + ". " + (who.empty() ? i18n::Tr("There is none here", "Aqu\xC3\xAD no hay ninguna") : i18n::Tr("Here: ", "Aqu\xC3\xAD: ") + who) + ". /screens on|off");
    return true;
}

}  // namespace scarlett::script
