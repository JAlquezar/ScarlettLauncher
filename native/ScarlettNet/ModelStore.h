// SPDX-License-Identifier: Apache-2.0
// Gives the models of the resources to the real game, build 1.0.2.1. ModelShelf.h says which and when, and ModelSeat.h is how. If a single byte of
// the game is not the expected one nothing is done: the models are not there, and everything else goes on. Nothing is looked at, and nothing goes
// in front of a function of the game, until a resource brings its first model.
#pragma once

#include "CallGuard.h"
#include "ModelSeat.h"
#include "Trial.h"

namespace scarlett::ownmodel {

/// One for the process: what goes in front of the functions of the game stays there.
class ModelStore final : public Store {
public:
    static constexpr int kFalls = 2;  // in a row, just after the first model, before this version does not put any
    static constexpr uint64_t kProof = 30000;
    static constexpr const wchar_t* kFile = L"scarlett_models.trial";

    static ModelStore& The() { static ModelStore& one = *new ModelStore(); return one; }

    void Open(const std::wstring& directory, const std::string& version) {
        trial_.Open((directory.empty() || directory.back() == L'\\' ? directory : directory + L"\\") + kFile, version);
        if (trial_.Falls() >= kFalls) { broken_ = "the game closed twice just after the first one, so with this version there are none. /models on tries again"; fell_ = true; }
    }
    /// Once per frame, in the thread of the scripts.
    void Step(uintptr_t base, uint64_t now) {
        now_ = now;
        base_ = base;
        if (trying_ != 0 && now > trying_ + kProof) { trying_ = 0; trial_.Good(); }
    }
    /// The game closes in order.
    void OnExit() { if (trying_ != 0) trial_.Good(); }
    /// The player says so.
    void Again() { if (std::exchange(fell_, false)) { trial_.Good(); broken_.clear(); } }
    /// How many times the game built a shape of ours.
    static uint32_t Built() { return game::s_built.load(std::memory_order_relaxed); }

    std::string Add(const Content& c, size_t& place) override {
        if (std::string why = Ready(); !why.empty()) return why;
        if (base_ == 0) return Shelf::kWait;
        const size_t n = game::s_count.load(std::memory_order_relaxed);
        if (n == kMostModels) return "there is no room for more until the game is closed";
        Try();
        game::ForAdd q{};
        q.base = base_;
        q.key = c.key;
        q.shapeKey = abi::ModelFromText("scarlett/model/" + c.name);
        q.shape = &c.shape;
        const uint64_t args[3]{c.key};
        if (!calls::Run(game::kTake, &game::Add, &q, args, 1, false)) return Broken("the game failed while it took the name of one");
        switch (q.is) {
        case game::ForAdd::In: break;
        case game::ForAdd::NotYet: return Shelf::kWait;
        case game::ForAdd::Taken: return Shelf::kTaken;
        case game::ForAdd::Other: return Broken("the lists of the game are not what is known");
        case game::ForAdd::Full: return "the lists of the game are full";
        case game::ForAdd::Half: return Broken("the game did not take the name of one");
        }
        game::Seat& s = game::s_seats[n];
        s.slot = q.slot;
        s.low = q.low;
        s.high = q.high;
        game::s_base = base_;
        game::s_count.store(n + 1, std::memory_order_release);
        ours_[n].q = {base_, q.info, q.slot, q.shapeHandle, q.model, q.modelHandle, q.uses, nullptr, false, false, false, 0};
        ours_[n].key = c.key;
        place = n;
        if (std::string why = Hook(); !why.empty()) return Broken(why);
        return {};
    }
    void Give(size_t place, std::shared_ptr<const Content> c) override {
        Our& o = ours_[place];
        o.content = std::move(c);
        See(o, false, &o.content->shape);
        game::s_seats[place].content.store(o.content.get(), std::memory_order_release);
    }
    void Ask(size_t place) override { abi::AskGameForModel(base_, ours_[place].key); }
    int Look(size_t place, std::string& why) override {
        Our& o = ours_[place];
        if (!broken_.empty()) { why = broken_; return -1; }
        if (!See(o, false)) { why = Broken("the game failed while it looked at one"); return -1; }
        if (!o.q.in || !abi::GameHasModel(base_, o.key)) return 0;
        game::Seat& s = game::s_seats[place];
        o.times = s.times.load(std::memory_order_acquire);
        if (s.built.load(std::memory_order_relaxed) != o.content.get()) {
            // The game had it from before, with another shape: it has to read it again.
            See(o, true);
            return 0;
        }
        const char* const wrong = s.wrong.load(std::memory_order_relaxed);
        if (wrong == nullptr) return 1;
        why = Broken(std::string("what the game reads is not what is known: ") + wrong);
        return -1;
    }
    std::string Dress(size_t place) override {
        Our& o = ours_[place];
        if (!dressed_) { dressed_ = true; Try(); }
        game::ForDress q{base_, o.q.info, o.q.slot, 0, o.content->image.get(), o.texture, nullptr};
        const uint64_t args[3]{o.key};
        if (o.content->shape.Stops()) {
            if (o.bounds == 0 || o.boundsOf != o.content->id) {
                game::ForBounds b{base_, &o.content->shape, &o.content->mesh, 0, false};
                if (!calls::Run(game::kGroup, &game::MakeBounds, &b, args, 1, false)) return Broken("the game failed while it made a collision");
                if (b.noFaces) return "the game did not take its solid faces";  // the models that have only boxes go on
                if (b.at == 0) return Broken("the game did not make a collision");
                o.bounds = b.at;
                o.boundsOf = o.content->id;
            }
            q.bounds = o.bounds;
        }
        if (!calls::Run(game::kSetPicture, &game::Dress, &q, args, 1, false)) return Broken("the game failed while it dressed one");
        o.texture = q.texture;
        if (q.why == nullptr) o.dressed = o.times;
        return q.why == nullptr ? "" : q.why;
    }
    bool StillDressed(size_t place) override {
        Our& o = ours_[place];
        return See(o, false) && o.q.shape != 0 && game::s_seats[place].times.load(std::memory_order_acquire) == o.dressed;
    }
    /// When it cannot be known, something wears it: then it is left alone.
    bool Used(size_t place) override { Our& o = ours_[place]; return !See(o, false) || o.q.used; }
    bool LetGo(size_t place) override {
        Our& o = ours_[place];
        abi::SetModelAsNoLongerNeeded(base_, o.key);
        return See(o, true) && !o.q.in && o.q.shape == 0;
    }
    bool Free(size_t place) override {
        Our& o = ours_[place];
        if (!See(o, false) || o.q.shape != 0) return false;
        game::s_seats[place].content.store(nullptr, std::memory_order_release);
        if (o.texture != 0) {
            game::ForEnd q{base_, std::exchange(o.texture, 0)};
            const uint64_t args[3]{o.key};
            calls::Run(game::kEndPicture, &game::EndPicture, &q, args, 1, false);
        }
        last_ = std::move(o.content);  // a thread of the game may have taken it just before: it is kept until the next one
        return true;
    }

private:
    struct Our {
        uint64_t key = 0;
        game::ForLook q{};
        std::shared_ptr<const Content> content;
        uintptr_t bounds = 0, texture = 0;
        std::string boundsOf;
        uint32_t times = 0, dressed = ~0u;
    };

    std::string Broken(const std::string& why) { broken_ = why; return why; }
    void Try() { if (trying_ == 0) trial_.Begin(); trying_ = now_ + 1; }
    bool See(Our& o, bool go, const Shape* sizes = nullptr) {
        o.q.go = go;
        o.q.sizes = sizes;
        const uint64_t args[3]{o.key};
        return calls::Run(go ? game::kLetGo : game::kIsIn, &game::Look, &o.q, args, 1, false);
    }
    /// Whether the game is the one that is known.
    std::string Ready() {
        if (!broken_.empty() || base_ == 0 || known_) return broken_;
        struct Known { uintptr_t rva; const char* bytes; size_t n; };
        static constexpr Known all[] = {
            {game::kFind, "\x56\x57\x55\x53\x48\x85\xC9\x74\x4B\x44\x8B\x15\xB4\x64\x61\x07\x4D\x85\xD2\x74\x3F\x49\x89\xD1", 24},
            {game::kTakeModel, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xEC\x28\x48\x8B\x05\x54\xE7\x05\x05\x48\x89\xD6\x4C", 24},
            {game::kTakeShape, "\x41\x56\x56\x57\x53\x48\x83\xEC\x28\x48\x8B\x41\x58\x4C\x89\xCF\x48\x89\xD6\x48\x8D\x51\x38\x49", 24},
            {game::kSlot, "\x81\xE2\xFF\xFF\x3F\x00\x41\xB8\xFF\xFF\xFF\xFF\x48\x8B\x41\x60", 16},
            {game::kTake, "\x56\x57\x48\x83\xEC\x28\x49\x8B\x00\x48\x89\xCF\x49\x89\xD1\x4C\x89\xC6\x4C\x89\xC1\x45\x31\xC0", 24},
            {game::kPublish, "\x56\x57\x48\x83\xEC\x28\x0F\xB6\x81\x84\x00\x00\x00\x83\xE0\x07\xFF\xC8\x83\xF8\x03\x77\x1C\x48", 24},
            {game::kMakeInfo, "\x56\x48\x83\xEC\x20\x48\x8B\x02\x48\x8D\x0D\x01\x5F\xCB\x00\x48\x8B\x40\x08\x48\x39\xC8\x0F\x85", 24},
            {game::kKindOfInfo, "\x48\x8B\x05\x11\x38\xD6\x00\xC3", 8},
            {game::kNeeds, "\x81\xE1\xFF\xFF\xFF\x0F\x81\xF9\xFF\xFF\xFF\x0F\x74\x16\x48\x8B\x05\xBB\xFC\xCC\x05", 21},
            {game::kSetNeeds, "\x81\xE1\xFF\xFF\xFF\x0F\xB8\xFF\xFF\xFF\xFF\x81\xF9\xFF\xFF\xFF\x0F\x0F\x45\xC1\xB9\x01\x00\x00", 24},
            {game::kFileOf, "\x56\x57\x53\x44\x8B\x0D\x5A\xB9\x8A\x06\x49\x89\xD0\x48\x89\xD0\x31\xD2\x4C\x8D", 20},
            {game::kAllocate, "\x48\x89\xC8\x48\x89\xD1\x48\x89\xC2\xE9\x12\x00\x00\x00", 14},
            {game::kIsIn, "\x56\x57\x48\x83\xEC\x28\x8B\x31\xE8\x33\xCA\xFF\xFF\x89\xF1\x81\xE1\xFF\xFF\xFF\x0F\x81\xF9\xFF", 24},
            {game::kLetGo, "\x56\x48\x83\xEC\x20\x89\xCE\xE8\xA4\x87\xE3\xFF\x48\x89\xC1\x89\xF2\x45\x31\xC0", 20},
            {game::kMakeBody, "\x41\x56\x56\x57\x55\x53\x48\x83\xEC\x20\x8A\x81\x84\x00\x00\x00\x24\x27\x3C\x22\x0F\x85\x97\x00", 24},
            {game::kSetBound, "\x48\x85\xD2\x75\x1A\x31\xD2\x48\x8B\x41\x20\x48\x89\x51\x20\x48\x85\xC0\x75\x01\xC3\x48\x89\xC1", 24},
            {game::kGroup, "\x56\x48\x83\xEC\x20\x48\x89\xCE\xE8\xE3\x8B\xC2\x04\xC4\xE2\x79\x18\x15\x82\x97\xE4\x05\xC5\xF8", 24},
            {game::kBox, "\x56\x57\x53\x48\x83\xEC\x20\x4C\x89\xC3\x48\x89\xD7\x48\x89\xCE\xE8\xEB\xA5\xA8\x04\x48\x8D\x05", 24},
            {game::kMakeBound, "\x56\x48\x83\xEC\x30\x31\xC0\x83\xF9\x0E\x0F\x87\x13\x03\x00\x00\x89\xC9\x48\x8D\x15\x5F\xFD\x5E", 24},
            {game::kMakeTree, "\x56\x57\x53\x48\x83\xEC\x40\x48\x89\xCE\xB9\x70\x00\x00\x00\xE8\xEC\x16\x7D\x00\x48\x89\xC7\x48", 24},
            {game::kSetPicture, "\x41\x57\x41\x56\x41\x54\x56\x57\x55\x53\x48\x83\xEC\x30\x0F\xB7\x69\x18\x66\x85\xED\x0F\x84\xC2", 24},
            {game::kEndPicture, "\x56\x48\x83\xEC\x20\x66\xB8\xFF\xFF\x66\xF0\x0F\xC1\x41\x46\x0F\xB7\xC0\xFF\xC8", 20},
            {picture::game::kMakeTexture, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53\x48\x83\xEC\x68\x49\x89\xCC\x48\x89\xD1", 22},
            // The two that ours go in front of, also when a port is there before: Suspect follows the shapes that the game makes.
            {game::kPlace, "\x41\x56\x56\x57\x53\x48\x81\xEC\x38\x02\x00\x00\x4C\x89\xC6\x89\xD7\x48\x89\xCB\xE8\x77\x0C\xDB", 24},
            {game::kBuffer, "\x41\x57\x41\x56\x56\x57\x55\x53\x48\x81\xEC\x98\x00\x00\x00\x0F\xB7\x41\x0C\x0F\xB7\x69\x0E\x48", 24},
        };
        for (const Known& k : all) if (!abi::IsFunction(base_, k.rva, reinterpret_cast<const uint8_t*>(k.bytes), k.n)) return Broken("this is another build of the game: " + abi::Begins(base_, k.rva));
        if (!abi::UseGameLock(base_)) return Broken("the lock of the game is not known: " + abi::Begins(base_, abi::kRvaScriptMutexLock));
        known_ = true;
        return {};
    }
    /// With the first one already in the lists: until then there is nothing for them to do.
    std::string Hook() {
        if (hooked_) return {};
        static constexpr uint8_t buffer[] = {0x41, 0x57, 0x41, 0x56, 0x56}, place[] = {0x41, 0x56, 0x56, 0x57, 0x53};
        // In this order: what builds a shape finds the other one already there.
        if (!game::s_bufferHook.Install(reinterpret_cast<uint8_t*>(base_ + game::kBuffer), buffer, sizeof(buffer), reinterpret_cast<void*>(&game::OnBuffer), reinterpret_cast<void**>(&game::s_buffer), true)) return "what builds the shapes is taken";
        if (!game::s_placeHook.Install(reinterpret_cast<uint8_t*>(base_ + game::kPlace), place, sizeof(place), reinterpret_cast<void*>(&game::OnPlace), reinterpret_cast<void**>(&game::s_place), true)) return "what reads the shapes is taken";
        hooked_ = true;
        return {};
    }

    uintptr_t base_ = 0;
    uint64_t now_ = 0, trying_ = 0;
    bool known_ = false, hooked_ = false, dressed_ = false, fell_ = false;
    std::string broken_;
    Our ours_[kMostModels];
    std::shared_ptr<const Content> last_;
    Trial trial_;
};

}  // namespace scarlett::ownmodel
