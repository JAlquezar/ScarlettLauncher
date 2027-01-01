// SPDX-License-Identifier: Apache-2.0
// A clip of the game on a body, by the names of its dictionary and of the clip. The others see it because the real posture of each player goes to
// them: nothing else travels. What the resources of FiveM ask for with the names of GTA V is in resource_fivem.h of ScarlettServer. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

inline void World::DefineClips() {
    // ScarlettPlayClip(ped, dictionary, clip, { ms = 4000, flags = 1, speed = 1.0, only = 'upper' or 'arms' }): the dictionary has to be loaded.
    // With a number instead of the table, it is the flags. False if the game does not have it ready or the body is not there.
    Define("ScarlettPlayClip", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const char* kAsks = "ScarlettPlayClip: a person, a dictionary, a clip and how";
        const auto hash = [&] { const std::string s = a.End() || !a.NextIsText() ? std::string() : a.Text(); return s.empty() ? 0u : detail::Joaat(s); };
        if (a.End()) throw mp::Error(kAsks);
        const abi::NativeHandle body = EntityAt(a.Int());
        clips::Clip c;
        c.set = hash();
        c.name = hash();
        if (c.set == 0 || c.name == 0) throw mp::Error(kAsks);
        const auto number = [&] { double v = 0; if (a.NextIsText() || a.NextIsMap() || a.NextIsList() || a.NextIsVector() || a.NextIsNil()) a.Skip(); else v = a.Number(); return std::isfinite(v) ? v : 0.0; };
        if (!a.End() && a.NextIsMap()) {
            for (size_t n = a.Map(); n > 0; --n) {
                const std::string key = a.NextIsText() ? a.Text() : (a.Skip(), std::string());
                if (key == "flags") clips::ReadFlags(static_cast<int64_t>(number()), c);
                else if (key == "ms") c.ms = static_cast<int32_t>((std::clamp)(number(), -1.0, 3600000.0));
                else if (key == "speed") c.speed = static_cast<float>((std::clamp)(number(), 0.1, 4.0));
                else if (key == "only") { const std::string part = a.NextIsText() ? a.Text() : (a.Skip(), std::string()); if (part == "upper") c.part = clips::Part::Upper; else if (part == "arms") c.part = clips::Part::Arms; }
                else a.Skip();
            }
        } else if (!a.End()) clips::ReadFlags(static_cast<int64_t>(number()), c);
        out.Array(1).Bool(body.IsValid() && game_.PlayClip(body, c));
    });
}

}  // namespace scarlett::script
