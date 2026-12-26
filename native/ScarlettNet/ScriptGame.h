// SPDX-License-Identifier: Apache-2.0
// What the scripts need from the real game. The rules are in ScriptWorld.h, which the checks run with an invented one.
#pragma once

#include "EntitySync.h"
#include "NametagOverlay.h"
#include "NativeInvoker.h"
#include "RemotePeers.h"
#include "ScriptWorld.h"

#include <atomic>
#include <functional>
#include <string_view>

namespace scarlett::script {

constexpr size_t NativeIndex(std::string_view name) {
    size_t i = 0;
    while (i < std::size(kNatives) && name != kNatives[i].name) ++i;
    return i;
}
constexpr size_t kFrameCount = NativeIndex("GetFrameCount");
static_assert(kFrameCount < std::size(kNatives));

class ScriptGame final : public GameLink {
public:
    ScriptGame(ent::EntitySync& entities, peers::RemotePeerManager& peers, ui::NametagOverlay& screen) : entities_(entities), peers_(peers), screen_(screen) {}

    /// The plugin enters once per script of the game, many times in each frame. True only the first time of each one.
    bool NewFrame(uintptr_t base, uint64_t now) {
        base_ = base;
        uint64_t ret[4]{};
        const bool counted = Call(kNatives[kFrameCount], Cells{}, ret);
        const uint64_t frame = counted ? uint32_t(ret[0]) : now;  // without it, the clock: about 60 per second
        if (frame == frame_) return false;
        frame_ = frame;
        ped_ = abi::GetLocalPlayerPed(base);
        return true;
    }
    std::vector<std::string> TakeLines() { std::lock_guard<std::mutex> lock(mu_); return std::exchange(lines_, {}); }

    abi::NativeHandle LocalPed() override { return ped_; }
    abi::NativeHandle PedOf(const std::string& playerId) override { return peers_.FindPeerPedById(playerId); }
    uint32_t NetIdOf(abi::NativeHandle h) override { return entities_.Active() ? entities_.NetIdOf(h, 0) : 0; }
    abi::NativeHandle EntityOf(uint32_t netId) override {
        abi::NativeHandle h{};
        entities_.ResolveVehicle(netId, h);
        return h;
    }
    bool Simulates(uint32_t netId) override { return entities_.Active() && entities_.Simulates(netId); }

    bool Call(const Native& n, const Cells& cells, uint64_t ret[4]) override {
        const size_t i = size_t(&n - kNatives);
        if (base_ == 0 || i >= std::size(kNatives)) return false;
        if (state_[i] == State::Unknown) {
            // Every function of the game carries its own hash: if it is not where the table says, this is another build.
            uint64_t there = 0;
            const bool same = abi::SafeReadCodeBytes(base_ + n.rva + n.mark, &there, sizeof(there)) && there == n.hash;
            state_[i] = same ? State::Good : State::Bad;
            if (!same) Log(2, "scripts", std::string(n.name) + " is not where it should be: it will not be called");
        }
        if (state_[i] == State::Bad) return false;
        since_.store(GetTickCount64(), std::memory_order_relaxed);
        inside_.store(n.name, std::memory_order_release);
        const bool done = backend::detail::InvokeNativeAddressPod(base_ + n.rva, cells.at, cells.count, ret);
        inside_.store(nullptr, std::memory_order_release);
        if (done) return true;
        state_[i] = State::Bad;
        Log(2, "scripts", std::string(n.name) + " failed inside the game: it will not be called again");
        return false;
    }

    /// From the network thread, which goes on when the game does not: the function that has not come back, said once. Empty if there is none.
    std::string Stuck(uint64_t now) {
        const char* name = inside_.load(std::memory_order_acquire);
        if (name == nullptr || name == stuck_ || now < since_.load(std::memory_order_relaxed) + kStuckMs) return {};
        stuck_ = name;
        return std::string("[scripts] ERROR the game has stopped inside ") + name + ", called by a resource. The server can close it with: /natives off " + name;
    }

    void Chat(const std::string& text) override { screen_.PushEvent(ui::EventKind::Chat, text); }
    void ClearChat() override { screen_.ClearChat(); }
    bool Talking(const std::string& playerId) override { return talking_ && talking_(playerId); }
    void VoiceRange(double metres) override { if (range_) range_(metres); }
    void Leave() override { leave_.store(true, std::memory_order_release); }

    void SetVoice(std::function<bool(const std::string&)> talking, std::function<void(double)> range) { talking_ = std::move(talking); range_ = std::move(range); }
    /// From the network thread, which is the one that leaves.
    bool TakeLeave() { return leave_.exchange(false, std::memory_order_acq_rel); }
    void Log(int level, const std::string& who, const std::string& text) override {
        std::string line = "[" + who + "] " + (level == 2 ? "ERROR " : level == 1 ? "WARNING " : "") + text;
        std::replace(line.begin(), line.end(), '\n', ' ');
        std::lock_guard<std::mutex> lock(mu_);
        if (lines_.size() < 512) lines_.push_back(std::move(line));
    }

private:
    enum class State : uint8_t { Unknown, Good, Bad };
    static constexpr uint64_t kStuckMs = 5000;

    ent::EntitySync& entities_;
    peers::RemotePeerManager& peers_;
    ui::NametagOverlay& screen_;
    uintptr_t base_ = 0;
    uint64_t frame_ = ~0ull;
    abi::NativeHandle ped_{};
    std::function<bool(const std::string&)> talking_;
    std::function<void(double)> range_;
    std::atomic<bool> leave_{false};
    std::atomic<const char*> inside_{nullptr};
    std::atomic<uint64_t> since_{0};
    const char* stuck_ = nullptr;
    std::array<State, std::size(kNatives)> state_{};
    std::mutex mu_;
    std::vector<std::string> lines_;
};

}  // namespace scarlett::script
