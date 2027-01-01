// SPDX-License-Identifier: Apache-2.0
// What the resources say about the police of the game, and what they are told of it. The server writes how many stars there may be, for
// everybody, for one player and in each area; this game keeps to the lowest. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

inline void World::StepPolice() {
    if (now_ < policeAt_) return;
    policeAt_ = now_ + 250;
    int64_t most = quiet_ ? 0 : 6;  // ScriptWorldPopulation.h
    const auto lower = [&](const Bytes& said) { if (mp::Reader a(said); !a.NextIsNil()) most = (std::min)(most, a.Int()); };
    try {
        lower(BagGet(kGlobalBag, "scarlett:maxStars"));
        lower(BagGet(kPlayerBag + std::to_string(self_), "scarlett:maxStars"));
        // {{x, y, z, metres, stars}, ...}
        const Bytes areas = BagGet(kGlobalBag, "scarlett:policeAreas");
        mp::Vec at{};
        if (mp::Reader a(areas); most > 0 && a.NextIsList() && OwnAt(at)) {
            for (size_t n = a.Array(); n > 0; --n) {
                if (a.Array() != 5) break;
                const double x = a.Number() - at.x, y = a.Number() - at.y, z = a.Number() - at.z, metres = a.Number();
                const int64_t stars = a.Int();
                if (x * x + y * y + z * z <= metres * metres) most = (std::min)(most, stars);
            }
        }
    } catch (const mp::Error&) {}
    game_.MostStars(static_cast<int>(std::clamp<int64_t>(most, 0, 6)));
    if (const int stars = game_.TakeArrest(); stars > 0 && open_) {
        Message m;
        m.kind = MessageKind::ClientEvent;
        m.name = "scarlett:arrested";
        m.data = mp::Writer().Array(1).Int(stars).Take();
        Send(m);
    }
}

inline void World::DefinePolice() {
    const auto mine = [this](const std::vector<detail::Given>& g) { return !g.empty() && g[0].AsInt() == int64_t(self_); };
    // The last one says whether it waits, and here it never does.
    DefineFiveM("SetPlayerWantedLevel", [this, mine](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (mine(g)) game_.WantStars(static_cast<int>(std::clamp(detail::NumberAt(g, 1), 0.0, 6.0)));
        out.Array(0);
    });
    DefineFiveM("SetPlayerWantedLevelNow", [](Resource&, mp::Reader&, mp::Writer& out) { out.Array(0); });
    DefineFiveM("ClearPlayerWantedLevel", [this, mine](Resource&, mp::Reader& a, mp::Writer& out) {
        if (mine(detail::Flatten(a))) game_.WantStars(0);
        out.Array(0);
    });
}

}  // namespace scarlett::script
