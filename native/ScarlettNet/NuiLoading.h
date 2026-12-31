// SPDX-License-Identifier: Apache-2.0
// The loading screen of the server: a page that covers the game from the moment that the player connects until the resources
// run and the world can be seen. The game takes long until it runs scripts, so nothing here waits for it.
#pragma once

#include "NuiArrival.h"
#include "NuiLink.h"
#include "ScriptWire.h"

#include <cstdio>

namespace scarlett::nui {

/// When it ends. Whatever happens, there is an end: a page that nobody closes must not leave the player without the game.
class LoadRules {
public:
    static constexpr uint64_t kSettleMs = 1400;    // everything is ready for this long: the list of resources arrives in pieces, and the bar gets to its end
    static constexpr uint64_t kStuckMs = 20000;    // the world is there, and nothing advances
    static constexpr uint64_t kManualMs = 180000;  // its resource said that it closes it, and does not

    enum class End { No, Ready, Stuck };

    void Begin(bool manual) { manual_ = manual; last_ = {}; world_ = moved_ = done_ = 0; }
    End Step(uint64_t now, const LoadState& s) {
        if (!s.Same(last_)) { last_ = s; moved_ = now; }
        if (!s.world) { done_ = 0; return End::No; }
        if (world_ == 0) world_ = moved_ = now;
        if (manual_) return now - world_ >= kManualMs ? End::Stuck : End::No;
        if (!s.AllStarted()) { done_ = 0; return now - moved_ >= kStuckMs ? End::Stuck : End::No; }
        if (done_ == 0) done_ = now;
        return now - done_ >= kSettleMs ? End::Ready : End::No;
    }

private:
    bool manual_ = false;
    LoadState last_;
    uint64_t world_ = 0, moved_ = 0, done_ = 0;
};

class Loading {
public:
    static constexpr int kLayer = 100000;  // over any other page
    using Log = std::function<void(int level, const std::string& resource, const std::string& text)>;

    explicit Loading(Pages& pages) : pages_(pages) {}

    /// @param times  the file where what each part takes in this PC is kept
    void Open(const std::wstring& cache, script::PackageStore::Fetch fetch, std::wstring times = {}) {
        store_.Open(cache, std::move(fetch));
        file_ = std::move(times);
        FILE* f = nullptr;
        if (file_.empty() || _wfopen_s(&f, file_.c_str(), L"rb") != 0 || !f) return;
        char text[128]{};
        std::fread(text, 1, sizeof(text) - 1, f);
        std::fclose(f);
        times_ = LoadTimes::Read(text);
    }
    void Stop() { store_.Stop(); }

    // ---- Any thread.

    /// The server announced it, or a part of it.
    bool Hear(const Bytes& part) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto whole = parts_.Add(part);
        script::LoadScreen s;
        if (!whole || !script::DecodeLoadScreen(*whole, s)) return false;
        if (state_.world && !address_.empty() && address_ == been_) return true;  // the connection was cut and came back, with the player playing
        screen_ = std::move(s);
        wanted_ = true;
        return true;
    }
    /// Another session, or none. The scripts still talk about the previous one until they say its name.
    void Session(const std::string& address) {
        std::lock_guard<std::mutex> lock(mu_);
        Close();
        parts_ = script::Assembler(64 << 10);
        address_ = address;
        known_ = false;
        screen_.facts.clear();
        state_.scripts = false;
        state_.started = state_.total = 0;
    }
    void ScriptsKnow() { std::lock_guard<std::mutex> lock(mu_); known_ = true; }
    void Scripts(bool on, int started, int total) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!known_) return;
        state_.scripts = on;
        state_.started = started;
        state_.total = total;
    }
    /// A script closes it, its resource stopped, or the player used the emergency key.
    void End(const std::string& resource = "", bool unlessManual = false) {
        std::lock_guard<std::mutex> lock(mu_);
        if ((unlessManual && screen_.manual) || (!resource.empty() && _stricmp(resource.c_str(), screen_.resource.c_str()) != 0)) return;
        Close();
    }
    bool Say(const std::string& json) {
        std::lock_guard<std::mutex> lock(mu_);
        if (name_.empty()) return false;
        pages_.Say(name_, json);
        return true;
    }
    void Loaded(const std::string& page) { std::lock_guard<std::mutex> lock(mu_); if (!name_.empty() && page == name_) covers_ = true; }
    /// It is on its way, or can be seen.
    bool Shown() const { std::lock_guard<std::mutex> lock(mu_); return wanted_ || ticket_ != 0 || !name_.empty(); }
    /// It can be seen.
    bool Covers() const { return covers_.load(std::memory_order_acquire); }
    /// The server wants the player to pass the title of the game by themselves.
    bool KeepsTitle() const { std::lock_guard<std::mutex> lock(mu_); return screen_.facts.find("\"start\":false") != std::string::npos; }

    /// Until the world is there the game also hears the keyboard: it could be asking for a key behind the page.
    Hold Holds() const {
        std::lock_guard<std::mutex> lock(mu_);
        Hold h;
        h.resource = name_;
        h.keyboard = true;
        h.pointer = screen_.cursor;
        h.quiet = true;
        h.keep = !state_.world;
        return h;
    }

    // ---- The thread of the pages.

    void Step(uint64_t now, bool runs, bool world, const Log& log) {
        std::lock_guard<std::mutex> lock(mu_);
        state_.runs = runs;
        state_.world = world;
        if (wanted_) {
            wanted_ = false;
            ticket_ = ++last_;
            rules_.Begin(screen_.manual);
            pace_.Begin(now, state_, times_);
            fraction_ = -1;
            saidAt_ = 0;
            stage_.clear();
            told_ = -1;
            store_.Want(ticket_, screen_.resource, screen_.digest);
        }
        for (script::PackageStore::Ready& r : store_.Take()) {
            if (r.ticket != ticket_ || ticket_ == 0) continue;
            ticket_ = 0;
            std::string page;
            if (r.package) if (const std::string* named = r.package->Meta("loadscreen", 0)) page = *named;
            if (page.empty()) { log(2, screen_.resource, "no loading screen: " + (r.error.empty() ? "its package does not name one" : r.error)); continue; }
            name_ = screen_.resource + kLoadingMark;
            PageFiles f;
            f.resource = name_;
            f.page = page;
            f.layer = kLayer;
            f.package = r.package;
            f.data = "{\"address\":\"" + Plain(address_) + "\",\"facts\":" + (screen_.facts.empty() ? "{}" : screen_.facts) + "}";
            pages_.Open(std::move(f));
            log(0, screen_.resource, "loading screen");
        }
        if (ticket_ == 0 && name_.empty()) return;
        const double along = pace_.Step(now, state_);
        if (pace_.Learn(now, times_)) Remember();
        const LoadRules::End end = rules_.Step(now, state_);
        if (end != LoadRules::End::No) {
            log(end == LoadRules::End::Ready ? 0 : 1, screen_.resource, end == LoadRules::End::Ready ? "the loading screen closes: the player is in" : screen_.manual ? "the loading screen closes: its resource did not call ShutdownLoadingScreenNui" : "the loading screen closes: the resources do not advance");
            Close();
            return;
        }
        if (name_.empty()) return;
        if (const std::string stage = LoadPace::Stage(state_, pace_.Ready(now)); stage != stage_) {
            stage_ = stage;
            pages_.Say(name_, "{\"eventName\":\"scarlettStage\",\"type\":\"scarlettStage\",\"stage\":\"" + stage + "\"}");
        }
        if (along - fraction_ >= (along >= 1 ? 1e-9 : 0.001) && now - saidAt_ >= LoadPace::kTellMs) {
            fraction_ = along;
            saidAt_ = now;
            char text[96];
            std::snprintf(text, sizeof(text), "{\"eventName\":\"loadProgress\",\"type\":\"loadProgress\",\"loadFraction\":%.3f}", along);
            pages_.Say(name_, text);
        }
        if (state_.scripts && state_.started != told_) {
            told_ = state_.started;
            pages_.Say(name_, "{\"eventName\":\"onLogLine\",\"type\":\"onLogLine\",\"message\":\"" + std::to_string(state_.started) + " / " + std::to_string(state_.total) + "\"}");
        }
    }

private:
    void Remember() const {
        FILE* f = nullptr;
        if (file_.empty() || _wfopen_s(&f, file_.c_str(), L"wb") != 0 || !f) return;
        const std::string text = times_.Text();
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }
    void Close() {
        if (!name_.empty()) { pages_.Close(name_); if (state_.world) been_ = address_; }
        name_.clear();
        ticket_ = 0;
        wanted_ = false;
        covers_.store(false, std::memory_order_release);
    }
    static std::string Plain(const std::string& s) { std::string o; for (const char c : s) if (uint8_t(c) > 32 && uint8_t(c) < 127 && c != '"' && c != '\\') o += c; return o; }

    Pages& pages_;
    script::PackageStore store_;
    mutable std::mutex mu_;
    script::Assembler parts_{64 << 10};
    script::LoadScreen screen_;
    LoadRules rules_;
    LoadPace pace_;
    LoadTimes times_;
    LoadState state_;
    std::wstring file_;
    std::string stage_;
    uint64_t saidAt_ = 0;
    std::string address_, been_, name_;
    uint32_t ticket_ = 0, last_ = 0;
    int told_ = -1;
    double fraction_ = -1;
    bool wanted_ = false, known_ = false;
    std::atomic<bool> covers_{false};
};

}  // namespace scarlett::nui
