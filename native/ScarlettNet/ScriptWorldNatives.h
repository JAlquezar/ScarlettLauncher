// SPDX-License-Identifier: Apache-2.0
// The functions of the game, for the scripts: the table of ScriptNatives.gen.h by name and by hash, and what the server turns off.
// Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// The server can close all that nobody has gone over ("checked"), or some by their name, while people play.
inline void World::ChooseNatives() {
    const auto value = [this](const char* name) { const auto it = convars_.find(name); return it == convars_.end() ? std::string() : Lower(it->second); };
    const bool checked = value(kNativesConvar) == "checked";
    std::set<std::string> off;
    std::string word;
    for (char c : value(kNativesOffConvar) + ",") {
        if (c != ',') { if (c != ' ') word += c; continue; }
        if (!word.empty()) off.insert(std::move(word));
        word.clear();
    }
    for (size_t i = 0; i < std::size(kNatives); ++i)
        nativeOff_[i] = (checked && i >= kFirstOfBulk) || (!off.empty() && off.count(Lower(kNatives[i].name)) != 0);
}

inline void World::CallNative(size_t i, Resource& r, mp::Reader& a, mp::Writer& out) {
    const Native& n = kNatives[i];
    if (nativeOff_[i]) throw mp::Error(std::string(n.name) + " is turned off in this server");
    if (!n.sure && !nativeTold_[i]) {
        nativeTold_[i] = true;
        game_.Log(0, "script:" + r.id, std::string(n.name) + ": only one public source gives this name. If it does something else, say it to the authors of Scarlett");
    }
    Cells cells;
    uint64_t ret[4]{};
    const bool there = PackCells(n, a, [this](int64_t number, uint64_t half[2]) {
        const abi::NativeHandle h = number == kOwnPed ? game_.LocalPed() : EntityAt(number);
        half[0] = h.lo;
        half[1] = h.hi;
        return h.IsValid();
    }, cells, r.dialect);
    // An entity that is gone gives zero, false or nothing, as in FiveM. The game never sees it.
    if (there && !game_.Call(n, cells, ret)) throw mp::Error(std::string(n.name) + " is not available in this game");
    UnpackResult(n, ret, cells, [this](uint64_t lo, uint64_t hi) { return HandleOf(abi::NativeHandle{lo, hi}); }, out, r.dialect);
}

inline void World::DefineNatives() {
    for (size_t i = 0; i < std::size(kNatives); ++i) {
        const Native& n = kNatives[i];
        nativeByHash_.emplace(n.hash, i);  // the first one with each hash: the reviewed ones go before
        Define(n.name, [this, i](Resource& r, mp::Reader& a, mp::Writer& out) { CallNative(i, r, a, out); });
    }
    // The first argument is the hash, the rest go to the function. What the world itself answers by that name goes first.
    Define("InvokeNative", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const uint64_t hash = a.NextIsText() ? std::strtoull(a.Text().c_str(), nullptr, 0) : uint64_t(a.Int());
        // This game keeps the hashes of Red Dead Redemption 2 with the halves swapped and every bit turned over.
        const uint64_t before = ~(hash << 32 | hash >> 32);
        auto it = nativeByHash_.find(hash);
        if (it == nativeByHash_.end()) it = nativeByHash_.find(before);
        if (it == nativeByHash_.end()) {
            char text[160];
            std::snprintf(text, sizeof(text), "0x%016llX is not a function that Scarlett offers. The hashes of GTA V are others: call it by its name", static_cast<unsigned long long>(hash));
            throw mp::Error(text);
        }
        functions_[size_t(functionIds_.at(kNatives[it->second].name))](r, a, out);
    });
}

}  // namespace scarlett::script
