// SPDX-License-Identifier: Apache-2.0
// The models that the resources bring: the lines "scarlett_model" of their manifest. Here they are read, and every function that asks about a model
// finds out about them. ModelShelf.h says when the game has each one. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

inline constexpr const char* kModelsConvar = "scarlett_models";
inline constexpr size_t kMostModelsOfOne = 64;

/// Before its maps and its scripts: they already speak of them. The files are read later, one in each frame.
inline void World::OpenModels(Resource& r) {
    if (!game_.Models()) return;
    for (int64_t i = 0; i < r.package->MetaCount("scarlett_model") && i < int64_t(kMostModelsOfOne); ++i) {
        const std::string* const path = r.package->Meta("scarlett_model", i);
        const std::string name = path ? ownmodel::NameOf(*path) : std::string();
        if (name.empty()) { Say(r, 1, "a model has a name that cannot be used"); continue; }
        LearnModel(name);
        const ModelComing m{r.instance, *path, name, abi::ModelFromText(name)};
        if (const std::string why = game_.Models()->Expect(r.instance, r.id, m.key); !why.empty()) Say(r, 1, *path + ": " + why);
        else modelsComing_.push_back(m);
    }
}

/// @return why not, or nothing
inline std::string World::ReadModel(const Resource& r, const ModelComing& m, ownmodel::Content& out) {
    const PackageFile* const f = r.package->Find(m.path);
    Bytes data;
    if (!f || f->bytes > ownmodel::kMostBytes || !store_.ReadCached(f->sha, f->bytes, data)) return "it did not come, or it is too big";
    std::vector<places::Wrong> wrong;
    if (!ownmodel::Read(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()), out.shape, wrong))
        return wrong.empty() ? "it cannot be read" : (wrong[0].line > 0 ? "line " + std::to_string(wrong[0].line) + ": " : std::string()) + wrong[0].why;
    out.mesh = ownmodel::solid::Build(out.shape);
    if (out.mesh.faces == 0 && !out.shape.solidFaces.empty()) return "none of its solid faces has a surface";
    out.name = m.name;
    out.key = m.key;
    out.id = f->sha;
    const auto image = std::make_shared<picture::Image>();
    if (out.shape.picture.empty()) {
        // One color is a small picture of that color.
        image->width = image->height = ownmodel::kLeastPicture;
        for (uint32_t i = 0; i < image->width * image->height; ++i) { image->rgba.insert(image->rgba.end(), out.shape.color, out.shape.color + 3); image->rgba.push_back(255); }
    } else {
        const PackageFile* const p = r.package->Find(ownmodel::BesideOf(m.path, out.shape.picture));
        if (!p || p->bytes > picture::kMostBytes || !store_.ReadCached(p->sha, p->bytes, data)) return "its picture " + out.shape.picture + " did not come, or it is too big";
        if (const char* const bad = picture::Read(data.data(), data.size(), *image)) return "its picture " + out.shape.picture + ": " + bad;
        if (!ownmodel::FitsPicture(image->width) || !ownmodel::FitsPicture(image->height)) return "its picture " + out.shape.picture + " needs sides of 16, 32, 64, 128, 256 or 512";
        out.id += p->sha;
    }
    out.image = image;
    return {};
}

/// 0 it is not one of these, 1 it is, and -1 it is but it cannot be used.
inline int World::OwnModel(uint64_t key) {
    const ownmodel::Shelf* const shelf = game_.Models();
    const int is = shelf ? shelf->Is(key) : 0;
    return is > 0 && ModelsOff() ? -1 : is;
}
/// @param wanted  somebody asks for it, and not only whether it has come
/// @return whether it is one of these and it is not ready, so that the game does not have to be asked
inline bool World::ModelWaits(uint64_t key, bool wanted) {
    ownmodel::Shelf* const shelf = game_.Models();
    if (!shelf || shelf->Is(key) == 0) return false;
    return wanted ? shelf->TheGate().Note(key) : !shelf->IsReady(key);
}
inline bool World::ModelsOff() const {
    const auto set = convars_.find(kModelsConvar);
    return modelsOff_ || (set != convars_.end() && Lower(set->second) == "off");
}

inline void World::StepModels() {
    ownmodel::Shelf* const shelf = game_.Models();
    if (!shelf) return;
    if (!modelsComing_.empty()) {
        const ModelComing m = std::move(modelsComing_.front());
        modelsComing_.pop_front();
        if (Resource* const r = Find(m.instance)) {
            const auto c = std::make_shared<ownmodel::Content>();
            std::string why = ReadModel(*r, m, *c);
            if (why.empty()) why = shelf->Bring(r->instance, r->id, c);
            else shelf->Forget(r->instance, m.key);
            if (!why.empty()) {
                Say(*r, 1, m.path + ": " + why);
                Report(r->id, 1, m.path + ": " + why);
                if (shelf->Is(m.key) == 0) placer_.Tell(m.key, false);
            }
        }
    }
    const bool off = ModelsOff();
    if (!shelf->Empty() && off != std::exchange(modelsWereOff_, off)) {
        game_.Log(0, "models", off ? "the models of the resources are off" : "the models of the resources are on");
        // What the scripts made with them goes too. The maps and the things of the server do it by themselves.
        for (auto it = made_.begin(); off && it != made_.end();) {
            if (it->state != Made::There || shelf->Is(it->model) == 0) { ++it; continue; }
            game_.Unmake(it->kind, it->entity);
            it = made_.erase(it);
        }
    }
    if (!shelf->Empty()) game_.PutModels(now_, off);
    for (const auto& c : shelf->TakeChanges()) {
        placer_.Tell(c.first, c.second);
        for (auto& s : shown_) if (s.second.is.model == c.first) s.second.again = 0;
        placedAt_ = placedReadAt_ = 0;
    }
    for (const auto& line : shelf->TakeLines()) {
        game_.Log(line.first ? 1 : 0, "models", line.second);
        if (line.first && open_) Report("models", 1, line.second);
    }
}

inline void World::ForgetModels(uint32_t instance) {
    modelsComing_.erase(std::remove_if(modelsComing_.begin(), modelsComing_.end(), [&](const ModelComing& m) { return m.instance == instance; }), modelsComing_.end());
    if (ownmodel::Shelf* const shelf = game_.Models()) shelf->Forget(instance);
}

/// "/models": which ones there are. "/models off" for who sees something strange, and "/models on" also tries again what could not be.
inline bool World::ModelOrders(const std::string& line) {
    const std::vector<std::string> words = Words(line);
    ownmodel::Shelf* const shelf = game_.Models();
    if (!shelf || words.empty() || Lower(words[0]) != "models") return false;
    const std::string what = words.size() > 1 ? Lower(words[1]) : "";
    if (what == "on" || what == "off") modelsOff_ = what == "off";
    if (what == "on") { game_.RetryModels(); shelf->Again(); }
    std::string now;
    size_t here = 0, all = 0;
    for (const ownmodel::Shelf::Line& m : shelf->Now()) {
        ++all;
        here += m.here;
        if (all <= 12) now += (now.empty() ? "" : ", ") + m.name + (m.bad ? i18n::Tr(" (it cannot be used)", " (no se puede usar)") : m.here ? "" : i18n::Tr(" (waiting)", " (en espera)"));
    }
    if (all > 12) now += "...";
    SayInChat("", (ModelsOff() ? i18n::Tr("The models of this server are off. ", "Los modelos de este servidor est\xC3\xA1n apagados. ") : std::string())
        + i18n::Tr("Models in the game: ", "Modelos en el juego: ") + std::to_string(here) + i18n::Tr(" of ", " de ") + std::to_string(all) + (now.empty() ? "" : ": " + now) + ". /models on, /models off");
    return true;
}

}  // namespace scarlett::script
