// SPDX-License-Identifier: Apache-2.0
// The phone of the game for the scripts: icons of their own in it, and the ones of the game that the server does not want.
// These functions begin with Scarlett because they are new and may still change. A resource uses scarlett-phone, which stays the same.
#pragma once

namespace scarlett::script {

inline std::string World::PhoneIcon(mp::Reader& a) {
    std::string id = a.Text();
    if (id.empty() || id.size() > 64) throw mp::Error("the id of an application has from 1 to 64 bytes");
    return id;
}

inline void World::DefinePhone() {
    // (id, name, event, drawing, dot). The drawing is one of the game or a PNG of the resource. Again with the same id changes it. When the player touches it, the event comes with the id.
    Define("ScarlettPhoneAdd", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        PhonePart::Mine m;
        m.id = PhoneIcon(a);
        m.icon.name = a.Text();
        m.event = a.Text();
        if (!Absent(a)) {
            mp::Reader look = a;
            const std::string file = look.NextIsText() ? look.Text() : std::string();
            if (IsDrawing(file)) { m.drawing = DrawingOf(r, file, picture::Use::Phone); a.Skip(); } else m.icon.picture = ModelAt(a);
        }
        m.icon.dot = !Absent(a) && a.Truth();
        const std::string& n = m.icon.name;
        if (n.empty() || n.size() > phone::kMostName) throw mp::Error("the name has from 1 to 40 bytes");
        // The game reads orders between these signs.
        if (std::any_of(n.begin(), n.end(), [](char c) { return uint8_t(c) < 0x20 || c == 0x7F || c == '~' || c == '<' || c == '>'; })) throw mp::Error("the name cannot have ~, < or >");
        if (m.event.empty() || m.event.size() > 128) throw mp::Error("the event has from 1 to 128 bytes");
        m.icon.key = Lower(r.id) + "/" + m.id;
        std::vector<PhonePart::Mine>& mine = phone_[r.instance].mine;
        auto it = std::find_if(mine.begin(), mine.end(), [&](const PhonePart::Mine& x) { return x.id == m.id; });
        size_t all = 0;
        for (const auto& kv : phone_) all += kv.second.mine.size();
        if (it == mine.end() && all >= phone::kMostApps) { out.Array(2).Bool(false).Text("there are already 32"); return; }
        if (it == mine.end()) mine.push_back(std::move(m)); else *it = std::move(m);
        phoneChanged_ = true;
        out.Array(1).Bool(true);
    });
    Define("ScarlettPhoneRemove", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string id = PhoneIcon(a);
        std::vector<PhonePart::Mine>& mine = phone_[r.instance].mine;
        const auto it = std::find_if(mine.begin(), mine.end(), [&](const PhonePart::Mine& x) { return x.id == id; });
        out.Array(1).Bool(it != mine.end());
        if (it == mine.end()) return;
        mine.erase(it);
        phoneChanged_ = true;
    });
    Define("ScarlettPhoneDot", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string id = PhoneIcon(a);
        const bool on = a.Truth();
        bool there = false;
        for (PhonePart::Mine& m : phone_[r.instance].mine) {
            if (m.id != id) continue;
            there = true;
            phoneChanged_ = phoneChanged_ || m.icon.dot != on;
            m.icon.dot = on;
        }
        out.Array(1).Bool(there);
    });
    // (icon of the game, yes or no). ScarlettPhoneIcons says which ones there are.
    for (const bool hide : {true, false})
        Define(hide ? "ScarlettPhoneHide" : "ScarlettPhoneLock", [this, hide](Resource& r, mp::Reader& a, mp::Writer& out) {
            const uint32_t id = uint32_t(a.Int());
            const bool on = Absent(a) || a.Truth();
            std::set<uint32_t>& set = hide ? phone_[r.instance].hidden : phone_[r.instance].locked;
            if (on && set.size() < 64) set.insert(id); else set.erase(id);
            phoneChanged_ = true;
            out.Array(0);
        });
    Define("ScarlettPhoneIcons", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const phone::Now now = game_.Phone();
        out.Array(1).Array(now.game.size());
        for (const phone::Known& k : now.game) out.Map(3).Text("id").Int(k.id).Text("name").Text(k.name).Text("picture").Int(int64_t(k.picture));
    });
    // Whether it can be used, whether it is out, how many icons of ours fit (nil until it has been out once), and all of it for a person.
    Define("ScarlettPhoneState", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const phone::Now now = game_.Phone();
        out.Array(4).Bool(now.ready && !phoneOff_).Bool(now.open);
        if (now.room < 0) out.Nil(); else out.Int(now.room);
        out.Text(phoneOff_ ? "the server turned it off" : now.text);
    });
    // (right, bottom, width, height, walk), in hundredths of the height of the window: what the pages draw there is seen in the screen of the
    // phone. With walk, the page that has the keyboard only hears the keys of the phone, as the ones of the game, and the player goes on walking;
    // if not, it has everything and the mouse stays in it. Without arguments it ends, as it does by itself when the phone goes away. Returns
    // whether it can be, and why not.
    Define("ScarlettPhoneGlass", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        if (Absent(a)) {
            if (glassOf_ == r.instance) LeavePhone();
            out.Array(1).Bool(true);
            return;
        }
        nui::Place p;
        for (double* const v : {&p.right, &p.bottom, &p.width, &p.height}) *v = a.Number();
        p.walk = !Absent(a) && a.Truth();
        if (!p.Good()) throw mp::Error("the place is right, bottom, width and height, in hundredths of the height of the window, and has to be inside of it");
        std::string why = !pages_ || !r.page ? "the resource has no page" : phoneOff_ || !phoneInside_ ? "the server turned it off" : glassOf_ != 0 && glassOf_ != r.instance ? "another resource has it" : game_.PhoneGlass();
        if (why.empty()) why = pages_->PutInPhone(p);
        if (why.empty()) { glassOf_ = r.instance; glassWalks_ = p.walk; }
        out.Array(2).Bool(why.empty());
        if (why.empty()) out.Nil(); else out.Text(why);
    });
    // The names of the keys to go back and to choose, that the player may have changed in the runner.
    Define("ScarlettPhoneKeys", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const auto names = pages_ ? pages_->PhoneKeyNames() : std::pair<std::string, std::string>{"R", "ENTER"};
        out.Array(2).Text(names.first).Text(names.second);
    });
}

inline void World::LeavePhone() {
    if (glassOf_ == 0) return;
    glassOf_ = 0;
    if (pages_) pages_->OutOfPhone();
}

/// Once per frame, before the scripts run.
inline void World::StepPhone() {
    const auto set = convars_.find(kPhoneConvar);
    const bool off = set != convars_.end() && set->second == "off", inside = !off && (set == convars_.end() || set->second != "icons");
    if (inside != phoneInside_) {
        phoneInside_ = inside;
        phoneChanged_ = true;
        if (!inside) LeavePhone();
        if (!off) game_.Log(0, "scripts", inside ? "the pages can be in the phone of the game" : "the phone of the game has only the icons: the pages open on the screen");
    }
    if (off != phoneOff_) {
        phoneOff_ = off;
        phoneChanged_ = true;
        game_.Log(0, "scripts", off ? "the server left the phone of the game as it is" : "the resources can use the phone of the game");
    }
    if (phoneChanged_) {
        phoneChanged_ = false;
        phone::Order order;
        // There is little room: the first icon of each resource goes before the second one of any.
        order.off = off;
        order.inside = inside;
        bool more = !off;
        for (size_t i = 0; more; ++i) {
            more = false;
            for (const auto& kv : phone_) if (i < kv.second.mine.size()) {
                const PhonePart::Mine& m = kv.second.mine[i];
                order.icons.push_back(m.icon);
                if (m.drawing != 0 && !picturesOff_) order.icons.back().picture = DrawingName(m.drawing);
                more = true;
            }
        }
        if (!off) for (const auto& kv : phone_) {
            order.hidden.insert(kv.second.hidden.begin(), kv.second.hidden.end());
            order.locked.insert(kv.second.locked.begin(), kv.second.locked.end());
        }
        game_.PhoneWants(order);
    }
    const bool open = game_.PhoneOut();
    if (open != phoneOpen_) {
        phoneOpen_ = open;
        if (!open) LeavePhone();
        mp::Writer w;
        w.Array(1).Bool(open);
        Emit("scarlett:gamePhone", w.Data());
    }
    for (const std::string& key : game_.PhoneTaps()) {
        std::string event, id;
        for (const auto& kv : phone_) for (const PhonePart::Mine& m : kv.second.mine) if (m.icon.key == key) { event = m.event; id = m.id; }
        if (!event.empty() && !off) Emit(event, OneText(id));
    }
}

inline void World::ForgetPhone(uint32_t instance) {
    if (phone_.erase(instance) != 0) phoneChanged_ = true;
    if (glassOf_ == instance) LeavePhone();
}

}  // namespace scarlett::script
