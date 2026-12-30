// SPDX-License-Identifier: Apache-2.0
// What the resources ask of the phone of the game, and what is known of it. PhoneApps.h does it, ScriptWorldPhone.h gives it to the scripts.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace scarlett::phone {

constexpr size_t kMostApps = 32, kMostName = 40;

/// An icon of a resource.
struct Icon {
    std::string key, name;     // the key says which one it is; the name is what the player reads
    uint64_t picture = 0;      // a drawing of the game, or zero for the usual one
    bool dot = false;
};

/// All that is wanted, each time that something changes.
struct Order {
    std::vector<Icon> icons;
    std::set<uint32_t> hidden, locked;  // icons of the game
    bool inside = true;  // a page may be in its screen
    bool off = false;  // the server wants the phone as the game made it: not even looked at
};

/// An icon of the game, as the phone had it the last time that it was taken out.
struct Known { uint32_t id = 0; std::string name; uint64_t picture = 0; };

struct Now {
    bool ready = false, open = false;
    int room = -1;             // for icons of ours, or -1 while the phone has not been out yet
    int in = 0;                // ours that are in it
    std::vector<Known> game;
    std::string text;          // the same, for a person
};

}  // namespace scarlett::phone
