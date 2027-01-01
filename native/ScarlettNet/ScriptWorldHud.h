// SPDX-License-Identifier: Apache-2.0
// What the plugin draws by itself (chat, list, names, marks, voice): the resources of the server decide which parts there are, and
// the functions of FiveM that talk about them.
#pragma once

namespace scarlett::script {

/// From any thread: a line of the chat that is not an order. True when the server will give it back to everybody, also here.
inline bool World::OfferChat(const std::string& line) {
    if (!Active() || !serverChat_.load(std::memory_order_acquire) || line.empty()) return false;
    std::lock_guard<std::mutex> lock(netMu_);
    inbox_.push_back(In{kTagChat, Bytes(line.begin(), line.end())});
    return true;
}

inline void World::Said(const std::string& line) {
    if (!open_) return;
    Message m;
    m.kind = MessageKind::ClientEvent;
    m.name = kChatEvent;
    mp::Writer w;
    w.Array(1).Text(line);
    m.data = w.Data();
    Send(m);
}

/// Without this setting the server is one of before, or runs no resources: everything is drawn.
inline void World::ChooseHud() {
    const auto it = convars_.find(kHudConvar);
    uint32_t hud = it == convars_.end() ? uint32_t(kHudAll) : 0;
    if (it != convars_.end()) {
        static constexpr const char* kParts[] = {"chat", "playerlist", "playernames", "playerblips", "voice"};
        const std::string all = "," + it->second + ",";
        for (uint32_t i = 0; i < std::size(kParts); ++i) if (all.find("," + std::string(kParts[i]) + ",") != std::string::npos) hud |= 1u << i;
        // The old shop has money of its own. Who has an economy says that it goes; a server of before says nothing, and it stays.
        if (all.find(",-shop,") == std::string::npos) hud |= kHudShop;
    }
    hud_.store(hud, std::memory_order_release);
    serverChat_.store(it != convars_.end(), std::memory_order_release);
}

// ---------------------------------------------------------------- what is shown while an order is written

inline std::vector<ChatHint> World::Suggest(const std::string& line, size_t most) const {
    std::vector<ChatHint> out;
    if (line.empty() || line[0] != '/') return out;
    const std::string word = Lower(line.substr(0, line.find(' '))), typed = Lower(line);
    const bool whole = line.find(' ') != std::string::npos;
    const auto fits = [&](const std::string& name) {  // also the ones of several words, as "/group invite"
        if (!whole || name == word) return true;
        if (name.compare(0, word.size(), word) != 0 || name[word.size()] != ' ') return false;
        return typed.compare(0, name.size(), name) == 0 || name.compare(0, typed.size(), typed) == 0;
    };
    std::lock_guard<std::mutex> lock(hintMu_);
    for (auto it = hints_.lower_bound(word); it != hints_.end() && out.size() < most; ++it) {
        if (it->first.compare(0, word.size(), word) != 0) break;
        if (fits(it->first)) out.push_back(it->second);
    }
    return out;
}

inline void World::AddHint(const std::string& name, const std::string& help, std::vector<std::string> words, Bytes whole) {
    if (name.size() < 2 || name[0] != '/' || name.size() > 64) return;
    std::lock_guard<std::mutex> lock(hintMu_);
    ChatHint& h = hints_[Lower(name)];
    // The server only knows the name: it does not erase what a resource explains.
    if (help.empty() && words.empty() && !h.name.empty()) return;
    if (hints_.size() > kMaxHints) { hints_.erase(Lower(name)); return; }
    if (whole.size() > kMaxHintBytes) {
        whole.clear();
        game_.Log(1, "scripts", name + ": its explanation takes more than 32 KB, so the chat only shows its name");
    }
    h = ChatHint{name, help.substr(0, 200), std::move(words), std::move(whole)};
}

/// A text, or one for each language: { en = '...', es = '...' }.
inline std::string World::HintText(mp::Reader& a) {
    if (a.NextIsText()) return a.Text();
    if (!a.NextIsMap()) { a.Skip(); return {}; }
    const std::string mine = game_.Language();
    std::string english, other;
    bool found = false;
    for (size_t n = a.Map(); n > 0; --n) {
        const std::string language = a.NextIsText() ? a.Text() : (a.Skip(), std::string());
        if (!a.NextIsText()) { a.Skip(); continue; }
        const std::string text = a.Text();
        if (language == mine) { other = text; found = true; }
        else if (language == "en") english = text;
    }
    return found ? other : english;
}

/// One command: { name = '/x', help = '...', params = { { name = 'player', help = '...' } } }
inline void World::ReadHint(mp::Reader& from) {
    Bytes whole = from.Raw();
    mp::Reader a(whole);
    std::string name, help;
    std::vector<std::string> words;
    for (size_t n = a.Map(); n > 0; --n) {
        const std::string key = a.Text();
        if (key == "name" && a.NextIsText()) name = a.Text();
        else if (key == "help") help = HintText(a);
        else if (key == "params") words = ReadHintWords(a);
        else a.Skip();
    }
    AddHint(name, help, std::move(words), std::move(whole));
}

inline std::vector<std::string> World::ReadHintWords(mp::Reader& a) {
    std::vector<std::string> words;
    if (!a.NextIsList()) { a.Skip(); return words; }
    for (size_t k = a.Array(); k > 0; --k) {
        if (!a.NextIsMap()) { a.Skip(); continue; }
        std::string word;
        for (size_t n = a.Map(); n > 0; --n) {
            if (a.Text() == "name") word = HintText(a);
            else a.Skip();
        }
        if (!word.empty() && words.size() < 12) words.push_back(word.substr(0, 40));
    }
    return words;
}

/// The events of the chat of FiveM, that the resources send without asking who draws it.
inline void World::ChatOrder(const std::string& name, const Bytes& args) {
    if (name == "chat:addMessage") { if (Hud() & kHudChat) ShowChat(args); return; }
    if (name == "chat:clear") { game_.ClearChat(); return; }
    try {
        mp::Reader a(args);
        size_t n = a.Array();
        if (n == 0) return;
        if (name == "chat:addSuggestions") {
            if (a.NextIsList()) for (size_t k = a.Array(); k > 0; --k) { if (a.NextIsMap()) ReadHint(a); else a.Skip(); }
            else if (a.NextIsMap()) ReadHint(a);
        } else if (name == "chat:addSuggestion") {
            if (a.NextIsMap()) { ReadHint(a); return; }
            if (!a.NextIsText()) return;
            mp::Writer w;
            w.Map((std::min)(n, size_t(3))).Text("name").Text(a.Text());
            if (n > 1) w.Text("help").Raw(a.Raw());
            if (n > 2) w.Text("params").Raw(a.Raw());
            const Bytes one = w.Data();
            mp::Reader again(one);
            ReadHint(again);
        } else if (name == "chat:removeSuggestion" && a.NextIsText()) {
            std::lock_guard<std::mutex> lock(hintMu_);
            hints_.erase(Lower(a.Text()));
        }
    } catch (const mp::Error&) {}  // whatever does not have that shape is not a suggestion
}

inline void World::ClearHud() {
    ChooseHud();
    game_.VoiceRange(0);
    game_.TalkRange(voiceMetres_ = 0);
    std::lock_guard<std::mutex> lock(hintMu_);
    hints_.clear();
}

inline void World::DefineHud() {
    // How far this player speaks, in metres: a whisper or a shout. The server has its own limit.
    for (const char* name : {"NetworkSetTalkerProximity", "MumbleSetTalkerProximity", "MumbleSetAudioInputDistance"})
        Define(name, [this](Resource&, mp::Reader& a, mp::Writer& out) { game_.TalkRange(voiceMetres_ = a.Number()); out.Array(0); });
    Define("MumbleSetAudioOutputDistance", [this](Resource&, mp::Reader& a, mp::Writer& out) { game_.VoiceRange(a.Number()); out.Array(0); });
    // How loud another player is, in this computer. With one value it only says it. It is remembered from one day to the next.
    Define("ScarlettVoiceVolume", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        uint32_t n = 0;
        const bool there = PlayerAt(a, n);
        const double set = a.End() || a.NextIsNil() ? -1.0 : (std::max)(0.0, (std::min)(2.0, a.Number()));
        if (there && n != self_) out.Array(1).Number(game_.VolumeOf(players_[n].id, set)); else out.Array(1).Nil();
    });
    for (const char* name : {"NetworkGetTalkerProximity", "MumbleGetTalkerProximity"})
        Define(name, [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Number(voiceMetres_ > 0 ? voiceMetres_ : game_.UsualVoice()); });
    for (const char* name : {"NetworkIsPlayerTalking", "MumbleIsPlayerTalking"})
        Define(name, [this](Resource&, mp::Reader& a, mp::Writer& out) {
            uint32_t n = 0;
            const bool there = PlayerAt(a, n);
            out.Array(1).Bool(there && game_.Talking(n == self_ ? std::string() : players_[n].id));
        });
    for (const char* name : {"MumbleIsConnected", "NetworkIsVoiceActive"})
        Define(name, [this](Resource&, mp::Reader&, mp::Writer& out) { out.Array(1).Bool((Hud() & kHudVoice) != 0); });
}

}  // namespace scarlett::script
