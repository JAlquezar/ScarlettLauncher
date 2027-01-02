// SPDX-License-Identifier: Apache-2.0
// What the scripts need from the real game. The rules are in ScriptWorld.h, which the checks run with an invented one.
#pragma once

#include "CamGate.h"
#include "CarPapers.h"
#include "CarWorkshop.h"
#include "CityParts.h"
#include "EntitySync.h"
#include "GameNotice.h"
#include "GameList.h"
#include "GamePrompt.h"
#include "GameScreen.h"
#include "BuildingDoors.h"
#include "GameShops.h"
#include "GameWallet.h"
#include "LiveWire.h"
#include "MapCalls.h"
#include "GameWeapons.h"
#include "MapThings.h"
#include "ModelStore.h"
#include "NametagOverlay.h"
#include "NativeInvoker.h"
#include "PhoneApps.h"
#include "PhoneGlass.h"
#include "Police.h"
#include "ObjectScreen.h"
#include "PictureStore.h"
#include "PlateIcons.h"
#include "RemotePeers.h"
#include "ScreenCard.h"
#include "ScriptSpawner.h"
#include "ScriptWorld.h"
#include "StoryScripts.h"
#include "StreetMap.h"
#include "Wardrobe.h"

#include <atomic>
#include <functional>
#include <map>
#include <optional>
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
        if (base != base_ || !hands_.corner) hands_ = prompts::OfTheGame(base);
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
    /// Where a body has its weapons, in the hand or put away.
    static constexpr int32_t kWeaponPlaces[] = {0, 1, 2, 3, 9, 10};

    struct Hooks {
        std::function<bool(uint64_t)> changeModel;
        std::function<bool()> changing, menu, framed, studio;  // framed: the plugin sees the frames of the game. studio: the player is making their character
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
        std::function<void(const std::string&)> told;
        std::function<void(const std::set<std::string>&)> tied;
        std::function<bool(abi::NativeHandle, std::shared_ptr<const motion::Motion>, const motion::Places&, const motion::How&)> play;
        std::function<void(abi::NativeHandle, double)> stopPlay;
        std::function<bool(abi::NativeHandle, motion::Moving&)> plays;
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
    const clothes::Found* Clothes(bool now) override {
        if (!now && !share::TheShare().May(share::Work::Looking)) return nullptr;
        return clothes_.Step(base_, GetTickCount64(), now);
    }
    std::vector<uint32_t> KindsOf(const std::vector<uint64_t>& keys) override { return clothes_.KindsOf(keys); }
    bool PlayClip(abi::NativeHandle h, const clips::Clip& c) override {
        if (!Exists(h) || !game::HasAnimDictLoaded(base_, c.set)) return false;
        game::TaskPlayClip(base_, h, clips_.Next(c));
        return true;
    }
    bool GameNotice(const std::string& kind, const std::string& title, const std::string& line, double seconds) override {
        const notice::Kind* k = notice::KindOf(kind);
        return k && notice::Show(base_, *k, title, line, seconds);
    }
    sound::Mix* Sounds() override { return sound_.mix; }
    picture::Shelf* Pictures() override { return &drawings_; }
    void PutPictures(uint64_t now, bool off) override {
        picture::PictureStore::The().Step(base_, now);
        drawings_.Step(picture::PictureStore::The(), now, off);
        for (const auto& line : drawings_.TakeLines()) Log(line.first ? 1 : 0, "pictures", line.second);
        if (!drawnSaid_ && picture::PictureStore::Drawn() > 0) { drawnSaid_ = true; Log(0, "pictures", "the phone of the game asked for the drawing of a resource, and it has it"); }
    }
    std::string BigMap(plates::View& v, uint64_t now) override {
        v = plates::PlateIcons::The().Last(now);
        return plates::PlateIcons::The().Ready(base_);
    }
    std::string PlateIcon(const std::string& text, uint32_t& name) override { return plates::PlateIcons::The().Icon(text, name); }
    size_t PlatesMade() override { return plates::PlateIcons::The().Made(); }
    size_t MarksLeft() override { return plates::PlateIcons::MarksLeft(base_); }
    ownmodel::Shelf* Models() override { ownmodel::Gate::Use(&models_.TheGate()); return &models_; }
    void PutModels(uint64_t now, bool off) override {
        ownmodel::ModelStore::The().Step(base_, now);
        models_.Step(ownmodel::ModelStore::The(), now, modelsOff_ = off);
        // How many shapes of ours the game has built: it reads one again each time that it took it out of its memory.
        if (const uint32_t built = ownmodel::ModelStore::Built(); built != modelsBuilt_ && now >= modelsTold_) { modelsTold_ = now + 30000; modelsBuilt_ = built; Log(0, "models", "shapes of the resources that the game has built: " + std::to_string(built)); }
    }
    void RetryModels() override { ownmodel::ModelStore::The().Again(); }
    /// Also when there is no server: the game gets back what nobody uses.
    void KeepModels(uint64_t now) { if (!models_.Empty() && base_ != 0) PutModels(now, modelsOff_); }
    photo::Camera* Camera() override { return camera_; }
    bool PhotosWanted() override { return photosWanted_; }
    void KeepPhotos(bool on) override { photosWanted_ = on; if (keepPhotos_) keepPhotos_(on); }
    std::string NoScreen(abi::NativeHandle h, int which) override {
        if (!hooks_.framed || !hooks_.framed()) return "the plugin is not inside of the frames of the game";
        return game::ObjectScreens::The().No(base_, h, which);
    }
    std::string ScreenOn(abi::NativeHandle h, int which, int wide, int high) override { return game::ObjectScreens::The().Give(base_, h, which, wide, high, GetTickCount64()); }
    bool ScreensWanted() override { return screensWanted_; }
    void KeepScreens(bool on) override { screensWanted_ = on; if (keepScreens_) keepScreens_(on); }
    void KeepSounds(int percent) override { if (sound_.keep) sound_.keep(percent); }
    bool PieceInFront(double metres, places::Ahead& out) override { return base_ != 0 && city::InFront(base_, ped_, float(metres), out); }
    bool HidePiece(const places::Hide& h, bool hide) override { return base_ != 0 && city::HidePiece(base_, h, hide); }
    places::PartIs CityPart(uint64_t key) override { return city::StateOf(base_, key); }
    void ShowCityPart(uint64_t key, bool show) override { if (base_ != 0) city::ShowPart(base_, key, show); }
    bool GroundMark(const ground::Spec& s, uint64_t now) override { return ground_.Want(s, now); }
    void EndGround(uint64_t now) override {
        ground_.Step(now, [this](const ground::Spec& s) { return game::MakeMarker(base_, ground::Object::Model(s)); }, [this](int32_t h) { game::RemoveMarker(base_, h); });
        if (!prompts_.Empty()) prompts_.Step(hands_, now);
    }
    int64_t MakePrompt(const std::string& words, uint32_t control, const mp::Vec* at, uint64_t now) override {
        const abi::Vec3 there = at ? abi::Vec3{float(at->x), float(at->y), float(at->z)} : abi::Vec3{};
        return base_ == 0 ? 0 : prompts_.Want(hands_, words, control, at ? &there : nullptr, now);
    }
    bool OpenList(const std::vector<std::string>& rows, size_t at, const mp::Vec* place) override {
        return base_ != 0 && lists::Open(base_, rows, at, place ? abi::Vec3{float(place->x), float(place->y), float(place->z)} : abi::Vec3{});
    }
    void MoveList(size_t at) override { if (base_ != 0) game::ListMove(base_, int32_t(at)); }
    void CloseList() override { if (base_ != 0) lists::Close(base_); }
    bool PromptPressed(int64_t id) override { return prompts_.Pressed(id); }
    void TakePrompt(int64_t id) override { prompts_.Drop(hands_, id); }
    int64_t MakePoint(const mp::Vec& at, bool last) override { return game::MakeMarker(base_, ground::Object::Point(float(at.x), float(at.y), float(at.z), last)); }
    void TakePoint(int64_t point) override { game::RemoveMarker(base_, static_cast<int32_t>(point)); }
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
    bool Money(int64_t& cash, int64_t& bank) override { return OpenWallet() && wallet_.Read(cash, bank, GetTickCount64()); }
    bool SetMoney(int64_t& cash, int64_t& bank) override { return OpenWallet() && wallet_.Set(cash, bank, GetTickCount64()); }
    bool OpenWallet() {
        if (storyMoney_) return false;
        if (wallet_.Asked() || base_ == 0) return wallet_.Resolve(base_);
        storyMoney_ = !game::HasOwnProfile();
        if (storyMoney_) { Log(1, "money", "this game plays with the save of the story, without a profile for the server: its money is not touched, and it goes apart from the one of the server"); return false; }
        const bool open = wallet_.Resolve(base_);
        if (open) Log(0, "money", "the shops, the workshops and the cash machines of the game charge the money of the server");
        else Log(1, "money", "the money of the game goes apart from the one of the server: a function is another one: " + abi::Begins(base_, wallet_.Other()));
        return open;
    }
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
        for (const int32_t place : kWeaponPlaces) {
            uint32_t held = 0;
            alignas(16) uint64_t which[2]{};
            if (!game::GetPedWeaponAt(base_, h, &held, place, false) || held == 0 || held == weapons::kEmptyHand || (weapon != 0 && held != weapon)) continue;
            if (game::GetPedWeaponGuid(base_, h, which, place, false) && (which[0] | which[1]) != 0) { game::RemovePedWeaponByGuid(base_, h, which, 0); ++taken; }
        }
        return taken;
    }
    bool HidesPanels() override { return hud::GameHud::On(); }
    void HidePanels(uint32_t panels) override { hud::Out().store(panels); }
    bool MakesCharacter() override { return hooks_.studio && hooks_.studio(); }
    int ModelAt(const float at[3], float reach, const std::vector<uint64_t>& models) override { return mapthings::Near(base_, at, reach, models.data(), models.size()); }
    bool Burn(const float at[3], int reach, bool gas) override { return base_ != 0 && game::StartScriptFire(base_, abi::Vec3{at[0], at[1], at[2]}, float(reach), nullptr, 1.0f, gas ? 1 : 0) != 0; }
    void TuneRadio(abi::NativeHandle car, uint32_t station) override { if (Exists(car)) game::TuneRadio(base_, car, station); }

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
        // These two tell every script of the game in the act (ScriptTurn.h).
        const bool tells = n.hash == 0x43D5F41AED047FF0ull || n.hash == 0xFDF2CBC60573BE17ull;
        std::optional<turn::Nobody> alone;
        if (tells && !alone.emplace(turn::Slot(base_))) {
            if (!toldTurn_) Log(1, "scripts", std::string(n.name) + " is not asked: it is not known how to do it without stopping the game");
            toldTurn_ = true;
            return true;
        }
        std::optional<camgate::Open> cam;
        if (camgate::Needs(n.name)) {
            if (camGate_ == State::Unknown) camGate_ = camgate::IsKnown([&](uintptr_t at, void* to, size_t n) { return abi::SafeReadCodeBytes(base_ + at, to, n); }) ? State::Good : State::Bad;
            if (camGate_ == State::Good) cam.emplace(reinterpret_cast<uint8_t*>(base_ + camgate::kFlag));
            if (!std::exchange(toldCam_, true)) Log(1, "scripts", std::string("cameras of scripts: ") + (!cam ? "the game is not asked in the usual place" : cam->WasUp() ? "the game had them open" : "the game had them closed, each call opens them"));
        }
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
    void Told(const std::string& text) override { if (hooks_.told) hooks_.told(text); }
    void ClearChat() override { screen_.ClearChat(); }
    void ChatByPage(bool on) override { screen_.ChatByPage(on); }
    bool ChatAsked() override { return screen_.TakeChatAsk(); }
    void LooksByPage(bool on) override { screen_.LooksByPage(on); }
    int LooksAsked() override { return screen_.TakeLooksAsk(); }
    void ChatWrite(const std::string& line) override { screen_.WriteChat(line); }
    void NoticesTo(float y) override { screen_.NoticesTo(y); }
    void HoldWeather(bool held) override { weatherHeld_ = held; }
    bool WeatherHeld() const { return weatherHeld_; }
    void HoldClock(bool held) override { clockHeld_ = held; }
    bool ClockHeld() const { return clockHeld_; }
    bool Talking(const std::string& playerId) override { return sound_.talking && sound_.talking(playerId); }
    void VoiceRange(double metres) override { if (sound_.hears) sound_.hears(metres); }
    void TalkRange(double metres) override { if (sound_.speaks) sound_.speaks(metres); }
    double UsualVoice() override { return sound_.usual ? sound_.usual() : 35.0; }
    double VolumeOf(const std::string& playerId, double set) override { return sound_.volume ? sound_.volume(playerId, set) : 1.0; }
    std::string PlateOf(abi::NativeHandle h) override { return Exists(h) ? game::TextOf(game::ReadPlate(base_, h)) : std::string(); }
    void GivePlate(abi::NativeHandle h, const std::string& text) override {
        const game::Plate p = game::PlateFrom(text);
        if (!entities_.HasPart(live::kPartPapers) || !game::Written(p) || game::ReadPlate(base_, h) == p) return;
        // One that the game does not take, or that it changes back, is not asked for for ever.
        int& tries = plates_[{h.lo, h.hi}];
        if (tries < 10 && !game::WritePlate(base_, h, p) && ++tries == 10) Log(1, "scripts", "the plate '" + text + "' could not be put on a vehicle");
        if (plates_.size() > 256) plates_.clear();
    }
    void LockCar(abi::NativeHandle h, bool shut) override {
        if ((shut && !entities_.HasPart(live::kPartPapers)) || !Exists(h)) return;
        game::LockDoors(base_, h, shut ? game::kDoorsShut : game::kDoorsOpen);
        // Whoever broke in does not have the key either.
        game::AskForKey(base_, h, shut && abi::GetPedInVehicleSeat(base_, h, -1) == ped_);
    }
    void NameMark(int64_t mark, const std::string& text) override { game::NameMark(base_, static_cast<int32_t>(mark), text); }
    double FuelOf(abi::NativeHandle h) override { return Exists(h) ? game::Fuel(base_, h) : -1.0; }
    void GiveFuel(abi::NativeHandle h, double share) override { if (Exists(h)) game::SetFuel(base_, h, static_cast<float>(share)); }
    void MostStars(int most) override { police::ThePolice().SetMost(most); }
    void WantStars(int stars) override { police::ThePolice().Ask(stars); }
    int TakeArrest() override { return police::ThePolice().TakeArrest(); }
    void Shops(bool closed, const std::map<uint32_t, uint32_t>& dollars) override {
        const bool mine = entities_.HasPart(live::kPartShops);
        shopsClosed_ = mine && closed;
        story::TheGate().CloseShops(shopsClosed_);
        shops::ThePrices().Want(mine ? dollars : std::map<uint32_t, uint32_t>{});
    }
    void WorldSystems(const std::map<uint32_t, bool>& systems) override {
        std::map<uint32_t, bool> all = entities_.HasPart(live::kPartStory) ? systems : std::map<uint32_t, bool>{};
        if (shopsClosed_) all.emplace(story::kShopSystem, false);
        story::TheSystems().Want(std::move(all));
    }
    bool TakeEaten(script::ShopEaten& out) override {
        shops::Eaten e;
        if (!shops::TheTable().Take(e) || !entities_.HasPart(live::kPartShops)) return false;
        out = {shops::KindName(e.kind), e.item};
        return true;
    }
    int64_t ShopPrice(uint32_t item) override { return shops::Prices::Of(shops::Prices::Table(base_), item); }
    std::vector<uint32_t> ShopItems(uint32_t dollars) override { return shops::Prices::Costing(shops::Prices::Table(base_), dollars, 100); }
    bool Play(abi::NativeHandle h, std::shared_ptr<const motion::Motion> m, const motion::Places& where, const motion::How& how) override { return hooks_.play && hooks_.play(h, std::move(m), where, how); }
    void StopPlay(abi::NativeHandle h, double fadeMs) override { if (hooks_.stopPlay) hooks_.stopPlay(h, fadeMs); }
    bool Plays(abi::NativeHandle h, motion::Moving& out) override { return hooks_.plays && hooks_.plays(h, out); }
    void Tied(const std::set<std::string>& ids) override { if (hooks_.tied) hooks_.tied(ids); }
    void Tasked(const std::vector<uint32_t>& ids) override { entities_.Tasked(ids); }
    bool Fall(abi::NativeHandle h, int32_t least, int32_t most) override {
        if (base_ == 0) return false;
        // Which fall, and how long in milliseconds: what the game reads of it is in 0x04BE4600. That number is a body that goes limp.
        alignas(16) uint32_t how[0x90 / 4]{0x1D381118u, uint32_t(least), uint32_t(most)};
        abi::SetPedCanRagdoll(base_, h, true);
        return game::PedFalls(base_, h, how);
    }
    std::vector<uint32_t> WeaponsOf(abi::NativeHandle h) override {
        std::vector<uint32_t> all;
        if (!Exists(h)) return all;
        for (const int32_t place : kWeaponPlaces) {
            uint32_t held = 0;
            if (game::GetPedWeaponAt(base_, h, &held, place, false) && held != 0 && held != weapons::kEmptyHand) all.push_back(held);
        }
        return all;
    }
    uint32_t WeaponInHand(abi::NativeHandle h) override { return Exists(h) ? abi::GetCurrentPedWeapon(base_, h) : 0; }
    bool Part(uint32_t part) override { return entities_.HasPart(part); }
    bool Population(float traffic, float people, int police) override {
        const bool on = entities_.HasPart(live::kPartPopulation);
        if (!on) { traffic = people = -1.0f; police = -1; }
        traffic_ = traffic;
        people_ = people;
        policeHere_ = police;
        entities_.SetEmpty(traffic == 0.0f, people == 0.0f);
        return on;
    }
    void Areas(const std::vector<streets::Area>& all) override { entities_.SetAreas(entities_.HasPart(live::kPartPopulation) ? all : std::vector<streets::Area>{}); }
    std::vector<streets::Point> StreetsNear(const mp::Vec& at, double metres, size_t most) override { return streets::TheBook(base_).Near(float(at.x), float(at.y), float(at.z), float(metres), most); }
    std::string StreetGrid(double x, double y, double cell, uint32_t across, uint32_t down) override { return streets::TheBook(base_).Grid(x, y, cell, across, down); }
    bool StreetPoint(uint32_t id, streets::Point& out) override { return streets::TheBook(base_).Find(id, out); }
    streets::Way StreetWay(uint32_t id, float dx, float dy) override { return streets::TheBook(base_).From(id, dx, dy); }
    std::string GameWords(uint32_t label) override { return streets::Words(base_, label); }
    /// What there has to be where this player is, when everywhere else it is that much.
    float TrafficHere(float usual) const { return traffic_ < 0 ? usual : traffic_; }
    float PeopleHere(float usual) const { return people_ < 0 ? usual : people_; }
    bool PoliceHere(bool usual) const { return policeHere_ < 0 ? usual : policeHere_ != 0; }
    void Doors(std::vector<doors::Rule> rules, std::vector<doors::Shared> open, uint32_t self) override {
        const bool mine = entities_.HasPart(live::kPartDoors);
        doors::TheDesk().Say(mine ? std::move(rules) : std::vector<doors::Rule>{}, mine ? std::move(open) : std::vector<doors::Shared>{}, self);
    }
    bool TakeDoor(doors::Move& out) override { return doors::TheDesk().Take(out) && entities_.HasPart(live::kPartDoors); }
    std::vector<doors::Door> DoorsNear() override { return doors::TheBook().Near(); }
    void TurnDoor(uint64_t id, float ratio) override { if (entities_.HasPart(live::kPartDoors)) doors::TheDesk().Turn(id, ratio); }
    void Leave() override { leave_.store(true, std::memory_order_release); }

    /// What the scripts ask the voice for.
    struct Sound {
        std::function<bool(const std::string&)> talking;
        std::function<void(double)> hears, speaks;
        std::function<double()> usual;
        std::function<double(const std::string&, double)> volume;
        sound::Mix* mix = nullptr;               // the sounds of the resources
        std::function<void(int)> keep;           // how loud the player wants them, for the next day
    };
    void SetVoice(Sound sound) { sound_ = std::move(sound); }
    /// Who takes the photos, whether the player lets it, and how that is kept for the next day.
    void SetPhotos(photo::Camera* camera, bool wanted, std::function<void(bool)> keep) { camera_ = camera; photosWanted_ = wanted; keepPhotos_ = std::move(keep); }
    /// Whether the player lets the objects have pages, and how that is kept.
    void SetScreens(bool wanted, std::function<void(bool)> keep) { screensWanted_ = wanted; keepScreens_ = std::move(keep); }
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
    bool weatherHeld_ = false, clockHeld_ = false;
    float traffic_ = -1.0f, people_ = -1.0f;
    int policeHere_ = -1;
    std::map<std::pair<uint64_t, uint64_t>, int> plates_;  // times that the game did not take one
    game::Wallet wallet_;
    bool storyMoney_ = false;  // it plays with the save of the story
    clothes::Reader clothes_;  // the clothes of the game do not change from one server to another
    uint64_t wantedModel_ = 0;
    uint64_t frame_ = ~0ull;
    abi::NativeHandle ped_{};
    Sound sound_;
    picture::Shelf drawings_;
    ownmodel::Shelf models_;
    bool modelsOff_ = false;
    uint32_t modelsBuilt_ = 0;
    uint64_t modelsTold_ = 0;
    bool drawnSaid_ = false;  // once per game: it is the only sign in the log that the icon of a resource was on the screen
    photo::Camera* camera_ = nullptr;
    bool photosWanted_ = true, screensWanted_ = true;
    std::function<void(bool)> keepPhotos_, keepScreens_;
    std::atomic<bool> leave_{false};
    bool shopsClosed_ = false;
    std::atomic<const char*> inside_{nullptr};
    std::atomic<uint64_t> since_{0};
    const char* stuck_ = nullptr;
    std::array<State, std::size(kNatives)> state_{};
    bool toldTurn_ = false, toldCam_ = false;
    State camGate_ = State::Unknown;
    ground::Marks ground_;
    prompts::Desk prompts_;
    prompts::Hands hands_;
    clips::Blocks clips_;
    std::mutex mu_;
    std::vector<std::string> lines_;
};

}  // namespace scarlett::script
