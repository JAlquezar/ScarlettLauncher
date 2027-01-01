// SPDX-License-Identifier: Apache-2.0
// How much traffic and how many people there are where this player is, and whether there is police: each dimension has its own, as the
// resources of the server say. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// The dimension where the server says that this player is.
inline int64_t World::Dimension() {
    try { if (mp::Reader a(BagGet(kPlayerBag + std::to_string(self_), "scarlett:bucket")); !a.NextIsNil()) return a.Int(); } catch (const mp::Error&) {}
    return 0;
}

inline void World::StepPopulation() {
    if (now_ < populationAt_) return;
    populationAt_ = now_ + 250;
    // {traffic, people, police}. Below zero, what the server says for everybody.
    double traffic = -1, people = -1;
    int64_t police = -1;
    const int64_t at = Dimension();
    try {
        if (mp::Reader a(BagGet(kGlobalBag, "scarlett:population" + (at == 0 ? std::string() : ":" + std::to_string(at)))); !a.NextIsNil() && a.Array() == 3) {
            traffic = a.Number();
            people = a.Number();
            police = a.Int();
        }
    } catch (const mp::Error&) { traffic = people = -1; police = -1; }
    quiet_ = game_.Population(float((std::min)(traffic, 1.5)), float((std::min)(people, 1.5)), static_cast<int>(std::clamp<int64_t>(police, -1, 1))) && police == 0;
}

}  // namespace scarlett::script
