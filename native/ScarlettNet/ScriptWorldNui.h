// SPDX-License-Identifier: Apache-2.0
// The pages of the resources and the keys that they listen to, as the scripts see them. Part of ScriptWorld.h.
#pragma once

#include "NativeI18n.h"

namespace scarlett::script {

/// The server can turn the pages off for everybody, and on again, while people play.
inline bool World::PagesAllowed() const {
    const auto it = convars_.find(kPagesConvar);
    return pages_ != nullptr && (it == convars_.end() || it->second != "off");
}

inline void World::OpenPage(Resource& r) {
    const std::string* const written = r.package->Meta("ui_page");
    if (!written || written->empty() || !PagesAllowed()) return;
    std::string page = *written;
    std::replace(page.begin(), page.end(), '\\', '/');
    const std::string own = "nui://" + Lower(r.id) + "/";
    if (Lower(page).compare(0, own.size(), own) == 0) page = page.substr(own.size());
    while (page.compare(0, 2, "./") == 0) page.erase(0, 2);
    if (page.find("://") == std::string::npos) {
        const std::string file = page.substr(0, page.find_first_of("?#"));
        if (!r.package->Find(file)) { Say(r, 2, "ui_page '" + file + "' did not arrive: the page is not opened"); return; }
    }
    r.page = true;
    pages_->OpenPage(r.id, page, r.package);
}

inline void World::ClosePage(Resource& r) {
    if (!r.page) return;
    r.page = false;
    focus_.Forget(r.id);
    pages_->ClosePage(r.id);
    for (auto it = pageCalls_.begin(); it != pageCalls_.end();) it = it->second == r.instance ? pageCalls_.erase(it) : std::next(it);
}

/// Before the threads of the scripts run in this frame.
inline void World::StepPages() {
    if (!pages_) return;
    const auto mode = convars_.find(kPagesConvar);
    const bool window = mode != convars_.end() && mode->second == "window";
    if (window != pagesWindow_) { pagesWindow_ = window; pages_->PagesInWindow(window); }
    const auto rest = convars_.find("scarlett_pages_rest");
    const bool may = rest == convars_.end() || Lower(rest->second) != "off";
    if (may != pagesRest_) { pagesRest_ = may; pages_->PagesMayRest(may); }
    const bool allowed = PagesAllowed();
    if (allowed != pagesWere_) {
        pagesWere_ = allowed;
        game_.Log(0, "scripts", allowed ? "pages on" : "the server turned the pages off");
        for (const auto& r : resources_) if (allowed) OpenPage(*r); else ClosePage(*r);
        if (!allowed) pages_->EndLoading("", false);
    }
    if (pages_->TakeReleased()) {
        const std::vector<std::string> had = focus_.TakeBack(now_);
        held_ = nui::Hold{};
        pages_->HoldInput(held_);  // something asked for between the key and now does not count
        for (const std::string& id : had) game_.Log(1, "script:" + id, "the player took the control back with Shift+Escape");
        // A resource may listen to it to close what it had open.
        for (const std::string& id : had) Emit("scarlett:focusTaken", OneText(id));
    }
    for (const nui::PageCall& c : pages_->TakeCalls()) OnPageCall(c);
    StepKeys();
}

/// How many resources are running, for the loading screen.
inline void World::TellLoading() {
    const std::tuple<bool, int, int> now{open_, int(resources_.size()), int(resources_.size() + waiting_.size())};
    if (!pages_ || now == loadingTold_) return;
    loadingTold_ = now;
    pages_->LoadingState(std::get<0>(now), std::get<1>(now), std::get<2>(now));
}

/// After them: what they asked for is applied once.
inline void World::ApplyFocus() {
    if (!pages_) return;
    nui::Hold now = focus_.Now();
    if (const Resource* const chat = chatOf_ == 0 ? nullptr : Find(chatOf_)) now.over = now.resource == chat->id;
    if (now == held_) return;
    held_ = now;
    pages_->HoldInput(now);
}

inline void World::OnPageCall(const nui::PageCall& c) {
    Resource* r = Find(c.resource);
    if (!r || !r->page) { pages_->AnswerPage(c.number, 404, "", ""); return; }
    const std::string path = c.name.substr(0, c.name.find('?')), first = path.substr(0, path.find('/'));
    mp::Writer w;
    w.Array(6).Text(first).Text(path).Text(c.method).Map(c.headers.size());
    for (const auto& h : c.headers) w.Text(h.first).Text(h.second);
    w.Text(c.body).Int(c.number);
    pageCalls_[c.number] = r->instance;
    if (pageCalls_.size() > kMaxPageCalls) pageCalls_.erase(pageCalls_.begin());  // the page already stopped waiting for it
    Bytes out;
    std::string why;
    const uint32_t instance = r->instance;
    const bool ok = r->vm->Enter(SCARLETT_ENTRY_PAGE, w.Data(), now_, out, why);
    r->next = 0;
    bool known = false;
    if (ok) try { mp::Reader a(out); known = a.Array() != 0 && a.Truth(); } catch (const mp::Error&) {}
    if (!ok) Say(*r, 2, why);
    const auto it = pageCalls_.find(c.number);
    if (known || it == pageCalls_.end() || it->second != instance) return;
    pageCalls_.erase(it);
    if (ok) Say(*r, 1, "the page called '" + path.substr(0, 128) + "', and there is no RegisterNUICallback for it");
    pages_->AnswerPage(c.number, ok ? 404 : 500, "", "");
}

// ---------------------------------------------------------------- keys

inline World::KeyState& World::Watched(int code) {
    const auto it = keys_.find(code);
    if (it != keys_.end()) return it->second;
    KeyState& k = keys_[code];
    k.down = k.before = pages_ && pages_->KeyDown(code);  // it was down before anybody looked: that is not a press
    return k;
}

inline void World::StepKeys() {
    const bool ours = pages_->KeysForGame();
    disabledKeys_.clear();
    disabledControls_.clear();
    for (auto& kv : keys_) {
        kv.second.before = kv.second.down;
        kv.second.down = pages_->KeyDown(kv.first);
        kv.second.ours = ours;
    }
    struct Press { bool raw; uint32_t instance; int64_t id; std::string command; bool down; };
    std::vector<Press> now;  // a script may register others meanwhile
    for (auto& kv : mappings_) {
        Mapping& m = kv.second;
        const KeyState k = m.code > 0 ? Watched(m.code) : KeyState{};
        if (!m.down && ours && k.down && !k.before) { m.down = true; now.push_back({false, m.instance, 0, m.command, true}); }
        else if (m.down && (!k.down || !ours)) { m.down = false; if (m.command[0] == '+') now.push_back({false, m.instance, 0, "-" + m.command.substr(1), false}); }
    }
    for (auto& kv : rawKeys_) {
        RawKey& m = kv.second;
        const KeyState k = Watched(m.code);
        if (!m.down && ours && k.down && !k.before) { m.down = true; now.push_back({true, kv.first.first, kv.first.second, "", true}); }
        else if (m.down && (!k.down || !ours)) { m.down = false; now.push_back({true, kv.first.first, kv.first.second, "", false}); }
    }
    for (const Press& p : now) {
        if (!p.raw) { if (p.command[0] == '+' || p.command[0] == '-') RunCommand(p.command); else Typed(p.command); continue; }
        mp::Writer w;
        w.Array(2).Int(p.id).Bool(p.down);
        if (Resource* r = Find(p.instance)) Enter(*r, SCARLETT_ENTRY_KEY, w.Data());
    }
}

inline void World::ForgetKeys(uint32_t instance) {
    for (auto it = mappings_.begin(); it != mappings_.end();) it = it->second.instance == instance ? mappings_.erase(it) : std::next(it);
    for (auto it = rawKeys_.begin(); it != rawKeys_.end();) it = it->first.first == instance ? rawKeys_.erase(it) : std::next(it);
    if (mappings_.empty() && rawKeys_.empty()) keys_.clear();
    TellKeys();
}

inline void World::TellKeys() {
    std::vector<KeyOffer> now;
    for (const auto& kv : mappings_) now.push_back({kv.first, kv.second.description.empty() ? kv.second.command : kv.second.description, NameOfKey(kv.second.code)});
    std::lock_guard<std::mutex> lock(netMu_);
    keyOffers_ = std::move(now);
}

/// @returns false when that key is not known
inline bool World::Bind(const std::string& id, Mapping& m, const std::string& key) {
    const std::string name = Lower(key);
    const int code = name == "none" || name == "-" ? -1 : name == "default" ? 0 : KeyCode(key);
    if (code == 0 && name != "default") return false;
    choices_.Set(id, code);
    m.code = code == 0 ? m.fallback : code;
    m.down = false;
    TellKeys();
    return true;
}
inline void World::OnKeyChoice(const std::string& both) {
    const size_t cut = both.find('\0');
    const auto it = mappings_.find(both.substr(0, cut));
    if (cut != std::string::npos && cut + 1 < both.size() && it != mappings_.end()) Bind(it->first, it->second, both.substr(cut + 1));
}

/// "/keys" and "/bind", when no resource has a command with that name. The player decides which key does what.
inline bool World::KeyOrders(const std::string& line) {
    if (!pages_) return false;
    const std::vector<std::string> words = Words(line);
    const std::string order = words.empty() ? "" : Lower(words[0]);
    if (order != "keys" && order != "bind") return false;
    const auto show = [this](const Mapping& m) { SayInChat("", NameOfKey(m.code) + ": " + (m.description.empty() ? m.command : m.description) + " (" + m.command + ")"); };
    if (order == "keys" || words.size() < 2) {
        if (mappings_.empty()) { SayInChat("", i18n::Tr("No resource of this server uses keys of its own.", "Ningun recurso de este servidor usa teclas propias.")); return true; }
        size_t shown = 0;
        for (const auto& kv : mappings_) if (++shown <= 12) show(kv.second);
        SayInChat("", i18n::Tr("To change one: /bind command KEY. To remove it: /bind command none", "Para cambiar una: /bind orden TECLA. Para quitarla: /bind orden none"));
        return true;
    }
    const std::string wanted = Lower(words[1]);
    const auto it = std::find_if(mappings_.begin(), mappings_.end(), [&](const auto& kv) { return Lower(kv.second.command) == wanted || Lower(kv.second.command) == "+" + wanted; });
    if (it == mappings_.end()) { SayInChat("", i18n::Tr("There is no key for that command: /keys shows them all.", "Esa orden no tiene tecla: /keys las muestra todas.")); return true; }
    if (words.size() > 2) {
        if (!Bind(it->first, it->second, words[2])) { SayInChat("", i18n::Tr("That key is not known. Examples: F6, K, NUMPAD1, LSHIFT, MOUSE_MIDDLE", "Esa tecla no se conoce. Ejemplos: F6, K, NUMPAD1, LSHIFT, MOUSE_MIDDLE")); return true; }
    }
    show(it->second);
    return true;
}

// ---------------------------------------------------------------- functions

inline void World::DefinePages() {
    Define("SendNuiMessage", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string json = a.Text();
        if (json.size() > kMaxPageMessage) throw mp::Error("a message for the page may have up to " + std::to_string(kMaxPageMessage >> 20) + " MB");
        if (r.page) pages_->SayToPage(r.id, json);
        out.Array(1).Bool(r.page);
    });
    Define("ScarlettAnswerPage", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto it = pageCalls_.find(a.Int());
        out.Array(0);
        if (it == pageCalls_.end() || it->second != r.instance) return;  // answered, or not a call of this resource
        const int status = int((std::max)(int64_t(200), (std::min)(int64_t(599), a.Int())));
        std::string headers;
        for (size_t n = a.Map(); n > 0; --n) {
            std::string name = a.NextIsText() ? a.Text() : (a.Skip(), std::string());
            std::string value;
            if (a.NextIsText()) value = a.Text(); else a.Skip();
            const auto bad = [](char c) { return uint8_t(c) < 32 || uint8_t(c) == 127; };
            if (name.empty() || name.find(':') != std::string::npos || std::any_of(name.begin(), name.end(), bad) || std::any_of(value.begin(), value.end(), bad)) continue;
            headers += name + ": " + value + "\r\n";
        }
        pages_->AnswerPage(it->first, status, headers, a.Text());
        pageCalls_.erase(it);
    });
    Define("SetNuiFocus", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const bool keyboard = a.Truth(), pointer = !a.End() && !a.NextIsNil() && a.Truth();
        out.Array(0);
        // Without a page there would be nothing to see, and nothing to click to leave.
        if (!r.page) { if ((keyboard || pointer) && !r.warnedFocus) { r.warnedFocus = true; Say(r, 1, "SetNuiFocus: this resource has no page open, so the player keeps the control"); } return; }
        if (!focus_.Ask(r.id, keyboard, pointer, now_) && !r.warnedFocus) { r.warnedFocus = true; Say(r, 1, "SetNuiFocus: the player just took the control back, so it is not taken now"); }
    });
    Define("SetNuiFocusKeepInput", [this](Resource& r, mp::Reader& a, mp::Writer& out) { focus_.Keep(r.id, a.Truth()); out.Array(0); });
    Define("IsNuiFocused", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(focus_.Now().Any()); });
    Define("IsNuiFocusKeepingInput", [this](Resource&, mp::Reader&, mp::Writer& out) { const nui::Hold h = focus_.Now(); out.Array(1).Bool(h.Any() && h.keep); });
    Define("SetNuiZindex", [this](Resource& r, mp::Reader& a, mp::Writer& out) { if (r.page) pages_->PageLayer(r.id, int((std::max)(int64_t(-1000), (std::min)(int64_t(1000), a.Int())))); out.Array(0); });
    Define("GetNuiCursorPosition", [this](Resource&, mp::Reader&, mp::Writer& out) { int x = 0, y = 0; if (pages_) pages_->PointerAt(x, y); out.Array(2).Int(x).Int(y); });
    // Only while a page has the pointer: a resource does not move the mouse of Windows on its own.
    for (const char* name : {"SetCursorLocation", "SetCursorPosition"})
        Define(name, [this](Resource&, mp::Reader& a, mp::Writer& out) {
            const double x = a.Number(), y = a.Number();
            const bool can = pages_ && held_.pointer && x >= 0 && x <= 1 && y >= 0 && y <= 1;
            if (can) pages_->MovePointer(x, y);
            out.Array(1).Bool(can);
        });

    Define("ScarlettTellLoadingScreen", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const std::string json = a.Text();
        if (json.size() > kMaxPageMessage) throw mp::Error("a message for the page may have up to " + std::to_string(kMaxPageMessage >> 20) + " MB");
        out.Array(1).Bool(pages_ && pages_->SayToLoading(json));
    });
    Define("ShutdownLoadingScreenNui", [this](Resource&, mp::Reader&, mp::Writer& out) { if (pages_) pages_->EndLoading("", false); out.Array(0); });
    // The one of the game itself, in FiveM. There it also ends the page, unless the manifest says that its resource does it.
    Define("ShutdownLoadingScreen", [this](Resource&, mp::Reader&, mp::Writer& out) { if (pages_) pages_->EndLoading("", true); out.Array(0); });
    Define("VimpIsLoadingScreenShown", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(pages_ && pages_->LoadingShown()); });

    // Pages painted on the objects of the world. Which texture of the game is each screen is not known in this version of it, so nothing
    // is painted; a resource that asks first (IsDuiAvailable) knows it, and the others go on without their screen.
    Define("CreateDui", [this](Resource& r, mp::Reader&, mp::Writer& out) {
        if (!r.warnedDui) { r.warnedDui = true; Say(r, 1, "CreateDui: pages on the objects of the world are not available yet; the resource goes on without them"); }
        out.Array(1).Int(++lastDui_);
    });
    Define("IsDuiAvailable", [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(false); });
    Define("GetDuiHandle", [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Text(""); });
    for (const char* name : {"DestroyDui", "SetDuiUrl", "SendDuiMessage", "SendDuiMouseMove", "SendDuiMouseDown", "SendDuiMouseUp", "SendDuiMouseWheel"})
        Define(name, [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(0); });

    Define("RegisterKeyMapping", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        std::string command = a.Text();
        const std::string description = a.Text(), mapper = Lower(a.Text()), key = a.Text();
        out.Array(0);
        if (command.empty() || command.size() > 64 || std::any_of(command.begin(), command.end(), [](char c) { return uint8_t(c) < 32 || c == '='; })) throw mp::Error("RegisterKeyMapping: the command is empty or too long");
        if (mappings_.size() >= KeyChoices::kMax) throw mp::Error("RegisterKeyMapping: too many keys");
        const std::string id = command;
        if (command.compare(0, 2, "~!") == 0) command.erase(0, 2);  // another key for the same command
        if (command.empty() || command == "+") throw mp::Error("RegisterKeyMapping: the command is empty");
        Mapping m;
        m.command = command;
        for (char c : description.substr(0, 80)) m.description += uint8_t(c) < 32 ? ' ' : c;
        m.instance = r.instance;
        m.fallback = key.empty() ? 0 : KeyCode(key);
        if (m.fallback == 0 && !key.empty()) Say(r, 1, "RegisterKeyMapping: the key '" + mapper + " " + key + "' is not known; the player can choose one with /bind");
        const int chosen = choices_.Get(id);
        m.code = chosen != 0 ? chosen : m.fallback;
        mappings_[id] = m;
        TellKeys();
    });
    Define("ScarlettWatchKey", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const int64_t id = a.Int(), code = a.Int();
        if (code <= 0 || code > 255) throw mp::Error("RegisterRawKeymap: a key of Windows goes from 1 to 255");
        if (rawKeys_.size() >= KeyChoices::kMax) throw mp::Error("RegisterRawKeymap: too many keys");
        rawKeys_[{r.instance, id}] = RawKey{int(code), false};
        out.Array(0);
    });
    struct Look { const char* name; bool down, before, same; };  // same: only now, whatever it was before
    static constexpr Look looks[] = {{"Down", true, false, true}, {"Up", false, false, true}, {"Pressed", true, false, false}, {"Released", false, true, false}};
    for (const bool disabled : {false, true})
        for (const Look& l : looks)
            Define(std::string(disabled ? "IsDisabledRawKey" : "IsRawKey") + l.name, [this, l, disabled](Resource&, mp::Reader& a, mp::Writer& out) {
                const int64_t code = a.Int();
                bool is = false;
                if (code > 0 && code <= 255 && pages_) {
                    const KeyState& k = Watched(int(code));
                    const bool heard = k.ours && (disabled || disabledKeys_.count(int(code)) == 0);
                    is = l.same ? (k.down && heard) == l.down : heard && k.down == l.down && k.before == l.before;
                }
                out.Array(1).Bool(is);
            });
    Define("DisableRawKeyThisFrame", [this](Resource&, mp::Reader& a, mp::Writer& out) { const int64_t code = a.Int(); if (code > 0 && code <= 255) disabledKeys_.insert(int(code)); out.Array(0); });
}

}  // namespace scarlett::script
