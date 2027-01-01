// SPDX-License-Identifier: Apache-2.0
// The models of the resources while they are in the game: who brings each one, when the game has to read it, when it can be used and when it
// goes back. ModelStore.h does each step in the real game.
//
// A model is not in the memory of the game because a resource has it, but because somebody asked for it: a script, a map that has it near, or
// another player's object. When nothing wears it for a while the game lets it go. Its name stays taken until the game closes: the lists of the
// game where it is written are read by many threads, and nothing is ever taken out of them.
#pragma once

#include "ModelSolid.h"
#include "ModelGate.h"
#include "PictureFile.h"

#include <map>
#include <memory>

namespace scarlett::ownmodel {

inline constexpr size_t kMostOfAll = 1000000;  // corners of all of them together

struct Content {
    std::string name;
    uint64_t key = 0;
    std::string id;  // what its files say: the same one is the same model
    Shape shape;
    solid::Mesh mesh;  // what stops somebody face by face, as the game keeps it
    std::shared_ptr<const picture::Image> image;
};

/// What the real game does. A reason is why not, or nothing.
struct Store {
    virtual ~Store() = default;
    /// Its name, in the lists of the game. "wait" when it is too soon, and "taken" when the game has a model with that name.
    virtual std::string Add(const Content& c, size_t& place) = 0;
    /// What the game will find there the next time that it reads it. Only while it is not in the memory.
    virtual void Give(size_t place, std::shared_ptr<const Content> c) = 0;
    virtual void Ask(size_t place) = 0;
    /// 1 the game has it with our shape, 0 not yet, -1 it cannot be, and why.
    virtual int Look(size_t place, std::string& why) = 0;
    /// Its collision and its picture, once it is there.
    virtual std::string Dress(size_t place) = 0;
    /// The game can take out what it does not need and read it again: then it has our shape, and nothing else.
    virtual bool StillDressed(size_t place) = 0;
    /// Whether something in the world wears it.
    virtual bool Used(size_t place) = 0;
    /// @return whether it is out of the memory of the game
    virtual bool LetGo(size_t place) = 0;
    /// Some time later: what was kept for it. False if the game has read it again meanwhile.
    virtual bool Free(size_t place) = 0;
};

class Shelf {
public:
    static constexpr const char* kWait = "wait";
    static constexpr const char* kTaken = "taken";
    static constexpr uint64_t kGraceMs = 20000;     // after its resource stops: it may be starting again
    static constexpr uint64_t kIdleMs = 60000;      // without anybody who asks for it, and nothing that wears it
    static constexpr uint64_t kSettleMs = 3000;     // for what was on its way
    static constexpr uint64_t kPatienceMs = 20000, kLookMs = 500;
    static constexpr uint64_t kLongMs = 60000;      // it should have gone: the log says what keeps it

    Gate& TheGate() { return gate_; }

    /// A resource has one, and its file was not read yet: from now on, who asks for it waits. @return why not, or nothing
    std::string Expect(uint32_t owner, const std::string& who, uint64_t key) {
        size_t at = gate_.Find(key);
        if (at >= seats_.size()) for (at = 0; at < seats_.size() && seats_[at].key != 0;) ++at;
        if (at == kMostModels) return "there have been " + std::to_string(kMostModels) + " different models since the game was opened, and it has no room for more until it is closed";
        if (at == seats_.size()) seats_.emplace_back();
        Seat& s = seats_[at];
        if (s.key == 0) { s = {}; s.key = key; gate_.Set(at, key); }
        s.owners[owner] = who;
        return {};
    }
    /// @return why not, or nothing. Then that resource does not have it
    std::string Bring(uint32_t owner, const std::string& who, std::shared_ptr<const Content> c) {
        if (std::string why = Expect(owner, who, c->key); !why.empty()) return why;
        Seat& s = seats_[gate_.Find(c->key)];
        size_t all = c->shape.corners.size();
        for (const Seat& o : seats_) if (&o != &s && o.content) all += o.content->shape.corners.size();
        std::string why = all > kMostOfAll ? "all the models together have up to " + std::to_string(kMostOfAll) + " corners" : "";
        if (!s.content || s.content->id != c->id) {
            for (const auto& o : s.owners) if (o.first != owner && s.content && why.empty()) why = "the resource " + o.second + " has another model with the same name";
            if (why.empty()) { s.content = std::move(c); s.bad = false; s.told = false; }
        }
        if (!why.empty()) Forget(owner, s.key);
        return why;
    }
    void Forget(uint32_t owner, uint64_t key = 0) {
        for (size_t i = 0; i < seats_.size(); ++i) {
            Seat& s = seats_[i];
            if (key != 0 && s.key != key) continue;
            s.owners.erase(owner);
            if (s.key == 0 || !s.owners.empty() || s.added || s.state != Out) continue;
            // The game never heard of it: its place is for another one.
            if (s.said) changes_.emplace_back(s.key, false);
            gate_.Set(i, 0);
            s = {};
        }
    }
    /// What could not be is tried once more.
    void Again() { for (Seat& s : seats_) s.bad = false; }

    bool Empty() const { for (const Seat& s : seats_) if (s.key != 0) return false; return true; }
    /// 0 it is not one of ours, 1 it is, and -1 it is but nobody can have it now.
    int Is(uint64_t key) const {
        const size_t i = gate_.Find(key);
        return i >= seats_.size() ? 0 : off_ || seats_[i].bad || seats_[i].owners.empty() ? -1 : 1;
    }
    bool IsReady(uint64_t key) const { const size_t i = gate_.Find(key); return i < seats_.size() && gate_.IsReady(i); }

    struct Line { std::string name; size_t faces = 0, boxes = 0; bool here = false, bad = false; };
    /// The ones that some resource has now.
    std::vector<Line> Now() const {
        std::vector<Line> out;
        for (const Seat& s : seats_) if (s.key != 0 && !s.owners.empty() && s.content) out.push_back({s.content->name, s.content->shape.faces.size(), s.content->shape.boxes.size(), s.state == Here, s.bad});
        return out;
    }
    /// For the log: whether it is a warning, and what.
    std::vector<std::pair<bool, std::string>> TakeLines() { return std::exchange(lines_, {}); }
    /// The ones that can be used from now on, and the ones that cannot any more.
    std::vector<std::pair<uint64_t, bool>> TakeChanges() { return std::exchange(changes_, {}); }

    /// Once per frame, in the thread where the scripts of the game run, and one step that costs in each. @param off none of ours now
    void Step(Store& store, uint64_t now, bool off) {
        if (now == last_) return;
        last_ = now;
        off_ = off;
        busy_ = false;
        for (size_t i = 0; i < seats_.size(); ++i) {
            Seat& s = seats_[i];
            if (s.key == 0) continue;
            if (gate_.TakeAsked(i)) s.asked = now;
            if (!s.owners.empty()) s.owned = now;
            const uint64_t key = s.key;
            Advance(store, now, s, i);
            const bool good = Good(s);
            gate_.Ready(i, good && s.state == Here && s.given == s.content);
            if (good != std::exchange(s.said, good)) changes_.emplace_back(key, good);
            if (s.owners.empty() && s.state == Out) s.content.reset();
        }
    }

private:
    enum State : uint8_t { Out, Coming, Here, Leaving };
    struct Seat {
        uint64_t key = 0;
        std::shared_ptr<const Content> content, given;  // what its resource has, and what the game got
        std::map<uint32_t, std::string> owners;
        State state = Out;
        bool added = false, bad = false, said = false, told = false, late = false;
        size_t place = 0;
        uint64_t asked = 0, owned = 0, since = 0, look = 0, out = 0;
    };

    bool Good(const Seat& s) const { return s.key != 0 && !off_ && !s.bad && !s.owners.empty() && s.content; }
    bool Wanted(const Seat& s, uint64_t now) const { return Good(s) && s.asked != 0 && now - s.asked < kIdleMs; }
    void Say(bool warning, std::string text) { if (lines_.size() < 64) lines_.emplace_back(warning, std::move(text)); }
    static void Go(Seat& s, State state, uint64_t now) { s.state = state; s.since = now; s.look = 0; s.out = 0; }

    void Fail(Seat& s, const std::string& why, uint64_t now) {
        s.bad = true;
        // The same one for all of them is said for the first ones only.
        if (!std::exchange(s.told, true) && ++whys_[why] <= 3) Say(true, "the model " + s.content->name + " cannot be used: " + why);
        Go(s, s.given ? Leaving : Out, now);
    }

    void Advance(Store& store, uint64_t now, Seat& s, size_t i) {
        switch (s.state) {
        case Out:
            if (!Good(s) || busy_) return;
            if (!s.added) {
                if (now < next_) return;
                busy_ = true;
                const std::string why = store.Add(*s.content, s.place);
                if (why == kWait) { next_ = now + kLookMs; return; }
                if (why == kTaken) {
                    // The name is of the game: the one of the game is the one that there is.
                    Say(true, "the model " + s.content->name + " cannot be used: the game has one with that name. Call it in another way");
                    gate_.Set(i, 0);
                    s = {};
                    return;
                }
                if (!why.empty()) return Fail(s, why, now);
                s.added = true;
                return;
            }
            if (!Wanted(s, now)) return;
            busy_ = true;
            store.Give(s.place, s.content);
            s.given = s.content;
            return Go(s, Coming, now);
        case Coming: {
            const bool wanted = Wanted(s, now);
            if (!Good(s) || s.given != s.content || (!wanted && !store.Used(s.place))) return Go(s, Leaving, now);
            // What is far from the player can be out of the memory with its object in the world: the game brings it when it needs it.
            if (!wanted) s.since = now;
            else if (now >= s.look) { s.look = now + kLookMs; store.Ask(s.place); }
            std::string why;
            const int is = store.Look(s.place, why);
            if (is < 0) return Fail(s, why, now);
            if (is == 0) { if (now - s.since > kPatienceMs) Fail(s, "the game did not read it in " + std::to_string(kPatienceMs / 1000) + " seconds", now); return; }
            if (busy_) return;
            busy_ = true;
            why = store.Dress(s.place);
            if (why == kWait) return;
            if (!why.empty()) return Fail(s, why, now);
            Go(s, Here, now);
            s.look = now + kLookMs;
            if (!std::exchange(s.told, true)) Say(false, "the model " + s.content->name + " is in the game: " + std::to_string(s.content->shape.faces.size()) + " faces and " + std::to_string(s.content->shape.boxes.size()) + " boxes" + (s.content->mesh.faces == 0 ? "" : ", and " + std::to_string(s.content->mesh.faces) + " faces that stop who touches them"));
            return;
        }
        case Here:
            if (now < s.look) return;
            s.look = now + kLookMs;
            if (off_ || s.bad || (s.owners.empty() && now - s.owned > kGraceMs) || (!s.owners.empty() && s.given != s.content) ||
                (now - s.asked > kIdleMs && !store.Used(s.place))) return Go(s, Leaving, now);
            if (!store.StillDressed(s.place)) Go(s, Coming, now);
            return;
        case Leaving:
            if (now < s.look) return;
            s.look = now + kLookMs;
            if (s.given == s.content && Wanted(s, now)) return Go(s, Coming, now);
            if (now - s.since < kSettleMs) return;
            if (s.out == 0) {
                const bool used = store.Used(s.place);
                if (!used && store.LetGo(s.place)) s.out = now;
                else if (now - s.since > kLongMs && !std::exchange(s.late, true)) Say(false, "the model " + s.given->name + (used ? " is still in the world: it goes when nothing has it" : " is still in the memory of the game"));
                return;
            }
            if (now - s.out < kSettleMs) return;
            if (!store.Free(s.place)) { s.out = 0; return; }
            Say(false, "the model " + s.given->name + " went back to the game");
            s.given.reset();
            s.late = false;
            return Go(s, Out, now);
        }
    }

    Gate gate_;
    std::vector<Seat> seats_;
    std::map<std::string, int> whys_;
    bool off_ = false, busy_ = false;
    uint64_t last_ = 0, next_ = 0;
    std::vector<std::pair<bool, std::string>> lines_;
    std::vector<std::pair<uint64_t, bool>> changes_;
};

}  // namespace scarlett::ownmodel
