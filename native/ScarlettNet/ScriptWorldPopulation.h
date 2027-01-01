// SPDX-License-Identifier: Apache-2.0
// How much traffic and how many people there are where this player is, and whether there is police: each dimension has its own, as the
// resources of the server say. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// The dimension where the server says that this player is.
inline int64_t World::Dimension() {
    try { const Bytes bag = BagGet(kPlayerBag + std::to_string(self_), "scarlett:bucket"); if (mp::Reader a(bag); !a.NextIsNil()) return a.Int(); } catch (const mp::Error&) {}
    return 0;
}

/// The places of that dimension with an amount of their own: the ones of the server and the ones of the scripts of this player.
inline std::vector<streets::Area> World::AreasHere(int64_t dimension) {
    std::vector<streets::Area> out;
    // {{dimension, x, y, z, metres, traffic, people}, ...}
    try {
        const Bytes bag = BagGet(kGlobalBag, "scarlett:populationAreas"); if (mp::Reader a(bag); a.NextIsList()) {
            for (size_t n = a.Array(); n > 0 && out.size() < streets::kMostAreas; --n) {
                if (a.Array() != 7) break;
                const int64_t in = a.Int();
                streets::Area one;
                for (float* v : {&one.x, &one.y, &one.z, &one.metres, &one.cars, &one.people}) *v = float(a.Number());
                if (in == dimension && one.metres > 0 && std::isfinite(one.x + one.y + one.z + one.metres + one.cars + one.people)) out.push_back(one);
            }
        }
    } catch (const mp::Error&) { out.clear(); }
    for (const auto& o : ownAreas_) out.push_back(o.second.second);
    return out;
}

inline void World::StepPopulation() {
    if (now_ < populationAt_) return;
    populationAt_ = now_ + 250;
    // {traffic, people, police}. Below zero, what the server says for everybody.
    double traffic = -1, people = -1;
    int64_t police = -1;
    const int64_t at = Dimension();
    try {
        const Bytes bag = BagGet(kGlobalBag, "scarlett:population" + (at == 0 ? std::string() : ":" + std::to_string(at))); if (mp::Reader a(bag); !a.NextIsNil() && a.Array() == 3) {
            traffic = a.Number();
            people = a.Number();
            police = a.Int();
        }
    } catch (const mp::Error&) { traffic = people = -1; police = -1; }
    const std::vector<streets::Area> areas = AreasHere(at);
    streets::Amount here{float((std::min)(traffic, 1.5)), float((std::min)(people, 1.5))};
    if (mp::Vec me{}; !areas.empty() && OwnAt(me)) here = streets::Around(areas, float(me.x), float(me.y), float(me.z), here);
    quiet_ = game_.Population(here.cars, here.people, static_cast<int>(std::clamp<int64_t>(police, -1, 1))) && police == 0;
    game_.Areas(areas);
}

}  // namespace scarlett::script
