// SPDX-License-Identifier: Apache-2.0
// Small plates with letters on the big map, for what a city has by the hundreds: its postal codes. A resource says all of them once, and the
// ones that fit are on the map only while it is open: MapPlates.h says which, and PlateIcons.h has their drawings in the game. They are not
// counted among the marks of the resource. Part of ScriptWorld.h.
//   setr scarlett_plates off     there are none
#pragma once

namespace scarlett::script {

inline constexpr const char* kPlatesConvar = "scarlett_plates";
inline constexpr size_t kPlatesPut = 6, kPlatesTaken = 24, kPlateIcons = 2;  // in each frame. An icon is a picture that the game has to make
inline constexpr uint64_t kMapStays = 10000;  // milliseconds after the player moved the map, if the game does not say that it is open

inline void World::DefinePlates() {
    // ScarlettMapPlates({ { 120.5, -340.0, '4512' }, ... }, { label = 'Postal', apart = 1024 }): all of them, in place of the ones of before.
    // An entry may also be { x = 120.5, y = -340.0, code = '4512' }. Without a list there are none. False if this game cannot show them.
    Define("ScarlettMapPlates", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        std::vector<plates::Plate> all;
        std::string label;
        double apart = plates::kApart;
        const auto word = [](mp::Reader& from) { return from.NextIsText() ? from.Text() : std::to_string(from.Int()); };
        if (Absent(a)) {}
        else if (a.NextIsMap()) a.Skip();  // an empty table of Lua
        else for (size_t left = a.Array(); left > 0; --left) {
            mp::Vec at;
            std::string text;
            if (a.NextIsMap()) {
                for (size_t n = a.Map(); n > 0; --n) {
                    const std::string key = word(a);
                    if (key == "x") at.x = a.Number(); else if (key == "y") at.y = a.Number(); else if (key == "code") text = word(a); else a.Skip();
                }
            } else {
                const size_t n = a.Array();
                if (n < 3) throw mp::Error("ScarlettMapPlates: each one is { x, y, text }");
                at.x = a.Number();
                at.y = a.Number();
                text = word(a);
                for (size_t i = 3; i < n; ++i) a.Skip();
            }
            if (!(std::fabs(at.x) < 20000) || !(std::fabs(at.y) < 20000)) throw mp::Error("ScarlettMapPlates: that place is not of this map");
            if (!plates::Good(text)) throw mp::Error("ScarlettMapPlates: from 1 to 5 digits, letters without accents or a dash, and not '" + text.substr(0, 40) + "'");
            if (all.size() >= plates::kMostOfOne) throw mp::Error("ScarlettMapPlates: up to " + std::to_string(plates::kMostOfOne));
            all.push_back({float(at.x), float(at.y), std::move(text)});
        }
        if (a.NextIsMap()) for (size_t n = a.Map(); n > 0; --n) {
            const std::string key = a.Text();
            if (key == "label") label = word(a); else if (key == "apart") apart = a.Number(); else a.Skip();
        }
        if (!(apart >= 0) || apart > 20000) throw mp::Error("ScarlettMapPlates: apart goes from 0 to 20000 metres");
        ForgetPlates(r.instance);
        bool can = true;
        if (!all.empty()) {
            PlateSet& mine = plateSets_[r.instance];
            mine.label = label;
            mine.board.Set(std::move(all), float(apart));
            plates::View v;
            can = PlatesFail(game_.BigMap(v, now_));
        }
        out.Array(1).Bool(can);
    });
}

/// It is said once. @return false if there will be none
inline bool World::PlatesFail(const std::string& why) {
    if (why.empty() || why == picture::Shelf::kWait) return true;
    if (platesSaid_ != why) { platesSaid_ = why; game_.Log(1, "plates", "there are no plates on the map: " + why); }
    return false;
}

inline void World::TakePlate(int64_t mark) { Ask(server_side_, "RemoveBlip", mp::Writer().Array(1).Int(mark).Take()); }

/// Once per frame. While the map is open, a few more of the ones that should be there, and a few less of the others.
inline void World::StepPlates() {
    if (plateSets_.empty()) return;
    const auto set = convars_.find(kPlatesConvar);
    plates::View v;
    bool open = (set == convars_.end() || Lower(set->second) != "off") && PlatesFail(game_.BigMap(v, now_));
    if (open && !game_.MenuOpen() && !(v.zoom && v.ago < kMapStays)) open = false;
    if (!open) {
        platesRoom_ = 0;
        size_t left = kPlatesTaken;
        for (auto& s : plateSets_) while (left > 0 && !s.second.on.empty()) { TakePlate(s.second.on.begin()->second); s.second.on.erase(s.second.on.begin()); --left; }
        return;
    }
    if (platesRoom_ == 0) {
        // Never more than a part of what the game has left: its own marks and the ones of the resources go first.
        platesRoom_ = (std::min)(plates::kMostShown, game_.MarksLeft() / 4);
        if (!v.zoom && !std::exchange(platesBlind_, true)) game_.Log(0, "plates", "it is not known how near the map is: the plates are the ones around the player");
    }
    if (platesRoom_ == 0 || now_ < platesNext_) return;
    if (!v.zoom) for (const Seen& s : game_.Around(false)) if (s.type == 11) { v.x = float(s.x); v.y = float(s.y); break; }
    size_t put = kPlatesPut, taken = kPlatesTaken, icons = kPlateIcons;
    for (auto& s : plateSets_) {
        PlateSet& mine = s.second;
        mine.board.Look(v, platesRoom_ / plateSets_.size());
        const std::vector<uint32_t>& seen = mine.board.Seen();
        const std::set<uint32_t> wanted(seen.begin(), seen.end());
        for (auto it = mine.on.begin(); it != mine.on.end() && taken > 0;) {
            if (wanted.count(it->first) != 0) { ++it; continue; }
            TakePlate(it->second);
            it = mine.on.erase(it);
            --taken;
        }
        for (const uint32_t i : seen) {
            if (put == 0 || icons == 0) break;
            if (mine.on.count(i) != 0 || mine.on.size() >= seen.size()) continue;
            const plates::Plate& p = mine.board.All()[i];
            uint32_t icon = 0;
            const size_t before = game_.PlatesMade();
            const std::string why = game_.PlateIcon(p.text, icon);
            if (icon == 0) {
                if (why == picture::Shelf::kWait) { platesNext_ = now_ + 500; return; }
                PlatesFail(why);
                continue;  // the ones that were drawn before can still be put
            }
            if (game_.PlatesMade() != before) --icons;
            const int64_t mark = detail::FirstNumber(Ask(server_side_, "BlipAddForCoords", mp::Writer().Array(2).Int(int64_t(plates::kStyle)).Vector(mp::Vec{p.x, p.y, 5}).Take()));
            if (mark == 0) { platesNext_ = now_ + 2000; return; }
            Ask(server_side_, "SetBlipSprite", mp::Writer().Array(3).Int(mark).Int(int64_t(icon)).Bool(true).Take());
            for (const uint32_t style : {marks::kOnlyNear, plates::kPlain}) Ask(server_side_, "BlipAddModifier", mp::Writer().Array(2).Int(mark).Int(int64_t(style)).Take());
            game_.NameMark(mark, marks::Label(mine.label.empty() ? p.text : mine.label + " " + p.text));
            mine.on[i] = mark;
            --put;
            if (!std::exchange(platesShown_, true)) game_.Log(0, "plates", "the map has the first one: " + p.text);
        }
    }
}

inline void World::ForgetPlates(uint32_t instance) {
    const auto it = plateSets_.find(instance);
    if (it == plateSets_.end()) return;
    for (const auto& one : it->second.on) TakePlate(one.second);
    plateSets_.erase(it);
}

}  // namespace scarlett::script
