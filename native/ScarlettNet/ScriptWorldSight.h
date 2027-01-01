// SPDX-License-Identifier: Apache-2.0
// What the scripts do to the screen of this player's game: the panels of the game hidden one by one, its effects and its colour filters,
// and who shows a camera of their own. All of it goes back to how the game has it when the resource stops. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {

/// The game keeps its effects only by their hash. These are the ones that others saw change the screen: the first eight are red splashes,
/// which end by themselves in about three seconds.
inline constexpr uint32_t kEffects[] = {0x9FCA3277, 0xBE516F85, 0x83B67A50, 0x712C553C, 0x1B9F0455, 0x6BE3A4F1, 0x0A3A61A0, 0x06705A0C, 0x365A2BF1, 0x6F091D4E, 0x50B8E0AE, 0x8DAA5A90};
/// And the filters, by their name. The last one makes the clouds run.
inline constexpr const char* kFilters[] = {"MKU_drugtrip_intro", "POSTFX_DRUG_cokeGOOD", "Drug_Mandy_Spangled", "timelapse_sleep"};
inline constexpr uint64_t kEffectMs = 3000, kPanelMs = 100;
inline constexpr float kFilterStrength = 0.5f;  // the one that was seen

/// The effect of GTA V with that name, in this game: 1 a red splash, 2 a filter, 0 there is none like it.
inline int LikeGtaV(const std::string& lower) {
    if (lower.find("deathfail") == 0) return 1;
    return lower.find("drug") != std::string::npos || lower.find("peyote") != std::string::npos ? 2 : 0;
}
inline bool Truth(const std::vector<Given>& g, size_t i, bool otherwise) { return i >= g.size() || g[i].type == Given::Nil ? otherwise : g[i].type == Given::Text || g[i].AsNumber() != 0; }

}  // namespace detail

// ---------------------------------------------------------------- the panels of the game

inline uint32_t World::PanelsOut() const {
    uint32_t out = 0;
    if (!TurnedOff("ScarlettHideHud")) for (const auto& p : panelsOf_) out |= p.second;
    if (radarOf_ != 0 && !TurnedOff("DisplayRadar")) out |= hud::PanelBit(hud::PanelNamed("minimap"));
    if (hudOf_ != 0 && !TurnedOff("DisplayHud")) out |= hud::kEveryPanel & ~hud::PanelBit(hud::PanelNamed("minimap"));
    for (uint32_t i = 0; i < hud::kPanelCount; ++i) if (now_ < panelUntil_[i]) out |= 1u << i;
    return out;
}

/// A script that asks in each frame may miss one: the panel waits a little before it comes back, and does not blink.
inline void World::HidePanelsNow(uint32_t panels) {
    for (uint32_t i = 0; i < hud::kPanelCount; ++i) if ((panels >> i & 1) != 0) panelUntil_[i] = now_ + detail::kPanelMs;
}

// ---------------------------------------------------------------- the effects and the filters

inline bool World::PlayEffect(uint32_t instance, uint32_t effect) {
    if (std::find(std::begin(detail::kEffects), std::end(detail::kEffects), effect) == std::end(detail::kEffects)) return false;
    Effect& e = effects_[effect];
    const bool first = e.who.empty();
    e.who.insert(instance);
    if (!first && now_ - e.at < detail::kEffectMs) return true;
    const auto one = [&] { return mp::Writer().Array(1).Int(int64_t(effect)).Take(); };
    if (!first) Ask(server_side_, "AnimpostfxStopStackhashPostfx", one());
    Ask(server_side_, "AnimpostfxPlayTag", one());
    e.at = now_;
    return true;
}

inline void World::EndEffects(uint32_t instance) {
    for (auto it = effects_.begin(); it != effects_.end();) {
        if (it->second.who.erase(instance) == 0 || !it->second.who.empty()) { ++it; continue; }
        Ask(server_side_, "AnimpostfxStopStackhashPostfx", mp::Writer().Array(1).Int(int64_t(it->first)).Take());
        it = effects_.erase(it);
    }
}

/// The game shows one filter: the one of whoever asked last, and the one before it when that one goes.
inline void World::PutFilter(const Filter& f) {
    const auto mine = std::find_if(filters_.begin(), filters_.end(), [&](const Filter& o) { return o.instance == f.instance; });
    if (mine != filters_.end()) *mine = f; else filters_.push_back(f);
}
inline void World::EndFilter(uint32_t instance) {
    filters_.erase(std::remove_if(filters_.begin(), filters_.end(), [&](const Filter& f) { return f.instance == instance; }), filters_.end());
}

inline void World::StepSight() {
    if (const uint32_t out = PanelsOut(); out != panelsTold_) game_.HidePanels(panelsTold_ = out);
    if (filters_.empty() && filterTold_.hash == 0) return;
    filters_.erase(std::remove_if(filters_.begin(), filters_.end(), [&](const Filter& f) { return f.until != 0 && now_ >= f.until; }), filters_.end());
    const Filter wanted = filters_.empty() || TurnedOff("ScarlettScreenFilter") ? Filter{} : filters_.back();
    if (wanted.hash == filterTold_.hash && wanted.strength == filterTold_.strength) return;
    filterTold_ = wanted;
    if (wanted.hash == 0) { Ask(server_side_, "ClearTimecycleModifier", mp::Writer().Array(0).Take()); return; }
    Ask(server_side_, "SetTransitionTimecycleModifier", mp::Writer().Array(2).Int(int64_t(wanted.hash)).Number(wanted.seconds).Take());
    Ask(server_side_, "SetTimecycleModifierStrength", mp::Writer().Array(1).Number(wanted.strength).Take());
}

inline void World::ForgetSight(uint32_t instance) {
    panelsOf_.erase(instance);
    if (radarOf_ == instance) radarOf_ = 0;
    if (hudOf_ == instance) hudOf_ = 0;
    panelUntil_ = {};  // who still wants them out asks again in the next frame
    EndEffects(instance);
    EndFilter(instance);
    StepSight();
}

// ---------------------------------------------------------------- what the scripts call

inline void World::DefineSight() {
    using detail::Given;
    // (a panel, several of them or 'all', whether it is hidden): false when this game cannot.
    DefinePlace("ScarlettHideHud", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        size_t names = 0;
        uint32_t panels = 0;
        for (; names < g.size() && g[names].type == Given::Text; ++names) {
            const std::string name = Lower(g[names].s);
            const uint32_t bit = name == "all" ? hud::kEveryPanel : hud::PanelBit(hud::PanelNamed(name));
            if (bit != 0) { panels |= bit; continue; }
            std::string all;
            for (const auto& p : hud::kPanels) all += std::string(p.name) + ", ";
            throw mp::Error("ScarlettHideHud: there is no panel called '" + g[names].s + "'. They are " + all + "and 'all'");
        }
        if (names == 0) throw mp::Error("ScarlettHideHud: the name of a panel, and whether it is hidden");
        uint32_t& mine = panelsOf_[r.instance];
        if (detail::Truth(g, names, true)) mine |= panels; else mine &= ~panels;
        out.Array(1).Bool(game_.HidesPanels());
    });
    DefinePlace("ScarlettGetHudParts", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const bool can = game_.HidesPanels();
        out.Array(1).Array(can ? hud::kPanelCount : 0);
        if (can) for (const auto& p : hud::kPanels) out.Text(p.name);
    });
    const auto lasting = [this](const char* name, uint32_t World::* whose) {
        DefineFiveM(name, [this, whose](Resource& r, mp::Reader& a, mp::Writer& out) {
            this->*whose = detail::Truth(detail::Flatten(a), 0, true) ? 0 : r.instance;
            out.Array(0);
        });
    };
    lasting("DisplayRadar", &World::radarOf_);
    lasting("DisplayHud", &World::hudOf_);
    DefineFiveM("IsRadarHidden", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool((PanelsOut() & hud::PanelBit(hud::PanelNamed("minimap"))) != 0); });
    DefineFiveM("IsHudHidden", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(hudOf_ != 0); });
    DefineFiveM("HideHudAndRadarThisFrame", [this](Resource&, mp::Reader&, mp::Writer& out) { HidePanelsNow(hud::kEveryPanel); out.Array(0); });
    DefineFiveM("HideHudComponentThisFrame", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const int64_t component = g.empty() ? 0 : g[0].AsInt();
        const uint32_t panels = hud::OfGtaV(component);
        if (panels == 0 && r.idle.size() < 512 && r.idle.insert("hud " + std::to_string(component)).second) Say(r, 0, "HideHudComponentThisFrame: this game has no panel like the " + std::to_string(component) + " of GTA V");
        HidePanelsNow(panels);
        out.Array(0);
    });

    // (an effect by its hash, or 'hurt'): without one, the ones of the resource end.
    DefinePlace("ScarlettScreenEffect", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.empty() || g[0].type == Given::Nil) { EndEffects(r.instance); out.Array(1).Bool(true); return; }
        const uint32_t effect = g[0].type != Given::Text ? uint32_t(g[0].AsInt()) : Lower(g[0].s) == "hurt" ? detail::kEffects[0] : detail::Joaat(g[0].s);
        out.Array(1).Bool(PlayEffect(r.instance, effect));
    });
    // (a filter, how much of it from 0 to 1, in how many seconds): without one, the one of the resource goes.
    DefinePlace("ScarlettScreenFilter", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.empty() || g[0].type == Given::Nil) { EndFilter(r.instance); out.Array(1).Bool(true); return; }
        const uint32_t hash = g[0].type == Given::Text ? detail::Joaat(g[0].s) : uint32_t(g[0].AsInt());
        const bool known = std::any_of(std::begin(detail::kFilters), std::end(detail::kFilters), [&](const char* f) { return detail::Joaat(f) == hash; });
        if (known) PutFilter(Filter{r.instance, hash, float(std::clamp(detail::NumberAt(g, 1, detail::kFilterStrength), 0.0, 1.0)), float(std::clamp(detail::NumberAt(g, 2, 0.5), 0.0, 10.0))});
        out.Array(1).Bool(known);
    });
    for (const char* name : {"StartScreenEffect", "AnimpostfxPlay"})
        DefineFiveM(name, [this, name](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            const std::string wanted = g.empty() ? std::string() : detail::TextOf(g[0]);
            const double ms = std::clamp(detail::NumberAt(g, 1), 0.0, 3600000.0);
            const int like = detail::LikeGtaV(Lower(wanted));
            if (like == 1) PlayEffect(r.instance, detail::kEffects[0]);
            else if (like == 2) PutFilter(Filter{r.instance, detail::Joaat(detail::kFilters[0]), detail::kFilterStrength, 0.5f, ms > 0 && !detail::Truth(g, 2, false) ? now_ + uint64_t(ms) : 0});
            else if (r.idle.size() < 512 && r.idle.insert("effect " + wanted).second) Say(r, 0, std::string(name) + ": this game has no effect like '" + wanted + "' of GTA V");
            out.Array(0);
        });
    for (const char* name : {"StopScreenEffect", "AnimpostfxStop"})
        DefineFiveM(name, [this](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            const int like = g.empty() ? 0 : detail::LikeGtaV(Lower(detail::TextOf(g[0])));
            if (like == 1) EndEffects(r.instance); else if (like == 2) EndFilter(r.instance);
            out.Array(0);
        });
    DefineFiveM("StopAllScreenEffects", [this](Resource& r, mp::Reader&, mp::Writer& out) { EndEffects(r.instance); EndFilter(r.instance); out.Array(0); });
    for (const char* name : {"AnimpostfxIsRunning", "GetScreenEffectIsActive"})
        DefineFiveM(name, [this](Resource& r, mp::Reader& a, mp::Writer& out) {
            const auto g = detail::Flatten(a);
            const int like = g.empty() ? 0 : detail::LikeGtaV(Lower(detail::TextOf(g[0])));
            const bool splash = std::any_of(effects_.begin(), effects_.end(), [&](const auto& e) { return e.second.who.count(r.instance) != 0 && now_ - e.second.at < detail::kEffectMs; });
            const bool filter = std::any_of(filters_.begin(), filters_.end(), [&](const Filter& f) { return f.instance == r.instance; });
            out.Array(1).Bool(like == 1 ? splash : like == 2 && filter);
        });

    // The name of the resource that shows a camera of its own, "character" while the player makes theirs, or nil.
    Define("ScarlettGetCameraOwner", [this](Resource&, mp::Reader&, mp::Writer& out) {
        out.Array(1);
        if (game_.MakesCharacter()) { out.Text("character"); return; }
        const Resource* r = filming_ >= 0 ? Find(uint32_t(filming_)) : nullptr;
        if (r) out.Text(r->id); else out.Nil();
    });
}

}  // namespace scarlett::script
