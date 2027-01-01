// SPDX-License-Identifier: Apache-2.0
// What is known of a street, and the places with less traffic or fewer people than the rest of their dimension: a square for a concert, a
// street that is closed. Only numbers: who reads the streets of the game is StreetMap.h, who says those places ScriptWorldPopulation.h, and
// who takes the cars away EntitySync.h.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace scarlett::streets {

/// A point of a street, and how far it is from whoever asked.
struct Point { float x = 0, y = 0, z = 0; uint32_t id = 0; float metres = 0; };
/// Where the traffic goes from a point, in degrees as the scripts have them, and how many lanes there are between both directions.
struct Way { bool known = false; float heading = 0; int lanes = 0; };

/// Zero is the north and ninety the west.
inline float Degrees(float dx, float dy) {
    const float d = std::atan2(-dx, dy) * 57.29577951f;
    return d < 0 ? d + 360.0f : d;
}

struct Area {
    float x = 0, y = 0, z = 0, metres = 0;
    float cars = -1, people = -1;  // from 0 to 1.5; below zero, this place says nothing of it
};
struct Amount { float cars = -1, people = -1; };

/// The game makes its traffic all around the player: near the edge, or in a small place, it would be missing outside of it too. There, what
/// comes in is taken away one by one.
inline constexpr float kDeep = 60.0f;
inline constexpr size_t kMostAreas = 256;

inline float Outside(const Area& a, float x, float y, float z) {
    const float dx = x - a.x, dy = y - a.y, dz = z - a.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) - a.metres;
}

/// What there has to be around somebody who is there, when the dimension says that much. Between two, the one that wants less.
inline Amount Around(const std::vector<Area>& all, float x, float y, float z, Amount usual) {
    const auto least = [](float a, float b) { return a < 0 ? b : b < 0 ? a : (std::min)(a, b); };
    for (const Area& a : all) {
        if (Outside(a, x, y, z) > -kDeep) continue;
        usual.cars = least(usual.cars, a.cars);
        usual.people = least(usual.people, a.people);
    }
    return usual;
}

/// Whether there must be nothing of that kind exactly there.
inline bool Bare(const std::vector<Area>& all, float x, float y, float z, bool car) {
    return std::any_of(all.begin(), all.end(), [&](const Area& a) { return (car ? a.cars : a.people) == 0.0f && Outside(a, x, y, z) <= 0; });
}

}  // namespace scarlett::streets
