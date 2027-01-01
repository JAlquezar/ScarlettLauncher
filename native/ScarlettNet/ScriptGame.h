// SPDX-License-Identifier: Apache-2.0
// What the scripts need from the real game. The rules are in ScriptWorld.h, which the checks run with an invented one.
#pragma once

#include "CarWorkshop.h"
#include "EntitySync.h"
#include "GameScreen.h"
#include "GameWallet.h"
#include "GameWeapons.h"
#include "MapParts.h"
#include "NametagOverlay.h"
#include "NativeInvoker.h"
#include "PhoneApps.h"
#include "PhoneGlass.h"
#include "RemotePeers.h"
#include "ScreenCard.h"
#include "ScriptSpawner.h"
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
    /// What is in other parts of the plugin, for the functions of ScriptWorldCompat.h. Whatever is missing answers nothing.
    struct Hooks {
        std::function<bool(uint64_t)> changeModel;
        std::function<bool()> changing, menu, framed;  // framed: the plugin sees the frames of the game
        std::function<void(bool)> dark;                // a script has the screen dark: the pages go over that
        std::function<bool(double*)> sticks;
        std::function<bool(abi::NativeHandle)> taken;
        std::function<void(abi::NativeHandle, SpawnKind)> made;
        std::function<std::string()> language;
        std::function<VoiceNow()> voice;
        std::function<void(const std::map<std::string, VoiceTone>&)> tones;
        std::function<void(bool)> gate;
        std::function<void()> talk;
        std::function<void(const Presence&)> presence;
    };
    void SetHooks(Hooks hooks) { hooks_ = std::move(hooks); }

    /// From the script of the game that may create things, with the type of its tasks.
    void StepSpawns(uintptr_t base, int32_t taskType, uint64_t now) {
        taskType_ = taskType;
        if (spawner_.Waiting() == 0) return;
        Spawner::Made made;
        spawner_.Step(base, taskType, now, [this](abi::NativeHandle h) { return h == ped_ || peers_.OwnsEntity(h) || entities_.Knows(h) || (hooks_.taken && hooks_.taken(h)); }, made);
        for (const auto& m : made) {
            if (hooks_.made) hooks_.made(m.second, m.first.kind);
            if (m.first.kind == SpawnKind::Vehicle && m.first.shared) entities_.Share(m.second);
        }
    }

    bool Exists(abi::NativeHandle h) override { return h.IsValid() && base_ != 0 && abi::DoesEntityExist(base_, h); }
    std::vector<Seen> Around(bool objects) override {
        std::vector<Seen> out;
        if (base_ == 0 || !ped_.IsValid()) return out;
        const abi::Vec3 me = abi::GetEntityCoords(base_, ped_);
        if (objects) {
            static game::ObjectSeen seen[256];
            const int n = game::ObjectsNear(base_, me, 100.0f, false, seen, int(std::size(seen)));
            for (int i = 0; i < n; ++i) out.push_back(Seen{seen[i].handle, 3, seen[i].x, seen[i].y, seen[i].z});
            return out;
        }
        out.push_back(Seen{ped_, 11, me.x, me.y, me.z});
        static abi::NativeHandle found[256];
        for (const bool cars : {false, true}) {
            const int n = cars ? abi::EnumNearbyVehicles(base_, me, 400.0f, found, int(std::size(found))) : abi::EnumNearbyPeds(base_, me, 400.0f, found, int(std::size(found)));
            for (int i = 0; i < n; ++i) {
                if (found[i] == ped_) continue;
                const abi::Vec3 p = abi::GetEntityCoords(base_, found[i]);
                out.push_back(Seen{found[i], cars ? 0 : peers_.OwnsEntity(found[i]) ? 11 : 6, p.x, p.y, p.z});
            }
        }
        return out;
    }
    bool MenuOpen() override { return hooks_.menu && hooks_.menu(); }
    bool Sticks(double axes[4]) override { return hooks_.sticks && hooks_.sticks(axes); }
    std::string Language() override { return hooks_.language ? hooks_.language() : std::string(); }
    uint64_t Make(const SpawnOrder& o) override { return spawner_.Ask(o, GetTickCount64()); }
    SpawnAnswer MadeNow(uint64_t ticket) override { return spawner_.Answer(ticket); }
    void DropMade(uint64_t ticket) override { spawner_.Drop(ticket); }
    void Unmake(SpawnKind kind, abi::NativeHandle h) override {
        if (base_ == 0 || (kind == SpawnKind::Vehicle && abi::GetVehiclePedIsIn(base_, ped_) == h)) return;  // the player goes on with the one they drive
        Spawner::Delete(base_, kind, h);
    }
    bool Arm(abi::NativeHandle h, uint32_t weapon, int32_t rounds, bool inHand) override {
        return base_ != 0 && taskType_ >= 0 && abi::IsWeaponValid(base_, weapon) && abi::GiveWeaponToPedAsync(base_, h, weapon, rounds, taskType_, inHand) != 0;
    }
    bool ChangeModel(uint64_t model) override {
        if (base_ == 0 || !hooks_.changeModel || (hooks_.changing && hooks_.changing()) || !hooks_.changeModel(model)) return false;
        wantedModel_ = model;
        return true;
    }
    int ModelState() override {
        if (wantedModel_ == 0) return 0;
        if (hooks_.changing && hooks_.changing()) return 1;
        return abi::GetEntityModel(base_, ped_) == wantedModel_ ? 2 : -1;
    }
    std::vector<uint64_t> Worn() override {
        std::vector<uint64_t> keys;
        if (base_ != 0 && ped_.IsValid()) abi::CapturePedOutfitItems(base_, ped_, keys);
        return keys;
    }
    bool Wear(const std::vector<uint64_t>& keys, bool whole) override {
        if (base_ == 0 || !ped_.IsValid()) return false;
        int step = 0;
        uint32_t filled = 0;
        return whole ? abi::ApplyPedOutfitItems(base_, ped_, keys) : abi::DressPedLiveKeys(base_, ped_, keys, step, filled);
    }
    void Draw(std::vector<Shape>&& shapes) override {
        if (hooks_.dark) hooks_.dark(!shapes.empty() && shapes.back().fade);
        screen_.SetShapes(std::move(shapes));
    }
    std::string ScreenCard(uint32_t width, uint32_t height, const std::string& line) override {
        if (!hooks_.framed || !hooks_.framed()) return "the plugin is not inside of the frames of the game";
        screen::GameScreen& s = screen::GameScreen::The();
        if (!s.Is(width, height) && !s.Show(width, height)) return "a side goes from " + std::to_string(screen::kLeastSide) + " to " + std::to_string(screen::kMostSide);
        s.Paint(screen::TestCard(width, height, std::wstring(line.begin(), line.end())));
        Log(0, "screen", "a card of " + std::to_string(width) + "x" + std::to_string(height) + " with '" + line + "': " + s.State());
        return {};
    }
    void ScreenOff() override {
        Log(0, "screen", "off: " + screen::GameScreen::The().State());
        screen::GameScreen::The().Hide();
    }
    bool ScreenState(std::string& text) override { text = screen::GameScreen::The().State(); return screen::GameScreen::The().Found(); }
    abi::NativeHandle Carried(uint64_t model, std::string& how) override {
        if (base_ == 0 || !ped_.IsValid()) return {};
        static game::ObjectSeen seen[64];
        const int n = game::ObjectsNear(base_, abi::GetEntityCoords(base_, ped_), 4.0f, false, seen, int(std::size(seen)));
        std::string others;
        int held = 0;
        for (int i = 0; i < n; ++i) {
            if (!game::IsAttachedToEntity(base_, seen[i].handle, ped_)) continue;
            const uint64_t its = abi::GetEntityModel(base_, seen[i].handle);
            if (its == model) { how = "among the things that are near"; return seen[i].handle; }
            if (++held <= 4) { char t[24]; std::snprintf(t, sizeof(t), " %016llX", static_cast<unsigned long long>(its)); others += t; }
        }
        const abi::NativeHandle there = game::GetEntityCarriedIn(base_, ped_, 0x851847C4u);
        const uint64_t its = there.IsValid() ? abi::GetEntityModel(base_, there) : 0;
        if (its == model) { how = "in its place of the body"; return there; }
        char t[96];
        std::snprintf(t, sizeof(t), "%d things near, %d of them on the player, in its place %016llX", n, held, static_cast<unsigned long long>(its));
        how = t + (others.empty() ? others : ", on the player" + others);
        return {};
    }
    void PhoneWants(const phone::Order& order) override { phone::PhoneApps::Want(order); }
    phone::Now Phone() override { return phone::PhoneApps::State(); }
    bool Money(int64_t& cash, int64_t& bank) override { return wallet_.Resolve(base_) && wallet_.Read(cash, bank); }
    bool SetMoney(int64_t& cash, int64_t& bank) override { return wallet_.Resolve(base_) && wallet_.Set(cash, bank, GetTickCount64()); }
    bool PhoneOut() override { return phone::PhoneApps::Out(); }
    std::vector<std::string> PhoneTaps() override { return phone::PhoneApps::TakeTaps(); }
    std::string PhoneGlass() override { return !hooks_.framed || !hooks_.framed() ? "the plugin is not inside of the frames of the game" : phone::PhoneGlass::Why(); }
    void ShowPresence(const Presence& p) override { if (hooks_.presence) hooks_.presence(p); }
    void VoiceTones(const std::map<std::string, VoiceTone>& t) override { if (hooks_.tones) hooks_.tones(t); }
    void VoiceGate(bool open) override { if (hooks_.gate) hooks_.gate(open); }
    void HoldTalk() override { if (hooks_.talk) hooks_.talk(); }
    VoiceNow Voice() override { return hooks_.voice ? hooks_.voice() : VoiceNow{}; }
    std::vector<uint32_t> CarSlots(abi::NativeHandle car) override { return workshop::Places(base_, car); }
    std::vector<uint32_t> CarParts(abi::NativeHandle car, uint32_t slot) override { return workshop::Parts(base_, car, slot); }
    std::vector<uint32_t> PartsFor(uint32_t slot) override { return workshop::AllParts(base_, slot); }

    /// Each one that the body carries is in one of its places, and it is taken away by its own number. It goes some frames later.
    int Disarm(abi::NativeHandle h, uint32_t weapon) override {
        if (!Exists(h)) return 0;
        int taken = 0;
        for (const int32_t place : {0, 1, 2, 3, 9, 10}) {
            uint32_t held = 0;
            alignas(16) uint64_t which[2]{};
            if (!game::GetPedWeaponAt(base_, h, &held, place, false) || held == 0 || held == weapons::kEmptyHand || (weapon != 0 && held != weapon)) continue;
            if (game::GetPedWeaponGuid(base_, h, which, place, false) && (which[0] | which[1]) != 0) { game::RemovePedWeaponByGuid(base_, h, which, 0); ++taken; }
        }
        return taken;
    }
    int MapPart(uint64_t key) override { return !mapparts::Has(base_, key) ? -1 : game::IsIplActiveHash(base_, key) ? 1 : 0; }
    void ShowMapPart(uint64_t key, bool on) override { if (on) game::RequestIplHash(base_, key); else game::RemoveIplHash(base_, key); }
    void HideModel(const float at[3], float radius, uint64_t model, bool scripts, bool hide) override {
        if (base_ == 0) return;
        const abi::Vec3 where{at[0], at[1], at[2]};
        if (!hide) game::RemoveModelHide(base_, where, radius, model, false);
        else if (scripts) game::CreateModelHide(base_, where, radius, model, true, false);
        else game::CreateModelHideExcludingScriptObjects(base_, where, radius, model, true);
    }
    bool Burn(const float at[3], int reach, bool gas) override { return base_ != 0 && game::StartScriptFire(base_, abi::Vec3{at[0], at[1], at[2]}, float(reach), nullptr, 1.0f, gas ? 1 : 0) != 0; }
    /// The game is given what its own menu of the vehicle fills in. The first one is only a place that can be read.
    void TuneRadio(abi::NativeHandle car, uint32_t station) override {
        if (!Exists(car)) return;
        alignas(16) uint64_t order[8]{};
        static const uint64_t s_nothing[8]{};
        order[0] = reinterpret_cast<uint64_t>(s_nothing);
        order[1] = uint64_t(station) << 32 | 8;
        order[3] = (station != 0 ? 1ull : 2ull) << 32;
        order[4] = station != 0 ? 1 : 0xFFFFFFFF00000002ull;
        order[5] = station != 0 ? 0x0001000100000000ull : 0x00010001FFFFFFFFull;
        order[6] = 0x100;
        game::SetVehicleRadioStation(base_, car, order);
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
        if (!Mends(n, cells)) return true;
        since_.store(GetTickCount64(), std::memory_order_relaxed);
        inside_.store(n.name, std::memory_order_release);
        const bool done = backend::detail::InvokeNativeAddressPod(base_ + n.rva, cells.at, cells.count, ret);
        inside_.store(nullptr, std::memory_order_release);
        if (done) return true;
        state_[i] = State::Bad;
        Log(2, "scripts", std::string(n.name) + " failed inside the game: it will not be called again");
        return false;
    }

    /// Resources mend their car in every frame, and each time costs memory that the game does not give back (CarHealth.h).
    /// @return false if the vehicle already has that health, or if it has been written too often
    bool Mends(const Native& n, const Cells& cells) {
        const bool engine = n.hash == 0x74B9AB107423A466ull, body = n.hash == 0x0D73985FAA33551Bull;
        if (!engine && !body && n.hash != 0x1C4136B3954D6E71ull) return true;
        const abi::NativeHandle veh{cells.at[0], cells.at[1]};
        const float v = std::clamp(detail::CellFloat(cells.at[2]), 0.0f, 1.0f) * carhealth::kWhole;
        using carhealth::Writes;
        if (engine) return carhealth::TheWrites().May(veh, Writes::kEngine, v, carhealth::Engine(base_, veh), carhealth::Now());
        if (body) return carhealth::TheWrites().May(veh, Writes::kBody, carhealth::kLeastBody + v * 0.8f, carhealth::Body(base_, veh), carhealth::Now());
        return carhealth::TheWrites().May(veh, Writes::kTank, v, carhealth::FromGame(game::GetPetrolTankHealth(base_, veh)), carhealth::Now());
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
    void ChatByPage(bool on) override { screen_.ChatByPage(on); }
    bool ChatAsked() override { return screen_.TakeChatAsk(); }
    void ChatWrite(const std::string& line) override { screen_.WriteChat(line); }
    void NoticesTo(float y) override { screen_.NoticesTo(y); }
    void HoldWeather(bool held) override { weatherHeld_ = held; }
    bool WeatherHeld() const { return weatherHeld_; }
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
    Hooks hooks_;
    Spawner spawner_;
    int32_t taskType_ = -1;
    bool weatherHeld_ = false;
    game::Wallet wallet_;
    uint64_t wantedModel_ = 0;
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
