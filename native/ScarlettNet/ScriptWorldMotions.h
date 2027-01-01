// SPDX-License-Identifier: Apache-2.0
// The movements that a resource brings in .bvh files, on its player or on a character that a script made. They go on the body itself, so the
// posture that travels already has them: the others need neither the file nor the resource. See MotionFile.h. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
constexpr uint64_t kMotionWaitMs = 15000, kMotionCheckMs = 100;
constexpr size_t kMotionsMost = 24;
/// Metres from the ground to the hips of somebody of the game, to say in metres where a movement begins.
constexpr double kUsualLegs = 0.93;
}  // namespace detail

/// The bones that it needs, by their names: a dog, or a body of another kind, does not have them.
inline motion::Places World::BonesFor(int64_t who) {
    motion::Places all;
    for (size_t i = 0; i < motion::kBones; ++i) {
        all[i] = -1;
        const Bytes got = Ask(server_side_, "GetPedBoneIndex", mp::Writer().Array(2).Int(who).Int(bones::TagOf(motion::kWanted[i].name)).Take());
        mp::Reader a(got);
        if (a.Array() != 0 && !a.NextIsNil()) all[i] = int(std::clamp<int64_t>(a.Int(), -1, 4096));
    }
    return all;
}

inline void World::MotionFails(Move& m, const std::string& why) {
    if (Resource* const r = Find(m.instance); r && motionTold_.size() < 500 && motionTold_.insert(r->id + "|" + m.name + "|" + why).second) {
        Say(*r, 1, m.name + ": " + why);
        Report(r->id, 1, m.name + ": " + why);
    }
}

inline void World::StepMotions() {
    if (moves_.empty()) return;
    for (auto it = moves_.begin(); it != moves_.end();) {
        Move& m = it->second;
        const abi::NativeHandle body = EntityAt(it->first);
        if (!body.IsValid() || !game_.Exists(body)) { it = moves_.erase(it); continue; }
        if (m.loading) {
            const motion::Shelf::Said said = motions_.Ask(m.sha, m.bytes);
            if (!said.motion && said.why.empty() && now_ - m.askedAt < detail::kMotionWaitMs) { ++it; continue; }
            if (!said.motion) { MotionFails(m, said.why.empty() ? "it takes too long to read" : said.why); it = moves_.erase(it); continue; }
            if (!game_.Play(body, said.motion, BonesFor(it->first), m.how)) { MotionFails(m, "the postures are off in this game, and without them nobody would see it"); it = moves_.erase(it); continue; }
            m.loading = false;
            m.check = now_ + detail::kMotionCheckMs;
            ++it;
            continue;
        }
        if (now_ < m.check) { ++it; continue; }
        m.check = now_ + detail::kMotionCheckMs;
        motion::Moving is;
        if (!game_.Plays(body, is)) { it = moves_.erase(it); continue; }
        // What happens to a body goes before what a resource wants of it.
        const Bytes one = mp::Writer().Array(1).Int(it->first).Take();
        if (!is.ends && (Yes("IsEntityDead", one) || Yes("IsPedRagdoll", one) || Yes("IsPedInAnyVehicle", one))) game_.StopPlay(body, 120);
        ++it;
    }
}

inline void World::ForgetMotions(uint32_t instance) {
    for (auto it = moves_.begin(); it != moves_.end();) {
        if (it->second.instance != instance) { ++it; continue; }
        if (const abi::NativeHandle body = EntityAt(it->first); body.IsValid() && !it->second.loading) game_.StopPlay(body, 200);
        it = moves_.erase(it);
    }
}

inline void World::ClearMotions() {
    for (const auto& [who, m] : moves_) if (const abi::NativeHandle body = EntityAt(who); body.IsValid() && !m.loading) game_.StopPlay(body, 0);
    moves_.clear();
    motionTold_.clear();
    motions_.Clear();
}

inline void World::DefineMotions() {
    const auto file = [this](Resource& r, const std::string& name, std::string& why) {
        const PackageFile* const f = SoundNamed(r, name);
        if (!f) why = "it is not in the files of its fxmanifest.lua";
        return f;
    };
    // (file). Nothing while it is being read, and false if it cannot be used. Then { length, frames, x, y, heading }: where its person begins, in metres
    // and degrees, so that two files of the same take can be put together.
    Define("ScarlettMotion", [this, file](Resource& r, mp::Reader& a, mp::Writer& out) {
        Move m;
        m.instance = r.instance;
        m.name = a.Text();
        std::string why;
        const PackageFile* const f = file(r, m.name, why);
        motion::Shelf::Said said;
        if (f) { said = motions_.Ask(f->sha, f->bytes); why = said.why; }
        out.Array(1);
        if (!why.empty()) { MotionFails(m, why); out.Bool(false); return; }
        if (!said.motion) { out.Nil(); return; }
        motion::Still s;
        said.motion->At(0, s);
        const int hips = said.motion->Find(motion::Part::Hips);
        const double size = detail::kUsualLegs / said.motion->Legs();
        const motion::Spot ahead = s.turn[hips] * motion::Spot{0, 1, 0};
        const double heading = std::atan2(-double(ahead.x), double(ahead.y)) * 57.29577951308232;
        out.Map(5).Text("length").Number(said.motion->Length()).Text("frames").Int(int64_t(said.motion->Frames())).Text("x").Number(s.at[hips].x * size).Text("y").Number(s.at[hips].y * size)
            .Text("heading").Number(heading < 0 ? heading + 360 : heading);
    });
    // (person, file, { ms, again, stays, speed, from, fade, only = 'upper' or 'arms', inplace, turn }). False if it is known that it cannot be.
    Define("ScarlettPlayMotion", [this, file](Resource& r, mp::Reader& a, mp::Writer& out) {
        const char* kAsks = "ScarlettPlayMotion: a person, a .bvh file and how";
        if (a.End()) throw mp::Error(kAsks);
        const int64_t who = a.Int();
        if (a.End() || !a.NextIsText()) throw mp::Error(kAsks);
        Move m;
        m.instance = r.instance;
        m.name = a.Text();
        const auto number = [&] { double v = 0; if (a.NextIsText() || a.NextIsMap() || a.NextIsList() || a.NextIsVector() || a.NextIsNil()) a.Skip(); else v = a.Number(); return std::isfinite(v) ? v : 0.0; };
        const auto yes = [&] { return a.Truth(); };
        if (!a.End() && a.NextIsMap()) {
            for (size_t n = a.Map(); n > 0; --n) {
                const std::string key = a.NextIsText() ? a.Text() : (a.Skip(), std::string());
                if (key == "ms") m.how.ms = std::clamp(number(), -1.0, 3600000.0);
                else if (key == "again" || key == "loop") m.how.again = yes();
                else if (key == "stays") m.how.stays = yes();
                else if (key == "inplace") m.how.inPlace = yes();
                else if (key == "turn") m.how.asIs = yes();
                else if (key == "speed") m.how.speed = std::clamp(number(), 0.1, 4.0);
                else if (key == "from") m.how.from = std::clamp(number(), 0.0, 900.0);
                else if (key == "fade") m.how.fadeIn = m.how.fadeOut = std::clamp(number(), 0.0, 3000.0);
                else if (key == "only") { const std::string part = a.NextIsText() ? a.Text() : (a.Skip(), std::string()); m.how.only = part == "upper" ? motion::Only::Upper : part == "arms" ? motion::Only::Arms : motion::Only::Whole; }
                else a.Skip();
            }
        }
        const abi::NativeHandle body = EntityAt(who);
        out.Array(1);
        const bool mine = body.IsValid() && (body == game_.LocalPed() || std::any_of(made_.begin(), made_.end(), [&](const Made& x) { return x.entity == body && x.kind == SpawnKind::Ped; }));
        if (!mine || (moves_.count(who) == 0 && moves_.size() >= detail::kMotionsMost)) { out.Bool(false); return; }
        std::string why;
        const PackageFile* const f = file(r, m.name, why);
        if (f) why = motions_.Ask(f->sha, f->bytes).why;
        if (!why.empty()) { MotionFails(m, why); out.Bool(false); return; }
        m.sha = f->sha;
        m.bytes = f->bytes;
        m.askedAt = now_;
        moves_[who] = std::move(m);
        out.Bool(true);
    });
    // (person, how long it takes to go away in ms).
    Define("ScarlettStopMotion", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const int64_t who = a.End() ? 0 : a.Int();
        const double fade = a.End() || a.NextIsNil() ? 300.0 : a.Number();
        const auto it = moves_.find(who);
        out.Array(1).Bool(it != moves_.end());
        if (it == moves_.end()) return;
        if (it->second.loading) { moves_.erase(it); return; }
        if (const abi::NativeHandle body = EntityAt(who); body.IsValid()) game_.StopPlay(body, std::isfinite(fade) ? std::clamp(fade, 0.0, 3000.0) : 300.0);
    });
    // (person). Nothing when it does none. { file, at, length, loading }, in seconds.
    Define("ScarlettMotionNow", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const int64_t who = a.End() ? 0 : a.Int();
        const auto it = moves_.find(who);
        motion::Moving is;
        out.Array(1);
        if (it == moves_.end() || (!it->second.loading && !game_.Plays(EntityAt(who), is))) { out.Nil(); return; }
        out.Map(4).Text("file").Text(it->second.name).Text("at").Number(is.at).Text("length").Number(is.length).Text("loading").Bool(it->second.loading);
    });
}

}  // namespace scarlett::script
