// SPDX-License-Identifier: Apache-2.0
// The sounds of the resources: which file, from where and how loud. See SoundMix.h. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// What a script may say of a sound. What it does not say stays as it was.
inline void World::ReadHow(mp::Reader& a, Noise& n, double& from, int& fadeMs) {
    if (a.NextIsNil()) { if (!a.End()) a.Skip(); return; }
    for (size_t left = a.NextIsMap() ? a.Map() : a.Array(); left > 0; --left) {
        const std::string what = a.NextIsText() ? a.Text() : (a.Skip(), std::string());
        if (what == "at" || what == "coords") {
            mp::Vec v;
            if (a.NextIsVector()) v = a.Vector();
            else if (a.NextIsList()) { const size_t k = a.Array(); double p[3]{}; for (size_t i = 0; i < k; ++i) if (i < 3) p[i] = a.Number(); else a.Skip(); v = {p[0], p[1], p[2]}; }
            else if (!a.Truth()) { n.how.placed = false; n.entity = 0; continue; }  // false: from nowhere
            else throw mp::Error("at: a place is a vector3");
            if (!(std::fabs(v.x) <= places::kFarthest && std::fabs(v.y) <= places::kFarthest && std::fabs(v.z) <= places::kFarthest)) throw mp::Error("at: that place is not in the world");
            n.how.at = {float(v.x), float(v.y), float(v.z)};
            n.how.placed = true;
            n.entity = 0;
        }
        else if (what == "entity") { n.entity = a.NextIsNil() ? (a.Skip(), 0) : a.Int(); n.how.placed = n.how.placed || n.entity != 0; }
        else if (what == "volume") n.how.volume = float(a.Number());
        else if (what == "range") n.how.metres = float(a.Number());
        else if (what == "loop") n.how.loop = a.Truth();
        else if (what == "paused") n.how.paused = a.Truth();
        else if (what == "from") from = a.Number();
        else if (what == "fade") { const double ms = a.Number(); fadeMs = ms >= 0 && ms <= 10000 ? int(ms) : fadeMs; n.how.fadeMs = (std::max)(1, fadeMs); }
        else a.Skip();
    }
}

/// The file that a script names: one of its own, or "@resource/path" for the one of another, that also has to have it in its files.
inline const PackageFile* World::SoundNamed(Resource& r, std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    Resource* who = &r;
    if (!name.empty() && name[0] == '@') {
        const size_t cut = name.find('/');
        if (cut == std::string::npos) return nullptr;
        who = Find(name.substr(1, cut - 1));
        name.erase(0, cut + 1);
    }
    while (name.compare(0, 2, "./") == 0 || (!name.empty() && name[0] == '/')) name.erase(0, name[0] == '/' ? 1 : 2);
    return who ? who->package->Find(name) : nullptr;
}

inline void World::DefineSounds() {
    // (file, { at, entity, range, volume, loop, from, fade, paused }). Its number, or nothing when that file is not there.
    Define("ScarlettPlaySound", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string name = a.Text();
        Noise n;
        n.instance = r.instance;
        n.name = name;
        double from = 0;
        int fade = n.how.fadeMs;
        ReadHow(a, n, from, fade);
        n.from = from;
        out.Array(1);
        const auto no = [&](const std::string& why) { if (noiseTold_.insert(r.id + "|" + name).second && noiseTold_.size() < 500) Say(r, 1, "ScarlettPlaySound: " + name + ": " + why); out.Nil(); };
        const PackageFile* const f = SoundNamed(r, name);
        if (!f) return no("it is not in the files of its fxmanifest.lua");
        if (!SoundsOn() || !game_.Sounds()) { out.Nil(); return; }
        if (noises_.size() >= sound::kMostSounds || std::count_if(noises_.begin(), noises_.end(), [&](const auto& x) { return x.second.instance == r.instance; }) >= int64_t(sound::kMostOfOne))
            return no("there are already " + std::to_string(sound::kMostOfOne) + " sounds of this resource. ScarlettStopSound takes one away");
        const int64_t id = ++lastNoise_;
        if (!shelf_.Want(id, f->sha, f->bytes)) return no("too many sounds were asked for at once");
        n.askedAt = now_;
        noises_[id] = std::move(n);
        out.Int(id);
    });
    // (number, { the same }). Only the ones of this resource.
    Define("ScarlettChangeSound", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto it = noises_.find(a.Int());
        const bool mine = it != noises_.end() && it->second.instance == r.instance;
        out.Array(1).Bool(mine);
        if (!mine) return;
        Noise& n = it->second;
        double from = -1;
        int fade = n.how.fadeMs;
        ReadHow(a, n, from, fade);
        if (n.loading) { if (from >= 0) n.from = from; return; }
        if (sound::Mix* const mix = game_.Sounds()) { mix->Change(it->first, n.how); if (from >= 0) mix->Seek(it->first, from); }
    });
    Define("ScarlettStopSound", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto it = noises_.find(a.Int());
        const double fade = a.NextIsNil() ? 30.0 : a.Number();
        const bool mine = it != noises_.end() && it->second.instance == r.instance;
        out.Array(1).Bool(mine);
        if (!mine) return;
        if (sound::Mix* const mix = game_.Sounds()) mix->Stop(it->first, fade > 0 && fade <= 10000 ? int(fade) : 30);
        noises_.erase(it);
    });
    // (number). Nothing once it is over.
    Define("ScarlettSoundState", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto it = noises_.find(a.Int());
        sound::Mix* const mix = game_.Sounds();
        sound::Mix::State s;
        out.Array(1);
        if (it == noises_.end() || !mix || (!it->second.loading && !mix->Now(it->first, s))) { out.Nil(); return; }
        const Noise& n = it->second;
        out.Map(5).Text("state").Text(n.loading ? "loading" : s.paused ? "paused" : "playing").Text("seconds").Number(n.loading ? n.from : s.seconds)
            .Text("length").Number(s.length).Text("volume").Number(n.how.volume).Text("heard").Bool(s.heard);
    });
    // (name, without its folder nor its ending). Where some resource has it, as ScarlettPlaySound takes it.
    Define("ScarlettFindSound", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const std::string want = Lower(a.Text());
        out.Array(1);
        const auto in = [&](const Resource& who) -> std::string {
            for (const PackageFile& f : who.package->files) {
                const size_t cut = f.path.rfind('/'), dot = f.path.rfind('.');
                const size_t begin = cut == std::string::npos ? 0 : cut + 1;
                if (dot == std::string::npos || dot < begin) continue;
                const std::string ending = Lower(f.path.substr(dot));
                if ((ending == ".ogg" || ending == ".opus" || ending == ".wav") && Lower(f.path.substr(begin, dot - begin)) == want) return "@" + who.id + "/" + f.path;
            }
            return {};
        };
        std::string found = in(r);
        for (auto it = resources_.begin(); found.empty() && it != resources_.end(); ++it) found = in(**it);
        if (found.empty()) out.Nil(); else out.Text(found);
    });
}

inline bool World::SoundsOn() const {
    const auto said = convars_.find("scarlett_sounds");
    return said == convars_.end() || Lower(said->second) != "off";
}

inline void World::StepSounds() {
    sound::Mix* const mix = game_.Sounds();
    if (!mix) return;
    if (!SoundsOn()) { if (!noises_.empty()) ClearSounds(); return; }
    for (sound::Shelf::Ready& ready : shelf_.Take()) {
        const auto it = noises_.find(ready.ticket);
        if (it == noises_.end()) continue;
        Noise& n = it->second;
        std::string why = ready.why;
        if (why.empty() && ready.clip->opus && !mix->OpensOpus()) why = "scarlett_opus.dll is missing in this computer, and only the WAV are heard";
        // One that began some seconds ago for everybody goes on from where the others hear it.
        const double from = n.from > 0 ? n.from + double(now_ - n.askedAt) / 1000.0 : 0.0;
        if (n.entity != 0) PlaceNoise(n);
        if (why.empty() && mix->Start(it->first, n.instance, ready.clip, n.how, from)) { n.loading = false; continue; }
        if (Resource* const r = Find(n.instance); r && !why.empty() && noiseTold_.insert(r->id + "|" + n.name).second && noiseTold_.size() < 500) {
            Say(*r, 1, n.name + ": " + why);
            Report(r->id, 1, n.name + ": " + why);
        }
        noises_.erase(it);
    }
    for (auto it = noises_.begin(); it != noises_.end();) {
        Noise& n = it->second;
        sound::Mix::State s;
        if (n.loading) { ++it; continue; }
        if (!mix->Now(it->first, s)) { it = noises_.erase(it); continue; }
        // It goes with the car or the person that has it, and ends with them.
        if (n.entity != 0) { if (PlaceNoise(n)) mix->Move(it->first, n.how.at); else { mix->Stop(it->first, 200); it = noises_.erase(it); continue; } }
        ++it;
    }
}

inline bool World::PlaceNoise(Noise& n) {
    const abi::NativeHandle h = EntityAt(n.entity);
    if (!h.IsValid() || !game_.Exists(h)) return false;
    const Bytes got = Ask(server_side_, "GetEntityCoords", mp::Writer().Array(1).Int(n.entity).Take());
    mp::Reader a(got);
    if (a.Array() == 0 || !a.NextIsVector()) return false;
    const mp::Vec at = a.Vector();
    if (!std::isfinite(at.x + at.y + at.z)) return false;
    n.how.at = {float(at.x), float(at.y), float(at.z)};
    return true;
}

inline void World::ForgetSounds(uint32_t instance) {
    for (auto it = noises_.begin(); it != noises_.end();) it = it->second.instance == instance ? noises_.erase(it) : std::next(it);
    if (sound::Mix* const mix = game_.Sounds()) mix->Forget(instance);
}

inline void World::ClearSounds() {
    noises_.clear();
    noiseTold_.clear();
    shelf_.Clear();
    if (sound::Mix* const mix = game_.Sounds()) mix->Clear();
}

/// "/sounds", "/sounds 40", "/sounds off". What the player says is over what any resource says, and stays for the next day.
inline bool World::SoundOrders(const std::string& line) {
    const std::vector<std::string> words = Words(line);
    sound::Mix* const mix = game_.Sounds();
    if (!mix || words.empty() || Lower(words[0]) != "sounds") return false;
    if (words.size() > 1) {
        const std::string what = Lower(words[1]);
        char* end = nullptr;
        const double n = std::strtod(what.c_str(), &end);
        const bool number = end != what.c_str() && (*end == 0 || std::strcmp(end, "%") == 0) && n >= 0 && n <= 100;
        if (what == "on" || what == "off" || number) {
            const int percent = what == "on" ? 100 : what == "off" ? 0 : int(n + 0.5);
            mix->Choose(float(percent) / 100.0f);
            game_.KeepSounds(percent);
        }
    }
    std::map<std::string, int> whose;
    for (const auto& kv : noises_) if (const Resource* const r = Find(kv.second.instance)) ++whose[r->id];
    std::string now;
    for (const auto& w : whose) now += (now.empty() ? "" : ", ") + w.first + " (" + std::to_string(w.second) + ")";
    SayInChat("", i18n::Tr("The sounds of the resources are at ", "Los sonidos de los recursos est\xC3\xA1n al ") + std::to_string(int(mix->Chosen() * 100.0f + 0.5f)) + "%"
        + (SoundsOn() ? "" : i18n::Tr(", and this server has them off", ", y este servidor los tiene apagados"))
        + ". " + (now.empty() ? i18n::Tr("There is none now", "Ahora no hay ninguno") : i18n::Tr("Now: ", "Ahora: ") + now) + ". /sounds 0-100");
    return true;
}

}  // namespace scarlett::script
