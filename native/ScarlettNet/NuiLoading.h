// SPDX-License-Identifier: Apache-2.0
// The loading screen of the server: a page that covers the game from the moment that the player connects until the resources
// run and the world can be seen. The game takes long until it runs scripts, so nothing here waits for it.
#pragma once

#include "NuiLink.h"
#include "ScriptWire.h"

#include <cstdio>

namespace scarlett::nui {

/// How far the join is, told by the game and by the scripts.
struct LoadState {
    bool world = false;    // the player can see the world
    bool scripts = false;  // the resources of this server are being started
    int started = 0, total = 0;
    bool Same(const LoadState& o) const { return world == o.world && scripts == o.scripts && started == o.started && total == o.total; }
};

/// When it ends. Whatever happens, there is an end: a page that nobody closes must not leave the player without the game.
class LoadRules {
public:
    static constexpr uint64_t kSettleMs = 1000;    // everything is ready for this long: the list of resources arrives in pieces
    static constexpr uint64_t kStuckMs = 20000;    // the world is there, and nothing advances
    static constexpr uint64_t kManualMs = 180000;  // its resource said that it closes it, and does not

    enum class End { No, Ready, Stuck };

    void Begin(bool manual) { manual_ = manual; last_ = {}; world_ = moved_ = done_ = 0; }
    End Step(uint64_t now, const LoadState& s) {
        if (!s.Same(last_)) { last_ = s; moved_ = now; }
        if (!s.world) { done_ = 0; return End::No; }
        if (world_ == 0) world_ = moved_ = now;
        if (manual_) return now - world_ >= kManualMs ? End::Stuck : End::No;
        if (!s.scripts || s.started < s.total) { done_ = 0; return now - moved_ >= kStuckMs ? End::Stuck : End::No; }
        if (done_ == 0) done_ = now;
        return now - done_ >= kSettleMs ? End::Ready : End::No;
    }
    /// From 0 to 1, and only what is known: connected, the game runs, the resources, the world.
    static double Fraction(const LoadState& s) {
        return 0.1 + (s.scripts || s.world ? 0.2 : 0) + (s.scripts && s.total > 0 ? 0.5 * s.started / s.total : 0) + (s.world ? 0.2 : 0);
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

    void Open(const std::wstring& cache, script::PackageStore::Fetch fetch) { store_.Open(cache, std::move(fetch)); }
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

    void Step(uint64_t now, bool world, const Log& log) {
        std::lock_guard<std::mutex> lock(mu_);
        state_.world = world;
        if (wanted_) {
            wanted_ = false;
            ticket_ = ++last_;
            rules_.Begin(screen_.manual);
            fraction_ = -1;
            told_ = -1;
            store_.Want(ticket_, screen_.resource, screen_.digest);
        }
        for (script::PackageStore::Ready& r : store_.Take()) {
            if (r.ticket != ticket_ || ticket_ == 0) continue;
            ticket_ = 0;
            std::string page;
            if (r.package) if (const auto it = r.package->metadata.find("loadscreen"); it != r.package->metadata.end()) page = it->second;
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
        const LoadRules::End end = rules_.Step(now, state_);
        if (end != LoadRules::End::No) {
            log(end == LoadRules::End::Ready ? 0 : 1, screen_.resource, end == LoadRules::End::Ready ? "the loading screen closes: the player is in" : screen_.manual ? "the loading screen closes: its resource did not call ShutdownLoadingScreenNui" : "the loading screen closes: the resources do not advance");
            Close();
            return;
        }
        if (name_.empty()) return;
        const double f = LoadRules::Fraction(state_);
        if (f != fraction_) {
            fraction_ = f;
            char text[96];
            std::snprintf(text, sizeof(text), "{\"eventName\":\"loadProgress\",\"type\":\"loadProgress\",\"loadFraction\":%.3f}", f);
            pages_.Say(name_, text);
        }
        if (state_.scripts && state_.started != told_) {
            told_ = state_.started;
            pages_.Say(name_, "{\"eventName\":\"onLogLine\",\"type\":\"onLogLine\",\"message\":\"" + std::to_string(state_.started) + " / " + std::to_string(state_.total) + "\"}");
        }
    }

private:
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
    LoadState state_;
    std::string address_, been_, name_;
    uint32_t ticket_ = 0, last_ = 0;
    int told_ = -1;
    double fraction_ = -1;
    bool wanted_ = false, known_ = false;
    std::atomic<bool> covers_{false};
};

}  // namespace scarlett::nui
