// SPDX-License-Identifier: Apache-2.0
// The models, for the scripts of FiveM. They know them by a number of 32 bits that comes from the name, and this game by another one of
// 64 that comes from the same name. Many names are in both games, so what is kept here is the name behind each short number.
// Part of ScriptWorld.h.
#pragma once

#include <iterator>

namespace scarlett::script {

inline void World::LearnModel(const std::string& name) {
    constexpr size_t kMost = 32768;
    if (name.empty() || name.size() > 64 || modelNames_.size() >= kMost) return;
    const uint32_t number = detail::Joaat(name);
    if (!modelNames_.emplace(number, name).second) return;
    modelShorts_.emplace(PlayerModelOf(abi::ModelFromText(name)), number);
}

/// What the scripts write between ` and `, and what they give to GetHashKey as it is. The rest is told while they run.
inline void World::LearnModels(Resource& r, const std::string& code) {
    const auto word = [&](size_t from, char end) {
        size_t to = from;
        while (to < code.size() && to - from <= 64 && (std::isalnum(uint8_t(code[to])) != 0 || code[to] == '_' || code[to] == '-')) ++to;
        if (to > from && to < code.size() && code[to] == end) LearnModel(code.substr(from, to - from));
    };
    for (size_t i = code.find('`'); i != std::string::npos; i = code.find('`', i + 1)) word(i + 1, '`');
    for (const char* f : {"GetHashKey", "joaat"})
        for (size_t i = code.find(f); i != std::string::npos; i = code.find(f, i + 1)) {
            size_t at = i + std::strlen(f);
            while (at < code.size() && (code[at] == ' ' || code[at] == '(')) ++at;
            if (at < code.size() && (code[at] == '\'' || code[at] == '"')) word(at + 1, code[at]);
        }
    if (r.longModels) return;
    r.longModels = code.find("GetModelKey") != std::string::npos;
    for (size_t i = code.find("0x"); i != std::string::npos && !r.longModels; i = code.find("0x", i + 2)) {
        size_t to = i + 2;
        while (to < code.size() && std::isxdigit(uint8_t(code[to])) != 0) ++to;
        r.longModels = to - i == 18;
    }
}

/// The game says it. What it does not have now may be there later, so only the good answers are kept.
inline bool World::ModelIsHere(uint64_t key) {
    if (key == 0) return false;
    if (const int own = OwnModel(key); own != 0) return own > 0;
    if (modelsHere_.count(key) != 0) return true;
    static const size_t kAsk = size_t(std::find_if(std::begin(kNatives), std::end(kNatives), [](const Native& n) { return std::strcmp(n.name, "IsModelInCdimage") == 0; }) - std::begin(kNatives));
    if (kAsk >= std::size(kNatives)) return true;
    Cells cells;
    cells.Add(key);
    uint64_t ret[4]{};
    if (game_.Call(kNatives[kAsk], cells, ret) && uint32_t(ret[0]) == 0) return false;
    modelsHere_.insert(key);
    return true;
}

inline World::Model World::ModelMeant(const detail::Given& g) {
    uint64_t m = PlayerModelOf(g.type == detail::Given::Text ? abi::ModelFromText(g.s) : uint64_t(g.AsInt()));
    if (IsShort(m)) {
        const auto it = modelNames_.find(uint32_t(m));
        if (m == 0 || it == modelNames_.end()) return Model{};
        m = PlayerModelOf(abi::ModelFromText(it->second));
    }
    return Model{m, ModelIsHere(m)};
}

inline void World::TellModel(Resource& r, const detail::Given& g, const char* what) {
    std::string name = g.type == detail::Given::Text ? g.s : std::to_string(g.AsInt());
    if (g.type != detail::Given::Text) { const auto it = modelNames_.find(uint32_t(g.AsInt())); if (it != modelNames_.end()) name = it->second; }
    if (r.idle.insert("model " + name + what).second) game_.Log(0, "script:" + r.id, "the model '" + name + "' is not in this game: " + what);
}

/// A model that the game says, as this resource knows it: with the short number when somebody wrote its name, unless its scripts
/// already speak of the ones of this game.
inline int64_t World::ModelFor(const Resource& r, uint64_t key) const {
    if (r.dialect != Dialect::FiveM || r.longModels) return int64_t(key);
    const auto it = modelShorts_.find(key);
    return it == modelShorts_.end() ? int64_t(key) : int64_t(int32_t(it->second));
}

}  // namespace scarlett::script
