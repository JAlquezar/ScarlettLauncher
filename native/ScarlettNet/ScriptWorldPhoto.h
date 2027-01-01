// SPDX-License-Identifier: Apache-2.0
// The photos of the game for the resources. Only the game is in them: no page, no chat and nothing of the computer. Part of ScriptWorld.h.
#pragma once

#include "SyncBase64.h"

namespace scarlett::script {

/// Why none can be taken now, or nothing if it can.
inline std::string World::PhotosOff() {
    if (!game_.Camera()) return "this game cannot take them";
    if (!game_.PhotosWanted()) return "the player has the photos off";
    const auto said = convars_.find("scarlett_photos");
    return said != convars_.end() && Lower(said->second) == "off" ? "this server has the photos off" : std::string();
}

inline void World::DefinePhotos() {
    // ({ width, quality }). Its number for ScarlettPhoto, or nothing and why.
    Define("ScarlettTakePhoto", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        double wide = photo::kUsualWide, quality = 0.8;
        if (!a.NextIsNil()) for (size_t left = a.NextIsMap() ? a.Map() : a.Array(); left > 0; --left) {
            const std::string what = a.NextIsText() ? a.Text() : (a.Skip(), std::string());
            if (what == "width") wide = a.Number();
            else if (what == "quality") quality = a.Number();
            else a.Skip();
        }
        if (!(wide >= 1 && wide <= 100000) || !(quality >= 0 && quality <= 100)) throw mp::Error("a photo is from 64 to 1920 points wide, and its quality goes from 0.1 to 1");
        std::string why = PhotosOff();
        const uint64_t number = why.empty() ? photos_.Want(r.instance, uint32_t(wide), float(quality), now_, why) : 0;
        if (number == 0) { out.Array(2).Nil().Text(why); return; }
        if (++photosBy_[r.id] == 1) game_.Log(0, "photos", r.id + " takes photos of the game. Only the game is in them, without pages nor chat. /photos off if you do not want it");
        out.Array(1).Int(int64_t(number));
    });
    // (number, 'uri'). Nothing while it is not done. After that, once: { data, width, height } or { why }. With 'uri', data is for a page.
    Define("ScarlettPhoto", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const int64_t number = a.Int();
        const bool uri = a.NextIsText() && a.Text() == "uri";
        photo::Photo p;
        const photo::Desk::Is is = photos_.Pick(uint64_t(number), r.instance, p);
        out.Array(1);
        if (is == photo::Desk::Is::Waiting) { out.Nil(); return; }
        if (is == photo::Desk::Is::Unknown) p.why = "there is no photo with that number, or it was already picked up";
        if (!p.why.empty() || p.jpeg.empty()) { out.Map(1).Text("why").Text(p.why.empty() ? "it is empty" : p.why); return; }
        out.Map(3).Text("width").Int(p.width).Text("height").Int(p.height).Text("data").Text(uri ? "data:image/jpeg;base64," + syncb64::EncodeBytes(reinterpret_cast<const uint8_t*>(p.jpeg.data()), p.jpeg.size()) : p.jpeg);
    });
}

inline void World::StepPhotos() {
    if (photo::Camera* const camera = photos_.Empty() ? nullptr : game_.Camera()) photos_.Step(*camera, now_);
}

/// "/photos", "/photos off", "/photos on". It stays for the next day.
inline bool World::PhotoOrders(const std::string& line) {
    const std::vector<std::string> words = Words(line);
    if (words.empty() || Lower(words[0]) != "photos" || !game_.Camera()) return false;
    const std::string what = words.size() > 1 ? Lower(words[1]) : std::string();
    if (what == "on" || what == "off") game_.KeepPhotos(what == "on");
    std::string who;
    for (const auto& kv : photosBy_) who += (who.empty() ? "" : ", ") + kv.first + " (" + std::to_string(kv.second) + ")";
    const auto said = convars_.find("scarlett_photos");
    SayInChat("", (game_.PhotosWanted() ? i18n::Tr("The resources can take photos of the game, without pages nor chat", "Los recursos pueden hacer fotos del juego, sin p\xC3\xA1ginas ni chat") : i18n::Tr("No resource can take photos of your game", "Ning\xC3\xBAn recurso puede hacer fotos de tu juego"))
        + std::string(said != convars_.end() && Lower(said->second) == "off" ? i18n::Tr(", and this server has them off", ", y este servidor las tiene apagadas") : "")
        + ". " + (who.empty() ? i18n::Tr("None was taken here", "Aqu\xC3\xAD no se ha hecho ninguna") : i18n::Tr("Taken here: ", "Hechas aqu\xC3\xAD: ") + who) + ". /photos on|off");
    return true;
}

}  // namespace scarlett::script
