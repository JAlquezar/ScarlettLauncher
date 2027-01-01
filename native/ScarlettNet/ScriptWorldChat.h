// SPDX-License-Identifier: Apache-2.0
// The chat drawn by the page of a resource. The plugin draws its own until a page says that it is there, and again as soon as that page
// cannot be seen. What is written goes to the server by the same way with one and with the other.
#pragma once

namespace scarlett::script {

/// What the plugin draws meanwhile: the page that comes later has it too. With netMu_ held.
inline void World::Missed(const std::string& author, const std::string& text) {
    if (text.empty()) return;
    missed_.push_back(MissedLine{author, text, std::chrono::steady_clock::now()});
    if (missed_.size() > kMaxMissed) missed_.pop_front();
}

/// From the thread of the network: a line that came for the chat. True when a page has it: then it is for that page.
inline bool World::OfferLine(const std::string& author, const std::string& text) {
    if (!chatByPage_.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(netMu_);
        Missed(author, text);
        return false;
    }
    Bytes both(author.begin(), author.end());
    both.push_back(0);
    both.insert(both.end(), text.begin(), text.end());
    std::lock_guard<std::mutex> lock(netMu_);
    if (++linesComing_ <= kMaxLinesComing) inbox_.push_back(In{kTagLine, std::move(both)});  // the game may not run for a long time
    return true;
}

inline void World::OnLine(const std::string& both) {
    const size_t cut = both.find('\0');
    SayInChat(both.substr(0, cut), cut == std::string::npos ? std::string() : both.substr(cut + 1));
}

inline void World::SayInChat(const std::string& author, const std::string& text) {
    Resource* const r = chatOf_ == 0 ? nullptr : Find(chatOf_);
    if (!r) {
        { std::lock_guard<std::mutex> lock(netMu_); Missed(author, text); }
        game_.Chat(author.empty() ? text : author + ": " + text);
        return;
    }
    game_.Told(author.empty() ? text : author + ": " + text);
    mp::Writer w;
    w.Array(2).Text(author).Text(text);
    Whisper(*r, "scarlett:chatLine", w.Data());
}

/// Why that resource cannot draw the chat now, or nothing if it can.
inline std::string World::NoChatFor(const Resource& r) const {
    if (!pages_ || !r.page) return "the resource has no page";
    const auto way = convars_.find(kChatConvar);
    if (way != convars_.end() && way->second == "native") return "the server wants the one of the plugin";
    if ((Hud() & kHudChat) == 0) return "the server turned the chat off";
    if (!pages_->PagesDrawn()) return "the pages are not on the screen";
    return {};
}

inline void World::HandChat(uint32_t instance) {
    if (chatOf_ == instance) return;
    chatOf_ = instance;
    chatByPage_.store(instance != 0, std::memory_order_release);
    game_.ChatByPage(instance != 0);
}

/// Once per frame, before the scripts run.
inline void World::StepChat() {
    const bool asked = game_.ChatAsked();  // also when nobody has it: a key of before does not open it later
    if (chatOf_ == 0) return;
    Resource* const r = Find(chatOf_);
    const std::string why = r ? NoChatFor(*r) : "its resource stopped";
    const Bytes none = mp::Writer().Array(0).Take();
    if (!why.empty()) {
        HandChat(0);
        game_.Log(0, "scripts", "the plugin draws the chat: " + why);
        if (r) Whisper(*r, "scarlett:chatLost", none);
    } else if (asked) {
        // A page that has all the keys goes first. One that is in the phone of the game, or that leaves the keys to the game, does not.
        const nui::Hold now = focus_.Now();
        if (now.resource == r->id || (now.keyboard && !now.keep && !(glassOf_ != 0 && glassWalks_))) return;
        focus_.Invite(r->id, now_);
        Whisper(*r, "scarlett:chatOpen", none);
    }
}

inline void World::DefineChat() {
    // (yes or no). With yes, the page of the resource draws the chat and the plugin does not. Returns whether it has it, why not, and what the plugin
    // drew of the players and of itself until now: { author, text, ago }, in milliseconds. Then it hears
    // scarlett:chatOpen when the player uses the key, scarlett:chatLine (author, text) and scarlett:chatLost.
    Define("ScarlettChatTake", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        if (!Absent(a) && !a.Truth()) {
            if (chatOf_ == r.instance) HandChat(0);
            out.Array(1).Bool(true);
            return;
        }
        std::string why = NoChatFor(r);
        if (why.empty() && chatOf_ != 0 && chatOf_ != r.instance && Find(chatOf_)) why = "another resource has it";
        if (!why.empty()) { out.Array(2).Bool(false).Text(why); return; }
        HandChat(r.instance);
        std::deque<MissedLine> missed;
        { std::lock_guard<std::mutex> lock(netMu_); missed.swap(missed_); }
        out.Array(3).Bool(true).Nil().Array(missed.size());
        const auto now = std::chrono::steady_clock::now();
        for (const MissedLine& m : missed) out.Map(3).Text("author").Text(m.author).Text("text").Text(m.text).Text("ago").Int(std::chrono::duration_cast<std::chrono::milliseconds>(now - m.at).count());
    });
    // What the player wrote: an order or something to say. Only from the one that draws the chat.
    Define("ScarlettChatSend", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        std::string line = a.Text();
        for (char& c : line) if (uint8_t(c) < 32 || uint8_t(c) == 127) c = ' ';
        line.erase(0, line.find_first_not_of(' '));
        line.erase(line.find_last_not_of(' ') + 1);
        const bool can = chatOf_ == r.instance && !line.empty() && line.size() <= kChatSent;
        if (can) game_.ChatWrite(line);
        out.Array(1).Bool(can);
    });
    // The orders that somebody explained or registered, as they were told: { name, help, params }. The plugin has them since before this resource.
    Define("ScarlettChatHints", [this](Resource&, mp::Reader&, mp::Writer& out) {
        std::lock_guard<std::mutex> lock(hintMu_);
        out.Array(1).Array(hints_.size());
        for (const auto& kv : hints_) if (kv.second.whole.empty()) out.Map(1).Text("name").Text(kv.second.name); else out.Raw(kv.second.whole);
    });
    // Everybody that is playing, also the ones that are too far away for GetActivePlayers.
    Define("ScarlettPlayers", [this](Resource&, mp::Reader&, mp::Writer& out) {
        out.Array(1).Array(players_.size());
        for (const auto& kv : players_) out.Map(2).Text("id").Int(kv.first).Text("name").Text(kv.second.name);
    });
    Define("GetRegisteredCommands", [this](Resource&, mp::Reader&, mp::Writer& out) {
        out.Array(1).Array(commands_.size());
        for (const auto& kv : commands_) {
            const Resource* const of = Find(kv.second.instance);
            out.Map(2).Text("name").Text(kv.second.name).Text("resource").Text(of ? of->id : std::string());
        }
    });
}

}  // namespace scarlett::script
