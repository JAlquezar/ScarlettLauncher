// SPDX-License-Identifier: Apache-2.0
// What the resources of FiveM ask of GTA V and this game does not have: controls by their number, the screen that goes dark, texts, help,
// notices and marks on the ground. The plugin draws all of it over the game. Only for the resources of that dialect: the ones of VI-MP look
// whether a function is there to know where they are. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {

inline double NumberAt(const std::vector<Given>& g, size_t i, double fallback = 0) {
    if (i >= g.size() || g[i].type == Given::Nil) return fallback;
    const double v = g[i].AsNumber();
    return std::isfinite(v) ? v : fallback;
}
/// What a script gives to a text: also a number.
inline std::string TextOf(const Given& g) {
    if (g.type == Given::Text) return g.s;
    if (g.type == Given::Int) return std::to_string(g.i);
    if (g.type == Given::Bool) return g.i ? "true" : "false";
    if (g.type != Given::Num) return {};
    char text[64];
    std::snprintf(text, sizeof(text), "%.14g", g.d);
    return text;
}
/// Up to that many bytes, without cutting a letter in two.
inline std::string Tidy(std::string s, size_t most) {
    s.erase(std::remove(s.begin(), s.end(), '\0'), s.end());
    if (s.size() <= most) return s;
    while (most > 0 && (uint8_t(s[most]) & 0xC0) == 0x80) --most;
    return s.substr(0, most);
}

}  // namespace detail

// ---------------------------------------------------------------- controls by their number

/// The keys and the button of that control: some of them now, and some of them in the frame before.
inline World::Pressed World::ControlNow(const Control& c) {
    Pressed p;
    if (!pages_) return p;
    for (const int code : {int(c.keys[0]), int(c.keys[1]), int(c.keys[2]), int(c.pad)}) {
        if (code == 0) continue;
        const KeyState& k = Watched(code);
        p.now = p.now || (k.down && k.ours);
        p.before = p.before || (k.before && k.ours);
    }
    return p;
}

inline void World::DefineControls() {
    static constexpr const char* kLooks[] = {"IsControlPressed", "IsControlReleased", "IsControlJustPressed", "IsControlJustReleased", "IsDisabledControlPressed", "IsDisabledControlReleased", "IsDisabledControlJustPressed",
        "IsDisabledControlJustReleased", "GetControlNormal", "GetDisabledControlNormal", "GetControlUnboundNormal", "GetDisabledControlUnboundNormal", "GetControlValue", "DisableControlAction", "EnableControlAction", "IsControlEnabled"};
    for (const char* name : kLooks) {
        const std::string n = name;
        const bool off = n.find("Disabled") != std::string::npos;
        std::string plain = n;
        if (off) plain.erase(plain.find("Disabled"), 8);
        const auto game = functionIds_.find(plain);
        const int64_t mine = game == functionIds_.end() ? -1 : game->second;
        DefineFiveM(n, [this, plain, off, mine](Resource& r, mp::Reader& a, mp::Writer& out) {
            const std::vector<detail::Given> g = detail::Flatten(a);
            const bool numbered = g.size() > 1 && (g[1].type == detail::Given::Int || g[1].type == detail::Given::Num) && g[1].AsNumber() >= 0 && g[1].AsNumber() < double(std::size(kControls));
            const auto ask = [&](const mp::Writer& args) { mp::Reader again(args.Data()); again.Array(); functions_[size_t(mine)](r, again, out); };
            // By its name, or by the hash of this game: what this game answers.
            if (!numbered) {
                if (mine < 0 || g.size() < 2) throw mp::Error("a control is a number of FiveM, from 0 to " + std::to_string(std::size(kControls) - 1) + ", or its name in this game");
                mp::Writer w;
                w.Array(2).Int(g[0].AsInt());
                if (g[1].type == detail::Given::Text) w.Text(g[1].s); else w.Int(g[1].AsInt());
                ask(w);
                return;
            }
            const size_t index = size_t(g[1].AsInt());
            const Control& c = kControls[index];
            const bool button = c.keys[0] != 0 || c.pad != 0;
            const auto gameHas = [&] { return c.here && mine >= 0; };
            const auto inGame = [&] { mp::Writer w; w.Array(2).Int(0).Int(int32_t(c.name)); ask(w); };
            if (plain == "DisableControlAction" || plain == "EnableControlAction") {
                const bool disable = (plain[0] == 'D') == (g.size() < 3 || g[2].type == detail::Given::Nil || g[2].AsNumber() != 0);
                if (disable) disabledControls_.insert(int(index)); else disabledControls_.erase(int(index));
                if (gameHas() && disable == (plain[0] == 'D')) inGame(); else out.Array(0);
                return;
            }
            const bool shut = disabledControls_.count(int(index)) != 0;
            if (plain == "IsControlEnabled") { out.Array(1).Bool(!shut); return; }
            const bool value = plain.compare(0, 3, "Get") == 0;
            if (!button || (value && (index < 7 || index == 30 || index == 31))) {  // a stick, the mouse or the two ways of walking: only the game knows how much
                if (gameHas() && (off || !shut)) { inGame(); return; }
                if (value) { if (plain == "GetControlValue") out.Array(1).Int(127); else out.Array(1).Number(0); }
                else out.Array(1).Bool(plain == "IsControlReleased");
                return;
            }
            Pressed p = ControlNow(c);
            if (shut && !off) p = {};
            if (plain == "GetControlValue") out.Array(1).Int(p.now ? 254 : 127);
            else if (value) out.Array(1).Number(p.now ? 1 : 0);
            else if (plain == "IsControlPressed") out.Array(1).Bool(p.now);
            else if (plain == "IsControlReleased") out.Array(1).Bool(!p.now);
            else if (plain == "IsControlJustPressed") out.Array(1).Bool(p.now && !p.before);
            else out.Array(1).Bool(!p.now && p.before);
        });
    }
    const auto all = functionIds_.find("DisableAllControlActions");
    const int64_t allOff = all == functionIds_.end() ? -1 : all->second;
    DefineFiveM("DisableAllControlActions", [this, allOff](Resource& r, mp::Reader& a, mp::Writer& out) {
        for (size_t i = 0; i < std::size(kControls); ++i) disabledControls_.insert(int(i));
        if (allOff >= 0) functions_[size_t(allOff)](r, a, out); else out.Array(0);
    });
    DefineFiveM("EnableAllControlActions", [this](Resource&, mp::Reader&, mp::Writer& out) { disabledControls_.clear(); out.Array(0); });
    // As FiveM writes a key inside of its texts: "t_E" is the key E.
    DefineFiveM("GetControlInstructionalButton", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        a.Skip();
        const int64_t n = a.Int();
        out.Array(1).Text("t_" + (n >= 0 && n < int64_t(std::size(kControls)) ? KeyOfControl(kControls[n].name) : std::string("?")));
    });
    for (const char* name : {"IsInputDisabled", "IsUsingKeyboard", "IsUsingKeyboardAndMouse"})
        DefineFiveM(name, [this](Resource&, mp::Reader&, mp::Writer& out) {
            double axes[4]{};
            const bool pad = game_.Sticks(axes) && std::any_of(std::begin(axes), std::end(axes), [](double v) { return std::fabs(v) > 0.3; });
            out.Array(1).Bool(!pad);
        });
}

/// The key that the player has to press: of one of FiveM by the hash of its name, or of one of RegisterKeyMapping.
inline std::string World::KeyOfControl(uint32_t hash) const {
    for (const auto& kv : mappings_) if ((detail::Joaat(kv.second.command) | 0x80000000u) == hash && kv.second.code > 0) return NameOfKey(kv.second.code);
    for (const Control& c : kControls)
        if (c.name == hash) {
            if (c.keys[0] == VK_LBUTTON) return "Mouse 1";
            if (c.keys[0] == VK_RBUTTON) return "Mouse 2";
            const int code = c.keys[0] != 0 ? c.keys[0] : c.pad;
            return code != 0 ? NameOfKey(code) : "?";
        }
    return "?";
}

// ---------------------------------------------------------------- texts

/// The text of a label, or nothing if nobody gave it.
inline const std::string* World::LabelOf(const std::string& name) const {
    const auto it = labels_.find(detail::Joaat(name));
    return it == labels_.end() ? nullptr : &it->second.second;
}

/// A label with what the script put in it. One that nobody wrote ("STRING" and its family) is only those parts, one after another.
inline std::string World::Compose(const Writing& w) const {
    std::string out;
    const std::string* label = LabelOf(w.entry);
    size_t next = 0;
    if (label) {
        for (size_t i = 0; i < label->size();) {
            const std::string mark = label->substr(i, 3);
            if (mark == "~a~" || mark == "~1~") { if (next < w.parts.size()) out += w.parts[next++]; i += 3; } else out += (*label)[i++];
        }
    } else for (const std::string& p : w.parts) out += p;
    return detail::Tidy(out, 1024);
}

/// Takes the marks out: ~r~ and its family change the colour, ~n~ goes to the next line and ~INPUT_X~ is the key. Then it breaks the lines that
/// are wider than `most`, in the 1080 lines of the screen of design.
inline std::vector<World::Line> World::LinesOf(const std::string& text, uint32_t colour, float size, float most) const {
    static constexpr std::pair<const char*, uint32_t> kInks[] = {{"r", 0xE0443E}, {"g", 0x6FCB6B}, {"b", 0x5FB4E8}, {"y", 0xEFC94F}, {"p", 0x9070E0}, {"o", 0xF5894F}, {"c", 0x909090}, {"m", 0x646464}, {"u", 0x101010},
        {"HUD_COLOUR_RED", 0xE0443E}, {"HUD_COLOUR_GREEN", 0x6FCB6B}, {"HUD_COLOUR_BLUE", 0x5FB4E8}, {"HUD_COLOUR_YELLOW", 0xEFC94F}, {"HUD_COLOUR_ORANGE", 0xF5894F}, {"HUD_COLOUR_PURPLE", 0x9070E0}};
    std::vector<Line> out(1);
    uint32_t ink = colour;
    const auto turn = [&](uint32_t to) { ink = to; out.back().inks.emplace_back(uint32_t(out.back().text.size()), ink); };
    const auto line = [&] { out.emplace_back(); if (ink != colour) turn(ink); };
    std::string word;
    const auto flush = [&] {
        if (word.empty()) return;
        if (most > 0 && !out.back().text.empty() && TextWidth(out.back().text + word, size) > most) line();
        out.back().text += word;
        word.clear();
    };
    for (size_t i = 0; i < text.size() && out.size() < 24; ++i) {
        const char c = text[i];
        if (c == '\n') { flush(); line(); continue; }
        const size_t end = c == '~' ? text.find('~', i + 1) : std::string::npos;
        if (end == std::string::npos || end - i > 40) {
            word += uint8_t(c) < 32 ? ' ' : c;
            if (c == ' ') flush();
            continue;
        }
        const std::string mark = text.substr(i + 1, end - i - 1);
        i = end;
        if (mark == "n") { flush(); line(); continue; }
        if (mark.compare(0, 6, "INPUT_") == 0) {
            const std::string rest = mark.substr(6);
            const bool hash = rest.size() == 8 && rest.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
            word += "[" + KeyOfControl(hash ? uint32_t(std::strtoul(rest.c_str(), nullptr, 16)) : detail::Joaat(mark)) + "]";
            continue;
        }
        flush();
        if (mark == "s" || mark == "w") { turn(colour); continue; }
        for (const auto& k : kInks) if (mark == k.first) { turn(k.second); break; }
    }
    flush();
    for (Line& l : out) l.text = detail::Tidy(l.text, kMaxShapeText);
    return out;
}

/// `down` is where the first line begins; all the measures are parts of the screen. Gives where the last one ends.
inline float World::WriteLines(const std::vector<Line>& lines, float x, float down, const Pen& pen, float px) {
    for (const Line& l : lines) {
        if (!l.text.empty() && drawing_.size() < kMaxShapes) {
            Shape s;
            s.kind = Shape::Text;
            s.part = true;
            s.x = x; s.y = down; s.h = px / kDesignHeight;
            s.align = pen.align; s.edge = pen.edge; s.colour = pen.colour; s.alpha = pen.alpha;
            s.text = l.text;
            s.inks = l.inks;
            drawing_.push_back(std::move(s));
        }
        down += px * kLineGap / kDesignHeight;
    }
    return down;
}

inline void World::DefineTexts() {
    using detail::NumberAt;
    const auto pen = [this](Resource& r) -> Pen& { return fivem_[r.instance].pen; };
    const auto colour = [](const std::vector<detail::Given>& g, size_t i) {
        const auto byte = [&](size_t k) { return uint32_t(std::clamp(NumberAt(g, i + k, 255), 0.0, 255.0)); };
        return byte(0) << 16 | byte(1) << 8 | byte(2);
    };
    const auto say = [&](std::initializer_list<const char*> names, std::function<void(Pen&, const std::vector<detail::Given>&)> change) {
        for (const char* name : names) DefineFiveM(name, [pen, change](Resource& r, mp::Reader& a, mp::Writer& out) { change(pen(r), detail::Flatten(a)); out.Array(0); });
    };
    say({"SetTextScale"}, [](Pen& p, const auto& g) { const double s = NumberAt(g, 1); p.size = float(std::clamp(s > 0 ? s : NumberAt(g, 0, 1), 0.05, 5.0)); });
    say({"SetTextColour", "SetTextColor"}, [colour](Pen& p, const auto& g) { p.colour = colour(g, 0); p.alpha = float(std::clamp(NumberAt(g, 3, 255), 0.0, 255.0) / 255); });
    say({"SetTextCentre"}, [](Pen& p, const auto& g) { p.align = !g.empty() && g[0].type != detail::Given::Nil && g[0].AsNumber() != 0 ? 1 : 0; });
    say({"SetTextRightJustify"}, [](Pen& p, const auto& g) { p.align = !g.empty() && g[0].type != detail::Given::Nil && g[0].AsNumber() != 0 ? 2 : 0; });
    say({"SetTextJustification"}, [](Pen& p, const auto& g) { const double j = NumberAt(g, 0, 1); p.align = j == 0 ? 1 : j == 2 ? 2 : 0; });
    say({"SetTextWrap"}, [](Pen& p, const auto& g) { p.left = float(NumberAt(g, 0)); p.right = float(NumberAt(g, 1, 1)); });
    say({"SetTextDropShadow", "SetTextDropshadow"}, [](Pen& p, const auto&) { if (p.edge == 0) p.edge = 1; });
    say({"SetTextOutline"}, [](Pen& p, const auto&) { p.edge = 2; });
    // There is one kind of letter, that already has its own widths.
    say({"SetTextFont", "SetTextProportional", "SetTextEdge", "SetTextLeading"}, [](Pen&, const auto&) {});

    // What a script writes goes in three steps: which label, its parts, and where.
    const auto begin = [this](std::initializer_list<const char*> names) {
        for (const char* name : names) DefineFiveM(name, [this](Resource& r, mp::Reader& a, mp::Writer& out) {
            fivem_[r.instance].writing = Writing{Absent(a) ? std::string() : detail::Tidy(a.Text(), 128), {}};
            out.Array(0);
        });
    };
    begin({"BeginTextCommandDisplayText", "SetTextEntry", "BeginTextCommandDisplayHelp", "SetTextComponentFormat", "BeginTextCommandPrint", "SetTextEntry_2", "BeginTextCommandSetBlipName", "BeginTextCommandThefeedPost", "SetNotificationTextEntry",
        "BeginTextCommandGetWidth", "BeginTextCommandGetScreenWidthOfDisplayText", "BeginTextCommandLineCount", "BeginTextCommandGetNumberOfLinesForString"});
    const auto part = [this](std::initializer_list<const char*> names, std::function<std::string(const std::vector<detail::Given>&)> text) {
        for (const char* name : names) DefineFiveM(name, [this, text](Resource& r, mp::Reader& a, mp::Writer& out) {
            Writing& w = fivem_[r.instance].writing;
            const std::vector<detail::Given> g = detail::Flatten(a);
            if (w.parts.size() < 16) w.parts.push_back(detail::Tidy(text(g), 512));
            out.Array(0);
        });
    };
    part({"AddTextComponentSubstringPlayerName", "AddTextComponentString", "AddTextComponentSubstringWebsite", "AddTextComponentSubstringKeyboardDisplay", "AddTextComponentScaleform", "AddTextComponentAppTitle"},
         [](const auto& g) { return g.empty() ? std::string() : detail::TextOf(g[0]); });
    part({"AddTextComponentInteger", "AddTextComponentFormattedInteger"}, [](const auto& g) { return g.empty() ? std::string() : std::to_string(g[0].AsInt()); });
    part({"AddTextComponentFloat"}, [](const auto& g) {
        char text[64];
        std::snprintf(text, sizeof(text), "%.*f", int(std::clamp(NumberAt(g, 1, 2), 0.0, 6.0)), NumberAt(g, 0));
        return std::string(text);
    });
    part({"AddTextComponentSubstringTextLabel"}, [this](const auto& g) { const std::string* l = g.empty() ? nullptr : LabelOf(detail::TextOf(g[0])); return l ? *l : std::string(); });
    const auto label = [this](Resource& r, uint32_t key, const std::string& text) {
        if (labels_.size() >= 8192 && labels_.count(key) == 0) throw mp::Error("there are too many texts");
        labels_[key] = {r.instance, detail::Tidy(text, 1024)};
    };
    DefineFiveM("AddTextEntry", [label](Resource& r, mp::Reader& a, mp::Writer& out) { const auto g = detail::Flatten(a); if (g.size() > 1) label(r, detail::Joaat(detail::TextOf(g[0])), detail::TextOf(g[1])); out.Array(0); });
    DefineFiveM("AddTextEntryByHash", [label](Resource& r, mp::Reader& a, mp::Writer& out) { const auto g = detail::Flatten(a); if (g.size() > 1) label(r, uint32_t(g[0].AsInt()), detail::TextOf(g[1])); out.Array(0); });
    DefineFiveM("GetLabelText", [this](Resource&, mp::Reader& a, mp::Writer& out) { 
        const std::string name = Absent(a) ? std::string() : a.Text();
        const std::string* l = name.empty() ? nullptr : LabelOf(name);
        out.Array(1);
        // Of a resource, or of the game itself.
        if (l != nullptr) { out.Text(*l); return; }
        const std::string words = name.empty() ? std::string() : game_.GameWords(detail::Joaat(name));
        out.Text(words.empty() ? "NULL" : words);
    });
    DefineFiveM("DoesTextLabelExist", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string name = a.Text();
        const Bytes got = Ask(r, "DoesTextLabelExist", mp::Writer().Array(1).Text(name).Take());
        mp::Reader game(got);
        out.Array(1).Bool(LabelOf(name) != nullptr || (game.Array() != 0 && game.Truth()));
    });

    const auto wrap = [](const Pen& p, double x) { return p.right > 0 && p.right < 1 ? float((std::max)(0.02, p.align == 1 ? double(p.right - p.left) : p.align == 2 ? double(p.right - p.left) : p.right - x)) * kDesignWidth : 0.0f; };
    for (const char* name : {"EndTextCommandDisplayText", "DrawText"})
        DefineFiveM(name, [this, wrap](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            FiveMPart& f = fivem_[r.instance];
            const Pen p = std::exchange(f.pen, {});  // each text begins from nothing, as in the game
            double x = NumberAt(g, 0), y = NumberAt(g, 1);
            out.Array(0);
            if (f.origin) { float ox = 0, oy = 0; if (!OnView(r, f.at, ox, oy)) return; x += ox; y += oy; }
            if (p.align == 2) x = p.right;
            if (std::fabs(x) > 4 || std::fabs(y) > 4) return;
            const float px = std::clamp(p.size * kLetter, 6.0f, 200.0f);
            WriteLines(LinesOf(Compose(f.writing), p.colour, px, wrap(p, x)), float(x), float(y), p, px);
        });
    for (const char* name : {"EndTextCommandGetWidth", "EndTextCommandGetScreenWidthOfDisplayText"})
        DefineFiveM(name, [this](Resource& r, mp::Reader&, mp::Writer& out) {
            const FiveMPart& f = fivem_[r.instance];
            float most = 0;
            const float px = std::clamp(f.pen.size * kLetter, 6.0f, 200.0f);
            for (const Line& l : LinesOf(Compose(f.writing), 0, px, 0)) most = (std::max)(most, TextWidth(l.text, px));
            out.Array(1).Number(most / kDesignWidth);
        });
    for (const char* name : {"EndTextCommandLineCount", "EndTextCommandGetNumberOfLinesForString"})
        DefineFiveM(name, [this, wrap](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            const FiveMPart& f = fivem_[r.instance];
            out.Array(1).Int(int64_t(LinesOf(Compose(f.writing), 0, std::clamp(f.pen.size * kLetter, 6.0f, 200.0f), wrap(f.pen, NumberAt(g, 0))).size()));
        });
    for (const char* name : {"GetTextScaleHeight", "GetRenderedCharacterHeight"})
        DefineFiveM(name, [](Resource&, mp::Reader& a, mp::Writer& out) { out.Array(1).Number(a.Number() * kLetter / kDesignHeight); });

    // Help above on the left, a line below and notices on the right.
    for (const char* name : {"EndTextCommandDisplayHelp", "DisplayHelpTextFromStringLabel"})
        DefineFiveM(name, [this](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            const bool always = g.size() > 1 && g[1].type != detail::Given::Nil && g[1].AsNumber() != 0;
            const double ms = NumberAt(g, 3, -1);
            help_ = Notice{r.instance, "", Compose(fivem_[r.instance].writing), always ? UINT64_MAX : now_ + uint64_t(ms > 0 ? (std::min)(ms, 60000.0) : 5000.0)};
            out.Array(0);
        });
    DefineFiveM("DisplayHelpTextThisFrame", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        Writing w;
        if (!Absent(a)) w.entry = a.Text();
        if (const std::string* l = LabelOf(w.entry)) help_ = Notice{r.instance, "", *l, now_ + 1};
        out.Array(0);
    });
    DefineFiveM("ClearHelp", [this](Resource&, mp::Reader&, mp::Writer& out) { help_ = {}; out.Array(0); });
    DefineFiveM("ClearAllHelpMessages", [this](Resource&, mp::Reader&, mp::Writer& out) { help_ = {}; out.Array(0); });
    DefineFiveM("HideHelpTextThisFrame", [this](Resource&, mp::Reader&, mp::Writer& out) { helpHidden_ = true; out.Array(0); });
    DefineFiveM("IsHelpMessageBeingDisplayed", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(help_.until > now_); });
    for (const char* name : {"EndTextCommandPrint", "DrawSubtitleTimed"})
        DefineFiveM(name, [this](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            print_ = Notice{r.instance, "", Compose(fivem_[r.instance].writing), now_ + uint64_t(std::clamp(NumberAt(g, 0, 2500), 1.0, 60000.0))};
            out.Array(0);
        });
    DefineFiveM("ClearPrints", [this](Resource&, mp::Reader&, mp::Writer& out) { print_ = {}; out.Array(0); });
    const auto post = [this](Resource& r, const std::string& title, mp::Writer& out) {
        if (feed_.size() >= 5) feed_.pop_front();
        feed_.push_back(Notice{r.instance, detail::Tidy(title, 96), Compose(fivem_[r.instance].writing), now_ + 6000, ++lastNotice_});
        out.Array(1).Int(lastNotice_);
    };
    for (const char* name : {"EndTextCommandThefeedPostTicker", "EndTextCommandThefeedPostTickerForced", "EndTextCommandThefeedPostTickerWithTokens", "DrawNotification", "DrawNotificationWithButton"})
        DefineFiveM(name, [post](Resource& r, mp::Reader&, mp::Writer& out) { post(r, "", out); });
    // (dictionary, picture, flash, kind of icon, who, about what). The pictures of GTA V are not here.
    for (const char* name : {"EndTextCommandThefeedPostMessagetext", "SetNotificationMessage"})
        DefineFiveM(name, [post](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            const std::string who = g.size() > 4 ? detail::TextOf(g[4]) : "", about = g.size() > 5 ? detail::TextOf(g[5]) : "";
            post(r, who + (who.empty() || about.empty() ? "" : ": ") + about, out);
        });
    for (const char* name : {"ThefeedRemoveItem", "RemoveNotification"})
        DefineFiveM(name, [this](Resource&, mp::Reader& a, mp::Writer& out) {
            const int64_t n = Absent(a) ? 0 : a.Int();
            feed_.erase(std::remove_if(feed_.begin(), feed_.end(), [&](const Notice& x) { return x.number == n; }), feed_.end());
            out.Array(0);
        });
}

/// What stays more than one frame: help, the line below and the notices.
inline void World::ShowNotices() {
    const auto card = [this](const Notice& n, float x, float y, float width, float px, bool toLeft) {
        Pen p;
        const float inside = width * kDesignWidth - 28;
        const std::vector<Line> title = n.title.empty() ? std::vector<Line>{} : LinesOf(n.title, 0xFFFFFF, px, inside), text = LinesOf(n.text, 0xE6E9EE, px, inside);
        float wide = 0;
        for (const auto* lines : {&title, &text}) for (const Line& l : *lines) wide = (std::max)(wide, TextWidth(l.text, px));
        Shape box;
        box.part = true;
        box.w = (std::min)(width, (wide * 1.06f + 28) / kDesignWidth);
        box.h = (float(title.size() + text.size()) * px * kLineGap + 20) / kDesignHeight;
        box.x = toLeft ? x - box.w : x; box.y = y;
        box.colour = 0x0D1117; box.alpha = 0.84f;
        const float left = box.x + 14 / kDesignWidth, bottom = box.y + box.h;
        drawing_.push_back(std::move(box));
        p.colour = 0xFFFFFF;
        y = WriteLines(title, left, y + 9 / kDesignHeight, p, px);
        p.colour = title.empty() ? 0xE6E9EE : 0xC3CAD4;
        WriteLines(text, left, y, p, px);
        return bottom;
    };
    if (help_.until > now_ && !help_.text.empty() && !helpHidden_) card(help_, 0.0156f, 0.03f, 0.25f, 22, false);
    helpHidden_ = false;
    if (print_.until > now_ && !print_.text.empty()) {
        Pen p;
        p.align = 1; p.edge = 2;
        const std::vector<Line> lines = LinesOf(print_.text, 0xFFFFFF, 26, 0.5f * kDesignWidth);
        WriteLines(lines, 0.5f, 0.93f - float(lines.size()) * 26 * kLineGap / kDesignHeight, p, 26);
    }
    while (!feed_.empty() && feed_.front().until <= now_) feed_.pop_front();
    float y = 0.16f;
    for (const Notice& n : feed_) y = card(n, 0.9844f, y, 0.22f, 20, true) + 0.008f;
    game_.NoticesTo(feed_.empty() ? 0.0f : y);
}

// ---------------------------------------------------------------- the screen goes dark

inline double World::FadeNow() const {
    if (fade_.ms == 0 || now_ >= fade_.at + fade_.ms) return fade_.to;
    return fade_.from + (fade_.to - fade_.from) * double(now_ - fade_.at) / double(fade_.ms);
}
inline void World::FadeTo(double to, int64_t ms, uint32_t owner) { fade_ = Fade{FadeNow(), to, now_, uint32_t(std::clamp(ms, int64_t(0), int64_t(20000))), owner}; }

inline void World::DefineFades() {
    DefineFiveM("DoScreenFadeOut", [this](Resource& r, mp::Reader& a, mp::Writer& out) { FadeTo(1, Absent(a) ? 500 : a.Int(), r.instance); out.Array(0); });
    DefineFiveM("DoScreenFadeIn", [this](Resource& r, mp::Reader& a, mp::Writer& out) { FadeTo(0, Absent(a) ? 500 : a.Int(), r.instance); out.Array(0); });
    // The game may also have it dark for its own reasons.
    const auto game = [this](Resource& r, const char* name) { const Bytes got = Ask(r, name, mp::Writer().Array(0).Take()); mp::Reader a(got); return a.Array() != 0 && a.Truth(); };
    // Scripts wait for the rooms of GTA V, in a loop without an end. One that is not here has nothing to wait for.
    DefineFiveM("IsInteriorReady", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const auto ask = [&](const char* name) { const Bytes got = Ask(r, name, mp::Writer().Array(1).Int(g.empty() ? 0 : g[0].AsInt()).Take()); mp::Reader b(got); return b.Array() != 0 && b.Truth(); };
        out.Array(1).Bool(!ask("IsValidInterior") || ask("IsInteriorReady"));
    });
    DefineFiveM("IsScreenFadedOut", [this, game](Resource& r, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(FadeNow() >= 1 || game(r, "IsScreenFadedOut")); });
    DefineFiveM("IsScreenFadedIn", [this, game](Resource& r, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(FadeNow() <= 0 && !game(r, "IsScreenFadedOut") && !game(r, "IsScreenFadingOut") && !game(r, "IsScreenFadingIn")); });
    DefineFiveM("IsScreenFadingOut", [this, game](Resource& r, mp::Reader&, mp::Writer& out) { const double f = FadeNow(); out.Array(1).Bool((fade_.to > 0 && f < 1) || game(r, "IsScreenFadingOut")); });
    DefineFiveM("IsScreenFadingIn", [this, game](Resource& r, mp::Reader&, mp::Writer& out) { const double f = FadeNow(); out.Array(1).Bool((fade_.to <= 0 && f > 0) || game(r, "IsScreenFadingIn")); });
}

/// After everything else: it covers all but the pages. A resource that forgets to bring the picture back does not leave the player blind.
inline void World::ShowFade() {
    if (fade_.to > 0 && now_ - fade_.at > fade_.ms + kDarkestMs) {
        if (Resource* r = Find(fade_.owner)) Say(*r, 1, "the screen was dark for " + std::to_string(kDarkestMs / 1000) + " seconds: it is shown again");
        FadeTo(0, 500, 0);
    }
    const double f = FadeNow();
    if (f <= 0) return;
    Shape s;
    s.part = s.fade = true;
    s.w = s.h = 1;
    s.colour = 0;
    s.alpha = float(f);
    drawing_.push_back(std::move(s));
}

// ---------------------------------------------------------------- shapes, on the screen and in the world

/// One of the functions by its name, as a script would call it. An empty list if it cannot answer.
inline Bytes World::Ask(Resource& r, const char* name, const Bytes& args) {
    mp::Writer out;
    try {
        mp::Reader a(args);
        a.Array();
        functions_[size_t(functionIds_.at(name))](r, a, out);
        return out.Take();
    } catch (const mp::Error&) { return mp::Writer().Array(0).Take(); }
}

/// Where a place of the world is on the screen. False when it is behind, or outside.
inline bool World::OnView(Resource& r, const mp::Vec& at, float& x, float& y) {
    const Bytes got = Ask(r, "GetScreenCoordFromWorldCoord", mp::Writer().Array(1).Vector(at).Take());
    mp::Reader a(got);
    if (a.Array() < 3 || !a.Truth()) return false;
    x = float(a.Number());
    y = float(a.Number());
    return std::isfinite(x + y);
}

/// Everything that is far is left out: it would be seen through the walls.
inline bool World::IsNear(Resource& r, const mp::Vec& at, double metres) {
    if (eyeAt_ != now_) {
        eyeAt_ = now_;
        const Bytes got = Ask(r, "GetEntityCoords", mp::Writer().Array(1).Int(HandleOf(game_.LocalPed())).Take());
        mp::Reader a(got);
        eye_ = a.Array() != 0 && a.NextIsVector() ? a.Vector() : mp::Vec{};
    }
    const double x = at.x - eye_.x, y = at.y - eye_.y, z = at.z - eye_.z;
    return x * x + y * y + z * z <= metres * metres;
}

inline void World::FillAround(Resource& r, const std::vector<mp::Vec>& points, uint32_t colour, float alpha) {
    std::vector<std::pair<float, float>> seen;
    for (const mp::Vec& p : points) { float x = 0, y = 0; if (OnView(r, p, x, y)) seen.emplace_back(x, y); }
    Shape s;
    s.kind = Shape::Area;
    s.part = true;
    s.points = script::Around(std::move(seen));
    s.colour = colour;
    s.alpha = alpha;
    if (!s.points.empty()) AddShape(std::move(s));
}

inline void World::AddShape(Shape&& s) {
    if (drawing_.size() >= kMaxShapes) throw mp::Error("up to 256 things are drawn in a frame");
    drawing_.push_back(std::move(s));
}

inline void World::DefineShapes() {
    using detail::NumberAt;
    const auto ink = [](const std::vector<detail::Given>& g, size_t i, uint32_t& colour, float& alpha) {
        const auto byte = [&](size_t k) { return uint32_t(std::clamp(NumberAt(g, i + k, 255), 0.0, 255.0)); };
        colour = byte(0) << 16 | byte(1) << 8 | byte(2);
        alpha = float(byte(3)) / 255.0f;
    };
    const auto place = [](const std::vector<detail::Given>& g, size_t i) { return mp::Vec{NumberAt(g, i), NumberAt(g, i + 1), NumberAt(g, i + 2)}; };
    // Its middle and its measures, in parts of the screen.
    DefineFiveM("DrawRect", [this, ink](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        Shape s;
        s.part = true;
        s.w = float(std::clamp(NumberAt(g, 2), 0.0, 4.0)); s.h = float(std::clamp(NumberAt(g, 3), 0.0, 4.0));
        s.x = float(std::clamp(NumberAt(g, 0), -4.0, 4.0)) - s.w / 2; s.y = float(std::clamp(NumberAt(g, 1), -4.0, 4.0)) - s.h / 2;
        ink(g, 4, s.colour, s.alpha);
        out.Array(0);
        const FiveMPart& f = fivem_[r.instance];
        if (f.origin) { float x = 0, y = 0; if (!OnView(r, f.at, x, y)) return; s.x += x; s.y += y; }
        if (s.w > 0 && s.h > 0 && s.alpha > 0) AddShape(std::move(s));
    });
    DefineFiveM("SetDrawOrigin", [this, place](Resource& r, mp::Reader& a, mp::Writer& out) { FiveMPart& f = fivem_[r.instance]; f.at = place(detail::Flatten(a), 0); f.origin = true; out.Array(0); });
    DefineFiveM("ClearDrawOrigin", [this](Resource& r, mp::Reader&, mp::Writer& out) { fivem_[r.instance].origin = false; out.Array(0); });
    DefineFiveM("GetActiveScreenResolution", [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(2).Int(GetSystemMetrics(SM_CXSCREEN)).Int(GetSystemMetrics(SM_CYSCREEN)); });
    const auto ring = [](const mp::Vec& c, double rx, double ry, double z, std::vector<mp::Vec>& to) {
        for (int i = 0; i < 14; ++i) { const double t = i * 6.283185307179586 / 14; to.push_back({c.x + std::cos(t) * rx, c.y + std::sin(t) * ry, c.z + z}); }
    };
    const auto ball = [ring](const mp::Vec& c, double rx, double ry, double rz, std::vector<mp::Vec>& to) {
        for (const double h : {-0.8, 0.0, 0.8}) ring(c, rx * std::sqrt(1 - h * h), ry * std::sqrt(1 - h * h), rz * h, to);
        to.push_back({c.x, c.y, c.z + rz});
        to.push_back({c.x, c.y, c.z - rz});
    };
    // (kind, x y z, towards, turned, measures, colour, ...). Its outline as it is seen from here, filled: a cylinder, a disc on the ground or a body.
    DefineFiveM("DrawMarker", [this, ink, place, ring, ball](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const int64_t kind = int64_t(NumberAt(g, 0));
        const mp::Vec at = place(g, 1), size = place(g, 10);
        uint32_t colour = 0;
        float alpha = 0;
        ink(g, 13, colour, alpha);
        out.Array(0);
        if (alpha <= 0 || !IsNear(r, at, kMarkMetres)) return;
        if (AsObject(r, kind, at, size, colour, alpha)) return;
        const double rx = std::fabs(size.x) / 2, ry = std::fabs(size.y) / 2;
        std::vector<mp::Vec> p;
        if (kind == 1) {
            ring(at, rx, ry, 0, p);
            FillAround(r, p, colour, alpha * 0.6f);
            ring(at, rx, ry, std::fabs(size.z), p);
            alpha *= 0.4f;
        }
        else if (kind == 23 || (kind >= 25 && kind <= 27)) ring(at, rx, ry, 0, p);
        else if (kind == 28) ball(at, rx * 2, ry * 2, std::fabs(size.z), p);
        else if (kind == 0 || kind == 2) {  // an arrow that points at the ground
            const double h = std::fabs(size.z) / 2;
            p = {{at.x - rx, at.y, at.z + h}, {at.x + rx, at.y, at.z + h}, {at.x, at.y - ry, at.z + h}, {at.x, at.y + ry, at.z + h}, {at.x, at.y, at.z - h}};
        }
        else ball(at, rx, ry, std::fabs(size.z) / 2, p);
        FillAround(r, p, colour, alpha);
    });
    DefineFiveM("DrawSphere", [this, ink, place, ball](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        uint32_t colour = 0;
        float alpha = 0;
        ink(g, 4, colour, alpha);
        out.Array(0);
        const mp::Vec at = place(g, 0);
        const double m = std::fabs(NumberAt(g, 3));
        std::vector<mp::Vec> p;
        ball(at, m, m, m, p);
        if (IsNear(r, at, kMarkMetres + m)) FillAround(r, p, colour, float(std::clamp(NumberAt(g, 7, 1), 0.0, 1.0)));
    });
    DefineFiveM("DrawBox", [this, ink, place](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec m = place(g, 0), n = place(g, 3);
        uint32_t colour = 0;
        float alpha = 0;
        ink(g, 6, colour, alpha);
        out.Array(0);
        if (alpha > 0 && IsNear(r, m, kMarkMetres)) FillAround(r, {m, {n.x, m.y, m.z}, {m.x, n.y, m.z}, {n.x, n.y, m.z}, {m.x, m.y, n.z}, {n.x, m.y, n.z}, {m.x, n.y, n.z}, n}, colour, alpha);
    });
    DefineFiveM("DrawPoly", [this, ink, place](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        uint32_t colour = 0;
        float alpha = 0;
        ink(g, 9, colour, alpha);
        out.Array(0);
        if (alpha > 0 && IsNear(r, place(g, 0), kMarkMetres)) FillAround(r, {place(g, 0), place(g, 3), place(g, 6)}, colour, alpha);
    });
    DefineFiveM("DrawLine", [this, ink, place](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const mp::Vec from = place(g, 0), to = place(g, 3);
        Shape s;
        ink(g, 6, s.colour, s.alpha);
        out.Array(0);
        float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        if (s.alpha <= 0 || !IsNear(r, from, kMarkMetres * 2) || !OnView(r, from, x1, y1) || !OnView(r, to, x2, y2)) return;
        const float dx = (x2 - x1) * kDesignWidth, dy = (y2 - y1) * kDesignHeight, long_ = std::sqrt(dx * dx + dy * dy);
        if (long_ < 0.5f) return;
        const float ax = -dy / long_ / kDesignWidth, ay = dx / long_ / kDesignHeight;
        s.kind = Shape::Area;
        s.part = true;
        s.points = {x1 + ax, y1 + ay, x2 + ax, y2 + ay, x2 - ax, y2 - ay, x1 - ax, y1 - ay};
        AddShape(std::move(s));
    });
}

// ---------------------------------------------------------------- all together

/// A function that does nothing here says so once in the log of the resource, and answers what lets it go on.
inline void World::DefineIdle() {
    for (const Idle& idle : kIdle) {
        std::string name;
        for (const char* c = idle.names;; ++c) {
            if (*c != ' ' && *c != 0) { name += *c; continue; }
            if (!name.empty()) {
                idleIds_[name] = int64_t(functions_.size());
                functions_.push_back([this, &idle, name](Resource& r, mp::Reader&, mp::Writer& out) {
                    if (r.idle.insert(name).second) Say(r, 0, name + " does nothing here: " + idle.why);
                    AnswerIdle(idle, out);
                });
            }
            name.clear();
            if (*c == 0) break;
        }
    }
}

inline std::string World::IdleList() {
    std::map<std::string, std::string> why;
    for (const Idle& idle : kIdle) {
        std::istringstream names(idle.names);
        for (std::string name; names >> name;) why[name] = idle.why;
    }
    std::string text;
    for (const auto& w : why) text += w.first + ": " + w.second + "\n";
    return text;
}

/// A script of the server moves somebody of this computer, or what this computer moves for the rest: a name of this list and its arguments,
/// where a pair is an entity (zero and a player, or one and its number of the network). One that is not here is nobody's fault.
inline void World::Obey(const Bytes& order) {
    static const std::set<std::string> kKnown = {"SetEntityCoords", "SetEntityHeading", "FreezeEntityPosition", "SetPedArmour", "GiveWeaponToPed", "RemoveWeaponFromPed", "RemoveAllPedWeapons", "SetPedAmmo", "ClearPedTasks", "ClearPedTasksImmediately",
        "TaskWarpPedIntoVehicle", "SetPedIntoVehicle", "SetVehicleDoorsLocked", "SetVehicleColours", "SetVehicleCustomPrimaryColour", "SetVehicleCustomSecondaryColour",
        "SetVehicleFuelLevel", "SetPlayerWantedLevel", "ClearPlayerWantedLevel",
        "TaskGoToCoordAnyMeans", "TaskGoToEntity", "TaskEnterVehicle", "TaskLeaveAnyVehicle", "TaskCombatPed", "TaskStandStill", "TaskHandsUp", "TaskTurnPedToFaceEntity", "TaskTurnPedToFaceCoord",
        "TaskVehicleDriveToCoord", "TaskVehicleDriveWander"};
    std::string name;
    try {
        mp::Reader a(order);
        const size_t count = a.Array();
        if (count < 2) return;
        name = a.Text();
        if (kKnown.count(name) == 0) return;
        mp::Writer args;
        args.Array(count - 1);
        for (size_t i = 1; i < count; ++i) {
            if (!a.NextIsList()) { args.Raw(a.Raw()); continue; }
            if (a.Array() != 2) return;
            const int64_t kind = a.Int(), number = a.Int();
            if (number <= 0 || number > UINT32_MAX) return;
            const auto player = players_.find(uint32_t(number));
            const abi::NativeHandle h = kind != 0 ? game_.EntityOf(uint32_t(number)) : uint32_t(number) == self_ ? game_.LocalPed() : player != players_.end() ? game_.PedOf(player->second.id) : abi::NativeHandle{};
            if (!h.IsValid()) return;
            args.Int(HandleOf(h));
        }
        const auto own = fivemIds_.find(name);
        mp::Writer out;
        mp::Reader again(args.Data());
        again.Array();
        functions_[Allowed(size_t(own != fivemIds_.end() ? own->second : functionIds_.at(name)))](server_side_, again, out);
    } catch (const std::exception& e) { game_.Log(1, "scripts", "the server asked for " + name + ": " + e.what()); }
}

inline void World::ForgetFiveM(uint32_t instance) {
    if (holder_ == int64_t(instance)) holder_ = -1;
    if (filming_ == int64_t(instance)) filming_ = -1;
    ForgetMarks(instance);
    if (list_.owner == instance) EndList(false);
    list_.answers.erase(instance);
    fivem_.erase(instance);
    for (auto it = labels_.begin(); it != labels_.end();) it = it->second.first == instance ? labels_.erase(it) : std::next(it);
    if (help_.owner == instance) help_ = {};
    if (print_.owner == instance) print_ = {};
    if (fade_.owner == instance && fade_.to > 0) FadeTo(0, 500, 0);
    ForgetWeather(instance);
    ForgetClothes(instance);
    ForgetDoors(instance);
    ForgetSeat(instance);
}

inline void World::DefineFiveMGame() {
    DefineControls();
    DefineBones();
    DefineTexts();
    DefineFades();
    DefineWeather();
    DefineMap();
    DefinePoints();
    DefineList();
    DefineCars();
    DefineClips();
    DefinePolice();
    DefineShops();
    DefineClothes();
    DefineDoors();
    DefinePlaced();
    DefineBodies();
    DefineTasks();
    DefineSeats();
    DefineSight();
    DefineShapes();
    DefineLanding();
    DefineWorkshop();
    DefineThings();
    DefinePlaces();
    DefineCity();
    DefineStreets();
    DefinePlates();
    DefineSounds();
    DefineMotions();
    DefinePhotos();
    DefineIdle();
    // The rounds of a weapon are kept by their kind.
    DefineFiveM("SetPedAmmo", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.size() < 3) throw mp::Error("SetPedAmmo: somebody, a weapon and how many");
        mp::Writer ask;
        ask.Array(2).Int(g[0].AsInt());
        if (g[1].type == detail::Given::Text) ask.Text(g[1].s); else ask.Int(g[1].AsInt());
        const Bytes got = Ask(r, "GetPedAmmoTypeFromWeapon", ask.Data());
        mp::Reader kind(got);
        if (kind.Array() != 0) Ask(r, "SetPedAmmoByType", mp::Writer().Array(3).Int(g[0].AsInt()).Int(kind.Int()).Int(g[2].AsInt()).Take());
        out.Array(0);
    });
}

}  // namespace scarlett::script
