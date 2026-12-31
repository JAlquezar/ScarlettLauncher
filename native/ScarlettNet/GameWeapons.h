// SPDX-License-Identifier: Apache-2.0
// The weapons of this game, by the names that people and resources write. The game does not know "pistol" nor WEAPON_PISTOL, of the game before:
// each weapon is one precise model, and its name is the one of its sheet, weaponspec_pistol_polymer_default. Here is which one is given for each
// of the others. The ones that our sessions have seen in a hand are the first choice of each kind. The game is asked before giving any.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace scarlett::weapons {

constexpr uint32_t Hash(std::string_view text) {
    uint32_t h = 0;
    for (char c : text) {
        h += uint8_t(c >= 'A' && c <= 'Z' ? c + 32 : c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

constexpr uint32_t kEmptyHand = 0x5595784Fu;  // what this game has in the hand of who carries nothing
static_assert(Hash("WEAPON_UNARMED") == 0xA2719263u && Hash("weaponspec_pistol_polymer_default") == 0x5875B5DCu);

/// sheet: "pistol_polymer_default" is weaponspec_pistol_polymer_default. Without a name, the number.
/// names: with spaces between. Each one is also valid with "weapon_" in front, and the first one is what a resource of FiveM reads back.
struct Weapon { const char* sheet; uint32_t number; const char* names; };

inline constexpr Weapon kWeapons[] = {
    {"pistol_polymer_default", 0, "pistol pistola pistol_mk2 pistol_m1899 pistol_semiauto glock"},
    {"pistol_military_default", 0, "combatpistol combat_pistol"},
    {"pistol_polymer_auto", 0, "appistol ap_pistol"},
    {"pistol_fiftycal_default", 0, "pistol50 deagle"},
    {"pistol_service_default", 0, "heavypistol heavy_pistol"},
    {"pistol_civilian_default", 0, "snspistol snspistol_mk2 vintagepistol"},
    {"pistol_tactical_default", 0, "ceramicpistol pistolxm3"},
    {"revolver_heavy_default", 0, "revolver revolver_mk2"},
    {"revolver_long_default", 0, "doubleaction navyrevolver"},
    {"revolver_magnum_default", 0, "magnum"},
    {"revolver_civilian_default", 0, "gadgetpistol"},
    {"smg_compact_default", 0, "smg smg_mk2 mp5 subfusil"},
    {"smg_micro_default", 0, "microsmg uzi"},
    {"smg_machine_default", 0, "machinepistol"},
    {"smg_tactical_default", 0, "minismg tecpistol"},
    {"smg_assault_default", 0, "assaultsmg p90"},
    {"smg_combatpdw_default", 0, "combatpdw"},
    {"smg_heavy_default", 0, "gusenberg"},
    {"autorifle_carbine_default", 0, "carbinerifle carbinerifle_mk2 carbine carabina rifle rifle_carbine auto_rifle m4 tacticalrifle"},
    {"autorifle_assault_default", 0, "assaultrifle assaultrifle_mk2 assault_rifle ak ak47"},
    {"autorifle_assault_short", 0, "compactrifle"},
    {"autorifle_bullpup_default", 0, "bullpuprifle bullpuprifle_mk2 advancedrifle"},
    {"autorifle_special_default", 0, "specialcarbine specialcarbine_mk2"},
    {"autorifle_battle_default", 0, "militaryrifle heavyrifle battlerifle"},
    {"tacrifle_carbine_default", 0, "tacrifle"},
    {"shotgun_pumpaction_default", 0, "pumpshotgun pumpshotgun_mk2 shotgun shotgun_pump escopeta pump"},
    {"shotgun_sbs_short", 0, "sawnoffshotgun sawnoff"},
    {"shotgun_double_short", 0, "dbshotgun"},
    {"shotgun_double_default", 0, "musket"},
    {"shotgun_combat_default", 0, "combatshotgun bullpupshotgun"},
    {"shotgun_assault_default", 0, "assaultshotgun"},
    {"shotgun_auto_default", 0, "heavyshotgun autoshotgun"},
    {"sniper_service_default", 0, "sniperrifle sniper precisionrifle francotirador"},
    {"sniper_heavy_default", 0, "heavysniper heavysniper_mk2"},
    {"tacrifle_marksman_default", 0, "marksmanrifle marksmanrifle_mk2"},
    {"heavy_combatmg_default", 0, "combatmg combatmg_mk2 minigun"},
    {"heavy_gpmg_default", 0, "mg"},
    {"launched_rpg_default", 0, "rpg bazooka"},
    {"launched_rpg_homing", 0, "hominglauncher"},
    {"launched_grenade_default", 0, "grenadelauncher"},
    {"launched_compactgl_default", 0, "compactlauncher"},
    {"thrown_grenade_default", 0, "grenade granada"},
    {"thrown_molotov_default", 0, "molotov"},
    {"thrown_bomb_default", 0, "stickybomb pipebomb"},
    {"thrown_flashbang_default", 0, "flashbang bzgas smokegrenade"},
    {"melee_knife_survival", 0, "knife melee_knife dagger cuchillo"},
    {"melee_knife_switchblade", 0, "switchblade navaja"},
    {"melee_machete_default", 0, "machete"},
    {"melee_cleaver_01a", 0, "hatchet battleaxe stone_hatchet melee_cleaver"},
    {"melee_bat_default", 0, "bat bate"},
    {"melee_wrench_01a", 0, "wrench"},
    {"melee_hammer_01a", 0, "hammer martillo"},
    {"melee_knuckle_default", 0, "knuckle"},
    {"melee_poolcue_default", 0, "poolcue"},
    {"sports_golf_driver_default", 0, "golfclub"},
    {"", 0xD39BACD9u, "crowbar"},
    {"", 0x304358EDu, "nightstick"},
    {"", 0xEBA4BBDEu, "flashlight linterna"},
    {"", 0xA2FB1CAEu, "petrolcan jerrycan gascan"},
    {"", 0xCECD88ABu, "flaregun"},
    {"", 0xF591E1D5u, "stungun taser"},
    {"", kEmptyHand, "unarmed"},
};

inline uint32_t Number(const Weapon& w) { return w.number != 0 ? w.number : Hash("weaponspec_" + std::string(w.sheet)); }

struct Tables {
    std::unordered_map<uint32_t, uint32_t> real, said;  // any other name -> the one of this game, and the way back
    Tables() {
        for (const Weapon& w : kWeapons) {
            const uint32_t number = Number(w);
            const std::string sheet = w.sheet, names = w.names;
            const auto also = [&](const std::string& name) { real.emplace(Hash(name), number); real.emplace(Hash("weapon_" + name), number); };
            for (size_t at = 0; at < names.size();) {
                const size_t end = (std::min)(names.find(' ', at), names.size());
                also(names.substr(at, end - at));
                if (at == 0) said.emplace(number, Hash("weapon_" + names.substr(0, end)));
                at = end + 1;
            }
            // weapon_pistol_polymer, that is the family of the game, and pistol_polymer_default.
            if (!sheet.empty()) {
                also(sheet);
                if (const size_t last = sheet.rfind("_default"); last != std::string::npos) also(sheet.substr(0, last));
            }
        }
    }
};
inline const Tables& All() { static const Tables t; return t; }

/// The number that this game understands, or the same one when it is not known here: it may be right already.
inline uint32_t Real(uint32_t number) { const auto& t = All().real; const auto it = t.find(number); return it == t.end() ? number : it->second; }
/// The number of FiveM for a weapon of this game, so that a resource finds in the hand the one that it gave.
inline uint32_t Said(uint32_t number) { const auto& t = All().said; const auto it = t.find(number); return it == t.end() ? number : it->second; }

/// What somebody wrote: "Combat pistol", WEAPON_PISTOL, weaponspec_pistol_polymer_auto or 0x5875B5DC.
inline uint32_t Named(std::string text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
    text.erase(0, text.find_first_not_of(" \t"));
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) return Real(uint32_t(std::strtoul(text.c_str() + 2, nullptr, 16)));
    for (char& c : text) if (c == ' ' || c == '-') c = '_';
    return text.empty() ? 0 : Real(Hash(text));
}

/// Whether the hashes of a function of the game are weapons.
inline bool IsAbout(const char* function) { return std::strstr(function, "Weapon") != nullptr || std::strcmp(function, "GetMaxAmmoInClip") == 0; }
/// Whether what it answers is one.
inline bool Answers(const char* function) {
    for (const char* one : {"GetSelectedPedWeapon", "GetPedCurrentHeldWeapon", "GetCurrentPedWeapon", "GetBestPedWeapon", "GetBestPedWeaponInGroup", "GetDefaultUnarmedWeaponHash"})
        if (std::strcmp(function, one) == 0) return true;
    return false;
}

}  // namespace scarlett::weapons
