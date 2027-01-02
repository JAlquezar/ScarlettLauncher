// SPDX-License-Identifier: Apache-2.0
// The resources that this player runs and everything that they share: the client side of ScriptWorld.cs.
// The network thread only leaves messages and takes others. Scripts run in the thread of the game, with a time limit.
#pragma once

#include "DiscordLink.h"
#include "ClipBlock.h"
#include "Doors.h"
#include "GameHud.h"
#include "GameList.h"
#include "GroundMarks.h"
#include "LiveWire.h"
#include "MapMarks.h"
#include "MapPlates.h"
#include "ModelShelf.h"
#include "MotionShelf.h"
#include "MotionFit.h"
#include "CityKeeper.h"
#include "PhotoDesk.h"
#include "PictureShelf.h"
#include "SoundMix.h"
#include "SoundShelf.h"
#include "Streets.h"
#include "MapPlacer.h"
#include "PhoneTypes.h"
#include "ScriptControls.gen.h"
#include "ScriptDraw.h"
#include "ScriptEngine.h"
#include "ScriptIdle.h"
#include "ScriptKeys.h"
#include "ScriptNatives.h"
#include "ScriptPackage.h"
#include "ScriptSpawner.h"
#include "ScriptStorage.h"
#include "Wardrobe.h"

#include <atomic>
#include <random>
#include <deque>
#include <set>
#include <sstream>
#include <unordered_map>
#include <tuple>

namespace scarlett::script {

/// Something that is near. 11 is a player, 6 somebody else, 0 a vehicle and 3 an object, as in FiveM's callbacks of entities.
struct Seen { abi::NativeHandle entity{}; int type = 0; float x = 0, y = 0, z = 0; };
/// What a character of the server can be told to do. The numbers are the ones of PedTask.cs of ScarlettServer.
enum class PedDoes : int { None, Go, Drive, Cruise, Follow, Protect, Enter, Leave, Stay, Look, Attack, Flee, Scenario, Clip, Hands, Cower, Wander, Pull };
/// How a player sounds here. A volume below zero is the one of the distance.
struct VoiceTone { float volume = -1; bool radio = false; bool operator==(const VoiceTone& o) const { return volume == o.volume && radio == o.radio; } };
/// What the player ate or drank: "food", "drink" or "alcohol", and its number.
struct ShopEaten { std::string kind; uint32_t item = 0; };
/// The microphone of this player.
struct VoiceNow { bool on = false, open = false, talking = false, muted = false; double level = 0; std::string key; };

/// What the scripts need from the game and from the rest of the plugin. The checks use an invented one.
struct GameLink {
    virtual ~GameLink() = default;
    virtual abi::NativeHandle LocalPed() = 0;
    virtual abi::NativeHandle PedOf(const std::string& playerId) = 0;
    virtual uint32_t NetIdOf(abi::NativeHandle h) = 0;
    virtual abi::NativeHandle EntityOf(uint32_t netId) = 0;
    /// Whether this computer moves that entity for the rest.
    virtual bool Simulates(uint32_t netId) = 0;
    virtual bool Call(const Native& n, const Cells& cells, uint64_t ret[4]) = 0;
    virtual void Log(int level, const std::string& who, const std::string& text) = 0;
    /// A line in the chat of this player only.
    virtual void Chat(const std::string& text) = 0;
    /// The same line, when a page is who draws it.
    virtual void Told(const std::string&) {}
    virtual void ClearChat() {}
    /// Whether that player is heard now. Without a name, the one of this computer.
    virtual bool Talking(const std::string&) { return false; }
    /// How far the others are heard. Zero: what the server says.
    virtual void VoiceRange(double) {}
    /// How far this player speaks. Zero: the usual of the server, that UsualVoice says.
    virtual void TalkRange(double) {}
    virtual double UsualVoice() { return 35.0; }
    /// How loud this player hears another one, from 0 to 2. Below zero it only says it. It is remembered.
    virtual double VolumeOf(const std::string&, double) { return 1.0; }
    /// "/disconnect", from a script.
    virtual void Leave() {}

    // ---- ScriptWorldCompat.h and ScriptWorldVoice.h.

    virtual bool Exists(abi::NativeHandle h) { return h.IsValid(); }
    virtual std::vector<Seen> Around(bool /*objects*/) { return {}; }
    virtual bool MenuOpen() { return false; }
    virtual bool Sticks(double /*axes*/[4]) { return false; }
    /// The one of the launcher, like "es". Empty when it is not known.
    virtual std::string Language() { return {}; }
    /// Something new in the game. Zero when it cannot begin; the answer comes some frames later.
    virtual uint64_t Make(const SpawnOrder&) { return 0; }
    virtual SpawnAnswer MadeNow(uint64_t) { SpawnAnswer a; a.state = SpawnAnswer::Failed; return a; }
    virtual void DropMade(uint64_t) {}
    virtual void Unmake(SpawnKind, abi::NativeHandle) {}
    virtual bool Arm(abi::NativeHandle, uint32_t /*weapon*/, int32_t /*rounds*/, bool /*inHand*/) { return false; }
    virtual bool ChangeModel(uint64_t) { return false; }
    /// 0 nothing was asked for, 1 on its way, 2 done, -1 it was not possible.
    virtual int ModelState() { return 0; }
    /// Each piece in the low half and its style in the high one.
    virtual std::vector<uint64_t> Worn() { return {}; }
    virtual bool Wear(const std::vector<uint64_t>&, bool /*whole*/) { return false; }
    virtual void Draw(std::vector<Shape>&&) {}
    /// The texture of the game with those measures shows a card of test with that line. Why not, or nothing if it will.
    virtual std::string ScreenCard(uint32_t /*width*/, uint32_t /*height*/, const std::string& /*line*/) { return "there is no screen here"; }
    virtual void ScreenOff() {}
    /// Whether the picture is already in the game, and all that is known.
    virtual bool ScreenState(std::string& /*text*/) { return false; }
    /// The thing with that model that the player has in the hand, and how it was found or why not.
    virtual abi::NativeHandle Carried(uint64_t /*model*/, std::string& /*how*/) { return {}; }
    virtual void ShowPresence(const Presence&) {}
    /// The money of the game: what its shops charge. False when it cannot be known.
    virtual bool Money(int64_t& /*cash*/, int64_t& /*bank*/) { return false; }
    /// Leaves in them what there is afterwards.
    virtual bool SetMoney(int64_t& /*cash*/, int64_t& /*bank*/) { return false; }
    /// The icons that the resources want in the phone of the game, all of them each time that something changes.
    virtual void PhoneWants(const phone::Order&) {}
    virtual phone::Now Phone() { return {}; }
    virtual bool PhoneOut() { return false; }
    /// The keys of the icons that the player touched.
    virtual std::vector<std::string> PhoneTaps() { return {}; }
    /// Why a page cannot be in the screen of the phone now, or nothing if it can.
    virtual std::string PhoneGlass() { return "there is no phone here"; }
    /// Whether a page draws the chat. Then the key of the chat only says that it was used, and what is written comes from the page.
    virtual void ChatByPage(bool) {}
    virtual bool ChatAsked() { return false; }
    virtual void ChatWrite(const std::string&) {}
    /// Whether a resource has the menu of how the player looks. Then its key only says that it was used: the key of Windows, or below zero for the one of the pad.
    virtual void LooksByPage(bool) {}
    virtual int LooksAsked() { return 0; }
    /// A resource says what weather there is: the one of the server is not put on until it stops.
    virtual void HoldWeather(bool) {}
    /// The same, with the time.
    virtual void HoldClock(bool) {}
    /// A mark on the ground as an object of the game. False: the plugin has to draw it, now at least.
    virtual bool GroundMark(const ground::Spec&, uint64_t) { return false; }
    virtual void EndGround(uint64_t) {}
    /// A point of a race, with its light. Zero if there is none.
    virtual int64_t MakePoint(const mp::Vec&, bool) { return 0; }
    virtual void TakePoint(int64_t) {}
    /// A button of the game with the words of a resource, in the corner or standing at a place. 0 if it cannot be.
    virtual int64_t MakePrompt(const std::string& /*words*/, uint32_t /*control*/, const mp::Vec* /*at*/, uint64_t /*now*/) { return 0; }
    virtual bool PromptPressed(int64_t) { return false; }
    virtual void TakePrompt(int64_t) {}
    /// The list of the game itself. False if it cannot be.
    virtual bool OpenList(const std::vector<std::string>& /*rows*/, size_t /*at*/, const mp::Vec* /*place*/) { return false; }
    virtual void MoveList(size_t) {}
    virtual void CloseList() {}
    /// A notice with the look of the game: band, big, tip, line or card. False if it does not take it.
    virtual bool GameNotice(const std::string&, const std::string&, const std::string&, double) { return false; }
    /// A clip of the game on a body: ScriptWorldClips.h. False if its dictionary is not loaded.
    virtual bool PlayClip(abi::NativeHandle, const clips::Clip&) { return false; }
    /// ScriptWorldMotions.h: a movement of a resource on a body of this game. False when it cannot be put on any.
    virtual bool Play(abi::NativeHandle, std::shared_ptr<const motion::Motion>, const motion::Places&, const motion::How&) { return false; }
    virtual void StopPlay(abi::NativeHandle, double /*fadeMs*/) {}
    virtual bool Plays(abi::NativeHandle, motion::Moving&) { return false; }
    /// ScriptWorldCity.h: the pieces of the city.
    virtual bool PieceInFront(double /*metres*/, places::Ahead&) { return false; }
    virtual bool HidePiece(const places::Hide&, bool /*hide*/) { return false; }
    virtual places::PartIs CityPart(uint64_t) { return places::PartIs::Unknown; }
    virtual void ShowCityPart(uint64_t, bool) {}
    /// ScriptWorldSound.h: the sounds of the resources. Nothing when this computer does not play them.
    virtual sound::Mix* Sounds() { return nullptr; }
    /// ScriptWorldPictures.h: the drawings of the resources that the game has. Nothing when it cannot have them.
    virtual picture::Shelf* Pictures() { return nullptr; }
    virtual void PutPictures(uint64_t, bool) {}
    /// ScriptWorldPlates.h: what is known of the big map, and why it cannot have plates, "wait", or nothing. And a plate as an icon of the map.
    virtual std::string BigMap(plates::View&, uint64_t /*now*/) { return "this game cannot do it"; }
    virtual std::string PlateIcon(const std::string& /*text*/, uint32_t& /*icon*/) { return "this game cannot do it"; }
    virtual size_t PlatesMade() { return 0; }
    virtual size_t MarksLeft() { return 0; }
    /// ScriptWorldOwnModels.h: the models of the resources that the game has. Nothing when it cannot have them.
    virtual ownmodel::Shelf* Models() { return nullptr; }
    virtual void PutModels(uint64_t, bool) {}
    virtual void RetryModels() {}
    /// ScriptWorldPhoto.h: who takes the photos of the game, and whether the player lets it.
    virtual photo::Camera* Camera() { return nullptr; }
    virtual bool PhotosWanted() { return true; }
    virtual void KeepPhotos(bool) {}
    /// ScriptWorldBoards.h: the screens of the objects. Why an object does not have one, and why it cannot be given one with those measures.
    virtual std::string NoScreen(abi::NativeHandle, int /*which*/) { return "this game cannot do it"; }
    virtual std::string ScreenOn(abi::NativeHandle, int /*which*/, int /*wide*/, int /*high*/) { return "this game cannot do it"; }
    virtual bool ScreensWanted() { return true; }
    virtual void KeepScreens(bool) {}
    virtual void KeepSounds(int /*percent*/) {}
    /// The name of a mark of the map, already as the game takes it.
    virtual void NameMark(int64_t, const std::string&) {}
    /// ScriptWorldCars.h. The plate is as the resource wrote it, and the fuel goes from 0 to 1: below zero there is no tank.
    virtual std::string PlateOf(abi::NativeHandle) { return {}; }
    virtual void GivePlate(abi::NativeHandle, const std::string&) {}
    virtual void LockCar(abi::NativeHandle, bool /*shut*/) {}
    virtual double FuelOf(abi::NativeHandle) { return -1; }
    virtual void GiveFuel(abi::NativeHandle, double) {}
    /// ScriptWorldPolice.h. The most stars that the police may give this player, and the ones that they have to have.
    virtual void MostStars(int) {}
    virtual void WantStars(int) {}
    /// The stars that they had when the police arrested them, once. Zero if it did not.
    virtual int TakeArrest() { return 0; }
    /// ScriptWorldShops.h. Whether the shops of the game are closed, and what things cost in them if it is not what the game says.
    virtual void Shops(bool /*closed*/, const std::map<uint32_t, uint32_t>& /*dollars*/) {}
    /// The systems of the game that have to be on or off. The rest, as the game wants.
    virtual void WorldSystems(const std::map<uint32_t, bool>&) {}
    /// One thing each time.
    virtual bool TakeEaten(ShopEaten&) { return false; }
    /// In dollars. Below zero, it is not sold for money.
    virtual int64_t ShopPrice(uint32_t /*item*/) { return -1; }
    virtual std::vector<uint32_t> ShopItems(uint32_t /*dollars*/) { return {}; }
    /// ScriptWorldClothes.h. What this game has to wear: it is read a little in each frame, or the rest of it now. Nothing while it is not known.
    virtual const clothes::Found* Clothes(bool /*now*/) { return nullptr; }
    /// The category of each one of those pieces, or zero.
    virtual std::vector<uint32_t> KindsOf(const std::vector<uint64_t>&) { return {}; }
    /// ScriptWorldPopulation.h. From 0 to 1.5, and the police 0 or 1; below zero, what the server says for everybody. False when that part is off.
    virtual bool Population(float /*traffic*/, float /*people*/, int /*police*/) { return false; }
    virtual void Areas(const std::vector<streets::Area>&) {}
    /// ScriptWorldStreets.h: the streets that are loaded around the player, the nearest first, and what the game writes for a label.
    virtual std::vector<streets::Point> StreetsNear(const mp::Vec&, double /*metres*/, size_t /*most*/) { return {}; }
    virtual bool StreetPoint(uint32_t /*id*/, streets::Point&) { return false; }
    virtual streets::Way StreetWay(uint32_t /*id*/, float /*dx*/, float /*dy*/) { return {}; }
    virtual std::string StreetGrid(double /*x*/, double /*y*/, double /*cell*/, uint32_t /*across*/, uint32_t /*down*/) { return {}; }
    virtual std::string GameWords(uint32_t /*label*/) { return {}; }
    /// ScriptWorldBodies.h. The players whose copies hang from something: nobody else moves them.
    virtual void Tied(const std::set<std::string>&) {}
    virtual bool Fall(abi::NativeHandle, int32_t /*least*/, int32_t /*most*/) { return false; }
    /// ScriptWorldTasks.h. The characters that do what the server says: nobody else sends them walking.
    virtual void Tasked(const std::vector<uint32_t>&) {}
    /// Everything that a body carries, in the hand or put away.
    virtual std::vector<uint32_t> WeaponsOf(abi::NativeHandle) { return {}; }
    virtual uint32_t WeaponInHand(abi::NativeHandle) { return 0; }
    /// Whether the server has that part of /fullsync on: LiveWire.h.
    virtual bool Part(uint32_t) { return true; }
    /// ScriptWorldDoors.h. Which doors of the buildings have to be shut or open, and which ones the players have open.
    virtual void Doors(std::vector<doors::Rule>, std::vector<doors::Shared>, uint32_t /*self*/) {}
    virtual bool TakeDoor(doors::Move&) { return false; }
    virtual std::vector<doors::Door> DoorsNear() { return {}; }
    virtual void TurnDoor(uint64_t /*id*/, float /*ratio*/) {}
    /// Down to where the notices of the resources come on the right side, in parts of the height.
    virtual void NoticesTo(float) {}
    virtual void VoiceTones(const std::map<std::string, VoiceTone>&) {}
    virtual void VoiceGate(bool) {}
    virtual void HoldTalk() {}
    virtual VoiceNow Voice() { return {}; }

    // ---- ScriptWorldWorkshop.h.

    /// The slots of the kit of that vehicle, and the parts that fit in one of them.
    virtual std::vector<uint32_t> CarSlots(abi::NativeHandle) { return {}; }
    virtual std::vector<uint32_t> CarParts(abi::NativeHandle, uint32_t /*slot*/) { return {}; }
    /// The parts of any vehicle of the game for that slot.
    virtual std::vector<uint32_t> PartsFor(uint32_t /*slot*/) { return {}; }

    // ---- ScriptWorldThings.h.

    /// Takes that weapon away, or all of them with zero. How many it took.
    virtual int Disarm(abi::NativeHandle, uint32_t /*weapon*/) { return 0; }
    /// Which of those models touches a ball there, also if it is a piece of the map, or -1.
    virtual int ModelAt(const float[3], float /*reach*/, const std::vector<uint64_t>&) { return -1; }
    /// How far the flames go, from 0 to 25. False when the game did not want to.
    virtual bool Burn(const float[3], int /*reach*/, bool /*gas*/) { return false; }
    /// Zero turns it off.
    virtual void TuneRadio(abi::NativeHandle, uint32_t /*station*/) {}

    // ---- ScriptWorldSight.h.

    /// Whether the panels of the game can be hidden, and the ones that are out from now on: a bit for each one of GameHud.h.
    virtual bool HidesPanels() { return false; }
    virtual void HidePanels(uint32_t) {}
    /// The player is making their character, with a camera of the plugin.
    virtual bool MakesCharacter() { return false; }
};

/// The parts of the screen that the plugin draws and a resource can take over.
enum HudPart : uint32_t { kHudChat = 1, kHudList = 2, kHudNames = 4, kHudBlips = 8, kHudVoice = 16, kHudShop = 32, kHudAll = 63 };

/// An order that the chat shows while it is written.
struct ChatHint { std::string name, help; std::vector<std::string> words; Bytes whole; };  // whole: as its resource told it, for a page

class World {
public:
    static constexpr uint32_t kFrameUs = 8000, kResourceUs = 4000;
    static constexpr size_t kCutsAllowed = 5, kMaxInboxBytes = 32u << 20, kMaxEventBytes = 256 << 10, kMaxClientEvent = 60 << 10, kMaxClientValue = 8 << 10, kChatBytes = 240;
    static constexpr int kChatPerSecond = 10;
    static constexpr uint64_t kCutsWindowMs = 60000;
    static constexpr int kNetSource = 65535;  // who sends an event of the server, as in FiveM
    static constexpr const char* kGlobalBag = "global";
    static constexpr const char* kPlayerBag = "player:";
    static constexpr const char* kPrivateBag = "private:";
    static constexpr const char* kEntityBag = "entity:";
    static constexpr const char* kLocalBag = "localEntity:";

    struct Out { bool hello = false; Bytes bytes; };

    static constexpr const char* kPagesConvar = "scarlett_pages";
    static constexpr const char* kHudConvar = "scarlett_hud";
    static constexpr const char* kNativesConvar = "scarlett_natives";
    static constexpr const char* kNativesOffConvar = "scarlett_natives_off";
    static constexpr const char* kLandingConvar = "scarlett_landing";
    static constexpr uint64_t kLandingAskMs = 200, kLandingMs = 4000, kLandingWetMs = 1200;
    static constexpr double kLandingJump = 30, kLandingGap = 1.5, kFeet = 1.05;  // metres
    static constexpr const char* kPhoneConvar = "scarlett_phone";
    static constexpr const char* kChatEvent = "scarlett:chat";
    static constexpr const char* kChatConvar = "scarlett_chat";
    static constexpr size_t kMaxMissed = 50, kMaxLinesComing = 200;  // lines of the chat
    static constexpr size_t kChatSent = 1024;  // the server has its own limit, in letters
    static constexpr const char* kVoiceEvent = "scarlett:voice";
    static constexpr const char* kOrderEvent = "scarlett:order";  // ScriptWorld.FiveM.cs of the server
    static constexpr uint64_t kHoldMs = 15000;  // without anything new, nobody waits longer
    static constexpr size_t kMadeVehicles = 32, kMadePeds = 64, kMadeObjects = 256;
    static constexpr size_t kMaxHints = 1024, kMaxHintBytes = 32u << 10;
    static constexpr size_t kMaxPageCalls = 256, kMaxPageMessage = 8u << 20;

    /// Without pages everything else works the same, and the functions of the pages say that there are none.
    World(GameLink& game, Engine& engine, PageLink* pages = nullptr) : game_(game), engine_(engine), pages_(pages) {
        server_side_.world = this;
        server_side_.id = "server";
        DefineAll();
    }
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    void Open(const std::wstring& directory, PackageStore::Fetch fetch) {
        directory_ = directory;
        store_.Open(directory + L"\\script_cache", std::move(fetch));
        shelf_.Use([this](const std::string& sha, uint64_t bytes, Bytes& out) { return store_.ReadCached(sha, bytes, out); });
        motions_.Use([this](const std::string& sha, uint64_t bytes, Bytes& out) { return store_.ReadCached(sha, bytes, out); });
        choices_.Open(directory + L"\\script_keys.txt");
    }

    // ---- Network thread.

    /// A new session: nothing from the previous one is valid.
    void OnNewSession(const std::string& server) {
        std::lock_guard<std::mutex> lock(netMu_);
        inbox_.clear();
        inboxBytes_ = linesComing_ = 0;
        missed_.clear();
        outbox_.clear();
        inbox_.push_back(In{0, Bytes(server.begin(), server.end())});
    }
    /// The player left. The next session of this or another server begins from nothing.
    void OnSessionEnd() { OnNewSession(""); }

    void OnMessage(uint8_t tag, Bytes payload) {
        std::lock_guard<std::mutex> lock(netMu_);
        inboxBytes_ += payload.size();
        if (inboxBytes_ > kMaxInboxBytes) return;  // the game has not run for a long time: Receive() turns the scripts off
        inbox_.push_back(In{tag, std::move(payload)});
    }
    std::vector<Out> TakeOutgoing() {
        std::lock_guard<std::mutex> lock(netMu_);
        return std::exchange(outbox_, {});
    }

    // ---- Any thread.

    bool Active() const { return active_.load(std::memory_order_acquire); }

    /// A line that starts with "/" in the chat. True when the scripts take care of it, here or in the server.
    bool OfferCommand(const std::string& line) {
        if (!Active() || line.size() < 2 || line[0] != '/') return false;
        std::lock_guard<std::mutex> lock(netMu_);
        inbox_.push_back(In{kTagCommand, Bytes(line.begin() + 1, line.end())});
        return true;
    }

    /// A line for the log of the server, as the ones of the resources that fail. From any thread.
    bool Tell(const std::string& about, const std::string& text) {
        if (!Active()) return false;
        Report(about, 1, text);
        return true;
    }

    bool OfferChat(const std::string& line);
    bool OfferLine(const std::string& author, const std::string& text);
    uint32_t Hud() const { return hud_.load(std::memory_order_acquire); }
    std::vector<ChatHint> Suggest(const std::string& line, size_t most) const;
    /// The keys that the resources offer, for a menu where the player changes them.
    struct KeyOffer { std::string id, label, key; };
    std::vector<KeyOffer> KeyOffers() const { std::lock_guard<std::mutex> lock(netMu_); return keyOffers_; }
    /// @param key  its name, "none" or "default"
    void OfferKey(const std::string& id, const std::string& key) {
        std::lock_guard<std::mutex> lock(netMu_);
        const std::string both = id + '\0' + key;
        if (inbox_.size() < 4096) inbox_.push_back(In{kTagKey, Bytes(both.begin(), both.end())});
    }

    // ---- Game thread.

    void Step(uint64_t now) {
        now_ = now;
        Receive();
        StartReady();
        StepPages();
        StepPictures();
        StepPlates();
        StepModels();
        StepPhone();
        StepChat();
        StepLooks();
        Frame();
        StepPlaces();
        StepLanding();
        StepSounds();
        StepMotions();
        StepPhotos();
        StepBoards();
        ApplyFocus();
        CheckCuts();
        ApplyVoice();
        StepWorkshop();
        ShowDrawing();
        TellLoading();
        kvp_.Step(now);
    }

    void StopAll() {
        store_.Cancel();
        waiting_.clear();
        begun_.clear();
        while (!resources_.empty()) Remove(*resources_.back(), "stopped");
        LeavePhone();
        HandChat(0);
        if (std::exchange(looksByPage_, false)) game_.LooksByPage(false);
        FreeOwn();      // also what the server itself asked for
        StopFilming();
        OpenCars();
        if (std::exchange(phoneChanged_, false)) game_.PhoneWants({});  // there may not be another step
        kvp_.SaveAll();
        players_.clear();
        bags_.clear();
        convars_.clear();
        ClearHud();
        ChooseNatives();
        handles_.clear();
        numbers_.clear();
        finds_.clear();
        calls_.clear();
        pageCalls_.clear();
        lines_ = {};
        linesTold_.clear();
        linesChanged_ = false;
        submixes_.clear();
        EndLanding();
        ClearPlaces();
        stood_ = {};
        ClearSounds();
        ClearMotions();
        photosBy_.clear();
        duis_.clear();
        screens_.clear();
        holder_ = filming_ = -1;
        toldBack_.clear();
        fivem_.clear();
        labels_.clear();
        feed_.clear();
        help_ = print_ = {};
        if (list_.owner != 0) game_.CloseList();
        list_ = {};
        fade_ = {};
        game_.EndGround(0);
        ClearPlaced();
        ClearBodies();
        ClearTasks();
        sits_ = {};
        seatAt_ = 0;
        modelNames_.clear();
        modelShorts_.clear();
        tuned_.clear();
        game_.VoiceTones({});
        game_.VoiceGate(true);
        ShowDrawing();
        game_.MostStars(6);
        policeAt_ = shopsAt_ = doorsAt_ = populationAt_ = 0;
        ForgetClothes(0);
        quiet_ = false;
        game_.Population(-1, -1, -1);
        game_.Areas({});
        ownAreas_.clear();
        doors_.clear();
        game_.Doors({}, {}, 0);
        game_.Shops(false, {});
        game_.WorldSystems({});
        focus_.Clear();
        ApplyFocus();
        generation_ = 0;
        open_ = false;
        active_.store(false, std::memory_order_release);
    }

    void Shutdown() {
        StopAll();
        store_.Stop();
    }

    /// Every name that the scripts may call, besides what the engine itself has.
    std::vector<std::string> FunctionNames() const { std::vector<std::string> out; for (const auto* m : {&functionIds_, &fivemIds_}) for (const auto& f : *m) out.push_back(f.first); return out; }
    std::vector<std::string> FiveMNames() const { std::vector<std::string> out; for (const auto& f : fivemIds_) out.push_back(f.first); return out; }
    std::vector<std::string> IdleNames() const { std::vector<std::string> out; for (const auto& f : idleIds_) out.push_back(f.first); return out; }
    /// For docs/compat/functions-idle-client.txt: each name and why it does nothing, in the order of the names.
    static std::string IdleList();
    std::vector<std::string> RunningNames() const { std::vector<std::string> out; for (const auto& r : resources_) out.push_back(r->id); return out; }
    size_t RunningCount() const { return resources_.size(); }
    bool IsRunning(const std::string& id) { return Named(id) != nullptr; }

private:
    static constexpr uint8_t kTagCommand = 0xFF, kTagChat = 0xFE, kTagLine = 0xFD, kTagKey = 0xFC;  // never on the network
    using Key = std::pair<uint64_t, uint64_t>;

    struct Resource {
        World* world = nullptr;
        std::string id;
        uint32_t instance = 0;
        std::shared_ptr<const Package> package;
        Dialect dialect = Dialect::FiveM;
        std::unique_ptr<Machine> vm;
        std::deque<uint64_t> cuts;
        uint32_t cutsSeen = 0;
        uint64_t next = 0;
        uint64_t logSecond = 0;
        int logLines = 0;
        bool page = false, warnedFocus = false, warnedDui = false;
        std::set<std::string> idle;  // of the functions that do nothing here, the ones that its log already has
        bool longModels = false;     // its scripts know the models of this game, of 64 bits
    };
    struct KeyState { bool down = false, before = false, ours = true; };
    /// What a resource has in the phone of the game.
    struct PhonePart {
        struct Mine { std::string id, event; phone::Icon icon; uint64_t drawing = 0; };
        std::vector<Mine> mine;
        std::set<uint32_t> hidden, locked;
    };
    struct Mapping { std::string command, description; uint32_t instance = 0; int fallback = 0, code = 0; bool down = false; };
    struct RawKey { int code = 0; bool down = false; };
    struct Model { uint64_t key = 0; bool here = false; };
    struct Waiting { uint32_t ticket; std::string id; bool ready = false; PackageStore::Ready result; };
    struct Player { std::string id, name; };
    struct Made { uint64_t ticket = 0; uint32_t instance = 0; SpawnKind kind = SpawnKind::Vehicle; enum State : uint8_t { Asked, There } state = Asked; abi::NativeHandle entity{}; bool shared = false; uint64_t model = 0; Bytes held{}; };
    /// Whom this player hears and speaks to besides those who are near.
    struct VoiceLines {
        struct Target { std::set<int64_t> channels, players; };
        uint32_t owner = 0;
        bool active = true;
        int64_t channel = 0, target = 0;
        std::set<int64_t> listens;
        std::map<int64_t, Target> targets;
        std::map<int64_t, VoiceTone> tones;
    };
    struct Call { uint32_t caller, target; };

    // ScriptWorldFiveM.h: what a resource is writing, and what all of them have on the screen.
    struct Pressed { bool now = false, before = false; };
    struct Pen { float size = 1, left = 0, right = 1, alpha = 1; uint32_t colour = 0xFFFFFF; int align = 0; uint8_t edge = 0; };
    struct Writing { std::string entry; std::vector<std::string> parts; };
    // ScriptWorldMap.h: a mark of the map, with what was said of it and what it wears.
    struct Mark { marks::Look look; mp::Vec at; bool area = false, follows = false; std::vector<uint32_t> worn; uint32_t picture = 0, dot = 0; uint64_t until = 0, drawing = 0; int64_t plain = 0; };
    static constexpr size_t kMostMarks = 512;  // of each resource
    struct FiveMPart { Pen pen; Writing writing; bool origin = false; mp::Vec at; std::map<int64_t, Mark> marks; std::set<int64_t> points, prompts; uint64_t noticeAt = 0; };
    struct Line { std::string text; std::vector<std::pair<uint32_t, uint32_t>> inks; };
    /// The game has only one. What it answers: a row, from 1, or a false when there is none any more.
    struct List { uint32_t owner = 0; size_t rows = 0, at = 0; std::map<uint32_t, std::vector<int64_t>> answers; };
    struct Notice { uint32_t owner = 0; std::string title, text; uint64_t until = 0; int64_t number = 0; };
    struct Fade { double from = 0, to = 0; uint64_t at = 0; uint32_t ms = 0, owner = 0; };

    // ScriptWorldLanding.h: the player after a resource of FiveM has put it somewhere.
    struct Landing { bool on = false, held = false, moved = false, back = false; int step = 0; mp::Vec to; uint64_t at = 0, asked = 0; uint32_t owner = 0; abi::NativeHandle ped{}; };
    struct Stood { mp::Vec at; bool known = false; };
    struct In { uint8_t tag = 0; Bytes payload; };
    struct Command { std::string name; uint32_t instance; };
    using Function = std::function<void(Resource&, mp::Reader&, mp::Writer&)>;

    // ---------------------------------------------------------------- network

    void Send(const Message& m) { std::lock_guard<std::mutex> lock(netMu_); outbox_.push_back(Out{false, Encode(m)}); }
    void SendHello(const Hello& h) { std::lock_guard<std::mutex> lock(netMu_); outbox_.push_back(Out{true, EncodeHello(h)}); }
    void Report(const std::string& id, uint32_t state, const std::string& text) { Message m; m.kind = MessageKind::ResourceReport; m.name = id; m.number = state; m.text = text; Send(m); }

    void Receive() {
        std::vector<In> in;
        bool flooded = false;
        {
            std::lock_guard<std::mutex> lock(netMu_);
            in.swap(inbox_);
            flooded = std::exchange(inboxBytes_, 0) > kMaxInboxBytes;
            linesComing_ = 0;
        }
        for (In& i : in) {
            if (i.tag == 0) {
                const std::string server(i.payload.begin(), i.payload.end());
                StopAll();
                server_ = server;
                parts_.Reset();
                kvp_.Open(directory_ + L"\\script_kvp", server);
                if (pages_) pages_->PageSession(server);
            }
            else if (i.tag == kTagHello) OnHello(i.payload);
            else if (i.tag == kTagCommand) Typed(std::string(i.payload.begin(), i.payload.end()));
            else if (i.tag == kTagChat) Said(std::string(i.payload.begin(), i.payload.end()));
            else if (i.tag == kTagLine) OnLine(std::string(i.payload.begin(), i.payload.end()));
            else if (i.tag == kTagKey) OnKeyChoice(std::string(i.payload.begin(), i.payload.end()));
            else if (const auto whole = parts_.Add(i.payload)) {
                Message m;
                if (generation_ != 0 && Decode(*whole, m)) Handle(m);
            }
        }
        if (flooded && generation_ != 0) {
            game_.Log(2, "scripts", "too many messages waited while the game was stopped: scripts are off until the next session");
            StopAll();
        }
    }

    void OnHello(const Bytes& payload) {
        Hello h;
        if (!DecodeHello(payload, h)) return;
        if (h.on && h.generation == generation_) return;
        const bool was = generation_ != 0;
        StopAll();
        parts_.Reset();
        if (!h.on) { if (was) game_.Log(0, "scripts", "the server turned them off"); return; }
        std::string why;
        const bool able = engine_.Ready() && h.version >= kWireVersion;
        if (!able) game_.Log(1, "scripts", "this server runs scripts and this client cannot: scarlett_script.dll is missing or from another version");
        SendHello(Hello{able, h.generation, 0, kWireVersion});
        if (!able) return;
        generation_ = h.generation;
        self_ = h.player;
    }

    /// The offer goes through lane 0 and the rest through lane 1, so one may arrive before the other. The server opens
    /// its side when it has the answer, and only then does this one speak.
    void OnBegin(uint32_t generation) {
        if (open_ || generation != generation_) return;
        open_ = true;
        Message begin;
        begin.number = generation_;
        Send(begin);
        active_.store(true, std::memory_order_release);
        game_.Log(0, "scripts", "on, as player " + std::to_string(self_));
    }

    void Handle(Message& m) {
        if (m.kind == MessageKind::Begin) { OnBegin(m.number); return; }
        if (!open_) return;
        switch (m.kind) {
            case MessageKind::ResourceStart: Want(m.name, m.data); break;
            case MessageKind::ResourceStop:
                waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(), [&](const Waiting& w) { return w.id == m.name; }), waiting_.end());
                if (Resource* r = Named(m.name)) Remove(*r, "stopped");
                if (pages_) pages_->EndLoading(m.name, false);
                break;
            case MessageKind::Event:
                if (m.name == kOrderEvent) { if (mp::IsList(m.data)) Obey(m.data); break; }
                if (mp::IsList(m.data)) Deliver(m.name, m.data, kNetSource, true); break;
            case MessageKind::BagSet: if (mp::IsOneValue(m.data)) BagStore(m.name, m.key, m.data, true); break;
            case MessageKind::BagDrop: bags_.erase(m.name); break;
            case MessageKind::Convar:
                convars_[Lower(m.name)] = m.text;
                if (Lower(m.name) == kHudConvar) ChooseHud();
                if (Lower(m.name) == kNativesConvar || Lower(m.name) == kNativesOffConvar) ChooseNatives();
                for (const uint32_t instance : std::set<uint32_t>(convarWatchers_)) if (Resource* r = Find(instance)) Whisper(*r, "#convar", OneText(m.name));
                break;
            case MessageKind::PlayerIn: {
                const bool known = players_.count(m.number) != 0;
                players_[m.number] = Player{m.key, m.name};
                if (lines_.tones.count(m.number) != 0) linesChanged_ = true;
                if (!known && m.number != self_) PlayerEvent("onPlayerJoining", m.number, m.name);
                break;
            }
            case MessageKind::PlayerOut: {
                const auto it = players_.find(m.number);
                if (it == players_.end()) break;
                PlayerEvent("onPlayerDropped", m.number, it->second.name);
                players_.erase(m.number);
                break;
            }
            default: break;
        }
    }

    void PlayerEvent(const char* name, uint32_t number, const std::string& who) {
        mp::Writer w;
        w.Array(3).Int(number).Text(who).Int(number);
        Emit(name, w.Data());
    }

    // ---------------------------------------------------------------- resources

    /// The ones that come together start together: their threads wait until the last one is there, since each one may call the others.
    bool Held(const Resource& r) const { return !waiting_.empty() && r.instance > heldFrom_ && now_ - heldSince_ < kHoldMs; }

    void Want(const std::string& id, const Bytes& digest) {
        if (waiting_.empty()) { heldFrom_ = lastInstance_; heldSince_ = now_; }
        waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(), [&](const Waiting& w) { return w.id == id; }), waiting_.end());
        if (Resource* r = Named(id)) Remove(*r, "stopped");
        if (resources_.size() + waiting_.size() >= kMaxResources) { Report(id, 1, "this client runs up to " + std::to_string(kMaxResources) + " resources"); return; }
        waiting_.push_back(Waiting{++lastTicket_, id, false, {}});
        store_.Want(lastTicket_, id, digest);
    }

    /// In the order in which the server announced them: one may need what another offers.
    void StartReady() {
        for (PackageStore::Ready& r : store_.Take())
            for (Waiting& w : waiting_) if (w.ticket == r.ticket) { w.ready = true; w.result = std::move(r); break; }
        // One in each turn: loading takes time and the game goes on.
        while (!waiting_.empty() && waiting_.front().ready) {
            const Waiting w = std::move(waiting_.front());
            waiting_.pop_front();
            heldSince_ = now_;
            if (w.result.error.empty()) { Start(w); return; }
            game_.Log(2, "script:" + w.id, "not started: " + w.result.error);
            Report(w.id, 1, w.result.error);
        }
        if (!waiting_.empty() && now_ - heldSince_ < kHoldMs) return;
        // This one goes with the first turn of the threads, when all of them are there. As in FiveM, onResourceStart does not wait.
        for (const std::string& id : std::exchange(begun_, {})) if (Named(id) != nullptr) Emit("onClientResourceStart", OneText(id));
    }

    void Start(const Waiting& w) {
        if (!Emit("onResourceStarting", OneText(w.id))) { Report(w.id, 1, "another resource did not let it start"); return; }
        auto r = std::make_unique<Resource>();
        r->world = this;
        r->id = w.id;
        r->instance = ++lastInstance_;
        r->package = w.result.package;
        if (const std::string* const d = r->package->Meta("scarlett_dialect")) r->dialect = *d == "gta6" ? Dialect::Gta6 : Dialect::FiveM;
        std::string why;
        // FiveM never cuts a script: it freezes the picture for a moment. The wardrobe of QBCore works for more than 100 ms at a time, and cut in the
        // middle it leaves somebody half dressed. A loop without an end is still cut.
        MachineLimits own = limits;
        if (r->dialect == Dialect::FiveM && own.sliceMs == 0) own.sliceMs = 500;
        r->vm = std::make_unique<Machine>(engine_, w.id, r->instance, own, &World::OnHost, r.get(), why);
        if (!r->vm->Alive()) { game_.Log(2, "script:" + w.id, why); Report(w.id, 1, why); return; }
        Resource& mine = *r;
        resources_.push_back(std::move(r));
        OpenPage(mine);  // before its scripts: what they say to it while they load waits for it
        OpenModels(mine);
        OpenPlaces(mine);
        std::string problem;
        size_t script = 0;
        for (const PackageFile& f : mine.package->files) if (f.script) LoadInto(mine, f.path[0] == '@' ? f.path : "@" + w.id + "/" + f.path, w.result.scripts[script++], problem);
        bool js = false;
        for (const PackageFile& f : mine.package->files) js = js || (f.script && IsJs(f.path));
        for (const std::string& name : mine.package->exports)
            if (IsIdentifier(name)) {
                std::string code = "exports('" + name + "', function(...) return " + name + "(...) end)";
                if (js) code = "if rawget(_G, '" + name + "') then " + code + " end";
                LoadInto(mine, "@exports", Bytes(code.begin(), code.end()), problem);
                if (!js) continue;
                code = "if (typeof " + name + " === 'function') exports('" + name + "', (...a) => " + name + "(...a))";
                LoadInto(mine, "@exports.js", Bytes(code.begin(), code.end()), problem);
            }
        Emit("onResourceStart", OneText(w.id));
        begun_.push_back(w.id);
        Say(mine, problem.empty() ? 0 : 1, problem.empty() ? "started" : "started with errors");
        Report(w.id, problem.empty() ? 0 : 2, problem);
    }

    void LoadInto(Resource& r, const std::string& name, const Bytes& code, std::string& problem) {
        if (r.dialect == Dialect::FiveM) LearnModels(r, std::string(code.begin(), code.end()));
        clothesSeen_ = clothesSeen_ || UsesClothes(code);
        // Editors on Windows add a mark that Lua does not know.
        const bool mark = code.size() >= 3 && code[0] == 0xEF && code[1] == 0xBB && code[2] == 0xBF;
        std::string why;
        if (!r.vm->Load(name, mark ? Bytes(code.begin() + 3, code.end()) : code, now_, why)) {
            Say(r, 2, why);
            if (problem.empty()) problem = why;
        }
        r.next = 0;
    }

    void Remove(Resource& r, const std::string& reason) {
        const std::string id = r.id;
        Emit("onResourceStop", OneText(id));
        Emit("onClientResourceStop", OneText(id));
        const uint32_t instance = r.instance;
        Say(r, 0, reason);
        ClosePage(r);
        ForgetKeys(instance);
        ForgetCompat(instance);
        ForgetPlaces(instance);
        ForgetSounds(instance);
        ForgetMotions(instance);
        ForgetPictures(instance);
        ForgetPlates(instance);
        ForgetModels(instance);
        photos_.Forget(instance);
        ForgetBoards(instance);
        const auto it = std::find_if(resources_.begin(), resources_.end(), [&](const auto& x) { return x.get() == &r; });
        const std::unique_ptr<Resource> gone = std::move(*it);
        resources_.erase(it);
        for (auto l = listeners_.begin(); l != listeners_.end();) { l->second.erase(instance); l = l->second.empty() ? listeners_.erase(l) : std::next(l); }
        bagWatchers_.erase(instance);
        for (auto c = commands_.begin(); c != commands_.end();) c = c->second.instance == instance ? commands_.erase(c) : std::next(c);
        std::vector<std::pair<int64_t, Call>> broken;
        for (auto c = calls_.begin(); c != calls_.end();) {
            if (c->second.caller != instance && c->second.target != instance) { ++c; continue; }
            broken.push_back(*c);
            c = calls_.erase(c);
        }
        for (const auto& c : broken) {
            Resource* caller = c.second.caller == instance ? nullptr : Find(c.second.caller);
            if (!caller) continue;
            mp::Writer w;
            w.Array(3).Int(c.first).Bool(false).Text("resource '" + id + "' stopped before answering");
            Enter(*caller, SCARLETT_ENTRY_RESOLVE, w.Data());
        }
    }

    /// Only by its own name.
    Resource* Named(const std::string& id) {
        for (const auto& r : resources_) if (_stricmp(r->id.c_str(), id.c_str()) == 0) return r.get();
        return nullptr;
    }
    /// Also by a name that it provides, as scripts look for the others.
    Resource* Find(const std::string& id) {
        if (Resource* r = Named(id)) return r;
        for (const auto& r : resources_) if (r->package->Provides(id)) return r.get();
        return nullptr;
    }
    Resource* Find(uint32_t instance) {
        for (const auto& r : resources_) if (r->instance == instance) return r.get();
        return nullptr;
    }

    // ---------------------------------------------------------------- time

    static uint64_t Micros() {
        LARGE_INTEGER c{}, f{};
        QueryPerformanceCounter(&c);
        QueryPerformanceFrequency(&f);
        return uint64_t(c.QuadPart / f.QuadPart * 1000000 + c.QuadPart % f.QuadPart * 1000000 / f.QuadPart);
    }

    /// One turn for everybody. What a turn starts runs in it too while there is time. Each frame begins with another one.
    void Frame() {
        const uint64_t start = Micros();
        const size_t count = resources_.size();
        std::vector<uint64_t> used(count);
        if (count != 0) first_ = (first_ + 1) % count;
        for (bool more = count != 0; more;) {
            more = false;
            for (size_t k = 0; k < count; ++k) {
                const size_t i = (first_ + k) % count;
                Resource& r = *resources_[i];
                if (r.next > now_ || used[i] >= kResourceUs || Held(r)) continue;
                const uint64_t from = Micros();
                if (from - start >= kFrameUs) return;
                r.next = r.vm->Tick(now_, uint32_t((std::min)(kResourceUs - used[i], kFrameUs - (from - start))));
                used[i] += Micros() - from + 1;
                more = more || r.next <= now_;
            }
        }
    }

    void CheckCuts() {
        std::vector<Resource*> slow;
        for (const auto& r : resources_) {
            const uint32_t cuts = r->vm->Stats().cuts;
            for (; r->cutsSeen != cuts; ++r->cutsSeen) r->cuts.push_back(now_);
            while (!r->cuts.empty() && now_ - r->cuts.front() > kCutsWindowMs) r->cuts.pop_front();
            if (r->cuts.size() >= kCutsAllowed) slow.push_back(r.get());
        }
        for (Resource* r : slow) {
            const std::string id = r->id;
            Remove(*r, "stopped: it blocked the game " + std::to_string(kCutsAllowed) + " times in a minute");
            Report(id, 3, "stopped: it blocked the game");
        }
    }

    // ---------------------------------------------------------------- calls of the machines

    static int32_t OnHost(void* user, uint32_t fn, const uint8_t* args, uint32_t len, ScarlettReplyFn reply, void* ctx) {
        Resource& r = *static_cast<Resource*>(user);
        mp::Writer out;
        int32_t rc = 0;
        try {
            mp::Reader a(args, len);
            a.Array();
            r.world->Host(r, ScarlettHostCall(fn), a, out);
        } catch (const std::exception& e) {  // it becomes an error of the script; nothing may cross to the engine
            out = mp::Writer();
            out.Array(1).Text(e.what());
            rc = 1;
        }
        reply(ctx, out.Data().data(), uint32_t(out.Data().size()));
        return rc;
    }

    void Host(Resource& r, ScarlettHostCall fn, mp::Reader& a, mp::Writer& out) {
        switch (fn) {
            case SCARLETT_HOST_LOG: { const int level = int(a.Int()); Say(r, level, a.Text()); out.Array(0); break; }
            case SCARLETT_HOST_EMIT: {
                const std::string name = a.Text(), args = a.Text();
                const Invoking as(*this, r.id);
                out.Array(1).Bool(Emit(name, Bytes(args.begin(), args.end())));
                break;
            }
            case SCARLETT_HOST_EMIT_NET: {
                Message m;
                m.kind = MessageKind::ClientEvent;
                m.name = a.Text();
                a.Skip();
                const std::string args = a.Text();
                if (args.size() > kMaxClientEvent) throw mp::Error("an event for the server may carry up to " + std::to_string(kMaxClientEvent >> 10) + " KB, and this one has " + std::to_string(args.size() >> 10));
                m.data.assign(args.begin(), args.end());
                Send(m);
                out.Array(0);
                break;
            }
            case SCARLETT_HOST_LISTEN: {
                const std::string name = a.Text();
                if (a.Truth()) listeners_[name].insert(r.instance);
                else if (const auto it = listeners_.find(name); it != listeners_.end()) { it->second.erase(r.instance); if (it->second.empty()) listeners_.erase(it); }
                out.Array(0);
                break;
            }
            case SCARLETT_HOST_CALL_EXPORT: { Resource* to = Find(a.Text()); Forward(r, to, SCARLETT_ENTRY_EXPORT, a, out); break; }
            case SCARLETT_HOST_CALL_REF: { Resource* to = Find(uint32_t(a.Int())); Forward(r, to, SCARLETT_ENTRY_REF, a, out); break; }
            case SCARLETT_HOST_RESOLVE: {
                const int64_t ticket = a.Int();
                const auto it = calls_.find(ticket);
                if (it != calls_.end() && it->second.target == r.instance) {  // only the machine that was called may answer
                    Resource* caller = Find(it->second.caller);
                    calls_.erase(it);
                    mp::Writer w;
                    w.Array(3).Int(ticket).Bool(a.Truth()).Raw(a.Raw());
                    if (caller) Enter(*caller, SCARLETT_ENTRY_RESOLVE, w.Data());
                }
                out.Array(0);
                break;
            }
            case SCARLETT_HOST_HOLD: {
                Resource* owner = Find(uint32_t(a.Int()));
                const uint32_t function = uint32_t(a.Int());
                const int32_t delta = int32_t(a.Int());
                if (owner) owner->vm->Hold(function, delta);
                out.Array(0);
                break;
            }
            case SCARLETT_HOST_FIND: {
                const std::string name = a.Text();
                int64_t id = -1;
                const auto look = [&](const std::map<std::string, int64_t>& in, const std::string& what) { if (id < 0) if (const auto it = in.find(what); it != in.end()) id = it->second; };
                if (r.dialect == Dialect::FiveM) look(fivemIds_, name);
                look(functionIds_, name);
                // FiveM calls N_0x... to one that nobody has given a name yet.
                if (id < 0 && name.compare(0, 4, "N_0x") == 0)
                    if (const auto native = nativeByHash_.find(std::strtoull(name.c_str() + 4, nullptr, 16)); native != nativeByHash_.end()) look(functionIds_, kNatives[native->second].name);
                if (r.dialect == Dialect::FiveM) look(idleIds_, name);
                out.Array(1);
                if (id < 0) out.Nil(); else out.Int(id);
                break;
            }
            case SCARLETT_HOST_INVOKE: {
                const uint64_t number = uint64_t(a.Int());
                if (number >= functions_.size()) throw mp::Error("unknown function");
                functions_[Allowed(size_t(number))](r, a, out);
                break;
            }
            case SCARLETT_HOST_BAG_GET: { const std::string bag = a.Text(), key = a.Text(); out.Array(1).Raw(BagGet(bag, key)); break; }
            case SCARLETT_HOST_BAG_SET: {
                const std::string bag = a.Text(), key = a.Text();
                const Bytes value = a.Raw();
                BagWrite(r, bag, key, value, a.Truth());
                out.Array(0);
                break;
            }
            case SCARLETT_HOST_BAG_WATCH: if (a.Truth()) bagWatchers_.insert(r.instance); else bagWatchers_.erase(r.instance); out.Array(0); break;
            case SCARLETT_HOST_COMMAND: {
                const std::string name = a.Text();
                if (name.empty() || name.size() > 64 || std::any_of(name.begin(), name.end(), [](char c) { return uint8_t(c) <= 32; })) throw mp::Error("a command is one word of up to 64 letters");
                if (a.Truth()) Say(r, 1, "command '" + name + "': only the server can restrict a command, and here it is not registered");
                else {
                    commands_[Lower(name)] = Command{name, r.instance};
                    if (!name.empty() && name[0] != '+' && name[0] != '-') AddHint("/" + name, "", {});
                }
                out.Array(0);
                break;
            }
            default: throw mp::Error("unknown call");
        }
    }

    /// Remembers who is calling, for GetInvokingResource.
    struct Invoking {
        World& w;
        Invoking(World& world, const std::string& id) : w(world) { w.invoking_.push_back(id); }
        ~Invoking() { w.invoking_.pop_back(); }
        Invoking(const Invoking&) = delete;
        Invoking& operator=(const Invoking&) = delete;
    };

    /// Runs the handlers of a local event now. False when one of them cancelled it.
    bool Emit(const std::string& name, const Bytes& args) { return Deliver(name, args, -1, false); }

    /// With net, only the resources that opened the event with RegisterNetEvent get it.
    bool Deliver(const std::string& name, const Bytes& args, int source, bool net) {
        if (name.compare(0, 5, "chat:") == 0) ChatOrder(name, args);
        const auto it = listeners_.find(name);
        if (it == listeners_.end()) return true;
        mp::Writer w;
        w.Array(4).Text(name);
        if (source < 0) w.Text(std::string_view()); else w.Int(source);
        w.Bool(net).Text(args);
        const std::set<uint32_t> who = it->second;  // a handler may add or remove others
        cancelled_.push_back(false);
        for (uint32_t instance : who) if (Resource* r = Find(instance)) Enter(*r, SCARLETT_ENTRY_EVENT, w.Data());
        lastCancelled_ = cancelled_.back();
        cancelled_.pop_back();
        return !lastCancelled_;
    }

    /// Something that only one machine has to know.
    void Whisper(Resource& r, const char* what, const Bytes& args) {
        mp::Writer w;
        w.Array(4).Text(what).Text(std::string_view()).Bool(false).Text(args);
        Enter(r, SCARLETT_ENTRY_EVENT, w.Data());
    }

    /// In FiveM a resource called chat does this. Here the plugin has its own chat: { args = { author, text } }, or a text.
    void ShowChat(const Bytes& args) {
        if (chatOf_ != 0) return;  // its resource hears the same event
        if (now_ / 1000 != chatSecond_) { chatSecond_ = now_ / 1000; chatLines_ = 0; }
        if (++chatLines_ > kChatPerSecond) return;
        std::string line;
        try {
            mp::Reader a(args);
            if (a.Array() == 0) return;
            if (a.NextIsText()) line = a.Text();
            else
                for (size_t n = a.Map(); n > 0; --n) {
                    if (a.Text() != "args") { a.Skip(); continue; }
                    for (size_t k = a.Array(); k > 0; --k) {
                        if (!a.NextIsText()) { a.Skip(); continue; }
                        if (!line.empty()) line += ": ";
                        line += a.Text();
                    }
                }
        } catch (const mp::Error&) { return; }
        std::string clean;
        for (size_t i = 0; i < line.size() && clean.size() < kChatBytes; ++i) {
            if (line[i] == '^' && i + 1 < line.size() && line[i + 1] >= '0' && line[i + 1] <= '9') { ++i; continue; }  // colour codes of FiveM
            clean += uint8_t(line[i]) < 32 ? ' ' : line[i];
        }
        if (clean.size() >= kChatBytes) {  // the last letter may have been cut in two
            while (clean.size() > 1 && (uint8_t(clean.back()) & 0xC0) == 0x80) clean.pop_back();
            clean.pop_back();
        }
        if (!clean.empty()) game_.Chat(clean);
    }

    bool Enter(Resource& r, ScarlettResourceEntry entry, const Bytes& args) {
        Bytes out;
        std::string why;
        const bool ok = r.vm->Enter(entry, args, now_, out, why);
        r.next = 0;  // it may have left threads ready
        if (!ok) Say(r, 2, why);
        return ok;
    }

    void Forward(Resource& from, Resource* to, ScarlettResourceEntry entry, mp::Reader& a, mp::Writer& out) {
        if (!to) { out.Array(1).Int(SCARLETT_CALL_MISSING); return; }
        const int64_t ticket = ++lastCall_;
        mp::Writer w;
        w.Array(3).Raw(a.Raw()).Raw(a.Raw()).Int(ticket);
        calls_[ticket] = Call{from.instance, to->instance};
        Bytes result;
        std::string why;
        bool ok = false;
        {
            const Invoking as(*this, from.id);
            ok = to->vm->Enter(entry, w.Data(), now_, result, why);
        }
        to->next = 0;
        if (!ok) { calls_.erase(ticket); out.Array(2).Int(SCARLETT_CALL_FAILED).Text(why); return; }
        mp::Reader r(result);
        r.Array();
        if (r.Int() == SCARLETT_CALL_WAITING) { out.Array(2).Int(SCARLETT_CALL_WAITING).Int(ticket); return; }
        calls_.erase(ticket);
        out.Raw(result);
    }

    // ---------------------------------------------------------------- state bags

    Bytes BagGet(const std::string& bag, const std::string& key) const {
        const auto b = bags_.find(bag);
        if (b == bags_.end()) return Bytes{mp::kNil};
        const auto v = b->second.find(key);
        return v == b->second.end() ? Bytes{mp::kNil} : v->second;
    }

    static bool NumberAfter(const std::string& bag, const char* prefix, uint32_t& out) {
        const size_t n = std::strlen(prefix);
        if (bag.compare(0, n, prefix) != 0 || bag.size() == n || bag.size() > n + 10 || bag.find_first_not_of("0123456789", n) != std::string::npos) return false;
        const uint64_t v = std::stoull(bag.substr(n));
        out = uint32_t(v);
        return v <= UINT32_MAX;
    }

    /// A script of this client. It writes the state of its player and of what this computer simulates; the server decides the rest.
    void BagWrite(Resource& r, const std::string& bag, const std::string& key, const Bytes& value, bool replicated) {
        if (bag.empty() || bag.size() > 128 || key.empty() || key.size() > 128) throw mp::Error("the name of a state is too long, or empty");
        uint32_t number = 0;
        if (bag == kGlobalBag) throw mp::Error("GlobalState can only be written by the server");
        if (bag.compare(0, std::strlen(kPrivateBag), kPrivateBag) == 0) throw mp::Error("what is private of a player can only be written by the server");
        if (NumberAfter(bag, kPlayerBag, number) && number != self_) throw mp::Error("the state of another player can only be written by that player and by the server");
        if (replicated && bag.compare(0, std::strlen(kLocalBag), kLocalBag) == 0) replicated = false;
        if (replicated && NumberAfter(bag, kEntityBag, number) && !game_.Simulates(number)) {
            Say(r, 1, "state '" + key + "' of an entity that another player moves: it stays in this computer");
            replicated = false;
        }
        if (value.size() > (replicated ? kMaxClientValue : kMaxEventBytes)) throw mp::Error("the state is too big: a client shares up to " + std::to_string(kMaxClientValue >> 10) + " KB in each one");
        if (!BagStore(bag, key, value, replicated) || !replicated) return;
        Message m;
        m.kind = MessageKind::ClientBagSet;
        m.name = bag;
        m.key = key;
        m.data = value;
        Send(m);
    }

    /// Tells the handlers first and keeps it afterwards, so that they can still read what there was. False when nothing changes.
    bool BagStore(const std::string& bag, const std::string& key, const Bytes& value, bool replicated) {
        if (BagGet(bag, key) == value) return false;
        mp::Writer w;
        w.Array(4).Text(bag).Text(key).Raw(value).Bool(replicated);
        const std::set<uint32_t> who = bagWatchers_;
        for (uint32_t instance : who) if (Resource* r = Find(instance)) Enter(*r, SCARLETT_ENTRY_BAG, w.Data());
        auto& values = bags_[bag];
        if (value.size() == 1 && value[0] == mp::kNil) values.erase(key); else values[key] = value;
        if (values.empty()) bags_.erase(bag);
        return true;
    }

    // ---------------------------------------------------------------- commands

    static std::vector<std::string> Words(const std::string& line) {
        std::vector<std::string> out;
        std::string word;
        bool open = false;
        char quote = 0;
        for (char c : line) {
            if (quote != 0) { if (c == quote) quote = 0; else word += c; }
            else if (c == '"' || c == '\'') { quote = c; open = true; }
            else if (uint8_t(c) <= 32) { if (open) out.push_back(std::exchange(word, {})); open = false; }
            else { word += c; open = true; }
        }
        if (open) out.push_back(word);
        return out;
    }

    /// False when no resource of this client has it.
    bool RunCommand(const std::string& line) {
        const std::vector<std::string> words = Words(line);
        const auto it = words.empty() ? commands_.end() : commands_.find(Lower(words[0]));
        Resource* r = it == commands_.end() ? nullptr : Find(it->second.instance);
        if (!r) return false;
        mp::Writer w;
        w.Array(4).Text(it->second.name).Int(self_).Array(words.size() - 1);
        for (size_t i = 1; i < words.size(); ++i) w.Text(words[i]);
        w.Text(line);
        Enter(*r, SCARLETT_ENTRY_COMMAND, w.Data());
        return true;
    }
    /// From the chat, or from ExecuteCommand: what is not from here is from the server.
    void Typed(const std::string& line) {
        if (!open_ || RunCommand(line) || KeyOrders(line) || PlaceOrders(line) || SoundOrders(line) || PhotoOrders(line) || BoardOrders(line) || ModelOrders(line)) return;
        if (Lower(line) == "disconnect") { game_.Leave(); return; }
        Message m;
        m.kind = MessageKind::ClientCommand;
        m.text = line;
        Send(m);
    }

    // ---------------------------------------------------------------- entities

    int64_t HandleOf(abi::NativeHandle h) {
        if (!h.IsValid()) return 0;
        const Key key{h.lo, h.hi};
        const auto it = numbers_.find(key);
        if (it != numbers_.end()) return it->second;
        if (handles_.size() >= kMaxHandles) { numbers_.erase(Key{handles_.begin()->second.lo, handles_.begin()->second.hi}); handles_.erase(handles_.begin()); }
        const int64_t number = ++lastHandle_;
        numbers_[key] = number;
        handles_[number] = h;
        return number;
    }
    abi::NativeHandle EntityAt(int64_t number) const {
        const auto it = handles_.find(number);
        return it == handles_.end() ? abi::NativeHandle{} : it->second;
    }

    // ---------------------------------------------------------------- pages and keys: ScriptWorldNui.h

    bool PagesAllowed() const;
    void OpenPage(Resource& r);
    void ClosePage(Resource& r);
    void StepPages();
    void TellLoading();
    void ApplyFocus();
    void OnPageCall(const nui::PageCall& c);
    KeyState& Watched(int code);
    void StepKeys();
    void ForgetKeys(uint32_t instance);
    bool KeyOrders(const std::string& line);
    bool Bind(const std::string& id, Mapping& m, const std::string& key);
    void OnKeyChoice(const std::string& both);
    void TellKeys();

    // ---------------------------------------------------------------- small things

    static Bytes OneText(const std::string& s) { mp::Writer w; w.Array(1).Text(s); return w.Take(); }
    static std::string Lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32); return s; }
    /// The same endings as in resource_vm.cpp.
    static bool IsJs(const std::string& path) {
        const size_t dot = path.rfind('.');
        const std::string end = Lower(dot == std::string::npos ? "" : path.substr(dot));
        return end == ".js" || end == ".mjs" || end == ".cjs";
    }
    static bool IsIdentifier(const std::string& s) {
        return !s.empty() && !(s[0] >= '0' && s[0] <= '9')
            && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; });
    }

    /// A script that writes in every frame must not fill the disk.
    void Say(Resource& r, int level, const std::string& text) {
        if (r.logSecond != now_ / 1000) { r.logSecond = now_ / 1000; r.logLines = 0; }
        if (++r.logLines > kLogLines + 1) return;
        game_.Log(level, "script:" + r.id, r.logLines > kLogLines ? "too many lines in one second; the rest are not written" : text.substr(0, 4096));
    }

    void Define(const std::string& name, Function f) { functionIds_[name] = int64_t(functions_.size()); functions_.push_back(std::move(f)); }
    void DefineFiveM(const std::string& name, Function f) {
        fivemIds_[name] = int64_t(functions_.size());
        functions_.push_back([f = std::move(f)](Resource& r, mp::Reader& a, mp::Writer& out) {
            struct Zero { const bool before = std::exchange(detail::Given::nilIsZero, true); ~Zero() { detail::Given::nilIsZero = before; } } zero;
            f(r, a, out);
        });
    }
    void DefineAll();
    void DefinePlayers();
    void DefineResources();
    void DefineStorage();
    void DefineEntities();
    void DefineNatives();
    void ChooseNatives();
    size_t Allowed(size_t number) const;
    void CallNative(size_t i, Resource& r, mp::Reader& a, mp::Writer& out);
    void DefinePages();
    void DefineHud();
    void DefineChat();
    void OnLine(const std::string& both);
    void SayInChat(const std::string& author, const std::string& text);
    void Missed(const std::string& author, const std::string& text);
    std::string NoChatFor(const Resource& r) const;
    void HandChat(uint32_t instance);
    void StepChat();
    void StepLooks();
    void ChooseHud();
    void ClearHud();
    void Said(const std::string& line);
    void ChatOrder(const std::string& name, const Bytes& args);
    void AddHint(const std::string& name, const std::string& help, std::vector<std::string> words, Bytes whole = {});
    std::string HintText(mp::Reader& a);
    void ReadHint(mp::Reader& a);
    std::vector<std::string> ReadHintWords(mp::Reader& a);
    bool PlayerAt(mp::Reader& a, uint32_t& number);

    // ---------------------------------------------------------------- the rest of FiveM and VI-MP: ScriptWorldCompat.h, ScriptWorldVoice.h

    static uint64_t ModelAt(mp::Reader& a);
    // ScriptWorldModels.h
    void LearnModels(Resource& r, const std::string& code);
    void LearnModel(const std::string& name);
    bool ModelIsHere(uint64_t key);
    Model ModelMeant(const detail::Given& g);
    void TellModel(Resource& r, const detail::Given& g, const char* what);
    int64_t ModelFor(const Resource& r, uint64_t key) const;
    void DefineCompat();
    void DefineFiveMGame();
    void DefineControls();
    void DefineBones();
    void DefineTexts();
    void DefineFades();
    void DefineShapes();
    Pressed ControlNow(const Control& c);
    std::string KeyOfControl(uint32_t hash) const;
    const std::string* LabelOf(const std::string& name) const;
    std::string Compose(const Writing& w) const;
    std::vector<Line> LinesOf(const std::string& text, uint32_t colour, float size, float most) const;
    float WriteLines(const std::vector<Line>& lines, float x, float down, const Pen& pen, float px);
    void ShowNotices();
    double FadeNow() const;
    void FadeTo(double to, int64_t ms, uint32_t owner);
    void ShowFade();
    void DefineWeather();
    void PutWeather(Resource& r, const char* name, double seconds);
    void StepWeather();
    void ForgetWeather(uint32_t instance);
    void LeaveClock(uint32_t instance);
    void DefineMap();
    Mark* MarkOf(int64_t id);
    void DressMark(Resource& r, int64_t id, Mark& m);
    int64_t KeepMark(Resource& r, int64_t id, Mark m);
    mp::Vec WhereMark(Resource& r, int64_t id, const Mark& m);
    void GoTo(Resource& r, const mp::Vec& at);
    void RouteTo(Resource& r, int64_t id, bool on);
    void StepMap();
    void DefinePoints();
    bool AsObject(Resource& r, int64_t kind, const mp::Vec& at, const mp::Vec& size, uint32_t colour, float alpha);
    void ForgetMarks(uint32_t instance);
    void DefineList();
    void StepList();
    void EndList(bool tell);
    void DefineCars();
    void DefineClips();
    void StepCars();
    void OpenCars();
    void DefinePolice();
    void StepPolice();
    void DefineShops();
    void StepShops();
    struct Garb { int drawable = 0, texture = 0, palette = 0; };
    struct Settled { Garb said; std::vector<uint64_t> keys; };  // what was asked for there, and what was worn in that place then
    static constexpr int kClothesTries = 4;
    void DefineClothes();
    std::string ClothesOff() const;
    bool HasClothes(bool now);
    bool OwnClothes(Resource& r, int64_t who, const std::string& name);
    uint8_t BodyNow();
    void LookAtClothes();
    std::vector<uint32_t> KindsOfClothes(const std::vector<uint64_t>& keys);
    static bool UsesClothes(const Bytes& code);
    std::vector<uint64_t> WornAt(size_t place);
    Garb GarbAt(size_t place);
    void AskClothes(size_t place, Garb g);
    void StepClothes();
    void CheckChosen();
    void ForgetClothes(uint32_t instance);
    /// A door of a resource of FiveM. A state below zero is none yet.
    struct FoundDoor { uint32_t owner = 0; mp::Vec at{}; int state = -1; bool Locked() const { return state == 1 || state == 2 || state == 4 || state == 6; } };
    void DefineDoors();
    void StepDoors();
    int64_t Dimension();
    void StepPopulation();
    std::vector<streets::Area> AreasHere(int64_t dimension);

    // ---------------------------------------------------------------- what the resources place: ScriptWorldPlaced.h

    struct Thing {
        Bytes said;
        bool person = false, solid = true;
        uint64_t model = 0;
        mp::Vec at, turn, from;  // from: where the one that carries it is
        double away = 0;
        std::string does, clip, bone;
        abi::NativeHandle by{};
        bool SamePerson(const Thing& o) const {
            return person && o.person && model == o.model && at.x == o.at.x && at.y == o.at.y && at.z == o.at.z && turn.z == o.turn.z;
        }
    };
    struct Shown { Thing is; abi::NativeHandle entity{}, on{}; uint64_t ticket = 0, again = 0, actUntil = 0; };
    struct Lit { mp::Vec at; int reach = 0; bool gas = false; uint64_t check = 0; };
    bool Yes(const char* name, const Bytes& args);
    bool WhereIs(abi::NativeHandle h, mp::Vec& at);
    bool Apart(abi::NativeHandle a, abi::NativeHandle b);
    bool AnyPlaced() const;
    std::map<int64_t, Thing> ThingsNear(const mp::Vec& me);
    void TakeThing(const Shown& s);
    void HangThing(Shown& s);
    void SettleThing(Shown& s);
    void ActThing(Shown& s);
    void StepPlaced();
    void StepFires(bool here, const mp::Vec& me);
    void ClearPlaced();
    void DefinePlaced();
    void NoteHeld(const Native& n, Resource& r, mp::Reader args, const Cells& cells, const uint64_t ret[4]);
    void TellHeld();
    void Hang(abi::NativeHandle body, abi::NativeHandle by, const std::string& bone, const mp::Vec& at, const mp::Vec& turn);

    // ---------------------------------------------------------------- what is done to the bodies: ScriptWorldBodies.h

    struct Tie { abi::NativeHandle body{}, by{}; Bytes said; uint64_t check = 0; };
    struct Arms { abi::NativeHandle body{}; std::map<uint32_t, int> tries, extra; std::set<uint32_t> given; };
    bool ReadTie(const Bytes& said, abi::NativeHandle& by, std::string& bone, mp::Vec& at, mp::Vec& turn);
    void Untie(Tie& t);
    void StepTies();
    bool MakeFall(int64_t who, int64_t least, int64_t most);
    bool WaitsLimp(const Cells& cells);
    void StepLimp();
    void StepArms();
    void TakeArms();
    void ClearBodies();
    void DefineBodies();

    // ---------------------------------------------------------------- what the characters of the server do: ScriptWorldTasks.h

    struct TaskStep { PedDoes does = PedDoes::None; int64_t who = 0; uint32_t car = 0; mp::Vec at; double speed = 0, reach = 0; int64_t number = 0, ms = 0; std::string name, clip; };
    struct Tasking {
        enum End { Not, Well, Badly };
        Bytes said;
        int64_t series = 0, marks = 0, done = 0;  // how many steps it has finished
        std::vector<TaskStep> steps;
        abi::NativeHandle body{}, foe{};
        std::string order, why;  // the last one that it was given, and why it cannot
        mp::Vec to, was;
        uint64_t givenAt = 0, movedAt = 0, toldAt = 0, foeAt = 0, startAt = 0, haltAt = 0, heldAt = 0;
        bool aside = false;  // it is on its way to the edge of the street
        int tries = 0;
        int64_t seat = -2;
        End ended = Not;
        void Begin(int64_t finished, uint64_t now) { done = finished; order.clear(); why.clear(); givenAt = toldAt = foeAt = startAt = haltAt = heldAt = 0; aside = false; movedAt = now; tries = 0; seat = -2; foe = {}; ended = Not; }
    };
    /// Somebody of the street that a resource has: what was kept for them, and the car where they were last.
    struct Street { abi::NativeHandle body{}, car{}, ride{}; };
    struct Gun { abi::NativeHandle body{}; Bytes said; uint64_t again = 0; int tries = 0; };
    int64_t Which(const char* name, const Bytes& args);
    double Much(const char* name, const Bytes& args);
    abi::NativeHandle BodyOf(int64_t who);
    static bool ReadTasks(const Bytes& said, Tasking& t);
    bool Keep(Tasking& t, const std::string& order, int64_t is, const mp::Vec& to, double drift, uint64_t stillMs, const std::function<void(int64_t)>& give);
    void TellTask(uint32_t id, Tasking& t);
    static void FailTask(Tasking& t, const char* why);
    bool StepOut(Tasking& t, abi::NativeHandle ride);
    bool GetIn(Tasking& t, abi::NativeHandle ride, abi::NativeHandle car, int64_t seat, double pace, bool mine);
    abi::NativeHandle FoeOf(uint32_t id, Tasking& t, abi::NativeHandle guarded, const mp::Vec& me);
    void GoBehind(Tasking& t, const TaskStep& s, abi::NativeHandle who, abi::NativeHandle ride, const mp::Vec& me, const mp::Vec& at);
    void DoTask(uint32_t id, Tasking& t);
    bool EdgeAhead(abi::NativeHandle car, const mp::Vec& at, double speed, mp::Vec& out);  // ScriptWorldTraffic.h
    void HoldCar(Tasking& t, abi::NativeHandle car);
    void PullOver(Tasking& t, abi::NativeHandle car);
    void KeepStreet(uint32_t id, const Tasking& t);
    void DropStreet(uint32_t id, const Tasking& t);
    void KeepArmed(uint32_t id, const Bytes& said);
    void DropTask(uint32_t id, Tasking& t);
    void StepTasks();
    void ClearTasks();
    void DefineTasks();

    // ScriptWorldSeats.h: the seats that the map has.
    struct Seat { int64_t point = 0; uint32_t scene = 0; mp::Vec at; double heading = 0; };
    struct Sits {
        enum Is { No, Asked, Going, There } is = No;
        uint32_t owner = 0;  // the resource
        int64_t number = 0;
        Seat seat;
        abi::NativeHandle body{};
        mp::Vec was;
        uint64_t since = 0, movedAt = 0, lostAt = 0;
        bool again = false;
    };
    bool SeatTaken(const mp::Vec& at);
    bool SeatAt(uint32_t scene, const mp::Vec& from, double metres, bool free, Seat& out);
    bool KnowsSeat(uint32_t scene, const Seat& found);
    bool FindSeat(const mp::Vec& from, double metres, const std::vector<uint32_t>& scenes, Seat& best);
    void SayToServer(const char* name, Bytes data);
    void EndSeat(const char* what, const std::string& why, bool stand, bool quick);
    void StepSeat();
    void ForgetSeat(uint32_t instance);
    void DefineSeats();
    void ForgetDoors(uint32_t instance);
    bool ShutForMe(const Bytes& state) const;
    Bytes Ask(Resource& r, const char* name, const Bytes& args);
    bool OnView(Resource& r, const mp::Vec& at, float& x, float& y);
    bool IsNear(Resource& r, const mp::Vec& at, double metres);
    void FillAround(Resource& r, const std::vector<mp::Vec>& points, uint32_t colour, float alpha);
    void AddShape(Shape&& s);
    void DefineIdle();

    // ---------------------------------------------------------------- colours and parts of the vehicles: ScriptWorldWorkshop.h

    /// What a model lets change: its slots, and the parts that fit in each one.
    struct Kit { uint32_t number = 0; std::vector<uint32_t> places; std::map<uint32_t, std::vector<uint32_t>> parts; };
    /// What the resources did to one vehicle.
    struct Tuned {
        struct Want { uint32_t part = 0; uint64_t at = 0; int times = 0; };
        std::map<uint32_t, uint32_t> factory;  // by slot: what it had before the first change
        std::map<uint32_t, Want> want;         // what was asked for and is not seen yet
        std::map<int, int> parts;              // by kind of part of GTA V: asked for in this frame
        bool paint[2]{}, neon = false;         // the same, for the colours
        int64_t own[2]{-1, -1}, neonColour = -1;
        int number[2]{-1, -1}, tubes = -1, wheels = -1;
        double power = 0, torque = 0, powered = 0;
        uint64_t askedAt = 0, torqueAt = 0, poweredAt = 0;
    };
    uint32_t AskCar(const char* name, abi::NativeHandle car, int64_t with = -1);
    const Kit* KitOf(abi::NativeHandle car);
    static uint32_t PlaceFor(const Kit& kit, int kind);
    static const std::vector<uint32_t>& PartsIn(const Kit& kit, uint32_t place);
    int64_t ColourOf(uint32_t part);
    uint32_t PaintLike(const Kit& kit, uint32_t place, uint32_t colour);
    uint32_t PartNow(const Tuned* t, abi::NativeHandle car, uint32_t place);
    Tuned* TunedOf(abi::NativeHandle car, bool make);
    void WantPart(Tuned& t, abi::NativeHandle car, uint32_t place, int64_t part);
    void Resolve(Tuned& t, abi::NativeHandle car);
    void StepParts(Tuned& t, abi::NativeHandle car);
    void StepPower(Tuned& t, abi::NativeHandle car);
    void StepWorkshop();
    std::string KindOfCar(abi::NativeHandle car);
    int PaintNumber(const Tuned* t, abi::NativeHandle car, int side, bool* exact = nullptr);
    int PartNumber(const Tuned* t, abi::NativeHandle car, int kind);
    void DefineWorkshop();

    // ---------------------------------------------------------------- what is taken away or brought: ScriptWorldThings.h

    struct Fire { uint32_t instance = 0; int64_t number = 0; mp::Vec at; };
    // ScriptWorldSight.h
    struct Effect { std::set<uint32_t> who; uint64_t at = 0; };
    struct Filter { uint32_t instance = 0, hash = 0; float strength = 0, seconds = 0; uint64_t until = 0; };
    uint32_t PanelsOut() const;
    void HidePanelsNow(uint32_t panels);
    bool PlayEffect(uint32_t instance, uint32_t effect);
    void EndEffects(uint32_t instance);
    void PutFilter(const Filter& f);
    void EndFilter(uint32_t instance);
    void StepSight();
    void ForgetSight(uint32_t instance);
    void DefineSight();
    bool TurnedOff(const char* name) const { return !off_.empty() && off_.count(Lower(name)) != 0; }
    void DefinePlace(const char* name, Function f);
    void PutOut(const Fire& f);
    void ForgetFires(uint32_t instance);
    void DefineThings();

    // ScriptWorldPlaces.h: the maps of objects.
    struct PlaceHands;
    void DefinePlaces();
    bool PutPlaces(Resource& r, const std::string& name, std::string_view text, std::string& why);
    void OpenPlaces(Resource& r);
    void StepPlaces();
    void ForgetPlaces(uint32_t instance);
    void ClearPlaces();
    bool PlaceOrders(const std::string& line);
    void DefineCity();                   // ScriptWorldCity.h
    void DefineStreets();                // ScriptWorldStreets.h
    bool StreetAt(const mp::Vec& at, double number, streets::Point& out);
    void ForgetAreas(uint32_t instance);
    bool PieceOrders(const std::string& line);
    // ScriptWorldSound.h: one that a script asked for, until it is over.
    struct Noise { uint32_t instance = 0; std::string name; sound::How how; double from = 0; int64_t entity = 0; uint64_t askedAt = 0; bool loading = true; };
    void DefineSounds();
    void ReadHow(mp::Reader& a, Noise& n, double& from, int& fadeMs);
    const PackageFile* SoundNamed(Resource& r, std::string name);
    bool SoundsOn() const;
    void StepSounds();
    bool PlaceNoise(Noise& n);
    void ForgetSounds(uint32_t instance);
    // ScriptWorldMotions.h
    struct Move { uint32_t instance = 0; std::string name, sha; uint64_t bytes = 0; motion::How how; uint64_t askedAt = 0, check = 0; bool loading = true; };
    void DefineMotions();
    motion::Places BonesFor(int64_t who);
    void MotionFails(Move& m, const std::string& why);
    void StepMotions();
    void ForgetMotions(uint32_t instance);
    void ClearMotions();
    // ScriptWorldPictures.h
    static bool IsDrawing(const std::string& name);
    uint64_t DrawingOf(Resource& r, const std::string& file, picture::Use use);
    uint64_t DrawingName(uint64_t id);
    void DrawMark(Mark& m);
    void StepPictures();
    void ForgetPictures(uint32_t instance);
    // ScriptWorldPlates.h: the ones that a resource wants, and the marks of the ones that are on the map.
    struct PlateSet { std::string label; plates::Board board; std::map<uint32_t, int64_t> on; };
    void DefinePlates();
    bool PlatesFail(const std::string& why);
    void TakePlate(int64_t mark);
    void StepPlates();
    void ForgetPlates(uint32_t instance);
    // ScriptWorldOwnModels.h: one whose file was not read yet.
    struct ModelComing { uint32_t instance = 0; std::string path, name; uint64_t key = 0; };
    void OpenModels(Resource& r);
    std::string ReadModel(const Resource& r, const ModelComing& m, ownmodel::Content& out);
    int OwnModel(uint64_t key);
    bool ModelWaits(uint64_t key, bool wanted);
    bool ModelsOff() const;
    void StepModels();
    void ForgetModels(uint32_t instance);
    bool ModelOrders(const std::string& line);
    void ClearSounds();
    bool SoundOrders(const std::string& line);
    void DefinePhotos();                 // ScriptWorldPhoto.h
    std::string PhotosOff();
    void StepPhotos();
    bool PhotoOrders(const std::string& line);

    /// ScriptWorldBoards.h. A page for the objects: it has a place, and is open, from the first object on which it is put.
    struct Dui {
        struct On { int64_t object = 0; int which = 0; };
        uint32_t instance = 0, buttons = 0, copies = 0;
        std::string address;
        int wide = 0, high = 0, slot = -1, textureWide = 0, textureHigh = 0, asks = 0;
        double x = 0, y = 0;
        bool open = false, shown = false, drawn = false, told = false;
        uint64_t askAt = 0;
        std::vector<On> on;
        std::vector<std::string> early;  // what was said to it before it was open
    };
    struct ScreenOf { int slot = 0, wide = 0, high = 0; };
    static constexpr int kBoards = kBoardPlaces, kBoardsOfOne = 4, kMostAsks = 6;
    static constexpr size_t kMostDuis = 16, kMostScreens = 16, kMostEarly = 200;
    static constexpr uint64_t kAskAgainMs = 5000;
    static constexpr double kBoardFar = 80;  // metres from which a page on an object is not drawn
    void DefineBoards();
    std::string BoardsOff();
    std::string BoardPage(Resource& r, std::string page, std::string& why);
    Dui* DuiOf(Resource& r, int64_t number);
    void OpenDui(Resource& r, Dui& d);
    void CloseDui(Dui& d);
    bool SeatDui(Dui& d, int wanted);
    std::string PutDui(Resource& r, Dui& d, int64_t object, int which);
    double NearestOf(Dui& d, const mp::Vec& me);
    void StepBoards();
    void ForgetBoards(uint32_t instance);
    bool HasBoard(uint32_t instance) const;
    bool BoardOrders(const std::string& line);
    void DefineLanding();
    void StepLanding();
    void EndLanding();
    void GoBack(const char* why);
    bool OwnIs(const char* question);
    bool OwnAt(mp::Vec& at);
    void HoldOwn(bool still);
    void FreeOwn();
    void StopFilming();
    void PutOwn(const mp::Vec& at);
    bool GroundAt(const mp::Vec& at, double& ground);
    bool OverNothing(int64_t thing);
    void Obey(const Bytes& order);
    void ForgetFiveM(uint32_t instance);
    void DefineAround();
    void DefineMade();
    void DefineLooks();
    void DefineDrawing();
    void DefineScreen();
    void DefinePhone();
    void DefineMoney();
    static std::string PhoneIcon(mp::Reader& a);
    void StepPhone();
    void ForgetPhone(uint32_t instance);
    void LeavePhone();
    void DefineDiscord();
    void DefineVoice();
    void ForgetMade(uint32_t instance);
    void ForgetCompat(uint32_t instance);
    void ShowDrawing();
    void ShowPresence();
    void ApplyVoice();

    static constexpr size_t kMaxHandles = 16384;
    static constexpr uint64_t kMaxReadBytes = 2u << 20;  // LoadResourceFile runs in the thread of the game
    static constexpr int kLogLines = 40;
    static constexpr float kDesignWidth = 1920.0f, kLetter = 55.0f, kLineGap = 1.3f;  // of FiveM: how big the letters of "1.0" are
    static constexpr double kMarkMetres = 60.0;
    static constexpr uint64_t kDarkestMs = 60000;

public:
    MachineLimits limits;

private:
    GameLink& game_;
    Engine& engine_;
    PageLink* pages_ = nullptr;
    std::wstring directory_;
    PackageStore store_;
    KvpStore kvp_;
    Assembler parts_;

    mutable std::mutex netMu_;
    std::vector<In> inbox_;
    std::vector<Out> outbox_;
    size_t inboxBytes_ = 0, linesComing_ = 0;
    struct MissedLine { std::string author, text; std::chrono::steady_clock::time_point at; };
    std::deque<MissedLine> missed_;  // of the chat, with netMu_
    std::atomic<bool> active_{false}, serverChat_{false}, chatByPage_{false};
    std::atomic<uint32_t> hud_{kHudAll};
    mutable std::mutex hintMu_;
    std::map<std::string, ChatHint> hints_;
    double voiceMetres_ = 0.0;
    std::string server_;
    std::set<uint32_t> convarWatchers_;
    std::vector<Made> made_;
    uint64_t dressAt_ = 0;
    std::vector<Shape> drawing_;
    std::map<uint32_t, FiveMPart> fivem_;
    std::map<uint32_t, std::pair<uint32_t, std::string>> labels_;  // by the hash of the name: of whom, and the text
    std::set<int> disabledControls_;
    List list_;
    Notice help_, print_;
    std::deque<Notice> feed_;
    int64_t lastNotice_ = 0;
    bool helpHidden_ = false;
    Fade fade_;
    uint32_t weatherOf_ = 0;             // ScriptWorldWeather.h: the resource that says what weather there is
    uint32_t clockOf_ = 0;               // and the one that says what time it is
    const char* weatherNext_ = nullptr;  // the one that is coming, and when it has to be there
    uint64_t weatherAt_ = 0;
    int64_t route_ = 0;                  // ScriptWorldMap.h: the mark that the player is being taken to
    mp::Vec routeAt_;
    uint64_t routeNext_ = 0;
    uint64_t carsAt_ = 0;                // ScriptWorldCars.h
    uint64_t policeAt_ = 0;              // ScriptWorldPolice.h
    uint64_t shopsAt_ = 0;               // ScriptWorldShops.h
    clothes::Wardrobe wardrobe_;         // ScriptWorldClothes.h
    bool clothesSeen_ = false, clothesBrief_ = false, clothesFirst_ = false, chosenNews_ = false;
    uint32_t chosenBy_ = 0;              // the resource that said what some numbers are
    std::map<size_t, Garb> clothesAsked_;
    std::map<size_t, Settled> clothesSettled_;
    std::map<size_t, std::pair<uint64_t, uint64_t>> clothesRefused_;  // the piece that the game did not put on, and until when it is not asked again
    std::vector<uint64_t> worn_, firstLook_;
    std::vector<uint32_t> wornKinds_;
    Bytes clothesBody_;                  // the model that they belong to
    uint8_t body_ = 0;
    uint64_t wornAt_ = 0, bodyAt_ = 0, clothesAt_ = 0;
    int clothesTries_ = 0;
    std::set<std::string> clothesTold_;
    std::map<uint32_t, FoundDoor> doors_;  // ScriptWorldDoors.h
    uint64_t doorsAt_ = 0, populationAt_ = 0;
    bool quiet_ = false;  // there is no police in this dimension
    std::map<int64_t, std::pair<uint32_t, streets::Area>> ownAreas_;  // ScriptWorldStreets.h: by their number, of whom and where
    int64_t lastArea_ = 0;
    std::minstd_rand random_{std::random_device{}()};
    std::map<int64_t, Shown> shown_;
    std::map<int64_t, Lit> lit_;
    std::set<uint64_t> placedRefused_;
    std::map<int64_t, int32_t> boneTags_;  // by the place of a bone in the body of this player: its number
    Bytes heldTold_;
    std::map<uint32_t, Tie> ties_;
    std::set<std::string> tiedIds_;
    abi::NativeHandle tiedBy_{};
    Bytes tiedOwn_, tiedOwnTold_, armsTold_;
    std::map<int64_t, uint64_t> fell_;
    std::set<int64_t> limp_;
    std::map<uint32_t, Arms> arms_;
    std::map<uint32_t, Tasking> tasking_;  // ScriptWorldTasks.h: by the number of the character
    std::map<uint32_t, Gun> guns_;
    std::map<uint32_t, Street> street_;
    std::vector<uint32_t> taskedIds_;
    uint64_t tasksAt_ = 0;
    uint64_t tiesAt_ = 0, armsAt_ = 0;
    uint64_t placedAt_ = 0, placedReadAt_ = 0;
    std::set<uint32_t> shut_;            // the vehicles that do not open for this player
    Sits sits_;                          // ScriptWorldSeats.h
    int64_t lastSeat_ = 0;
    uint64_t seatAt_ = 0;
    std::map<uint32_t, bool> seatScenes_;  // whether the game knows each one
    places::Placer placer_;              // ScriptWorldPlaces.h
    places::CityKeeper city_;            // ScriptWorldCity.h
    sound::Shelf shelf_;                 // ScriptWorldSound.h
    std::map<int64_t, Noise> noises_;
    motion::Shelf motions_;              // ScriptWorldMotions.h
    std::map<int64_t, Move> moves_;      // by the number of who does it
    std::set<std::string> motionTold_;
    std::set<std::string> noiseTold_;
    int64_t lastNoise_ = 0;
    std::map<std::tuple<uint32_t, std::string, picture::Use>, uint64_t> drawings_;  // ScriptWorldPictures.h: of which resource, which file and where
    uint32_t picturesSeen_ = 0;
    bool picturesOff_ = false;
    std::map<uint32_t, PlateSet> plateSets_;  // ScriptWorldPlates.h
    std::string platesSaid_;
    bool platesShown_ = false, platesBlind_ = false;
    size_t platesRoom_ = 0;
    uint64_t platesNext_ = 0;
    std::deque<ModelComing> modelsComing_;  // ScriptWorldOwnModels.h
    bool modelsOff_ = false, modelsWereOff_ = false;
    photo::Desk photos_;                 // ScriptWorldPhoto.h
    std::map<std::string, int> photosBy_;  // how many each resource took on this server
    places::Spot placesEye_;
    uint64_t placesAt_ = 0;
    bool placesSeen_ = false, placesOff_ = false;
    Landing landing_;
    Stood stood_;                 // where it was before the resources moved it
    int64_t holder_ = -1, filming_ = -1;  // the resource that keeps the character still, and the one that shows its own camera
    std::set<uint32_t> toldBack_;
    Resource server_side_;  // who gives the orders of the server: it has no machine
    mp::Vec eye_;
    uint64_t eyeAt_ = 0;
    bool drew_ = false;
    uint32_t screenOf_ = 0;  // the resource that has the screen of ScreenCard
    std::map<uint32_t, PhonePart> phone_;  // of each resource
    bool phoneChanged_ = false, phoneOff_ = false, phoneOpen_ = false, phoneInside_ = true;
    uint32_t glassOf_ = 0;  // the resource whose page is in the screen of the phone
    bool glassWalks_ = false;  // and it only has the keys of the phone
    bool looksByPage_ = false;  // ScriptWorldLooks.h
    uint32_t chatOf_ = 0;   // the one whose page draws the chat
    std::map<uint32_t, Presence> presence_;
    uint32_t presenceOf_ = 0;
    VoiceLines lines_;
    std::vector<bool> submixes_;
    Bytes linesTold_;
    bool linesChanged_ = false;
    uint64_t linesAt_ = 0;

    uint64_t now_ = 0;
    uint32_t generation_ = 0, self_ = 0, lastTicket_ = 0, lastInstance_ = 0;
    bool open_ = false, lastCancelled_ = false;
    int64_t lastCall_ = 0, lastHandle_ = 0, lastFind_ = 0;
    uint64_t chatSecond_ = 0;
    int chatLines_ = 0;
    size_t first_ = 0;
    std::deque<Waiting> waiting_;
    std::vector<std::string> begun_;
    uint32_t heldFrom_ = 0;
    uint64_t heldSince_ = 0;
    std::vector<std::unique_ptr<Resource>> resources_;
    std::map<uint32_t, Player> players_;
    std::map<std::string, std::map<std::string, Bytes>> bags_;
    std::map<std::string, std::string> convars_;
    std::map<std::string, std::set<uint32_t>> listeners_;
    std::set<uint32_t> bagWatchers_;
    std::map<std::string, Command> commands_;
    std::map<int64_t, Call> calls_;
    std::vector<bool> cancelled_;
    std::vector<std::string> invoking_;
    std::map<int64_t, std::deque<std::string>> finds_;
    std::map<Key, int64_t> numbers_;
    std::map<int64_t, abi::NativeHandle> handles_;
    nui::Focus focus_;
    nui::Hold held_;
    bool pagesWere_ = true, pagesWindow_ = false, pagesRest_ = true;
    std::tuple<bool, int, int> loadingTold_{};
    int64_t lastDui_ = 0;
    std::map<int64_t, Dui> duis_;  // ScriptWorldBoards.h
    std::map<std::pair<int64_t, int>, ScreenOf> screens_;  // the objects that were given one. They keep it, with its measures, until they are deleted
    uint64_t boardsAt_ = 0;
    std::map<int64_t, uint32_t> pageCalls_;
    KeyChoices choices_;
    std::map<std::string, Mapping> mappings_;
    std::vector<KeyOffer> keyOffers_;  // the same for the other threads, with the lock of the network
    std::map<std::pair<uint32_t, int64_t>, RawKey> rawKeys_;
    std::map<int, KeyState> keys_;
    std::set<int> disabledKeys_;
    std::array<bool, std::size(kNatives)> nativeOff_{}, nativeTold_{};
    std::unordered_map<uint64_t, size_t> nativeByHash_;
    std::map<std::string, int64_t> functionIds_, fivemIds_, idleIds_;
    std::map<int64_t, std::pair<std::string, int64_t>> closed_;  // the ones of FiveM that the server turned off, and the one to call instead
    std::unordered_map<uint32_t, std::string> modelNames_;  // by the short number of FiveM, and the other way round
    std::unordered_map<uint64_t, uint32_t> modelShorts_;
    std::set<uint64_t> modelsHere_;
    std::map<Key, Tuned> tuned_;
    uint64_t tunedLook_ = 0;
    std::map<uint32_t, Kit> kits_;                          // what the game says does not change while it runs
    std::map<uint32_t, std::vector<uint32_t>> paints_;
    std::unordered_map<uint32_t, int64_t> partColours_;
    std::set<std::string> off_;                             // what the server turned off, in small letters
    std::vector<Fire> fires_;
    std::map<uint32_t, uint32_t> panelsOf_;  // resource -> the panels of the game that it has out
    std::array<uint64_t, hud::kPanelCount> panelUntil_{};
    uint32_t radarOf_ = 0, hudOf_ = 0, panelsTold_ = 0;
    std::map<uint32_t, Effect> effects_;
    std::vector<Filter> filters_;  // the last one is the one that is seen
    Filter filterTold_;
    int64_t fireNumber_ = 0;
    std::vector<Function> functions_;
};

}  // namespace scarlett::script

#include "ScriptWorldModels.h"
#include "ScriptWorldNatives.h"
#include "ScriptWorldApi.h"
#include "ScriptWorldNui.h"
#include "ScriptWorldHud.h"
#include "ScriptWorldCompat.h"
#include "ScriptWorldChat.h"
#include "ScriptWorldLooks.h"
#include "ScriptWorldVoice.h"
#include "ScriptWorldMoney.h"
#include "ScriptWorldPhone.h"
#include "ScriptWorldFiveM.h"
#include "ScriptWorldWeather.h"
#include "ScriptWorldMap.h"
#include "ScriptWorldCars.h"
#include "ScriptWorldClips.h"
#include "ScriptWorldPolice.h"
#include "ScriptWorldShops.h"
#include "ScriptWorldClothes.h"
#include "ScriptWorldPopulation.h"
#include "ScriptWorldDoors.h"
#include "ScriptWorldPlaced.h"
#include "ScriptWorldBodies.h"
#include "ScriptWorldTasks.h"
#include "ScriptWorldTraffic.h"
#include "ScriptWorldSeats.h"
#include "ScriptWorldBones.h"
#include "ScriptWorldLanding.h"
#include "ScriptWorldWorkshop.h"
#include "ScriptWorldThings.h"
#include "ScriptWorldSight.h"
#include "ScriptWorldPlaces.h"
#include "ScriptWorldCity.h"
#include "ScriptWorldStreets.h"
#include "ScriptWorldSound.h"
#include "ScriptWorldMotions.h"
#include "ScriptWorldPictures.h"
#include "ScriptWorldPlates.h"
#include "ScriptWorldOwnModels.h"
#include "ScriptWorldPhoto.h"
#include "ScriptWorldBoards.h"
