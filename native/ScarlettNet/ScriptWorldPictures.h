// SPDX-License-Identifier: Apache-2.0
// The drawings of the resources: a PNG of their files where a name of the game can go, in an icon of the phone and in a mark of the map.
// PictureShelf.h says how many, and PictureStore.h gives them to the game. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

inline constexpr const char* kPicturesConvar = "scarlett_pictures";
inline constexpr size_t kMostPicturesOfOne = 64;  // files of a resource, good or bad: each one is read once

/// Whether what a script says is one of its files, and not something of the game.
inline bool World::IsDrawing(const std::string& name) {
    const std::string s = Lower(name.substr(0, 512));
    return s.size() > 4 && s.compare(s.size() - 4, 4, ".png") == 0;
}

/// @return its number, or zero: it is said once why
inline uint64_t World::DrawingOf(Resource& r, const std::string& file, picture::Use use) {
    picture::Shelf* const shelf = game_.Pictures();
    if (!shelf) return 0;
    const auto key = std::make_tuple(r.instance, file, use);
    const auto it = drawings_.find(key);
    if (it != drawings_.end()) return it->second;
    const auto first = drawings_.lower_bound(std::make_tuple(r.instance, std::string(), picture::Use::Phone));
    size_t mine = 0;
    for (auto i = first; i != drawings_.end() && std::get<0>(i->first) == r.instance; ++i) ++mine;
    if (mine > kMostPicturesOfOne) return 0;
    uint64_t& id = drawings_[key];
    std::string why;
    const PackageFile* const f = SoundNamed(r, file);
    Bytes data;
    const auto image = std::make_shared<picture::Image>();
    if (mine == kMostPicturesOfOne) why = "a resource can use up to 64 drawings";
    else if (!f) why = "it is not in the files of its fxmanifest.lua";
    else if (f->bytes > picture::kMostBytes) why = "it is bigger than 512 KB";
    else if (!store_.ReadCached(f->sha, f->bytes, data)) why = "it could not be read";
    else if (const char* const bad = picture::Read(data.data(), data.size(), *image)) why = bad;
    else {
        if (use == picture::Use::Map && picture::Full(picture::Shape(*image))) Say(r, 1, "drawing " + file + ": the map only uses its shape, and nothing of it is clear: it will be a full square");
        id = shelf->Want(image, use, why);
    }
    if (id == 0) Say(r, 1, "drawing " + file + ": " + why);
    return id;
}

/// What the game calls it. Zero while it does not have it.
inline uint64_t World::DrawingName(uint64_t id) {
    picture::Shelf* const shelf = id != 0 ? game_.Pictures() : nullptr;
    return shelf ? shelf->Name(id) : 0;
}

/// A mark with a drawing wears it when the game has it. Meanwhile, and if it goes away, what it had before.
inline void World::DrawMark(Mark& m) {
    if (m.drawing == 0) return;
    const uint64_t name = DrawingName(m.drawing);
    m.look.sprite = name != 0 ? int64_t(name) : m.plain;
}

/// Once per frame, before the phone and the map look at them.
inline void World::StepPictures() {
    picture::Shelf* const shelf = game_.Pictures();
    if (!shelf) return;
    const auto set = convars_.find(kPicturesConvar);
    const bool off = set != convars_.end() && set->second == "off";
    if (off != picturesOff_) {
        picturesOff_ = off;
        phoneChanged_ = true;  // those of the phone are not taken out of the game: it is told to use its own
        game_.Log(0, "pictures", off ? "the server turned the drawings of the resources off" : "the drawings of the resources are on");
    }
    if (drawings_.empty() && picturesSeen_ == shelf->Changes()) return;
    game_.PutPictures(now_, off);
    if (picturesSeen_ == shelf->Changes()) return;
    picturesSeen_ = shelf->Changes();
    phoneChanged_ = true;
    for (auto& r : fivem_) for (auto& m : r.second.marks) if (m.second.drawing != 0) { DrawMark(m.second); DressMark(server_side_, m.first, m.second); }
}

inline void World::ForgetPictures(uint32_t instance) {
    picture::Shelf* const shelf = game_.Pictures();
    for (auto it = drawings_.lower_bound(std::make_tuple(instance, std::string(), picture::Use::Phone)); it != drawings_.end() && std::get<0>(it->first) == instance; it = drawings_.erase(it))
        if (shelf && it->second != 0) shelf->LetGo(it->second);
    if (shelf && drawings_.empty()) game_.PutPictures(now_, false);  // there may not be another step, and the map has to get its own back
}

}  // namespace scarlett::script
