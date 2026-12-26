// SPDX-License-Identifier: Apache-2.0
// The voice for the scripts, with the names of Mumble that FiveM uses. The server decides whom each voice reaches; here a script says
// which channel this player is in, which ones it hears and whom it speaks to, and the server is told. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// After a change, and not more than ten times each second.
inline void World::ApplyVoice() {
    if (!open_ || !linesChanged_ || now_ < linesAt_ + 100) return;
    linesChanged_ = false;
    linesAt_ = now_;
    static const VoiceLines::Target kNobody;
    const auto t = lines_.targets.find(lines_.target);
    const VoiceLines::Target& to = lines_.target == 0 || t == lines_.targets.end() ? kNobody : t->second;
    mp::Writer w;
    w.Array(4).Int(lines_.channel);
    for (const std::set<int64_t>* set : std::initializer_list<const std::set<int64_t>*>{&lines_.listens, &to.channels, &to.players}) { w.Array(set->size()); for (const int64_t n : *set) w.Int(n); }
    if (w.Data() != linesTold_) {
        linesTold_ = w.Data();
        Message m;
        m.kind = MessageKind::ClientEvent;
        m.name = kVoiceEvent;
        m.data = linesTold_;
        Send(m);
    }
    std::map<std::string, VoiceTone> tones;
    for (const auto& kv : lines_.tones) if (const auto p = players_.find(uint32_t(kv.first)); p != players_.end()) tones[p->second.id] = kv.second;
    game_.VoiceTones(tones);
}

inline void World::DefineVoice() {
    // The one that touches it last answers for it: when it stops, the voice goes back to how it was.
    const auto change = [this](Resource& r) { lines_.owner = r.instance; linesChanged_ = true; };
    const auto channel = [](mp::Reader& a) { const int64_t n = a.Int(); if (n < 0 || n > 1000000) throw mp::Error("a channel is a number from 0 up to 1000000"); return n; };
    const auto within = [](std::set<int64_t>& set, int64_t n) { if (n > 0 && (set.size() < 64 || set.count(n) != 0)) set.insert(n); };

    for (const char* name : {"MumbleSetVoiceChannel", "NetworkSetVoiceChannel"})
        Define(name, [=](Resource& r, mp::Reader& a, mp::Writer& out) { lines_.channel = channel(a); change(r); out.Array(0); });
    for (const char* name : {"MumbleClearVoiceChannel", "NetworkClearVoiceChannel"})
        Define(name, [=](Resource& r, mp::Reader&, mp::Writer& out) { lines_.channel = 0; change(r); out.Array(0); });
    Define("MumbleAddVoiceChannelListen", [=](Resource& r, mp::Reader& a, mp::Writer& out) { within(lines_.listens, channel(a)); change(r); out.Array(0); });
    Define("MumbleRemoveVoiceChannelListen", [=](Resource& r, mp::Reader& a, mp::Writer& out) { lines_.listens.erase(channel(a)); change(r); out.Array(0); });
    Define("MumbleDoesChannelExist", [=](Resource&, mp::Reader& a, mp::Writer& out) { channel(a); out.Array(1).Bool(true); });
    Define("MumbleCreateChannel", [=](Resource&, mp::Reader& a, mp::Writer& out) { channel(a); out.Array(0); });
    Define("MumbleGetVoiceChannelFromServerId", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        uint32_t n = 0;
        out.Array(1);
        if (!PlayerAt(a, n)) { out.Int(-1); return; }
        if (n == self_) { out.Int(lines_.channel); return; }
        const Bytes v = BagGet(kPlayerBag + std::to_string(n), "assignedChannel");  // as pma-voice tells the others
        if (v.empty() || v[0] == mp::kNil) out.Int(0); else out.Raw(v);
    });

    // A target is a list with a number: of channels and of players. The one that is chosen counts; 0 is only who is near.
    const auto target = [=](mp::Reader& a) -> VoiceLines::Target& {
        const int64_t n = a.Int();
        if (n < 0 || n > 31) throw mp::Error("a target is a number from 0 to 31");
        return lines_.targets[n];
    };
    Define("MumbleSetVoiceTarget", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        const int64_t n = a.Int();
        if (n < 0 || n > 31) throw mp::Error("a target is a number from 0 to 31");
        lines_.target = n;
        change(r);
        out.Array(0);
    });
    Define("MumbleClearVoiceTarget", [=](Resource& r, mp::Reader& a, mp::Writer& out) { target(a) = {}; change(r); out.Array(0); });
    Define("MumbleClearVoiceTargetChannels", [=](Resource& r, mp::Reader& a, mp::Writer& out) { target(a).channels.clear(); change(r); out.Array(0); });
    Define("MumbleClearVoiceTargetPlayers", [=](Resource& r, mp::Reader& a, mp::Writer& out) { target(a).players.clear(); change(r); out.Array(0); });
    Define("MumbleAddVoiceTargetChannel", [=](Resource& r, mp::Reader& a, mp::Writer& out) { auto& t = target(a); within(t.channels, channel(a)); change(r); out.Array(0); });
    Define("MumbleRemoveVoiceTargetChannel", [=](Resource& r, mp::Reader& a, mp::Writer& out) { auto& t = target(a); t.channels.erase(channel(a)); change(r); out.Array(0); });
    for (const char* name : {"MumbleAddVoiceTargetPlayer", "MumbleAddVoiceTargetPlayerByServerId"})
        Define(name, [=](Resource& r, mp::Reader& a, mp::Writer& out) { auto& t = target(a); within(t.players, a.Int()); change(r); out.Array(0); });
    for (const char* name : {"MumbleRemoveVoiceTargetPlayer", "MumbleRemoveVoiceTargetPlayerByServerId"})
        Define(name, [=](Resource& r, mp::Reader& a, mp::Writer& out) { auto& t = target(a); t.players.erase(a.Int()); change(r); out.Array(0); });

    // How each one sounds here: with the same volume from anywhere, or as through a radio.
    for (const char* name : {"MumbleSetVolumeOverride", "MumbleSetVolumeOverrideByServerId"})
        Define(name, [=](Resource& r, mp::Reader& a, mp::Writer& out) {
            uint32_t n = 0;
            const bool there = PlayerAt(a, n);
            const double v = a.Number();
            if (there) { lines_.tones[n].volume = v < 0 ? -1.0f : float((std::min)(v, 1.5)); change(r); }
            out.Array(0);
        });
    // The only effect that there is here is the one of a radio. A submix that a script made without it changes nothing.
    Define("CreateAudioSubmix", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        a.Skip();
        if (submixes_.size() >= 64) throw mp::Error("too many submixes");
        submixes_.push_back(false);
        out.Array(1).Int(int64_t(submixes_.size()));
    });
    Define("SetAudioSubmixEffectRadioFx", [=](Resource& r, mp::Reader& a, mp::Writer& out) { const int64_t n = a.Int(); if (n > 0 && n <= int64_t(submixes_.size())) { submixes_[size_t(n - 1)] = true; change(r); } out.Array(0); });
    for (const char* name : {"SetAudioSubmixEffectParamInt", "SetAudioSubmixEffectParamFloat", "AddAudioSubmixOutput", "SetAudioSubmixOutputVolumes", "MumbleSetAudioInputIntent", "MumbleSetServerAddress"})
        Define(name, [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(0); });
    Define("MumbleSetSubmixForServerId", [=](Resource& r, mp::Reader& a, mp::Writer& out) {
        uint32_t n = 0;
        const bool there = PlayerAt(a, n);
        const int64_t s = a.Int();
        if (there) { lines_.tones[n].radio = s > 0 && s <= int64_t(submixes_.size()) && submixes_[size_t(s - 1)]; change(r); }
        out.Array(0);
    });

    for (const char* name : {"MumbleSetActive", "NetworkSetVoiceActive"})
        Define(name, [=](Resource& r, mp::Reader& a, mp::Writer& out) { game_.VoiceGate(lines_.active = a.Truth()); change(r); out.Array(0); });
    Define("MumbleIsActive", [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool(lines_.active); });
    // Of the controls that a script can press in FiveM, here only the one to speak: this game has no numbers for the others.
    Define("SetControlNormal", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        a.Skip();
        if (a.Int() == 249 && a.Number() > 0.5) game_.HoldTalk();
        out.Array(0);
    });
    Define("GetVimpVoiceState", [this](Resource&, mp::Reader&, mp::Writer& out) {
        const VoiceNow v = game_.Voice();
        out.Array(1);
        if (!v.on || !(Hud() & kHudVoice)) { out.Nil(); return; }
        out.Map(10).Text("mode").Text(v.open ? "open" : "ptt").Text("key").Text(v.key).Text("talking").Bool(v.talking).Text("muted").Bool(!lines_.active)
            .Text("serverMuted").Bool(v.muted).Text("monitor").Bool(false).Text("micLevel").Number(v.level).Text("ackAgo").Int(-1).Text("heardBy").Int(0)
            .Text("channel").Int(lines_.channel);
    });
}

}  // namespace scarlett::script
