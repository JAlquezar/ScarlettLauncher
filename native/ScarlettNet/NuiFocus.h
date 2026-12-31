// SPDX-License-Identifier: Apache-2.0
// Who has the keyboard and the pointer: the game, or the page of a resource. Only rules, for the checks to go through.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace scarlett::nui {

/// What the pages hold now.
struct Hold {
    std::string resource;  // the last one that asked, which gets the keys and the clicks
    bool keyboard = false, pointer = false, keep = false;
    bool quiet = false;    // the game does not hear the mouse, although no page asked for the pointer
    bool phone = false;    // of the keyboard and the pad, only what the phone of the game uses: the player goes on walking
    bool writing = false;  // the player writes in a page that is in that phone: until they end, every key is for it
    bool over = false;     // it is not in that phone, although another page is: the chat, opened while they use it
    bool GameKeys() const { return !keyboard || keep || phone; }       // the game hears the keyboard and the pad
    bool GamePointer() const { return keep || (!pointer && !quiet); }            // the game hears the mouse
    bool Any() const { return keyboard || pointer; }
    bool operator==(const Hold& o) const { return resource == o.resource && keyboard == o.keyboard && pointer == o.pointer && keep == o.keep && quiet == o.quiet && phone == o.phone && writing == o.writing && over == o.over; }
};

/// Each resource asks for itself. With several at once, the last one that asked is the one that hears the player.
class Focus {
public:
    /// After the emergency key nobody takes the control for a while. Who insists in the meantime waits again from the
    /// beginning, so a resource that asks in every frame never gets it back by itself.
    static constexpr uint64_t kRestMs = 3000;

    bool Ask(const std::string& resource, bool keyboard, bool pointer, uint64_t now) {
        const auto it = Find(resource);
        if (!keyboard && !pointer) { if (it != asks_.end()) asks_.erase(it); return true; }
        if (now < restUntil_ && !(resource == invited_ && now < invitedUntil_)) { restUntil_ = now + kRestMs; return false; }
        const bool keep = it != asks_.end() && it->keep;
        if (it != asks_.end()) asks_.erase(it);
        asks_.push_back(One{resource, keyboard, pointer, keep || std::find(keeps_.begin(), keeps_.end(), resource) != keeps_.end()});
        return true;
    }
    /// The player asked for that page with a key of their own: it does not have to wait.
    void Invite(const std::string& resource, uint64_t now) { invited_ = resource; invitedUntil_ = now + 500; }
    void Keep(const std::string& resource, bool keep) {
        keeps_.erase(std::remove(keeps_.begin(), keeps_.end(), resource), keeps_.end());
        if (keep) keeps_.push_back(resource);
        const auto it = Find(resource);
        if (it != asks_.end()) it->keep = keep;
    }
    /// The resource stopped, or its page went away.
    void Forget(const std::string& resource) {
        keeps_.erase(std::remove(keeps_.begin(), keeps_.end(), resource), keeps_.end());
        const auto it = Find(resource);
        if (it != asks_.end()) asks_.erase(it);
    }
    void Clear() { asks_.clear(); keeps_.clear(); restUntil_ = invitedUntil_ = 0; }

    /// The emergency key. It says who had the control, to tell them that they do not have it any more.
    std::vector<std::string> TakeBack(uint64_t now) {
        std::vector<std::string> had;
        for (const One& o : asks_) had.push_back(o.resource);
        asks_.clear();
        keeps_.clear();
        restUntil_ = now + kRestMs;
        return had;
    }

    Hold Now() const {
        Hold h;
        if (asks_.empty()) return h;
        const One& last = asks_.back();
        h.resource = last.resource;
        h.keep = last.keep;
        for (const One& o : asks_) { h.keyboard = h.keyboard || o.keyboard; h.pointer = h.pointer || o.pointer; }
        return h;
    }

private:
    struct One { std::string resource; bool keyboard, pointer, keep; };
    std::vector<One>::iterator Find(const std::string& r) { return std::find_if(asks_.begin(), asks_.end(), [&](const One& o) { return o.resource == r; }); }
    std::vector<One> asks_;
    std::vector<std::string> keeps_;
    std::string invited_;
    uint64_t restUntil_ = 0, invitedUntil_ = 0;
};

}  // namespace scarlett::nui
