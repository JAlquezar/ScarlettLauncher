// SPDX-License-Identifier: Apache-2.0
// Original clean-room native runtime & RAGE 9 gameplay bridge for Scarlett Launcher.
// Zero dependencies on third-party mod SDKs (no VISE Luau / Menyoo code).

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>

#include "AmbientSync.h"
#include "BugReport.h"
#include "CrashLog.h"
#include "Backend_Scarlett1021.h"
#include "CharacterStudio.h"
#include "D3D12Overlay.h"
#include "EntitySync.h"
#include "LiveSync.h"
#include "GameAbi.h"
#include "WeatherBlend.h"
#include "InputBlocker.h"
#include "LauncherLink.h"
#include "LiveMenus.h"
#include "LeadSwap.h"
#include "LocalPlayerMorph.h"
#include "NametagOverlay.h"
#include "NativeI18n.h"
#include "NetTransport.h"
#include "FrameShare.h"
#include "GameGuards.h"
#include "StreetLights.h"
#include "GameHud.h"
#include "FrameWatch.h"
#include "GamePanel.h"
#include "GameRoom.h"
#include "GameWeapons.h"
#include "LineFile.h"
#include "NetWatch.h"
#include "NuiDesk.h"
#include "PadGame.h"
#include "PadOrders.h"
#include "PadPoll.h"
#include "PauseMenu.h"
#include "PhoneApps.h"
#include "PedCatalog.h"
#include "Police.h"
#include "RemotePeers.h"
#include "HttpDownload.h"
#include "ScriptGame.h"
#include "SessionRules.h"
#include "Snet2Protocol.h"
#include "SyncTraceLog.h"
#include "TaskOrder.h"
#include "ViewportProjection.h"
#include "VoiceOrders.h"
#include "WardrobeCatalog.h"
#include "WheelGame.h"
#include "WheelOrders.h"
#include "WheelWish.h"

#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace {

using namespace scarlett::transport;
using namespace scarlett::morph;

struct SessionConfig {
    std::string serverUrl;
    std::string serverName;
    std::string sessionToken;
    std::string playerId;
    std::string playerName;
    std::string relayAddress;
    std::string serverKeyHex;
    std::string transportMode;
    std::string language;
    std::string characterModel;
    std::string keyChat;
    std::string keyScoreboard;
    std::string keyCharacter;
    std::string keyShop;
    std::string padChat;
    std::string padScoreboard;
    std::string padCharacter;
    std::string padShop;
    std::string padVoice;
    bool allowPause = false;
    bool returnsAlone = false;  // the launcher goes back in by itself after a restart that was said
    int textSize = 100;  // how big the letters of the pages are, in hundredths
    bool homeGuard = true;  // the pages of the server do not see the network of the player
    bool serverAway = false;  // it is reached by the launcher, so its address is of this PC without the server being here
    bool voiceEnabled = true;
    bool voicePushToTalk = true;
    std::string keyVoicePtt = "V";
    std::string keyVoiceRadio = "B";
    int voiceVolume = 100;
    double voiceRangeMeters = 35.0;
};

struct PendingWorldEnv {
    bool dirty = false;
    std::string weather = "clear";
    std::string weatherFrom;       // only while it changes
    uint64_t weatherSince = 0;     // GetTickCount64
    uint64_t weatherOver = 0;
    int hour = 12;
    int minute = 0;
    int timeScale = 1;
    std::string gameMode = "freeroam";
    bool friendlyFire = true;
};

struct PendingCombatAction {
    bool isRevive = false;
    int32_t damage = 0;
    uint32_t weaponHash = 0;
    std::string attackerId;
    std::string peerName;
    int32_t bone = -1;
};

enum class CmdKind {
    Teleport,
    SetMoney,
    GiveItem,
    SpawnEntity,
    Wanted,
    NeverWanted,
    Heal,
    GodMode,
    RepairVehicle,
    ClearVehicles,
    SetCharacter,
};

struct PendingAdminCmd {
    CmdKind kind = CmdKind::Teleport;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    int32_t intVal = 0;
    bool flagVal = false;
    std::string textVal;
    std::string subVal;
    bool silent = false;
};

HMODULE g_module = nullptr;
HANDLE g_worker = nullptr;
HANDLE g_udpWorker = nullptr;
HANDLE g_keeperThread = nullptr;
HANDLE g_crashThread = nullptr;
std::atomic<bool> g_running{false};
std::atomic<bool> g_allowPause{false};
std::atomic<bool> g_liveMenus{false};  // an option of the server
scarlett::live::WorldKeeper g_worldKeeper;
std::atomic<ULONGLONG> g_allowPartnerSwapUntilMs{0};
std::atomic<bool> g_sessionActive{false};
std::atomic<bool> g_cleanupPeersRequested{false};
std::atomic<bool> g_sawFirstTick{false};
std::atomic<bool> g_loggedFirstTick{false};
std::atomic<bool> g_gameplayReady{false};
std::atomic<bool> g_loggedGameplayReady{false};
std::atomic<bool> g_loggedFirstSync{false};
std::atomic<bool> g_loggedWelcomeToast{false};
std::atomic<uintptr_t> g_gameBase{0};
std::atomic<uintptr_t> g_pedTaskProgram{0};
std::atomic<uintptr_t> g_lastScannedProgram{0};
std::atomic<int32_t> g_pedTaskTypeId{-1};
std::atomic<bool> g_hasPedTaskLog{false};
std::atomic<bool> g_loggedPedTaskDiag{false};
std::atomic<ULONGLONG> g_lastVisualSampleMs{0};
std::atomic<ULONGLONG> g_lastTickSampleMs{0};
std::atomic<ULONGLONG> g_lastShotPktMs{0};
std::atomic<ULONGLONG> g_lastAutoPassMs{0};
std::atomic<ULONGLONG> g_gameplayStableSinceMs{0};
std::atomic<ULONGLONG> g_lastMatchingProgMs{0};
std::atomic<ULONGLONG> g_lastWantedSyncMs{0};
std::atomic<bool> g_neverWanted{false};
std::atomic<bool> g_godMode{false};
bool g_godGiven = false, g_clockStopped = false;  // only the thread of the game: what the session did to it, to undo it
std::atomic<ULONGLONG> g_clearWantedGraceUntilMs{0};
std::atomic<bool> g_wasWantedSuppressed{false};
std::atomic<bool> g_controlsLocked{false};
std::atomic<bool> g_appliedInitialChar{false};
std::atomic<uint64_t> g_initialCharHash{0};
std::atomic<bool> g_profileRestoredToGame{false};
std::atomic<bool> g_pendingCashRestore{false};
std::atomic<int32_t> g_restoreCashValue{0};
std::atomic<int64_t> g_econCash{5000};
std::atomic<int64_t> g_econBank{15000};
std::atomic<bool> g_hasSavedPos{false};

scarlett::backend::Backend_Scarlett1021 g_backend;
scarlett::peers::RemotePeerManager g_remotePeers;
scarlett::ambient::AmbientSyncManager g_ambientSync;
scarlett::ent::EntitySync g_entitySync;
scarlett::live::LiveSync g_live{g_entitySync};
scarlett::ui::NametagOverlay g_nametagOverlay;
scarlett::script::Engine g_scriptEngine;
scarlett::script::ScriptGame g_scriptGame{g_entitySync, g_remotePeers, g_nametagOverlay};
scarlett::d3d12::D3D12OverlayHost g_d3d12Overlay;
// It is never destroyed: when the game closes, its threads are already gone and its locks may be taken.
scarlett::nui::Desk& g_pages = *new scarlett::nui::Desk(g_d3d12Overlay);
scarlett::script::World g_scripts{g_scriptGame, g_scriptEngine, &g_pages};
scarlett::script::DiscordLink g_discord;
bool g_scriptMenuOpen = false;  // the menu of the game, for the scripts
// The panel of this plugin, and the line with the launcher that it asks. They are never destroyed either.
scarlett::panel::Panel& g_panel = *new scarlett::panel::Panel(g_pages);
scarlett::launcher::Line& g_launcherLine = *new scarlett::launcher::Line();
scarlett::voice::VoiceEngine g_voiceEngine;
scarlett::sound::Mix g_sounds;  // of the resources, in the same speakers
scarlett::studio::CharacterStudio g_charStudio;
scarlett::net::Snet2ClientSession g_snet2;
uint32_t g_snet2MoveSeq = 0;
bool g_prevStudioBucketActive = false;

scarlett::studio::StudioSpot g_creatorSpawn{-822.0f, -676.0f, 82.26f, 3.14159265f};
scarlett::studio::StudioSpot g_worldSpawn{1124.5f, -1480.2f, 4.2f, 0.0f};
LocalAppearanceState g_localAppearance{};
PendingWorldEnv g_lastServerEnv{};
std::atomic<bool> g_studioActiveAtomic{false};
std::atomic<bool> g_pendingOpenStudio{false};
std::atomic<bool> g_pendingStudioIsInitial{false};
std::atomic<bool> g_pendingSaveAppearancePost{false};
std::atomic<bool> g_pendingBroadcastOutfit{false};
std::atomic<bool> g_pendingSendAppearance{false};

inline std::vector<uint32_t> BuildOutfitItemsUnlocked(const LocalAppearanceState& app) {
    std::vector<uint32_t> out;
    for (const auto& kv : app.catItems) {
        if (kv.second == 0) continue;
        out.push_back(kv.second);
        if (out.size() >= 24) break;
    }
    return out;
}
// What our character wears in the game, whoever dressed it. It is what the others have to see. Under g_stateMutex.
std::vector<uint64_t> g_wornKeys;
uint64_t g_wornModel = 0;
std::atomic<bool> g_pedCatalogReady{false};
size_t g_pedScanCursor = 0;
std::vector<scarlett::ui::VerifiedPedEntry> g_pedScanVerified;

void StepPedCatalogScan(uintptr_t base, std::vector<std::string>& tickLogs) {
    if (!base || g_pedCatalogReady.load()) return;
    if (g_pedScanCursor == 0) {
        g_pedScanVerified.clear();
        g_pedScanVerified.reserve(1600);
    }
    const size_t total = scarlett::peds::kRawPedCatalogCount;
    const size_t end = (std::min)(total, g_pedScanCursor + 256);
    for (size_t i = g_pedScanCursor; i < end; ++i) {
        const auto& raw = scarlett::peds::kRawPedCatalog[i];
        if (std::strncmp(raw.modelName, "ag_beu_", 7) == 0 ||
            std::strncmp(raw.modelName, "ag_tss_", 7) == 0 ||
            std::strncmp(raw.modelName, "player_story000", 15) == 0) {
            continue;
        }
        uint64_t h = scarlett::abi::MurmurHash3_x64_128_Lo(raw.modelName);
        if (h != 0 &&
            scarlett::abi::IsModelInCdImage64(base, h) &&
            scarlett::abi::IsModelAPed64(base, h)) {
            g_pedScanVerified.push_back(scarlett::ui::VerifiedPedEntry{
                raw.catId, h, std::string(raw.displayName)});
        }
    }
    g_pedScanCursor = end;
    if (g_pedScanCursor >= total) {
        g_pedCatalogReady.store(true);
        size_t kept = g_pedScanVerified.size();
        g_nametagOverlay.SetVerifiedPedCatalog(std::move(g_pedScanVerified));
        g_pedScanVerified.clear();
        char pBuf[160];
        std::snprintf(
            pBuf, sizeof(pBuf),
            "PedCatalog verified live: %zu/%zu spawnable game models across %zu categories",
            kept, total, scarlett::peds::kPedCategoryCount);
        tickLogs.push_back(pBuf);
    }
}

std::mutex g_statusMutex;
std::string g_lastStatus = "ScarlettNet idle";

std::mutex g_logMutex;
std::mutex g_udpCfgMutex;
SessionConfig g_udpCfg{};
std::atomic<bool> g_hasUdpCfg{false};

std::mutex g_stateMutex;
std::string g_localPlayerId;
std::string g_localPlayerName;
std::string g_cachedServerName;
std::string g_gameMode = "freeroam";
std::atomic<bool> g_friendlyFire{true};
std::vector<std::string> g_outgoingRawUdp;
std::vector<PendingCombatAction> g_pendingCombatActions;
std::string g_overrideCharacterModel;
std::string g_pedTaskLogMsg;
std::vector<std::string> g_ownedVehicles;
float g_savedPosX = 0.0f;
float g_savedPosY = 0.0f;
float g_savedPosZ = 0.0f;
scarlett::abi::PedTaskTypeInfo g_lastScanDiag{};
LocalSnapshot g_localState{};
PendingWorldEnv g_pendingEnv{};
std::vector<PendingAdminCmd> g_pendingCmds;
std::vector<std::string> g_pendingTickLogs;
PendingModelSpawn g_activeSpawn{};
PendingPlayerMorph g_pendingMorph{};
scarlett::abi::NativeHandle g_originalProtagonistPed{};
LeadSwap g_leadSwap;                          // a resource asked for Jason or Lucia
scarlett::abi::NativeHandle g_leadSwapOld{};  // who the player was
scarlett::abi::NativeHandle g_parkedLead{};   // the other one of the two, out of sight while the player is this one
scarlett::abi::Vec3 g_leadSwapAt{};
float g_leadSwapHeading = 0.0f;
std::atomic<bool> g_otherSession{false};      // another server began: nothing of the one before goes on
std::vector<scarlett::abi::NativeHandle> g_morphedTempPeds;
std::vector<scarlett::abi::NativeHandle> g_spawnedVehicles;
std::atomic<uint32_t> g_localVehNetCounter{0};
uint32_t g_localVehNetId = 0;
uint64_t g_lastLocalVehLo = 0;
uint64_t g_lastLocalVehHi = 0;
int32_t g_lastLocalRawSeat = scarlett::abi::kNativeNoSeat;
std::atomic<bool> g_localIsDriver{false};
std::atomic<bool> g_localDrivingFast{false};
std::atomic<bool> g_localCombatFast{false};
std::atomic<bool> g_localMovingOnFoot{false};
scarlett::abi::NativeHandle g_lastGodPed{};
ULONGLONG g_lastLocalFireMs = 0;
ULONGLONG g_prevVehSampleMs = 0;
float g_prevVehHeading = 0.0f;
float g_prevVehFwdSpeed = 0.0f;
float g_smoothLocalSteer = 0.0f;
scarlett::live::OwnLights g_ownLights;
bool g_prevHKeyDown = false;
std::atomic<int32_t> g_currentWorldHour{12};
std::atomic<float> g_targetTrafficDensity{1.0f};
std::atomic<float> g_targetPedDensity{1.0f};
std::atomic<bool> g_randomCopsEnabled{true};
std::atomic<bool> g_lastRandomCopsApplied{true};
std::atomic<ULONGLONG> g_lastCopsApplyMs{0};
std::atomic<bool> g_sharedAmbientEnabled{true};
std::atomic<bool> g_loggedSpatialStatus{false};
ULONGLONG g_lastVehDmgSentMs = 0;
int32_t g_lastSentEngHp = 1000;
int32_t g_lastSentBodyHp = 1000;
uint8_t g_lastSentTyreMask = 0;
uint8_t g_lastSentDoorMask = 0;
uint8_t g_lastSentWinMask = 0;
uint32_t g_lastSentDeformSum = 0;
uint32_t g_lastSentDmgNetId = 0;
std::vector<scarlett::net::VehicleDamageNode> g_outgoingSnet2VehDmg;
ULONGLONG g_lastVehLookSampleMs = 0;
ULONGLONG g_lastVehLookSentMs = 0;
uint32_t g_lastSentLookNetId = 0;
uint64_t g_lastSentLookSig = 0;

struct ScarlettXInputGamepad {
    uint16_t wButtons;
    uint8_t bLeftTrigger;
    uint8_t bRightTrigger;
    int16_t sThumbLX;
    int16_t sThumbLY;
    int16_t sThumbRX;
    int16_t sThumbRY;
};

struct ScarlettXInputState {
    uint32_t dwPacketNumber;
    ScarlettXInputGamepad Gamepad;
};

static float WrapLocalRadians(float value) {
    constexpr float kTwoPi = 6.28318530718f;
    while (value > 3.14159265359f) value -= kTwoPi;
    while (value < -3.14159265359f) value += kTwoPi;
    return value;
}

static constexpr const wchar_t* kPadsOffFile = L"\\scarlett_pads_off.txt";
static constexpr const wchar_t* kWheelOffFile = L"\\scarlett_wheel_off.txt";

/// The gamepad that the player uses, as XInput says it. It may be of another maker.
static bool PollPad(ScarlettXInputState& outSt) {
    using FnXInputGetState = DWORD(WINAPI*)(DWORD, ScarlettXInputState*);
    static FnXInputGetState s_xiGetState = nullptr;
    static std::atomic<bool> s_xiInit{false};
    if (!s_xiInit.exchange(true)) {
        HMODULE xiMod = GetModuleHandleW(L"xinput1_4.dll");
        if (!xiMod) xiMod = LoadLibraryW(L"xinput1_4.dll");
        if (!xiMod) xiMod = GetModuleHandleW(L"xinput9_1_0.dll");
        if (!xiMod) xiMod = LoadLibraryW(L"xinput9_1_0.dll");
        if (xiMod) {
            s_xiGetState = reinterpret_cast<FnXInputGetState>(GetProcAddress(xiMod, "XInputGetState"));
        }
    }
    static scarlett::input::PadPoll s_pads;  // the thread of the pages asks too
    const ULONGLONG now = GetTickCount64();
    const bool any = s_xiGetState != nullptr && s_pads.First(now, [&](int slot) {
        ScarlettXInputState st{};
        if (s_xiGetState(static_cast<DWORD>(slot), &st) != 0) return false;
        outSt = st;
        return true;
    });
    const auto way = [](SHORT v) { return (std::max)(-1.0f, float(v) / 32767.0f); };
    const ScarlettXInputGamepad& g = outSt.Gamepad;
    const scarlett::pads::State xbox{any ? g.wButtons : 0u, g.bLeftTrigger / 255.0f, g.bRightTrigger / 255.0f, way(g.sThumbLX), way(g.sThumbLY), way(g.sThumbRX), way(g.sThumbRY)};
    scarlett::pads::State pad;
    if (!scarlett::pads::PadHub::The().Read(now, any ? &xbox : nullptr, pad)) return false;
    const auto raw = [](float v) { return static_cast<SHORT>(std::lround(v * 32767.0f)); };
    outSt.Gamepad = {static_cast<WORD>(pad.buttons), static_cast<BYTE>(std::lround(pad.leftTrigger * 255.0f)), static_cast<BYTE>(std::lround(pad.rightTrigger * 255.0f)),
                     raw(pad.leftX), raw(pad.leftY), raw(pad.rightX), raw(pad.rightY)};
    return true;
}

static bool SampleLocalAimInputHeld() {
    HWND fg = GetForegroundWindow();
    DWORD fgPid = 0;
    if (fg) GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid != GetCurrentProcessId()) return false;
    if (scarlett::input::PlayerKeyDown(VK_RBUTTON)) return true;
    ScarlettXInputState st{};
    return PollPad(st) && st.Gamepad.bLeftTrigger > 60;
}

/// The key or the button to get into a car.
static bool SampleGetInHeld() {
    HWND fg = GetForegroundWindow();
    DWORD fgPid = 0;
    if (fg) GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid != GetCurrentProcessId() || g_nametagOverlay.IsInputCaptured()) return false;
    if (scarlett::input::PlayerKeyDown('F')) return true;
    ScarlettXInputState st{};
    return PollPad(st) && (st.Gamepad.wButtons & 0x8000U) != 0;  // Y
}

static scarlett::WheelWish g_wheelWish;

static void GetInAsPassenger(uintptr_t base, ULONGLONG now, scarlett::abi::NativeHandle ped, scarlett::abi::NativeHandle veh, const std::string& driver) {
    g_lastAutoPassMs.store(now);
    int32_t freeSeat = scarlett::abi::kNativeNoSeat;
    const int32_t maxPass = scarlett::abi::GetVehicleMaxNumberOfPassengers(base, veh);
    for (int32_t s = 0; s < maxPass && freeSeat < 0; ++s) if (scarlett::abi::IsVehicleSeatFree(base, veh, s)) freeSeat = s;
    scarlett::abi::ClearPedTasksImmediately(base, ped);
    if (freeSeat < 0) { g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Vehicle full", "Veh\xC3\xAD" "culo lleno"), 2500); return; }
    scarlett::abi::TaskEnterVehicle(base, ped, veh, 6000, freeSeat, 2.0f, 1);
    g_nametagOverlay.ShowToast(std::string(scarlett::i18n::Tr("Entering as passenger (", "Subiendo de pasajero (")) + driver + ")", 2500);
}

/// The player goes for the wheel of a car that another player drives: a short press is a seat beside them, and holding the key
/// takes the car, if the server allows it.
static void WishForWheel(
    uintptr_t base, ULONGLONG now, scarlett::abi::NativeHandle ped, const scarlett::abi::Vec3& pos,
    scarlett::abi::NativeHandle inside, int32_t nativeSeat) {
    using Do = scarlett::WheelWish::Do;
    static scarlett::abi::NativeHandle s_car{};
    static std::string s_driver;
    scarlett::WheelWish::Seen w;
    w.now = now;
    const scarlett::abi::NativeHandle going = inside.IsValid() ? scarlett::abi::NativeHandle{} : scarlett::abi::GetVehiclePedIsEntering(base, ped);
    w.busy = going.IsValid();
    const bool engaged = g_wheelWish.Deciding() || g_wheelWish.Taking();
    if (!engaged && going.IsValid() && scarlett::abi::ElapsedMs(now, g_lastAutoPassMs.load()) >= 1200ULL &&
        scarlett::abi::GetSeatPedIsTryingToEnter(base, ped) == -1 && g_remotePeers.FindDriverOccupiedPeerVehicle(going, now, s_driver)) {
        s_car = going;
        const uint32_t id = g_entitySync.Active() ? g_entitySync.NetIdOf(going, 0) : 0;
        w.shared = id != 0;
        w.car = w.shared ? id : 1;
    }
    if (!engaged && w.car == 0) return;
    if (!scarlett::abi::DoesEntityExist(base, s_car)) s_car = scarlett::abi::NativeHandle{};
    w.key = !g_wheelWish.Taking() && SampleGetInHeld();
    if (s_car.IsValid()) {
        const scarlett::abi::Vec3 at = scarlett::abi::GetEntityCoords(base, s_car, true);
        w.beside = std::hypot(at.x - pos.x, at.y - pos.y) < 5.0f;
        w.atWheel = inside == s_car && nativeSeat == -1;
        w.wheelFree = !scarlett::abi::GetPedInVehicleSeat(base, s_car, -1).IsValid();
    }
    w.answer = g_entitySync.WheelAnswer();
    const bool taking = g_wheelWish.Taking();
    const Do what = g_wheelWish.Step(w);
    if (taking && !g_wheelWish.Taking()) g_entitySync.Note(w.atWheel ? "wheel: this player drives it now" : "wheel: it did not get in");
    if (what == Do::Nothing || !s_car.IsValid()) return;
    switch (what) {
        case Do::Refused:
            g_entitySync.Note(w.answer < 0 ? "wheel: the server says no" : "wheel: the server does not answer");
            g_nametagOverlay.ShowToast(scarlett::i18n::Tr("That car cannot be taken now", "Ahora no se puede quitar ese coche"), 2500);
            [[fallthrough]];
        case Do::Passenger: GetInAsPassenger(base, now, ped, s_car, s_driver); break;
        case Do::Ask:
            g_entitySync.Note("wheel: asks for the car of " + s_driver);
            g_entitySync.AskForWheel(g_wheelWish.Car());
            break;
        case Do::Allowed:
            g_entitySync.Note("wheel: the server says yes");
            g_remotePeers.YieldWheel(base, s_car, now, scarlett::WheelWish::kGetInMs);
            g_nametagOverlay.ShowToast(std::string(scarlett::i18n::Tr("Taking the car of ", "Quitando el coche a ")) + s_driver, 2500);
            break;
        case Do::GetIn:
            g_entitySync.Note("wheel: told to get in");
            scarlett::abi::TaskEnterVehicle(base, ped, s_car, 6000, -1, 2.0f, 1);
            break;
        default: break;
    }
}

static void SampleLocalDriverInputs(
    bool canSample,
    float& outSteer,
    bool& outThrottle,
    bool& outBrake,
    bool& outHandbrake,
    bool& outToggleLights) {
    outSteer = 0.0f;
    outThrottle = false;
    outBrake = false;
    outHandbrake = false;
    outToggleLights = false;

    HWND fg = GetForegroundWindow();
    DWORD fgPid = 0;
    if (fg) {
        GetWindowThreadProcessId(fg, &fgPid);
    }
    if (!canSample || fgPid != GetCurrentProcessId()) {
        g_prevHKeyDown = false;
        return;
    }

    const bool leftKey = (GetAsyncKeyState('A') & 0x8000) != 0 || (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0;
    const bool rightKey = (GetAsyncKeyState('D') & 0x8000) != 0 || (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
    if (leftKey && !rightKey) outSteer = 1.0f;
    else if (rightKey && !leftKey) outSteer = -1.0f;

    outThrottle = (GetAsyncKeyState('W') & 0x8000) != 0 || (GetAsyncKeyState(VK_UP) & 0x8000) != 0;
    outBrake = (GetAsyncKeyState('S') & 0x8000) != 0 || (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
    outHandbrake = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;

    bool hDown = (GetAsyncKeyState('H') & 0x8000) != 0;
    if (hDown && !g_prevHKeyDown) {
        outToggleLights = true;
    }
    g_prevHKeyDown = hDown;

    ScarlettXInputState st{};
    if (PollPad(st)) {
        int lxRaw = static_cast<int>(st.Gamepad.sThumbLX);
        if (lxRaw > 7849 || lxRaw < -7849) {
            float padSteer = (std::max)(-1.0f, (std::min)(1.0f, -static_cast<float>(lxRaw) / 32767.0f));
            if (std::fabs(padSteer) > std::fabs(outSteer)) {
                outSteer = padSteer;
            }
        }
        if (st.Gamepad.bRightTrigger > 30) outThrottle = true;
        if (st.Gamepad.bLeftTrigger > 30) outBrake = true;
        if ((st.Gamepad.wButtons & 0x0200u) != 0 || (st.Gamepad.wButtons & 0x1000u) != 0) {
            outHandbrake = true;
        }
    }
}

std::wstring GetModuleDirectory() {
    wchar_t path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(g_module, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return L".";
    std::wstring ws(path, len);
    size_t pos = ws.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : ws.substr(0, pos);
}

bool FileExistsW(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring ResolveModsDirectory() {
    std::wstring dllDir = GetModuleDirectory();
    if (FileExistsW(dllDir + L"\\scarlett_session.json")) return dllDir;

    wchar_t dataEnv[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"LARP_DATA_DIR", dataEnv, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring d(dataEnv, n);
        size_t pos = d.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            std::wstring candidate = d.substr(0, pos) + L"\\mods";
            if (FileExistsW(candidate + L"\\scarlett_session.json")) return candidate;
        }
    }

    wchar_t cwd[MAX_PATH] = {};
    if (GetCurrentDirectoryW(MAX_PATH, cwd) > 0) {
        std::wstring candidate = std::wstring(cwd) + L"\\mods";
        if (FileExistsW(candidate + L"\\scarlett_session.json")) return candidate;
    }
    return dllDir;
}

std::wstring Utf8ToWide(const std::string& input) {
    if (input.empty()) return L"";
    int needed = MultiByteToWideChar(CP_UTF8, 0, input.c_str(), -1, nullptr, 0);
    if (needed <= 1) return L"";
    std::wstring out(needed - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, input.c_str(), -1, out.data(), needed);
    return out;
}

void AppendFileLine(const std::wstring& path, const std::string& line) {
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, path.c_str(), L"ab") == 0 && fp != nullptr) {
        fwrite(line.data(), 1, line.size(), fp);
        fwrite("\n", 1, 1, fp);
        fclose(fp);
    }
}

scarlett::trace::LineFile g_logFile;  // with g_logMutex

/// How long the game takes and how much of it is ours. Only the thread of the game.
scarlett::trace::FrameWatch g_frames;
double PreciseMs() {
    static const double perMs = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return static_cast<double>(f.QuadPart) / 1000.0; }();
    LARGE_INTEGER t{};
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) / perMs;
}
/// What a function of the game is called, if it is one of those that the scripts have.
std::string NameOfCall(uintptr_t rva) {
    for (const auto& n : scarlett::script::kNatives) if (n.rva == rva) return n.name;
    char t[24];
    std::snprintf(t, sizeof(t), "0x%08llX", static_cast<unsigned long long>(rva));
    return t;
}
/// The same for whoever writes where the game fell: without asking for memory.
const char* PlainNameOfCall(uintptr_t rva) {
    for (const auto& n : scarlett::script::kNatives) if (n.rva == rva) return n.name;
    for (const auto& n : scarlett::game::kRows) if (n.rva == rva) return n.name;
    return nullptr;
}
std::wstring g_crashDir;
scarlett::crash::Fell g_fell;  // the time before, until the server has it

/// Without what the parts inside it take.
struct PartOfFrame {
    const char* name;
    double since = PreciseMs(), told = g_frames.Told();
    explicit PartOfFrame(const char* n) : name(n) {}
    PartOfFrame(const PartOfFrame&) = delete;
    PartOfFrame& operator=(const PartOfFrame&) = delete;
    ~PartOfFrame() { g_frames.Spent(name, (std::max)(0.0, PreciseMs() - since - (g_frames.Told() - told))); }
};

/// What none of the parts measures. Without it, time of ours looked like time of the game.
struct RestOfFrame {
    PartOfFrame part{"the rest"};
    RestOfFrame() { scarlett::share::TheShare().In(); }
    RestOfFrame(const RestOfFrame&) = delete;
    RestOfFrame& operator=(const RestOfFrame&) = delete;
    ~RestOfFrame() { scarlett::share::TheShare().Out(); }
};

/// For the thread of the game: if another one has the lock, how long it waits is told as such.
struct TickLock {
    std::mutex& mu;
    explicit TickLock(std::mutex& m) : mu(m) {
        if (mu.try_lock()) return;
        PartOfFrame part("waiting for the network");
        mu.lock();
    }
    TickLock(const TickLock&) = delete;
    TickLock& operator=(const TickLock&) = delete;
    ~TickLock() { mu.unlock(); }
};

void SetStatus(const std::string& status) {
    std::lock_guard<std::mutex> lock(g_statusMutex);
    g_lastStatus = status;
}

void LogLine(const std::wstring& dir, const std::string& msg) {
    std::string prefix = scarlett::trace::FormatUtcPrefix(GetTickCount64());
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        g_logFile.Append(dir + L"\\scarlett_net.log", prefix + msg + "\n");
    }
    g_panel.Lines().Push(msg);
    SetStatus(msg);
}

/// From the thread of the game, which does not touch the disk: the worker writes it.
void LogFromGame(std::string line) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingTickLogs.push_back(std::move(line));
}

bool LoadSessionConfig(const std::wstring& dir, SessionConfig& outCfg) {
    std::wstring path = dir + L"\\scarlett_session.json";
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, path.c_str(), L"rb") != 0 || fp == nullptr) return false;
    std::string raw;
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) raw.append(buf, n);
    fclose(fp);

    outCfg.serverUrl = ExtractJsonString(raw, "serverUrl");
    outCfg.serverName = ExtractJsonString(raw, "serverName");
    outCfg.sessionToken = ExtractJsonString(raw, "sessionToken");
    outCfg.playerId = ExtractJsonString(raw, "playerId");
    outCfg.playerName = ExtractJsonString(raw, "playerName");
    outCfg.relayAddress = ExtractJsonString(raw, "relayAddress");
    outCfg.serverKeyHex = ExtractJsonString(raw, "serverKeyHex");
    outCfg.transportMode = ExtractJsonString(raw, "transportMode");
    outCfg.characterModel = ExtractJsonString(raw, "characterModel");
    outCfg.allowPause = ExtractJsonBool(raw, "allowPause", false);
    outCfg.serverAway = ExtractJsonBool(raw, "serverAway", false);
    // The rest may have been changed in the panel since this file was written.
    scarlett::panel::Values said;
    for (const char* name : scarlett::panel::kSettings)
        if (std::string value = scarlett::panel::ReadOne(raw, name); !value.empty() && value != "null") said[name] = std::move(value);
    g_panel.Base(said);
    const auto on = [](const char* name, bool otherwise) { return g_panel.Get(name, otherwise ? "true" : "false") == "true"; };
    outCfg.language = g_panel.Get("language");
    outCfg.keyChat = g_panel.Get("keyChat");
    outCfg.keyScoreboard = g_panel.Get("keyScoreboard");
    outCfg.keyCharacter = g_panel.Get("keyCharacter");
    outCfg.keyShop = g_panel.Get("keyShop");
    outCfg.padChat = g_panel.Get("padChat");
    outCfg.padScoreboard = g_panel.Get("padScoreboard");
    outCfg.padCharacter = g_panel.Get("padCharacter");
    outCfg.padShop = g_panel.Get("padShop");
    outCfg.padVoice = g_panel.Get("padVoice");
    outCfg.homeGuard = on("homeGuard", true);
    outCfg.textSize = (std::max)(100, (std::min)(130, std::atoi(g_panel.Get("textSize", "100").c_str())));
    outCfg.returnsAlone = on("returnsAlone", false);
    outCfg.voiceEnabled = on("voiceEnabled", true);
    outCfg.voicePushToTalk = on("voicePushToTalk", true);
    outCfg.keyVoicePtt = g_panel.Get("keyVoicePtt", "V");
    outCfg.keyVoiceRadio = g_panel.Get("keyVoiceRadio", "B");
    outCfg.voiceVolume = std::atoi(g_panel.Get("voiceVolume", "100").c_str());
    const double vRange = std::strtod(g_panel.Get("voiceRangeMeters", "35").c_str(), nullptr);
    outCfg.voiceRangeMeters = (std::isfinite(vRange) && vRange > 0.0) ? vRange : 35.0;
    scarlett::i18n::SetLanguageFromCode(outCfg.language);
    g_nametagOverlay.SetInputBinds(
        outCfg.keyChat, outCfg.keyScoreboard, outCfg.keyCharacter, outCfg.keyShop,
        outCfg.padChat, outCfg.padScoreboard, outCfg.padCharacter, outCfg.padShop, outCfg.padVoice);
    return !outCfg.serverUrl.empty() && !outCfg.sessionToken.empty();
}

uint64_t ResolveModelHash64(const std::string& rawName) {
    std::string name = TrimCopy(rawName);
    if (name.empty()) return 0;
    if (name.rfind("0x", 0) == 0 || name.rfind("0X", 0) == 0) {
        return std::strtoull(name.c_str(), nullptr, 16);
    }
    return scarlett::abi::MurmurHash3_x64_128_Lo(name.c_str());
}

void StartModelSpawn(
    uintptr_t base,
    const std::string& name,
    const scarlett::abi::Vec3& playerPos,
    float playerHeadingRad,
    ULONGLONG now,
    std::vector<std::string>& tickLogs,
    bool warpInto = false) {
    uint64_t hash = ResolveModelHash64(name);
    if (hash == 0 || !scarlett::abi::IsModelInCdImage64(base, hash)) {
        char buf[224];
        std::snprintf(
            buf,
            sizeof(buf),
            "Spawn failed: model '%s' (0x%llX) not in CDIMAGE",
            name.c_str(),
            static_cast<unsigned long long>(hash));
        tickLogs.push_back(buf);
        g_nametagOverlay.ShowToast(
            std::string(scarlett::i18n::Tr("Model not found: ", "Modelo no encontrado: ")) + name, 4000);
        return;
    }

    float spawnX = playerPos.x - std::sin(playerHeadingRad) * 4.5f;
    float spawnY = playerPos.y + std::cos(playerHeadingRad) * 4.5f;
    float spawnZ = playerPos.z + 0.3f;

    g_activeSpawn = PendingModelSpawn{};
    g_activeSpawn.active = true;
    g_activeSpawn.name = name;
    g_activeSpawn.modelHash = hash;
    g_activeSpawn.x = spawnX;
    g_activeSpawn.y = spawnY;
    g_activeSpawn.z = spawnZ;
    g_activeSpawn.heading = playerHeadingRad;
    g_activeSpawn.startMs = now;
    g_activeSpawn.warpInto = warpInto;
    scarlett::abi::RequestModel64(base, hash);

    char qBuf[224];
    std::snprintf(
        qBuf,
        sizeof(qBuf),
        "Queued spawn '%s' (model=0x%llX) at (%.1f, %.1f, %.1f)",
        name.c_str(),
        static_cast<unsigned long long>(hash),
        spawnX,
        spawnY,
        spawnZ);
    tickLogs.push_back(qBuf);
}

void TickPendingModelSpawn(
    uintptr_t base,
    scarlett::abi::NativeHandle localPed,
    int32_t activePedTaskTypeId,
    ULONGLONG now,
    std::vector<std::string>& tickLogs) {
    if (!g_activeSpawn.active) return;

    if (g_activeSpawn.asyncTaskPtr == 0) {
        if (scarlett::abi::ElapsedMs(now, g_activeSpawn.startMs) > 6000ULL) {
            tickLogs.push_back("Spawn timeout waiting for model: " + g_activeSpawn.name);
            g_nametagOverlay.ShowToast(
                std::string(scarlett::i18n::Tr("Spawn timeout: ", "Tiempo agotado al spawnear: ")) + g_activeSpawn.name, 3500);
            g_activeSpawn.active = false;
            return;
        }
        scarlett::abi::RequestModel64(base, g_activeSpawn.modelHash);
        if (!scarlett::abi::HasModelLoaded64(base, g_activeSpawn.modelHash)) return;
        if (activePedTaskTypeId < 0) return;

        uint64_t vehTask = scarlett::abi::CreateVehicleAsync(
            base,
            g_activeSpawn.modelHash,
            g_activeSpawn.x,
            g_activeSpawn.y,
            g_activeSpawn.z,
            g_activeSpawn.heading,
            activePedTaskTypeId);
        if (vehTask != 0) {
            g_activeSpawn.isVehicle = true;
            g_activeSpawn.asyncTaskPtr = vehTask;
            return;
        }

        uint64_t objTask = scarlett::abi::CreateObjectAsync(
            base,
            g_activeSpawn.modelHash,
            g_activeSpawn.x,
            g_activeSpawn.y,
            g_activeSpawn.z,
            activePedTaskTypeId);
        if (objTask != 0) {
            g_activeSpawn.isVehicle = false;
            g_activeSpawn.triedObjectFallback = true;
            g_activeSpawn.asyncTaskPtr = objTask;
            return;
        }

        char errBuf[224];
        std::snprintf(
            errBuf,
            sizeof(errBuf),
            "Spawn failed for '%s' (0x%llX): neither vehicle nor object",
            g_activeSpawn.name.c_str(),
            static_cast<unsigned long long>(g_activeSpawn.modelHash));
        tickLogs.push_back(errBuf);
        g_nametagOverlay.ShowToast(
            std::string(scarlett::i18n::Tr("Spawn failed: ", "Error al spawnear: ")) + g_activeSpawn.name, 4000);
        g_activeSpawn.active = false;
        return;
    }

    scarlett::abi::NativeHandle ent{};
    uint8_t state = 0;
    bool done = scarlett::abi::ReadCompletedPedTask(base, g_activeSpawn.asyncTaskPtr, ent, state);
    if (done && ent.IsValid()) {
        bool ownedElsewhere = (ent == localPed) ||
                              g_remotePeers.OwnsEntity(ent) ||
                              g_ambientSync.IsManagedAmbientEntity(ent) || g_entitySync.Knows(ent);
        uint64_t actualModel = (!ownedElsewhere && scarlett::abi::DoesEntityExist(base, ent))
            ? scarlett::abi::GetEntityModel(base, ent)
            : 0ULL;
        bool typeOk = !g_activeSpawn.isVehicle || scarlett::abi::IsModelAVehicle64(base, actualModel);
        if (ownedElsewhere || actualModel == 0 || !typeOk || actualModel != g_activeSpawn.modelHash) {
            char guardBuf[224];
            std::snprintf(
                guardBuf, sizeof(guardBuf),
                "[async-guard] Ignored recycled/mismatched admin spawn handle for '%s' (got=0x%llX isVeh=%d, expected=0x%llX)",
                g_activeSpawn.name.c_str(),
                static_cast<unsigned long long>(actualModel),
                g_activeSpawn.isVehicle ? 1 : 0,
                static_cast<unsigned long long>(g_activeSpawn.modelHash));
            tickLogs.push_back(guardBuf);
            g_activeSpawn.asyncTaskPtr = 0;
            return;
        }
        scarlett::abi::SetEntityAsMissionEntity(base, ent, true, true);
        if (g_activeSpawn.isVehicle) {
            if (g_spawnedVehicles.size() >= 16) {
                g_spawnedVehicles.erase(g_spawnedVehicles.begin());
            }
            g_spawnedVehicles.push_back(ent);
        }
        if (g_activeSpawn.isVehicle && g_activeSpawn.warpInto && localPed.IsValid()) {
            scarlett::abi::SetPedIntoVehicle(base, localPed, ent, -1);
        }
        char okBuf[256];
        std::snprintf(
            okBuf,
            sizeof(okBuf),
            "Spawned %s '%s' (model=0x%llX, handle=0x%llX:0x%llX, warp=%d)",
            g_activeSpawn.isVehicle ? "vehicle" : "object",
            g_activeSpawn.name.c_str(),
            static_cast<unsigned long long>(g_activeSpawn.modelHash),
            static_cast<unsigned long long>(ent.lo),
            static_cast<unsigned long long>(ent.hi),
            (g_activeSpawn.isVehicle && g_activeSpawn.warpInto) ? 1 : 0);
        tickLogs.push_back(okBuf);
        g_nametagOverlay.ShowToast(
            std::string(scarlett::i18n::Tr("Spawned: ", "Spawneado: ")) + g_activeSpawn.name, 3500);
        g_activeSpawn.active = false;
        return;
    }

    if (state == 6 || state == 7 || scarlett::abi::ElapsedMs(now, g_activeSpawn.startMs) > 6000ULL) {
        if (g_activeSpawn.isVehicle && !g_activeSpawn.triedObjectFallback && activePedTaskTypeId >= 0) {
            g_activeSpawn.triedObjectFallback = true;
            uint64_t objTask = scarlett::abi::CreateObjectAsync(
                base,
                g_activeSpawn.modelHash,
                g_activeSpawn.x,
                g_activeSpawn.y,
                g_activeSpawn.z,
                activePedTaskTypeId);
            if (objTask != 0) {
                g_activeSpawn.isVehicle = false;
                g_activeSpawn.asyncTaskPtr = objTask;
                return;
            }
        }
        char failBuf[224];
        std::snprintf(
            failBuf,
            sizeof(failBuf),
            "Spawn async failed for '%s' (state=%u)",
            g_activeSpawn.name.c_str(),
            static_cast<unsigned int>(state));
        tickLogs.push_back(failBuf);
        g_nametagOverlay.ShowToast(
            std::string(scarlett::i18n::Tr("Spawn failed: ", "Error al spawnear: ")) + g_activeSpawn.name, 3500);
        g_activeSpawn.active = false;
    }
}

bool IsMorphedTempPed(const scarlett::abi::NativeHandle& h) {
    if (!h.IsValid()) return false;
    for (const auto& t : g_morphedTempPeds) {
        if (t == h) return true;
    }
    return false;
}

void CleanupOldMorphedTempPeds(uintptr_t base, const scarlett::abi::NativeHandle& activePed) {
    for (auto it = g_morphedTempPeds.begin(); it != g_morphedTempPeds.end();) {
        if (*it != activePed && it->IsValid() && *it != g_originalProtagonistPed) {
            if (scarlett::abi::DoesEntityExist(base, *it)) {
                scarlett::abi::SafeDeletePed(base, *it);
            }
            it = g_morphedTempPeds.erase(it);
        } else {
            ++it;
        }
    }
}

bool FindClosestHumanNpc(
    uintptr_t base,
    scarlett::abi::NativeHandle selfPed,
    const scarlett::abi::Vec3& pos,
    scarlett::abi::NativeHandle& outNpc) {
    outNpc = scarlett::abi::NativeHandle{};
    static constexpr float kSearch[9][2] = {
        {0.0f, 0.0f},
        {10.0f, 0.0f}, {-10.0f, 0.0f}, {0.0f, 10.0f}, {0.0f, -10.0f},
        {24.0f, 24.0f}, {-24.0f, 24.0f}, {24.0f, -24.0f}, {-24.0f, -24.0f},
    };
    for (const auto& off : kSearch) {
        scarlett::abi::NativeHandle npc{};
        if (!scarlett::abi::GetClosestPed(base, pos.x + off[0], pos.y + off[1], pos.z, 25.0f, npc)) continue;
        if (!npc.IsValid() || npc == selfPed || IsMorphedTempPed(npc) || g_remotePeers.OwnsPed(npc)) continue;
        int32_t maxHp = scarlett::abi::GetPedMaxHealth(base, npc);
        int32_t hp = scarlett::abi::GetEntityHealth(base, npc);
        if (maxHp < 100 || hp < 80) continue;
        uint64_t m = scarlett::abi::GetEntityModel(base, npc);
        if (m != 0) {
            outNpc = npc;
            return true;
        }
    }
    return false;
}

void DeleteMorphedTempPed(uintptr_t base, scarlett::abi::NativeHandle ped) {
    if (!base || !ped.IsValid() || ped == g_originalProtagonistPed) return;
    for (auto it = g_morphedTempPeds.begin(); it != g_morphedTempPeds.end();) {
        if (*it == ped) it = g_morphedTempPeds.erase(it);
        else ++it;
    }
    if (scarlett::abi::DoesEntityExist(base, ped)) {
        scarlett::abi::ClearPedTasksImmediately(base, ped);
        scarlett::abi::SetBlockingOfNonTemporaryEvents(base, ped, true);
        scarlett::abi::FreezeEntityPosition(base, ped, true);
        scarlett::abi::SetEntityInvincible(base, ped, true);
        scarlett::abi::SafeDeletePed(base, ped);
    }
}

void StartMorphToModel(
    uintptr_t base,
    scarlett::abi::NativeHandle curPed,
    uint64_t modelHash,
    const std::string& label,
    const scarlett::abi::Vec3& pos,
    float heading,
    ULONGLONG now,
    scarlett::abi::NativeHandle copyOutfitSrc = {},
    bool quiet = false) {
    if (scarlett::abi::IsPedInAnyVehicle(base, curPed)) {
        g_nametagOverlay.ShowToast(
            scarlett::i18n::Tr("Exit vehicle first to swap character", "Baja del veh\xC3\xAD" "culo para cambiar de personaje"), 3500);
        return;
    }
    if (modelHash == 0 ||
        !scarlett::abi::IsModelInCdImage64(base, modelHash) ||
        !scarlett::abi::IsModelAPed64(base, modelHash)) {
        g_nametagOverlay.ShowToast(
            scarlett::i18n::Tr("Character model not found", "Modelo de personaje no encontrado"), 3500);
        return;
    }
    if (g_pendingMorph.phase != PlayerMorphPhase::None &&
        g_pendingMorph.spawnedPed.IsValid() &&
        g_pendingMorph.spawnedPed != curPed &&
        g_pendingMorph.spawnedPed != g_originalProtagonistPed &&
        !g_pendingMorph.isRestore) {
        DeleteMorphedTempPed(base, g_pendingMorph.spawnedPed);
    }
    scarlett::abi::RequestModel64(base, modelHash);
    g_pendingMorph = PendingPlayerMorph{};
    g_pendingMorph.phase = PlayerMorphPhase::RequestingModel;
    g_pendingMorph.modelHash = modelHash;
    g_pendingMorph.label = label;
    g_pendingMorph.startMs = now;
    g_pendingMorph.lastReqModelMs = now;
    g_pendingMorph.oldPed = curPed;
    g_pendingMorph.copyOutfitFromPed = copyOutfitSrc;
    g_pendingMorph.targetPos = pos;
    g_pendingMorph.targetHeading = heading;
    g_pendingMorph.isRestore = false;
    g_pendingMorph.oldPedSettled = false;
    g_pendingMorph.quiet = quiet;

    if (!quiet) g_nametagOverlay.ShowToast(
        std::string(scarlett::i18n::Tr("Loading ", "Cargando ")) + label + "...", 2500);
}

void TrySubmitPendingAsyncOnMatchingProgram(
    uintptr_t base,
    int32_t cachedPedTaskId,
    ULONGLONG now,
    std::vector<std::string>& tickLogs) {
    if (cachedPedTaskId < 0) return;

    if (g_pendingMorph.phase == PlayerMorphPhase::RequestingModel && g_pendingMorph.asyncTaskPtr == 0) {
        if (!scarlett::abi::HasModelLoaded64(base, g_pendingMorph.modelHash)) {
            if (scarlett::abi::ElapsedMs(now, g_pendingMorph.lastReqModelMs) >= 50ULL) {
                scarlett::abi::RequestModel64(base, g_pendingMorph.modelHash);
                g_pendingMorph.lastReqModelMs = now;
            }
        } else {
            uint64_t taskPtr = scarlett::abi::CreatePedOutfitAsync(
                base,
                g_pendingMorph.modelHash,
                g_pendingMorph.targetPos.x + 1.2f,
                g_pendingMorph.targetPos.y,
                g_pendingMorph.targetPos.z,
                g_pendingMorph.targetHeading,
                cachedPedTaskId);
            if (taskPtr == 0) {
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("Failed to spawn morph ped", "Error al crear modelo"), 3500);
                tickLogs.push_back("CreatePedOutfitAsync returned 0 for morph -> " + g_pendingMorph.label);
                g_pendingMorph = PendingPlayerMorph{};
            } else {
                g_pendingMorph.asyncTaskPtr = taskPtr;
                g_pendingMorph.phase = PlayerMorphPhase::WaitingSpawn;
            }
        }
    }

    if (g_activeSpawn.active && g_activeSpawn.asyncTaskPtr == 0 &&
        scarlett::abi::HasModelLoaded64(base, g_activeSpawn.modelHash)) {
        uint64_t vehTask = scarlett::abi::CreateVehicleAsync(
            base,
            g_activeSpawn.modelHash,
            g_activeSpawn.x,
            g_activeSpawn.y,
            g_activeSpawn.z,
            g_activeSpawn.heading,
            cachedPedTaskId);
        if (vehTask != 0) {
            g_activeSpawn.isVehicle = true;
            g_activeSpawn.asyncTaskPtr = vehTask;
        } else {
            uint64_t objTask = scarlett::abi::CreateObjectAsync(
                base,
                g_activeSpawn.modelHash,
                g_activeSpawn.x,
                g_activeSpawn.y,
                g_activeSpawn.z,
                cachedPedTaskId);
            if (objTask != 0) {
                g_activeSpawn.isVehicle = false;
                g_activeSpawn.triedObjectFallback = true;
                g_activeSpawn.asyncTaskPtr = objTask;
            }
        }
    }
}

void TickPendingPlayerMorph(
    uintptr_t base,
    scarlett::abi::NativeHandle curPed,
    const scarlett::abi::Vec3& pos,
    float heading,
    int32_t activePedTaskTypeId,
    ULONGLONG now,
    std::vector<std::string>& tickLogs) {
    if (g_pendingMorph.phase == PlayerMorphPhase::None) return;

    if (scarlett::abi::ElapsedMs(now, g_pendingMorph.startMs) > 10000ULL) {
        if (g_pendingMorph.isRestore && g_originalProtagonistPed.IsValid() &&
            curPed != g_originalProtagonistPed &&
            scarlett::abi::DoesEntityExist(base, g_originalProtagonistPed)) {
            ParkStoryProtagonist(base, g_originalProtagonistPed);
        }
        if (g_pendingMorph.spawnedPed.IsValid() && g_pendingMorph.spawnedPed != g_originalProtagonistPed &&
            !g_pendingMorph.isRestore && scarlett::abi::DoesEntityExist(base, g_pendingMorph.spawnedPed)) {
            DeleteMorphedTempPed(base, g_pendingMorph.spawnedPed);
        }
        g_nametagOverlay.ShowToast(
            scarlett::i18n::Tr("Character load timed out", "Tiempo agotado al cargar personaje"), 3500);
        tickLogs.push_back("Player morph timed out -> " + g_pendingMorph.label);
        g_pendingMorph = PendingPlayerMorph{};
        return;
    }

    if (g_pendingMorph.phase == PlayerMorphPhase::RequestingModel) {
        scarlett::abi::RequestModel64(base, g_pendingMorph.modelHash);
        g_pendingMorph.lastReqModelMs = now;
        if (activePedTaskTypeId < 0) return;
        if (!scarlett::abi::HasModelLoaded64(base, g_pendingMorph.modelHash)) return;

        uint64_t taskPtr = scarlett::abi::CreatePedOutfitAsync(
            base, g_pendingMorph.modelHash, pos.x + 1.2f, pos.y, pos.z, heading, activePedTaskTypeId);
        if (taskPtr == 0) {
            g_nametagOverlay.ShowToast(
                scarlett::i18n::Tr("Failed to spawn morph ped", "Error al crear modelo"), 3500);
            tickLogs.push_back("CreatePedOutfitAsync returned 0 -> " + g_pendingMorph.label);
            g_pendingMorph = PendingPlayerMorph{};
            return;
        }
        g_pendingMorph.targetPos = pos;
        g_pendingMorph.targetHeading = heading;
        g_pendingMorph.asyncTaskPtr = taskPtr;
        g_pendingMorph.phase = PlayerMorphPhase::WaitingSpawn;
        return;
    }

    if (g_pendingMorph.phase == PlayerMorphPhase::WaitingSpawn) {
        scarlett::abi::NativeHandle newPed{};
        uint8_t state = 0;
        if (!scarlett::abi::ReadCompletedPedTask(base, g_pendingMorph.asyncTaskPtr, newPed, state)) {
            if (state == 6 || state == 7) {
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("Character async task failed", "Error al crear personaje"), 3500);
                tickLogs.push_back("CreatePedOutfitAsync failed state=" + std::to_string(state));
                g_pendingMorph = PendingPlayerMorph{};
            }
            return;
        }
        if (!newPed.IsValid() ||
            newPed == curPed ||
            !scarlett::abi::DoesEntityExist(base, newPed) ||
            g_remotePeers.OwnsEntity(newPed) ||
            g_ambientSync.IsManagedAmbientEntity(newPed) || g_entitySync.Knows(newPed)) {
            tickLogs.push_back("[async-guard] Ignored invalid/owned ped handle during morph -> " + g_pendingMorph.label);
            g_pendingMorph.asyncTaskPtr = 0;
            g_pendingMorph.phase = PlayerMorphPhase::RequestingModel;
            return;
        }
        uint64_t actualMorphModel = scarlett::abi::GetEntityModel(base, newPed);
        if (actualMorphModel == 0 ||
            !scarlett::abi::IsModelAPed64(base, actualMorphModel) ||
            actualMorphModel != g_pendingMorph.modelHash) {
            char mBuf[224];
            std::snprintf(
                mBuf, sizeof(mBuf),
                "[async-guard] Ignored recycled/mismatched morph ped handle (got=0x%llX, expected=0x%llX)",
                static_cast<unsigned long long>(actualMorphModel),
                static_cast<unsigned long long>(g_pendingMorph.modelHash));
            tickLogs.push_back(mBuf);
            g_pendingMorph.asyncTaskPtr = 0;
            g_pendingMorph.phase = PlayerMorphPhase::RequestingModel;
            return;
        }

        scarlett::abi::FreezeEntityPosition(base, newPed, true);
        scarlett::abi::SetEntityCollision(base, newPed, false, false, false);
        scarlett::abi::ClearPedTasksImmediately(base, newPed);
        scarlett::abi::SetEntityVisible(base, newPed, true);
        scarlett::abi::SetEntityAsMissionEntity(base, newPed, true, true);
        if (g_pendingMorph.copyOutfitFromPed.IsValid() &&
            scarlett::abi::DoesEntityExist(base, g_pendingMorph.copyOutfitFromPed)) {
            CopyOutfitBetweenPeds(base, g_pendingMorph.copyOutfitFromPed, newPed);
        }

        if (!g_originalProtagonistPed.IsValid() && !IsMorphedTempPed(curPed)) {
            g_originalProtagonistPed = curPed;
        }

        g_pendingMorph.oldPed = curPed;
        g_pendingMorph.spawnedPed = newPed;
        g_pendingMorph.targetPos = pos;
        g_pendingMorph.targetHeading = heading;
        if (!scarlett::abi::ChangePlayerToPed(base, newPed, true, false, false)) {
            DeleteMorphedTempPed(base, newPed);
            g_nametagOverlay.ShowToast(
                scarlett::i18n::Tr("Engine refused character swap", "El juego rechaz\xC3\xB3 el cambio"), 3500);
            tickLogs.push_back("ChangePlayerToPed refused morph -> " + g_pendingMorph.label);
            g_pendingMorph = PendingPlayerMorph{};
            return;
        }
        g_pendingMorph.phase = PlayerMorphPhase::WaitingSwap;
        return;
    }

    if (g_pendingMorph.phase == PlayerMorphPhase::WaitingSwap) {
        if (curPed != g_pendingMorph.spawnedPed) return;

        if (!g_pendingMorph.oldPedSettled) {
            const scarlett::abi::NativeHandle oldPed = g_pendingMorph.oldPed;
            if (oldPed.IsValid() && oldPed != curPed && scarlett::abi::DoesEntityExist(base, oldPed)) {
                if (oldPed == g_originalProtagonistPed) {
                    ParkStoryProtagonist(base, oldPed);
                } else if (IsMorphedTempPed(oldPed)) {
                    DeleteMorphedTempPed(base, oldPed);
                }
            }
            g_pendingMorph.oldPedSettled = true;
        }

        if (!g_pendingMorph.isRestore && curPed != g_originalProtagonistPed && !IsMorphedTempPed(curPed)) {
            g_morphedTempPeds.push_back(curPed);
        }

        scarlett::abi::SetEntityCoordsNoOffset(
            base, curPed, g_pendingMorph.targetPos.x, g_pendingMorph.targetPos.y, g_pendingMorph.targetPos.z);
        scarlett::abi::SetEntityHeading(base, curPed, g_pendingMorph.targetHeading);
        if (!g_charStudio.IsActive()) {
            scarlett::abi::FreezeEntityPosition(base, curPed, false);
        }
        scarlett::abi::SetEntityCollision(base, curPed, true, true, false);
        scarlett::abi::ResetEntityAlpha(base, curPed);
        scarlett::abi::SetEntityVisible(base, curPed, true);
        CleanupOldMorphedTempPeds(base, curPed);

        uint64_t actualModel = scarlett::abi::GetEntityModel(base, curPed);
        uint64_t reportedModel = (actualModel != 0) ? actualModel : g_pendingMorph.modelHash;
        char hexStr[32];
        std::snprintf(hexStr, sizeof(hexStr), "0x%llX", static_cast<unsigned long long>(reportedModel));
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            g_overrideCharacterModel = g_pendingMorph.isRestore ? "" : hexStr;
        }
        std::string toastMsg = g_pendingMorph.isRestore
            ? scarlett::i18n::Tr("Protagonist restored", "Protagonista restaurado")
            : (std::string(scarlett::i18n::Tr("Character: ", "Personaje: ")) + g_pendingMorph.label);
        if (!g_pendingMorph.quiet) {
            g_nametagOverlay.ShowToast(toastMsg, 3500);
            g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, toastMsg);
        }
        char settledBuf[256];
        std::snprintf(
            settledBuf,
            sizeof(settledBuf),
            "Applied real ChangePlayerToPed -> %s (req=0x%llX, actual=%s, old=0x%llX, new=0x%llX, orig=0x%llX)",
            g_pendingMorph.label.c_str(),
            static_cast<unsigned long long>(g_pendingMorph.modelHash),
            hexStr,
            static_cast<unsigned long long>(g_pendingMorph.oldPed.lo),
            static_cast<unsigned long long>(curPed.lo),
            static_cast<unsigned long long>(g_originalProtagonistPed.lo));
        tickLogs.push_back(settledBuf);
        if (g_pendingMorph.isRestore) {
            g_originalProtagonistPed = scarlett::abi::NativeHandle{};
        }
        g_pendingMorph = PendingPlayerMorph{};
    }
}

/// Jason or Lucia for a resource: the one that the story has, and not a copy with the same looks, that has other clothes and another name for the game.
bool BecomeLead(uintptr_t base, scarlett::abi::NativeHandle ped, uint64_t model, ULONGLONG now) {
    const scarlett::abi::Vec3 pos = scarlett::abi::GetEntityCoords(base, ped);
    const float heading = scarlett::abi::GetEntityHeading(base, ped);
    scarlett::abi::NativeHandle lead{};
    const scarlett::abi::NativeHandle original = g_originalProtagonistPed;
    for (const scarlett::abi::NativeHandle& one : {original, scarlett::abi::GetPartnerPed(base), g_parkedLead})
        if (!lead.IsValid() && one.IsValid() && one != ped && scarlett::abi::DoesEntityExist(base, one) && scarlett::abi::GetEntityModel(base, one) == model) lead = one;
    if (lead.IsValid()) {
        UnparkStoryProtagonist(base, lead);
        scarlett::abi::SetEntityCoordsNoOffset(base, lead, pos.x, pos.y, pos.z);
        scarlett::abi::SetEntityHeading(base, lead, heading);
        if (!scarlett::abi::ChangePlayerToPed(base, lead, lead == original, false, false)) { ParkStoryProtagonist(base, lead); return false; }
    } else {
        g_allowPartnerSwapUntilMs.store(now + 8000ULL, std::memory_order_release);
        scarlett::abi::ChangePlayerPersCharAsync(base, model == kLuciaModel ? kLuciaCharacter : kJasonCharacter);
    }
    g_leadSwap.Begin(model, now);
    g_leadSwapOld = ped;
    g_leadSwapAt = pos;
    g_leadSwapHeading = heading;
    return true;
}

void TickLeadSwap(uintptr_t base, scarlett::abi::NativeHandle ped, ULONGLONG now, std::vector<std::string>& tickLogs) {
    if (!g_leadSwap.Busy()) return;
    const uint64_t model = scarlett::abi::GetEntityModel(base, ped);
    const LeadSwap::Now is = g_leadSwap.Step(model, now);
    if (is == LeadSwap::Now::Late) tickLogs.push_back("[character] the game did not change to the other lead");
    if (is != LeadSwap::Now::Done) return;
    // The other one of the two waits out of sight. Whoever was from the street is not needed any more.
    scarlett::abi::NativeHandle other{};
    for (const scarlett::abi::NativeHandle& one : {g_leadSwapOld, g_originalProtagonistPed, g_parkedLead})
        if (!other.IsValid() && one.IsValid() && one != ped && !IsMorphedTempPed(one) && scarlett::abi::DoesEntityExist(base, one) && IsLeadModel(scarlett::abi::GetEntityModel(base, one))) other = one;
    g_originalProtagonistPed = scarlett::abi::NativeHandle{};
    if (other.IsValid()) ParkStoryProtagonist(base, other);
    g_parkedLead = other;
    CleanupOldMorphedTempPeds(base, ped);
    scarlett::abi::SetEntityCoordsNoOffset(base, ped, g_leadSwapAt.x, g_leadSwapAt.y, g_leadSwapAt.z);
    scarlett::abi::SetEntityHeading(base, ped, g_leadSwapHeading);
    scarlett::abi::FreezeEntityPosition(base, ped, false);
    scarlett::abi::SetEntityCollision(base, ped, true, true, false);
    scarlett::abi::ResetEntityAlpha(base, ped);
    scarlett::abi::SetEntityVisible(base, ped, true);
    {
        const TickLock lock(g_stateMutex);
        g_overrideCharacterModel.clear();
        g_localAppearance.baseType = model == kLuciaModel ? "lucia" : "jason";
        g_localAppearance.modelHash.clear();
        g_localAppearance.catItems.clear();  // they were of the other one
    }
    g_pendingSendAppearance.store(true);
    tickLogs.push_back(model == kLuciaModel ? "[character] a resource: the player is Lucia" : "[character] a resource: the player is Jason");
}

void ExecuteAdminCommandsOnTick(
    uintptr_t base,
    scarlett::abi::NativeHandle ped,
    const scarlett::abi::Vec3& pos,
    float heading,
    int32_t activePedTaskTypeId,
    ULONGLONG now,
    const std::vector<PendingAdminCmd>& cmds,
    std::vector<std::string>& tickLogs) {
    for (const PendingAdminCmd& cmd : cmds) {
        switch (cmd.kind) {
            case CmdKind::Teleport: {
                scarlett::abi::NativeHandle target = scarlett::abi::IsPedInAnyVehicle(base, ped)
                    ? scarlett::abi::GetVehiclePedIsIn(base, ped)
                    : ped;
                if (!target.IsValid()) target = ped;
                scarlett::abi::SetEntityCoordsNoOffset(base, target, cmd.x, cmd.y, cmd.z);
                g_ambientSync.SetGracePeriod(now + 1500ULL);
                char buf[160];
                std::snprintf(buf, sizeof(buf), "Executed teleport -> (%.1f, %.1f, %.1f)", cmd.x, cmd.y, cmd.z);
                tickLogs.push_back(buf);
                g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Teleported", "Teletransportado"), 2500);
                break;
            }
            case CmdKind::SetMoney: {
                scarlett::abi::SetPedMoney(base, ped, cmd.intVal);
                char buf[128];
                std::snprintf(buf, sizeof(buf), "Updated ped cash -> $%d", cmd.intVal);
                tickLogs.push_back(buf);
                if (!cmd.silent) {
                    g_nametagOverlay.ShowToast(
                        std::string(scarlett::i18n::Tr("Cash updated: $", "Dinero actualizado: $")) + std::to_string(cmd.intVal), 3500);
                }
                break;
            }
            case CmdKind::Wanted: {
                if (cmd.intVal <= 0) {
                    scarlett::abi::ClearPlayerWantedLevel(base, ped);
                    scarlett::abi::SetPlayerWantedLevel(base, ped, 0);
                    scarlett::abi::SetPoliceIgnorePlayer(base, ped, true);
                    g_clearWantedGraceUntilMs.store(now + 6000);
                    g_wasWantedSuppressed.store(true);
                    tickLogs.push_back("Cleared player wanted level (0★ + 6s police grace)");
                    g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Wanted level cleared", "Estrellas limpiadas (0\xE2\x98\x85)"), 3000);
                    g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Wanted,
                        scarlett::i18n::Tr("Wanted level cleared (0\xE2\x98\x85)", "B\xC3\xBAsqueda limpia (0\xE2\x98\x85)"));
                } else {
                    g_neverWanted.store(false);
                    g_clearWantedGraceUntilMs.store(0);
                    g_wasWantedSuppressed.store(false);
                    scarlett::abi::SetPoliceIgnorePlayer(base, ped, false);
                    scarlett::police::ThePolice().Ask(cmd.intVal);
                    tickLogs.push_back("Set player wanted level -> " + std::to_string(cmd.intVal));
                    g_nametagOverlay.ShowToast(
                        std::string(scarlett::i18n::Tr("Wanted level: ", "Nivel de b\xC3\xBAsqueda: ")) + std::to_string(cmd.intVal) + "\xE2\x98\x85", 3500);
                    g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Wanted,
                        std::string(scarlett::i18n::Tr("Wanted level: ", "B\xC3\xBAsqueda: ")) + std::to_string(cmd.intVal) + "\xE2\x98\x85");
                }
                break;
            }
            case CmdKind::NeverWanted: {
                if (cmd.flagVal) {
                    g_neverWanted.store(true);
                    g_wasWantedSuppressed.store(true);
                    scarlett::abi::SetMaxWantedLevel(base, 0);
                    scarlett::abi::ClearPlayerWantedLevel(base, ped);
                    scarlett::abi::SetPlayerWantedLevel(base, ped, 0);
                    scarlett::abi::SetPoliceIgnorePlayer(base, ped, true);
                    tickLogs.push_back("Never Wanted mode -> ON");
                    g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Never Wanted: ON", "Sin Polic\xC3\xAD" "a: ON"), 3500);
                    g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Wanted,
                        scarlett::i18n::Tr("Never Wanted enabled", "Sin Polic\xC3\xAD" "a activado"));
                } else {
                    g_neverWanted.store(false);
                    g_clearWantedGraceUntilMs.store(0);
                    g_wasWantedSuppressed.store(false);
                    scarlett::abi::SetPoliceIgnorePlayer(base, ped, false);
                    tickLogs.push_back("Never Wanted mode -> OFF");
                    g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Never Wanted: OFF", "Sin Polic\xC3\xAD" "a: OFF"), 3500);
                    g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Wanted,
                        scarlett::i18n::Tr("Never Wanted disabled", "Sin Polic\xC3\xAD" "a desactivado"));
                }
                break;
            }
            case CmdKind::ClearVehicles: {
                int removedCount = 0;
                for (scarlett::abi::NativeHandle& veh : g_spawnedVehicles) {
                    if (veh.IsValid() && scarlett::abi::DoesEntityExist(base, veh)) {
                        scarlett::abi::SafeDeleteVehicle(base, veh);
                        ++removedCount;
                    }
                }
                g_spawnedVehicles.clear();
                tickLogs.push_back("Cleared spawned vehicles: count=" + std::to_string(removedCount));
                g_nametagOverlay.ShowToast(
                    std::string(scarlett::i18n::Tr("Cleared ", "Borrados ")) + std::to_string(removedCount) +
                    scarlett::i18n::Tr(" vehicles", " veh\xC3\xAD" "culos"), 3500);
                g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info,
                    std::string(scarlett::i18n::Tr("Despawned ", "Eliminados ")) + std::to_string(removedCount) +
                    scarlett::i18n::Tr(" spawned vehicle(s)", " veh\xC3\xAD" "culo(s) spawneado(s)"));
                break;
            }
            case CmdKind::SetCharacter: {
                uint64_t hash = ResolveModelHash64(cmd.textVal);
                StartMorphToModel(base, ped, hash, cmd.textVal, pos, heading, now);
                tickLogs.push_back("Queued real player morph -> " + cmd.textVal);
                break;
            }
            case CmdKind::Heal: {
                int32_t maxHp = scarlett::abi::GetPedMaxHealth(base, ped);
                if (maxHp <= 0) maxHp = 200;
                scarlett::abi::SetEntityHealth(base, ped, maxHp);
                scarlett::abi::SetPedArmour(base, ped, 100.0f);
                tickLogs.push_back("Healed player ped + full armor (hp=" + std::to_string(maxHp) + ")");
                g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Healed + Full Armor", "Curado + Blindaje m\xC3\xA1x."), 3500);
                break;
            }
            case CmdKind::GodMode: {
                g_godMode.store(cmd.flagVal);
                g_lastGodPed = ped;
                scarlett::abi::SetEntityInvincible(base, ped, cmd.flagVal);
                g_godGiven = cmd.flagVal;
                tickLogs.push_back(cmd.flagVal ? "God Mode ON" : "God Mode OFF");
                g_nametagOverlay.ShowToast(cmd.flagVal
                    ? scarlett::i18n::Tr("God Mode ON", "Modo Dios ON")
                    : scarlett::i18n::Tr("God Mode OFF", "Modo Dios OFF"), 3500);
                break;
            }
            case CmdKind::RepairVehicle: {
                if (scarlett::abi::IsPedInAnyVehicle(base, ped)) {
                    scarlett::abi::NativeHandle veh = scarlett::abi::GetVehiclePedIsIn(base, ped);
                    if (veh.IsValid()) {
                        scarlett::abi::SetVehicleFixed(base, veh);
                        tickLogs.push_back("Repaired player vehicle");
                        g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Vehicle repaired", "Veh\xC3\xAD" "culo reparado"), 3500);
                        break;
                    }
                }
                tickLogs.push_back("Repair vehicle skipped: player not in a vehicle");
                g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Not in a vehicle", "No est\xC3\xA1s en un veh\xC3\xAD" "culo"), 3000);
                break;
            }
            case CmdKind::SpawnEntity: {
                StartModelSpawn(base, cmd.textVal, pos, heading, now, tickLogs, cmd.flagVal);
                break;
            }
            case CmdKind::GiveItem: {
                std::string rawName = cmd.textVal.empty() ? cmd.subVal : cmd.textVal;
                std::string low = ToLowerCopy(TrimCopy(rawName));
                int32_t qty = (cmd.intVal > 0) ? cmd.intVal : 1;

                if (low == "medkit" || low == "medkit_pack" || low == "heal" || low == "first_aid_kit") {
                    int32_t maxHp = scarlett::abi::GetPedMaxHealth(base, ped);
                    if (maxHp <= 0) maxHp = 200;
                    scarlett::abi::SetEntityHealth(base, ped, maxHp);
                    if (low == "medkit_pack") {
                        scarlett::abi::SetPedArmour(base, ped, 100.0f);
                    }
                    tickLogs.push_back("Used medkit -> restored full health (" + std::to_string(maxHp) + ")");
                    g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Health restored", "Salud restaurada"), 3000);
                    break;
                }
                if (low == "armour_vest" || low == "armor_vest" || low == "armor" || low == "armour" || low == "vest") {
                    scarlett::abi::SetPedArmour(base, ped, 100.0f);
                    tickLogs.push_back("Equipped armor vest -> full armor (100)");
                    g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Armor restored", "Blindaje restaurado"), 3000);
                    break;
                }
                if (low == "repair_kit" || low == "repair") {
                    if (scarlett::abi::IsPedInAnyVehicle(base, ped)) {
                        scarlett::abi::NativeHandle veh = scarlett::abi::GetVehiclePedIsIn(base, ped);
                        if (veh.IsValid()) {
                            scarlett::abi::SetVehicleFixed(base, veh);
                            tickLogs.push_back("Used repair_kit -> vehicle repaired");
                            g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Vehicle repaired", "Veh\xC3\xAD" "culo reparado"), 3000);
                            break;
                        }
                    }
                    tickLogs.push_back("repair_kit skipped: not in vehicle");
                    g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Get in a vehicle first", "S\xC3\xBA" "bete primero a un veh\xC3\xAD" "culo"), 3000);
                    break;
                }
                if (low == "ammo" || low == "refill") {
                    bool ok = scarlett::abi::RefillAmmoCurrentWeapon(base, ped);
                    tickLogs.push_back(ok ? "Refilled current weapon ammo" : "Refill ammo returned false");
                    g_nametagOverlay.ShowToast(ok
                        ? scarlett::i18n::Tr("Ammo refilled", "Munici\xC3\xB3n recargada")
                        : scarlett::i18n::Tr("No weapon equipped", "Ning\xC3\xBAn arma equipada"), 3000);
                    break;
                }
                if (low == "infinite_ammo" || low == "infammo") {
                    scarlett::abi::SetPedInfiniteAmmoAll(base, ped, true);
                    tickLogs.push_back("Enabled infinite ammo for player ped");
                    g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Infinite ammo ON", "Munici\xC3\xB3n infinita ON"), 3500);
                    break;
                }
                if (low == "money" || low == "cash") {
                    uint32_t cur = scarlett::abi::GetPedMoney(base, ped);
                    int32_t next = static_cast<int32_t>(cur) + qty;
                    scarlett::abi::SetPedMoney(base, ped, next);
                    tickLogs.push_back("Added cash +$" + std::to_string(qty) + " (total $" + std::to_string(next) + ")");
                    g_nametagOverlay.ShowToast("+$" + std::to_string(qty), 3000);
                    break;
                }

                const std::string matchedWeapon = TrimCopy(rawName);
                uint32_t wHash = scarlett::weapons::Named(rawName);
                if (wHash != 0 && !scarlett::abi::IsWeaponValid(base, wHash)) wHash = 0;

                if (wHash != 0) {
                    if (activePedTaskTypeId < 0) {
                        tickLogs.push_back("Give weapon skipped: waiting for Task<Ped> scrProgram (" + matchedWeapon + ")");
                        g_nametagOverlay.ShowToast(scarlett::i18n::Tr("The game is not ready to give weapons yet: ask for it again", "El juego a\xC3\xBAn no est\xC3\xA1 listo para dar armas: p\xC3\xAD" "delo otra vez"), 5000);
                        break;
                    }
                    int32_t ammo = (qty > 1) ? qty : 120;
                    uint64_t asyncW = scarlett::abi::GiveWeaponToPedAsync(base, ped, wHash, ammo, activePedTaskTypeId);
                    char wBuf[224];
                    std::snprintf(
                        wBuf,
                        sizeof(wBuf),
                        "Give weapon '%s' (0x%08X, ammo=%d, async=0x%llX)",
                        matchedWeapon.c_str(),
                        wHash,
                        ammo,
                        static_cast<unsigned long long>(asyncW));
                    tickLogs.push_back(wBuf);
                    g_nametagOverlay.ShowToast(
                        std::string(scarlett::i18n::Tr("Weapon: ", "Arma: ")) + matchedWeapon, 3500);
                    break;
                }

                uint64_t modelHash = ResolveModelHash64(rawName);
                if (modelHash != 0 && scarlett::abi::IsModelInCdImage64(base, modelHash)) {
                    StartModelSpawn(base, rawName, pos, heading, now, tickLogs);
                    break;
                }

                char unBuf[224];
                std::snprintf(
                    unBuf,
                    sizeof(unBuf),
                    "Give item ignored: '%s' is neither a valid weapon hash nor CDIMAGE model",
                    rawName.c_str());
                tickLogs.push_back(unBuf);
                g_nametagOverlay.ShowToast(
                    std::string(scarlett::i18n::Tr("Unknown item: ", "\xC3\x8Dtem desconocido: ")) + rawName, 3500);
                break;
            }
        }
    }
}

/// Whether the server wants that the plugin draws that part, or a resource draws its own.
bool DrawsPart(uint32_t part) { return (g_scripts.Hud() & part) != 0; }

void ApplyHudParts() {
    using namespace scarlett::script;
    g_nametagOverlay.SetParts(DrawsPart(kHudChat), DrawsPart(kHudList), DrawsPart(kHudShop));
    g_remotePeers.SetBlipsWanted(DrawsPart(kHudBlips));
    g_voiceEngine.SetWanted(DrawsPart(kHudVoice));
    g_voiceEngine.SetManners(g_snet2.Agreed(scarlett::net::kCapVoiceManners));
}

bool LiveMenusOn() { return g_liveMenus.load() && g_sessionActive.load() && g_gameplayReady.load(); }

DWORD WINAPI WorldKeeperThread(LPVOID) {
    while (g_running.load()) {
        const bool keep = LiveMenusOn();
        g_worldKeeper.Step(keep, GetTickCount64());
        Sleep(keep ? 1 : 50);
    }
    g_worldKeeper.Step(false, GetTickCount64());
    return 0;
}

/// The special ability slows the world down and makes its player faster in exchange, so with others it is not used.
/// By control and not by key, it is the same for every device; the second part is for whatever gets through.
void KeepAbilityOff(uintptr_t base) {
    using scarlett::backend::StoryPurgeController;
    scarlett::abi::DisableControlAction(base, 0, StoryPurgeController::kCtrlAbility, false);
    scarlett::abi::DisableControlAction(base, 0, StoryPurgeController::kCtrlAbilityPc, false);
    const scarlett::abi::NativeHandle ped = scarlett::abi::GetLocalPlayerPed(base);
    for (int32_t slot = 0; slot < 2; ++slot)
        if (scarlett::abi::EndSpecialAbility(base, ped, slot)) g_worldKeeper.AbilityEnded(slot);
}

/// Once per frame, before the usual passes move the copies.
void StepFullSync(uintptr_t base, ULONGLONG now) {
    using scarlett::live::LiveSync;
    if (g_cleanupPeersRequested.load()) return;
    LiveSync::Frame f;
    f.base = base;
    f.now = now;
    f.ped = scarlett::abi::GetLocalPlayerPed(base);
    if (!f.ped.IsValid()) return;
    f.pos = scarlett::abi::GetEntityCoords(base, f.ped, true);
    if (scarlett::abi::IsPedInAnyVehicle(base, f.ped)) f.vehicle = scarlett::abi::GetVehiclePedIsIn(base, f.ped);
    f.immortal = g_godMode.load();
    const int32_t hour = g_currentWorldHour.load();
    f.night = hour >= 20 || hour < 6;
    f.postures = g_snet2.Agreed(scarlett::net::kCapPosture);
    f.people = g_snet2.Agreed(scarlett::net::kCapNpcPosture);
    f.talking = g_remotePeers.Speaking();
    f.talks = g_voiceEngine.TalkingNow(now);
    const LiveSync::Result r = g_live.Step(f, g_live.On() ? g_remotePeers.LivePeers(base, now) : std::vector<scarlett::live::PeerView>{});
    g_remotePeers.SetFullSync(g_live.On());
    g_remotePeers.SetCatchUp(g_live.CatchesUp());
    g_remotePeers.SetHolds(r.holds);
    g_remotePeers.SetPosed(r.posed);
    g_remotePeers.SetBoards(r.boards);
    if (!r.again.empty()) g_remotePeers.MakeAgain(r.again);
    for (const scarlett::abi::Vec3& at : r.blasts) g_remotePeers.SetBlast(at, now);
    for (const LiveSync::Wound& w : r.wounds) g_nametagOverlay.ShowDamageFlash(w.amount, "NPC");
    std::vector<std::string> logs = g_live.TakeLogs();
    for (std::string& line : g_frames.TakeLines()) logs.push_back(std::move(line));
    if (logs.empty()) return;
    const TickLock lock(g_stateMutex);
    g_pendingTickLogs.insert(g_pendingTickLogs.end(), logs.begin(), logs.end());
}

/// What a session puts in the game itself, and the game keeps until somebody says otherwise.
void GiveBackTheGame(uintptr_t base, scarlett::abi::NativeHandle ped) {
    scarlett::abi::SetMaxWantedLevel(base, scarlett::police::kMostStars);
    scarlett::abi::SetCreateRandomCops(base, true);
    if (std::exchange(g_clockStopped, false)) scarlett::abi::PauseClock(base, false);
    if (!ped.IsValid()) return;
    scarlett::abi::SetPoliceIgnorePlayer(base, ped, false);
    if (std::exchange(g_godGiven, false)) scarlett::abi::SetEntityInvincible(base, ped, false);
}

/// Nothing of the others stays in the world. The vehicle where this player sits is not taken away.
void CleanUpSession(uintptr_t base) {
    const scarlett::abi::NativeHandle ped = scarlett::abi::GetLocalPlayerPed(base);
    const scarlett::abi::NativeHandle inside = ped.IsValid() && scarlett::abi::IsPedInAnyVehicle(base, ped)
        ? scarlett::abi::GetVehiclePedIsIn(base, ped) : scarlett::abi::NativeHandle{};
    GiveBackTheGame(base, ped);
    g_remotePeers.CleanupAll(base, inside, ped);
    g_ambientSync.CleanupAll(base);
    g_live.CleanupAll(base);
    g_entitySync.CleanupAll(base);
    CleanupOldMorphedTempPeds(base, ped);
    g_pendingMorph = PendingPlayerMorph{};
    g_leadSwap.Forget();
    if (const auto other = std::exchange(g_parkedLead, {}); other.IsValid() && other != ped) UnparkStoryProtagonist(base, other);
    g_spawnedVehicles.clear();
    g_nametagOverlay.Update({});
}

// What the scripts of the server need from the rest of the plugin.
scarlett::script::ScriptGame::Hooks ScriptHooks() {
    scarlett::script::ScriptGame::Hooks h;
    h.changeModel = [](uint64_t model) {
        const uintptr_t base = g_gameBase.load();
        const auto ped = scarlett::abi::GetLocalPlayerPed(base);
        if (!ped.IsValid() || g_charStudio.IsActive() || scarlett::abi::IsPedInAnyVehicle(base, ped) || g_pendingMorph.phase != PlayerMorphPhase::None || g_leadSwap.Busy()) return false;
        if (!scarlett::abi::IsModelInCdImage64(base, model) || !scarlett::abi::IsModelAPed64(base, model)) return false;
        if (IsLeadModel(model)) return BecomeLead(base, ped, model, GetTickCount64());
        StartMorphToModel(base, ped, model, "script", scarlett::abi::GetEntityCoords(base, ped), scarlett::abi::GetEntityHeading(base, ped), GetTickCount64(), {}, true);
        return g_pendingMorph.phase != PlayerMorphPhase::None;
    };
    h.changing = [] { return g_pendingMorph.phase != PlayerMorphPhase::None || g_leadSwap.Busy(); };
    h.menu = [] { return g_scriptMenuOpen; };
    h.framed = [] { return g_d3d12Overlay.IsInstalled(); };
    h.studio = [] { return g_charStudio.IsActive() || g_pendingOpenStudio.load(); };
    h.dark = [](bool on) { g_d3d12Overlay.SetPagesLast(on); };
    h.sticks = [](double* axes) {
        ScarlettXInputState st{};
        if (!PollPad(st)) return false;
        const SHORT raw[4] = {st.Gamepad.sThumbLX, st.Gamepad.sThumbLY, st.Gamepad.sThumbRX, st.Gamepad.sThumbRY};
        for (int i = 0; i < 4; ++i) axes[i] = (std::max)(-1.0, raw[i] / 32767.0);
        return true;
    };
    h.taken = [](scarlett::abi::NativeHandle e) { return g_ambientSync.IsManagedAmbientEntity(e) || IsMorphedTempPed(e); };
    h.made = [](scarlett::abi::NativeHandle e, scarlett::script::SpawnKind kind) {
        if (kind != scarlett::script::SpawnKind::Vehicle) return;
        if (g_spawnedVehicles.size() >= 32) g_spawnedVehicles.erase(g_spawnedVehicles.begin());
        g_spawnedVehicles.push_back(e);  // the traffic of before leaves it alone
    };
    h.language = [] { return std::string(scarlett::i18n::Code()); };
    h.voice = [] {
        scarlett::script::VoiceNow v;
        int channel = -1;
        g_voiceEngine.GetLocalHudState(GetTickCount64(), v.on, v.muted, channel, v.key);
        v.talking = channel >= 0;
        v.open = g_voiceEngine.OpenMic();
        v.level = g_voiceEngine.MicLevel();
        return v;
    };
    h.tones = [](const std::map<std::string, scarlett::script::VoiceTone>& tones) {
        std::unordered_map<std::string, scarlett::voice::VoiceEngine::Tone> all;
        for (const auto& t : tones) all[t.first] = {t.second.volume, t.second.radio};
        g_voiceEngine.SetTones(std::move(all));
    };
    h.gate = [](bool open) { g_voiceEngine.SetGate(open); };
    h.talk = [] { g_voiceEngine.HoldTalk(GetTickCount64()); };
    h.presence = [](const scarlett::script::Presence& p) { g_discord.Show(p); };
    h.tied = [](const std::set<std::string>& ids) { g_live.SetTied(ids); };
    h.play = [](scarlett::abi::NativeHandle who, std::shared_ptr<const scarlett::motion::Motion> what, const scarlett::motion::Places& where, const scarlett::motion::How& how) { return g_live.Play(who, std::move(what), where, how); };
    h.stopPlay = [](scarlett::abi::NativeHandle who, double fadeMs) { g_live.StopPlay(who, fadeMs); };
    h.plays = [](scarlett::abi::NativeHandle who, scarlett::motion::Moving& out) { return g_live.Plays(who, out); };
    h.told = [](const std::string& line) { g_panel.Lines().Push(line, "told"); };
    return h;
}

// The player decides whether a server may write in their Discord. It is kept in a file: on until they say no.
void AllowDiscord(const std::wstring& modDir, bool on) {
    const std::wstring path = modDir + L"\\scarlett_discord_off.txt";
    if (on) DeleteFileW(path.c_str());
    else if (HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); f != INVALID_HANDLE_VALUE) CloseHandle(f);
    g_discord.Allow(on);
}

/// What is written when the game falls (CrashLog.h). Kept in a file: on until they say no.
void WriteFalls(const std::wstring& modDir, bool on) {
    const std::wstring path = modDir + L"\\scarlett_crashlog_off.txt";
    if (!on) {
        if (HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); f != INVALID_HANDLE_VALUE) CloseHandle(f);
        scarlett::crash::Close();
        return;
    }
    DeleteFileW(path.c_str());
    scarlett::crash::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag, &PlainNameOfCall);
}

/// It does nothing else: when the game stops, the other threads may be waiting for something that it has.
DWORD WINAPI CrashThread(LPVOID) {
    namespace crash = scarlett::crash;
    crash::Watch watch;
    ULONGLONG keptMs = 0, tasksMs = GetTickCount64();
    bool told = false;
    uint32_t tasks = 0;
    while (g_running.load()) {
        const ULONGLONG now = GetTickCount64();
        const uintptr_t base = scarlett::calls::Base();
        if (now >= keptMs + 5000) {
            keptMs = now;
            crash::Keep();
            crash::KnowModules(base);
            if (base != 0 && !watch.Sees()) {
                watch.Use(crash::BeatOf(base));
                if (!std::exchange(told, true)) LogLine(g_crashDir, watch.Sees() ? "[crash] watching the main loop of the game" : "[crash] another build: a game that stops is not noticed");
            }
        }
        if (now >= tasksMs + 300000) {
            tasksMs = now;
            if (const uint32_t n = scarlett::calls::TasksInOrder(); n != std::exchange(tasks, n)) {
                char line[120];
                std::snprintf(line, sizeof(line), "[tasks] %u in order so far, the longest wait %.2f ms", n, scarlett::calls::LongestWaitMs());
                LogLine(g_crashDir, line);
            }
        }
        if (base != 0) {
            const auto phase = scarlett::abi::IsLoadingScreenActive(base) ? crash::Phase::Loading : scarlett::abi::IsInGameplay(base) ? crash::Phase::Playing : crash::Phase::Title;
            crash::Now().phase.store(static_cast<int>(phase));
        }
        if (const std::string line = watch.Step(now); !line.empty()) LogLine(g_crashDir, line);
        Sleep(250);
    }
    return 0;
}

/// From the script thread, every two seconds.
void CountForFalls(uintptr_t base, ULONGLONG now) {
    static ULONGLONG s_atMs = 0;
    if (now < s_atMs + 2000) return;
    s_atMs = now;
    const scarlett::abi::NativeHandle ped = scarlett::abi::GetLocalPlayerPed(base);
    if (!ped.IsValid()) return;
    const auto c = g_entitySync.CrowdAround(base, scarlett::abi::GetEntityCoords(base, ped, true));
    scarlett::crash::State& s = scarlett::crash::Now();
    s.cars.store(c.cars); s.people.store(c.people); s.carCopies.store(c.carCopies); s.peopleCopies.store(c.peopleCopies);
    s.players.store(static_cast<int>(g_remotePeers.LivePeers(base, now).size()) + 1);
    static_assert(std::size(s.room) == scarlett::room::kCounts);
    for (size_t i = 0; i < std::size(s.room); ++i)
        if (const scarlett::room::Count c = scarlett::room::TheRoom().Now(i); c.Known()) s.room[i].store(static_cast<uint64_t>(c.most) << 32 | static_cast<uint32_t>(c.used));
}

/// The server writes it in its log, so that whoever runs it knows why a player left. Once.
void TellFall() {
    if (!g_fell.Any() || !g_snet2.IsConnected() || !g_scripts.Tell("crash", "the last time the game closed by itself: " + g_fell.what.substr(0, 200))) return;
    if (!g_fell.stack.empty()) g_scripts.Tell("crash", g_fell.stack);
    g_fell = {};
    scarlett::crash::Told();
    LogLine(g_crashDir, "[crash] the server knows about the last fall");
}

/// "/bug <text>": what the player says, with what was going on.
void SaveBug(const std::wstring& modDir, const SessionConfig& cfg, const std::string& words) {
    namespace i18n = scarlett::i18n;
    if (words.empty()) {
        g_nametagOverlay.ShowToast(i18n::Tr("Write what happened after /bug", "Escribe detr\xC3\xA1s de /bug qu\xC3\xA9 ha pasado"), 5000);
        return;
    }
    LocalSnapshot me{};
    { std::lock_guard<std::mutex> lock(g_stateMutex); me = g_localState; }
    scarlett::crash::State& s = scarlett::crash::Now();
    char facts[400];
    std::snprintf(facts, sizeof(facts), "place=%.2f, %.2f, %.2f\r\nheading=%.1f\r\nvehicle=0x%llX\r\nhealth=%d\r\nplayers=%d\r\ncars=%d people=%d copies=%d/%d\r\nplugin=%s\r\nphase=%s\r\n",
        me.x, me.y, me.z, me.heading, static_cast<unsigned long long>(me.vehicleModel), me.health, s.players.load(), s.cars.load(), s.people.load(), s.carCopies.load(), s.peopleCopies.load(),
        scarlett::net::Snet2ClientSession::kClientTag, scarlett::crash::PhaseName(s.phase.load()));
    LogLine(modDir, "[bug] " + words);
    const std::wstring name = scarlett::bug::Save(modDir, words, std::string(facts) + "server=" + cfg.serverName + "\r\n", GetTickCount64());
    g_nametagOverlay.ShowToast(name.empty() ? i18n::Tr("The report could not be saved", "No se ha podido guardar el informe")
                                            : i18n::Tr("Saved. It goes in the ZIP that the launcher makes with Export logs", "Guardado. Va en el ZIP que crea el launcher al exportar los registros"), 6000);
}

/// The icons of the resources in the phone of the game, and its screen while a page can be in it.
void StepGamePhone() {
    scarlett::phone::PhoneApps::Step();
    scarlett::phone::PhoneGlass::Step(g_d3d12Overlay.IsInstalled() && scarlett::phone::PhoneApps::Inside());
    scarlett::picture::PictureStore::The().Step(g_gameBase.load(), GetTickCount64());
    scarlett::game::ObjectScreens::The().Step(GetTickCount64());
    g_scriptGame.KeepModels(GetTickCount64());
}

/// The weather of the server, and the way from one to the next. In the thread of the game.
class SkyOfServer {
public:
    void Take(uintptr_t base, const PendingWorldEnv& env) {
        base_ = base;
        const char* to = scarlett::weather::Of(env.weather);
        const char* from = env.weatherOver != 0 && !deaf_ && g_entitySync.HasPart(scarlett::live::kPartSky) ? scarlett::weather::Of(env.weatherFrom) : nullptr;
        blend_.Take(from, to ? to : "clear", env.weatherSince, env.weatherOver);
        const int place = PlaceOf(to ? to : "clear");
        if (said_ == env.weather && (place >= -1) == read_) return;
        if (said_ != env.weather) checks_ = 0;
        said_ = env.weather;
        read_ = place >= -1;
        LogFromGame("[weather] the server says " + env.weather + (from ? ", " + std::to_string(env.weatherOver / 1000) + " s from " + env.weatherFrom : "") + ": the game gets " + (to ? to : "clear") +
                    (place >= 0 ? ", number " + std::to_string(place) + " of its list" : place == -1 ? ", which it does not know" : ", and its list cannot be read: " + scarlett::abi::WeatherLists(base_)));
    }

    void Step(uintptr_t base, uint64_t now) {
        base_ = base;
        const auto put = blend_.Step(now);
        if (!put) return;
        const int from = PlaceOf(put->from), to = PlaceOf(put->to);
        if (put->at >= 1.0f || from < 0 || to < 0) {
            scarlett::abi::SetWeatherType(base, put->to);
            last_ = {-1, -1};
            return;
        }
        // What was put the last time has to be still there.
        if (last_.first == from && last_.second == to && checks_ < kChecks && ++checks_ == kChecks) {
            deaf_ = !scarlett::abi::WeatherIs(base, from, to);
            LogFromGame(deaf_ ? "[weather] the game does not keep a mix of two: from here on it changes at once" : "[weather] the game goes little by little from one to the next");
            if (deaf_) { blend_.Take(nullptr, put->to, 0, 0); return; }
        }
        scarlett::game::SetCurrWeatherState(base, scarlett::weather::HashOf(put->from), scarlett::weather::HashOf(put->to), put->at, false);
        last_ = {from, to};
    }

    void Forget() { blend_.Forget(); last_ = {-1, -1}; }

private:
    static constexpr int kChecks = 5;
    int PlaceOf(const char* name) const { return scarlett::abi::WeatherPlace(base_, scarlett::weather::HashOf(name)); }
    scarlett::weather::Blend blend_;
    std::string said_;
    std::pair<int, int> last_{-1, -1};
    int checks_ = 0;
    bool deaf_ = false, read_ = false;
    uintptr_t base_ = 0;
} g_sky;

/// What the steering wheel of this player, if there is one, has to know of the car: it drives only while this goes on saying so.
static void TellWheel(uintptr_t base, ULONGLONG now, scarlett::abi::NativeHandle vehicle, int32_t nativeSeat) {
    using scarlett::game::Ride;
    auto& desk = scarlett::wheel::Wheel::The().TheDesk();
    if (!desk.Wants()) return;
    static scarlett::abi::NativeHandle s_car{};
    static Ride s_ride = Ride::Unknown;
    static uint64_t s_number = 0;
    static float s_heading = 0;
    static double s_ms = 0;
    scarlett::wheel::Drive d;
    d.ms = now;
    if (!(vehicle == s_car)) { s_car = vehicle; s_ride = vehicle.IsValid() ? scarlett::game::RideOf(base, vehicle) : Ride::Unknown; ++s_number; s_ms = 0; }
    // A plane is not flown with a steering wheel. What is not known is a car of a mod.
    if (!vehicle.IsValid() || nativeSeat != -1 || scarlett::game::Flies(s_ride) || s_ride == Ride::Train) { desk.Tell(d); return; }
    d.driving = true;
    d.car = s_number;
    d.menu = g_scriptMenuOpen || g_controlsLocked.load();
    const scarlett::abi::Vec3 v = scarlett::abi::GetEntityVelocity(base, vehicle);
    const float heading = scarlett::abi::GetEntityHeading(base, vehicle), s = std::sin(heading), c = std::cos(heading);
    d.speed = c * v.y - s * v.x;
    d.side = c * v.x + s * v.y;
    const double at = PreciseMs(), since = at - s_ms;
    if (s_ms != 0 && since > 1.0 && since < 200.0) d.yaw = -std::remainder(heading - s_heading, 6.2831853f) / static_cast<float>(since / 1000.0);
    s_heading = heading;
    s_ms = at;
    if (scarlett::game::Pedals p; scarlett::game::HasPedals(s_ride) && scarlett::game::ReadPedals(base, vehicle, p)) d.steer = -p.steer;
    d.air = !scarlett::game::Floats(s_ride) && scarlett::game::IsEntityInAir(base, vehicle);
    desk.Tell(d);
}

/// In the turn of each script, also without a session: what the resources changed in the scripts and in the shops of the game is given back then.
void StepStory(uintptr_t base, void* scrVmContext) {
    const ULONGLONG now = GetTickCount64();
    const bool up = g_sessionActive.load() && g_gameplayReady.load() && !scarlett::abi::IsLoadingScreenActive(base);
    scarlett::story::StoryScripts::Turn(base, scrVmContext, up && g_entitySync.HasPart(scarlett::live::kPartStory), now);
    scarlett::doors::TheDesk().Step(base, up && g_entitySync.HasPart(scarlett::live::kPartDoors), now);
    scarlett::story::StoryScripts::Frame(base, now);
    if (!scarlett::shops::ThePrices().Idle()) scarlett::shops::ThePrices().Step(scarlett::shops::Prices::Table(base), now);
}

/// The session ended with the one who makes a character in the studio: it goes back to where it was. Nothing else lets it go.
void LeaveStudio(uintptr_t base) {
    static ULONGLONG s_lastMs = 0;
    const ULONGLONG now = GetTickCount64();
    if (now < s_lastMs + 14 || !g_gameplayReady.load() || scarlett::abi::IsLoadingScreenActive(base)) return;
    s_lastMs = now;
    g_remotePeers.SetStudioIsolation(false);
    g_charStudio.RequestExitToWorld(false);
    std::vector<std::string> lines;
    g_charStudio.Tick(base, scarlett::abi::GetLocalPlayerPed(base), false, now, lines);
    if (!g_charStudio.IsActive()) g_charStudio.ConsumeWorldRestoreFlag();
    const TickLock lock(g_stateMutex);
    g_pendingTickLogs.insert(g_pendingTickLogs.end(), lines.begin(), lines.end());
}

void OnGameTick(uintptr_t base, void* scrVmContext) {
    static bool s_leftClean = false;
    if (!g_running.load()) return;
    scarlett::crash::ThisIsTheGame();
    if (static ULONGLONG s_triedMs = 0; GetTickCount64() >= s_triedMs + 2000) { s_triedMs = GetTickCount64(); scarlett::Tried::Step(s_triedMs); }
    StepStory(base, scrVmContext);
    if (!g_sessionActive.load()) {
        // The player left: the scripts stop now, and undo what they did, not when the next session begins.
        if (g_scripts.Active() && g_scriptGame.NewFrame(base, GetTickCount64())) g_scripts.Step(GetTickCount64());
        // Its phone may be out, with icons of a server that is not there any more.
        static ULONGLONG s_phoneMs = 0;
        if (const ULONGLONG at = GetTickCount64(); at >= s_phoneMs + 50) {
            s_phoneMs = at;
            StepGamePhone();
            // What was being made when the session ended would stay in the world.
            g_entitySync.StepAlone(base);
            g_scriptGame.StepSpawns(base, -1, at);
        }
        if (g_live.On()) g_live.CleanupAll(base);
        if (g_charStudio.IsActive()) LeaveStudio(base);
        // With the chat or the shop open when the session ended, the player stayed without controls.
        if (g_controlsLocked.exchange(false)) scarlett::abi::SetPlayerControl(base, true, 0);
        if (!s_leftClean && g_cleanupPeersRequested.load() && g_gameplayReady.load() &&
            !scarlett::abi::IsLoadingScreenActive(base) && scarlett::abi::IsInGameplay(base)) {
            CleanUpSession(base);  // the request stays: the next session begins with another one, as always
            s_leftClean = true;
        }
        return;
    }
    s_leftClean = false;
    RestOfFrame rest;

    g_sawFirstTick.store(true);

    ULONGLONG now = GetTickCount64();
    void* curProg = scarlett::abi::GetScriptProgram(scrVmContext);
    const uintptr_t curProgAddr = reinterpret_cast<uintptr_t>(curProg);

    if (curProg != nullptr) {
        const uintptr_t cachedProg = g_pedTaskProgram.load();
        if (cachedProg != 0 && curProgAddr == cachedProg) {
            g_lastMatchingProgMs.store(now);
        }

        const bool urgentAsyncPending =
            (g_pendingMorph.phase == PlayerMorphPhase::RequestingModel) ||
            (g_activeSpawn.active && g_activeSpawn.asyncTaskPtr == 0) ||
            g_remotePeers.HasPendingAsyncWork() ||
            g_ambientSync.HasPendingSpawns() || g_entitySync.WantsToCreate() || g_live.WantsToCreate();
        const ULONGLONG staleProgMs = urgentAsyncPending ? 400ULL : 1500ULL;
        const bool needInitial = (g_pedTaskTypeId.load() < 0);
        const bool progSwitchedLongAgo =
            (!needInitial && curProgAddr != cachedProg &&
             scarlett::abi::ElapsedMs(now, g_lastMatchingProgMs.load()) >= staleProgMs);
        static scarlett::share::WithoutTasks s_without;
        const uint32_t groups = scarlett::abi::TypeGroupsOf(curProg);
        if ((needInitial || progSwitchedLongAgo) && g_lastScannedProgram.load() != curProgAddr && !s_without.Known(curProgAddr, groups, now)) {
            PartOfFrame part("looking for the tasks");
            g_lastScannedProgram.store(curProgAddr);
            scarlett::abi::PedTaskTypeInfo info{};
            if (scarlett::abi::FindPedTaskTypeId(base, curProg, info) >= 0) {
                char buf[320];
                std::snprintf(
                    buf,
                    sizeof(buf),
                    "Resolved Task<Ped> typeId=%d on scrProgram=0x%llX (hash=0x%llX, gc=0x%llX, kind=%u, payload=0x%X, align=%u, pad=%u, gcSpan=0x%llX, redir=%d)",
                    info.typeId,
                    static_cast<unsigned long long>(curProgAddr),
                    static_cast<unsigned long long>(info.typeHash),
                    static_cast<unsigned long long>(info.gcWord),
                    info.kind,
                    static_cast<unsigned int>(info.payloadSize),
                    static_cast<unsigned int>(info.alignShift),
                    static_cast<unsigned int>(info.pad),
                    static_cast<unsigned long long>(info.gcSpan),
                    info.wasRedirected ? 1 : 0);
                {
                    const TickLock lock(g_stateMutex);
                    g_pedTaskLogMsg = buf;
                }
                g_pedTaskProgram.store(curProgAddr);
                g_pedTaskTypeId.store(info.typeId);
                g_lastMatchingProgMs.store(now);
                g_hasPedTaskLog.store(true);
            } else {
                s_without.Remember(curProgAddr, groups, now);
                std::unique_lock<std::mutex> lock(g_stateMutex, std::try_to_lock);
                if (lock.owns_lock() && info.totalTypesScanned > g_lastScanDiag.totalTypesScanned) {
                    g_lastScanDiag = info;
                }
            }
        }
    }

    const int32_t cachedPedTaskId = g_pedTaskTypeId.load();
    const uintptr_t cachedPedTaskProg = g_pedTaskProgram.load();

    // Submit pending Task<Ped> / Vehicle / Object requests right on the matching scrProgram tick,
    // before the 50 ms gameplay cadence throttle, so morphs and spawns never miss their host script.
    if (g_gameplayReady.load() && curProgAddr != 0 && curProgAddr == cachedPedTaskProg && cachedPedTaskId >= 0) {
        PartOfFrame asking("asking the game");
        std::vector<std::string> fastLogs;
        if (!g_ambientSync.HasActiveSpawnTask() && !g_entitySync.HasActiveTask()) {
            TrySubmitPendingAsyncOnMatchingProgram(base, cachedPedTaskId, now, fastLogs);
        }
        const bool localAsyncBusy =
            (g_pendingMorph.phase == PlayerMorphPhase::RequestingModel ||
             g_pendingMorph.phase == PlayerMorphPhase::WaitingSpawn) ||
            g_activeSpawn.active;
        const bool allowPeerSpawns =
            !localAsyncBusy && !g_ambientSync.HasActiveSpawnTask() && !g_entitySync.HasActiveTask();
        scarlett::abi::NativeHandle fastPed = scarlett::abi::GetLocalPlayerPed(base);
        if (fastPed.IsValid()) {
            scarlett::abi::Vec3 fastPos = scarlett::abi::GetEntityCoords(base, fastPed, true);
            uint64_t fastModel = scarlett::abi::GetEntityModel(base, fastPed);
            g_remotePeers.TrySubmitPendingSpawnsOnMatchingProgram(
                base, fastPed, fastPos, fastModel, now, cachedPedTaskId, allowPeerSpawns);
        }
        const bool allowAmbientSpawns =
            !g_charStudio.IsActive() && !localAsyncBusy && !g_remotePeers.HasPendingAsyncWork();
        if (!g_charStudio.IsActive() && !localAsyncBusy && !g_ambientSync.HasActiveSpawnTask() &&
            !g_remotePeers.HasTaskInFlight()) {
            PartOfFrame part("creating");
            // One at a time while a player waits for a copy: with several, there would always be one on its way before theirs.
            g_entitySync.Create(base, cachedPedTaskId, g_remotePeers.HasPendingAsyncWork() ? 1 : 5);
            g_live.Create(base, now, cachedPedTaskId);
        }
        if (allowAmbientSpawns && !g_entitySync.HasActiveTask()) {
            g_ambientSync.TrySubmitSpawnsOnMatchingProgram(base, now, cachedPedTaskId, allowAmbientSpawns);
        }
        if (!fastLogs.empty()) {
            std::unique_lock<std::mutex> lock(g_stateMutex, std::try_to_lock);
            if (lock.owns_lock()) {
                g_pendingTickLogs.insert(g_pendingTickLogs.end(), fastLogs.begin(), fastLogs.end());
            }
        }
    }

    if (g_gameplayReady.load() && g_ambientSync.HasActiveSpawnTask()) {
        scarlett::abi::NativeHandle pollPed = scarlett::abi::GetLocalPlayerPed(base);
        if (pollPed.IsValid()) {
            scarlett::abi::NativeHandle pollVeh{};
            if (scarlett::abi::IsPedInAnyVehicle(base, pollPed)) {
                pollVeh = scarlett::abi::GetVehiclePedIsIn(base, pollPed);
            }
            std::vector<scarlett::abi::NativeHandle> pollExcl;
            g_remotePeers.CollectActiveEntityHandles(pollExcl);
            g_entitySync.CollectHandles(pollExcl);
            pollExcl.insert(pollExcl.end(), g_spawnedVehicles.begin(), g_spawnedVehicles.end());
            if (g_originalProtagonistPed.IsValid()) pollExcl.push_back(g_originalProtagonistPed);
            
            if (g_parkedLead.IsValid()) pollExcl.push_back(g_parkedLead);
            for (const auto& tp : g_morphedTempPeds) {
                if (tp.IsValid()) pollExcl.push_back(tp);
            }
            scarlett::abi::NativeHandle partnerPoll = scarlett::abi::GetPartnerPed(base);
            if (partnerPoll.IsValid()) pollExcl.push_back(partnerPoll);
            g_ambientSync.PollPendingSpawnsOnly(base, pollPed, pollVeh, now, pollExcl);
        }
    }

    // Enforce gameplay input lock & anti-pause on every script tick (before 50ms throttle)
    // so overlays never trigger game inputs/phone and Esc/P/Start cannot freeze online play.
    if (g_gameplayReady.load()) {
        if (g_nametagOverlay.IsInputCaptured()) {
            scarlett::abi::SetPlayerControl(base, false, 0);
            g_controlsLocked.store(true);
        } else if (g_controlsLocked.exchange(false)) {
            scarlett::abi::SetPlayerControl(base, true, 0);
        }
        g_backend.Invoker().DrainTick(base);
        if (g_scriptGame.NewFrame(base, now)) {
            { PartOfFrame part("tables"); scarlett::room::TheRoom().Look(base, now); }
            const scarlett::calls::SlowCall slow = scarlett::calls::TakeSlowest();
            g_frames.Frame(PreciseMs(), slow.rva == 0 ? std::string() : NameOfCall(slow.rva), slow.ms);
            scarlett::share::TheShare().Frame(now);
            { PartOfFrame part("full sync"); StepFullSync(base, now); }
            { PartOfFrame part("scripts"); g_scripts.Step(now); }
            { PartOfFrame part("phone"); StepGamePhone(); }
            { PartOfFrame part("for a fall"); CountForFalls(base, now); }
            ApplyHudParts();
        }
        const bool liveMenus = LiveMenusOn() && g_worldKeeper.Ready();
        if (liveMenus) KeepAbilityOff(base);
        g_scriptMenuOpen = g_worldKeeper.ScriptsRan(now) && liveMenus;
        g_nametagOverlay.SetGameMenuOpen(g_scriptMenuOpen);
        {
            PartOfFrame part("pause and story");
            bool pauseNotice = false;
            const ULONGLONG swapUntil = g_allowPartnerSwapUntilMs.load(std::memory_order_acquire);
            const bool allowSwap = (swapUntil != 0 && now < swapUntil);
            const uint32_t authCash = static_cast<uint32_t>(std::clamp<int64_t>(g_econCash.load(), 0, 2000000000LL));
            g_backend.TickOnlinePauseAndStoryPurge(
                g_gameplayReady.load(),
                g_studioActiveAtomic.load(),
                g_allowPause.load(),
                allowSwap,
                authCash,
                g_profileRestoredToGame.load(),
                now,
                pauseNotice);
            if (pauseNotice && !liveMenus) {
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("Online: World stays live in pause", "Online: El mundo sigue en vivo en pausa"),
                    2500);
            }
        }

        // ScarlettSync Phase 2 & 3: apply server-authoritative population multipliers (or force 0.0
        // when this client is an Area Host follower or inside Character Creator Studio).
        // With the entity registry it depends on who holds the map cell where the player is.
        const bool hostSuppress = g_ambientSync.ShouldSuppressLocalAmbient(now);
        const bool studioSuppress = g_studioActiveAtomic.load();
        const bool vehSuppress = studioSuppress ||
            (g_entitySync.HandlesTraffic() ? g_entitySync.SuppressVehicles() : hostSuppress);
        const bool ambSuppress = studioSuppress ||
            (g_entitySync.HandlesPeds() ? g_entitySync.SuppressPeds() : hostSuppress);
        const float tDens = vehSuppress ? 0.0f : g_scriptGame.TrafficHere(g_targetTrafficDensity.load()) * g_entitySync.ShareOfCars() * scarlett::room::TheRoom().ShareOfCars();
        const float pDens = ambSuppress ? 0.0f : g_scriptGame.PeopleHere(g_targetPedDensity.load()) * g_entitySync.ShareOfPeds() * scarlett::room::TheRoom().ShareOfPeople();
        if (tDens < 0.999f || tDens > 1.001f) {
            scarlett::abi::SetVehicleDensityMultiplierThisFrame(base, tDens);
            scarlett::abi::SetRandomVehicleDensityMultiplierThisFrame(base, tDens);
            scarlett::abi::SetParkedVehicleDensityMultiplierThisFrame(base, tDens);
        }
        if (pDens < 0.999f || pDens > 1.001f) {
            scarlett::abi::SetPedDensityMultiplierThisFrame(base, pDens);
            scarlett::abi::SetScenarioPedDensityMultiplierThisFrame(base, pDens);
        }
        const bool wantCops = g_scriptGame.PoliceHere(g_randomCopsEnabled.load()) && !g_neverWanted.load() && !ambSuppress;
        if (wantCops != g_lastRandomCopsApplied.load() ||
            scarlett::abi::ElapsedMs(now, g_lastCopsApplyMs.load()) >= 2000ULL) {
            g_lastRandomCopsApplied.store(wantCops);
            g_lastCopsApplyMs.store(now);
            scarlett::abi::SetCreateRandomCops(base, wantCops);
        }
    } else if (g_controlsLocked.exchange(false)) {
        scarlett::abi::SetPlayerControl(base, true, 0);
    }

    // Fast visual pass (~60 Hz): smooth vehicle/foot interpolation, 3D W2S nametags & carjack-to-passenger guard.
    ULONGLONG prevVis = g_lastVisualSampleMs.load();
    if (g_gameplayReady.load() && scarlett::abi::ElapsedMs(now, prevVis) >= 14ULL) {
        g_lastVisualSampleMs.store(now);
        scarlett::abi::NativeHandle fastPed = scarlett::abi::GetLocalPlayerPed(base);
        if (fastPed.IsValid()) {
            scarlett::abi::Vec3 fastPos = scarlett::abi::GetEntityCoords(base, fastPed, true);
            uint64_t fastModel64 = scarlett::abi::GetEntityModel(base, fastPed);
            scarlett::abi::NativeHandle fastVeh{};
            int32_t fastNativeSeat = scarlett::abi::kNativeNoSeat;
            if (scarlett::abi::IsPedInAnyVehicle(base, fastPed)) {
                fastVeh = scarlett::abi::GetVehiclePedIsIn(base, fastPed);
                fastNativeSeat = scarlett::abi::GetSeatPedIsUsing(base, fastPed);
            }
            { PartOfFrame part("steering wheel"); TellWheel(base, now, fastVeh, fastNativeSeat); }
            std::vector<scarlett::abi::NativeHandle> ambExcludedForPeers;
            g_ambientSync.CollectManagedEntityHandles(ambExcludedForPeers);
            g_entitySync.CollectHandles(ambExcludedForPeers);
            ambExcludedForPeers.insert(ambExcludedForPeers.end(), g_spawnedVehicles.begin(), g_spawnedVehicles.end());
            if (g_originalProtagonistPed.IsValid()) ambExcludedForPeers.push_back(g_originalProtagonistPed);
            
            if (g_parkedLead.IsValid()) ambExcludedForPeers.push_back(g_parkedLead);
            for (const auto& tp : g_morphedTempPeds) {
                if (tp.IsValid()) ambExcludedForPeers.push_back(tp);
            }
            g_remotePeers.PollPendingAsyncFast(
                base, fastPed, fastVeh, fastModel64, fastNativeSeat, now, ambExcludedForPeers);
            std::string fastSelfId;
            {
                const TickLock lock(g_stateMutex);
                fastSelfId = g_localPlayerId;
            }
            std::vector<scarlett::abi::NativeHandle> fastExcluded;
            g_remotePeers.CollectActiveEntityHandles(fastExcluded);
            g_entitySync.CollectHandles(fastExcluded);
            fastExcluded.insert(fastExcluded.end(), g_spawnedVehicles.begin(), g_spawnedVehicles.end());
            if (g_originalProtagonistPed.IsValid()) fastExcluded.push_back(g_originalProtagonistPed);
            
            if (g_parkedLead.IsValid()) fastExcluded.push_back(g_parkedLead);
            for (const auto& tp : g_morphedTempPeds) {
                if (tp.IsValid()) fastExcluded.push_back(tp);
            }
            scarlett::abi::NativeHandle partnerFast = scarlett::abi::GetPartnerPed(base);
            if (partnerFast.IsValid()) fastExcluded.push_back(partnerFast);
            std::vector<std::string> fastAmbUdp;
            PartOfFrame old("old traffic");
            g_ambientSync.FastTick(base, fastPed, fastVeh, now, fastSelfId, fastAmbUdp, fastExcluded);
            if (!fastAmbUdp.empty()) {
                const TickLock lock(g_stateMutex);
                g_outgoingRawUdp.insert(g_outgoingRawUdp.end(), fastAmbUdp.begin(), fastAmbUdp.end());
            }
            if (!g_cleanupPeersRequested.load()) {
                scarlett::ent::EntitySync::Frame frame;
                frame.base = base;
                frame.now = scarlett::ent::EntitySync::Clock();
                frame.ped = fastPed;
                frame.vehicle = fastVeh;
                frame.nativeSeat = fastNativeSeat;
                frame.pos = fastPos;
                g_entitySync.SetSelf(fastSelfId);
                { PartOfFrame part("copies"); g_entitySync.Fast(frame); }
                g_ambientSync.SetRegistry(g_entitySync.HandlesTraffic(), g_entitySync.HandlesPeds());
            }
            std::vector<scarlett::ui::NametagItem> fastNametags;
            { PartOfFrame part("players"); g_remotePeers.TickVisualsFast(base, fastPos, now, fastNametags); }
            if (!DrawsPart(scarlett::script::kHudNames)) fastNametags.clear();
            else { PartOfFrame part("names"); g_remotePeers.LookForWalls(base, fastPed, fastVeh, now); }
            const bool d3dActive = g_d3d12Overlay.IsActivelyCompositing();
            g_nametagOverlay.SetExternalD3dCompositing(
                d3dActive, g_d3d12Overlay.CanvasWidth(), g_d3d12Overlay.CanvasHeight());
            g_nametagOverlay.Update(d3dActive
                ? std::vector<scarlett::ui::NametagItem>{}
                : std::move(fastNametags));

            const bool aboard = scarlett::abi::IsPedInAnyVehicle(base, fastPed);
            if (!aboard || g_wheelWish.Taking()) WishForWheel(base, now, fastPed, fastPos, fastVeh, fastNativeSeat);
            if (const std::string robber = g_entitySync.TakeRobber(); !robber.empty()) {
                g_nametagOverlay.ShowToast(g_remotePeers.NameOf(robber) + scarlett::i18n::Tr(" takes your car", " te quita el coche"), 3000);
            }
            if (aboard) {
                static scarlett::abi::NativeHandle s_rodeIn{};
                static ULONGLONG s_rodeMs = 0;
                scarlett::abi::NativeHandle curVeh = scarlett::abi::GetVehiclePedIsIn(base, fastPed);
                const int32_t curSeat = scarlett::abi::GetSeatPedIsUsing(base, fastPed);
                if (curVeh.IsValid() && curSeat >= 0) {
                    s_rodeIn = curVeh;
                    s_rodeMs = now;
                }
                if (curVeh.IsValid() && curSeat == -1 &&
                    scarlett::abi::ElapsedMs(now, g_lastAutoPassMs.load()) >= 600ULL) {
                    std::string drvName;
                    const bool rode = s_rodeIn == curVeh && scarlett::abi::ElapsedMs(now, s_rodeMs) < 1500ULL;
                    if (g_remotePeers.EnforceLocalPassengerSeat(base, fastPed, curVeh, rode, now, drvName)) {
                        g_lastAutoPassMs.store(now);
                        g_nametagOverlay.ShowToast(
                            std::string(scarlett::i18n::Tr("Passenger seat (driver: ", "Asiento de pasajero (conductor: ")) + drvName + ")", 2500);
                    }
                }
            }
        }
    }

    ULONGLONG prev = g_lastTickSampleMs.load();
    if (scarlett::abi::ElapsedMs(now, prev) < 33ULL) return;  // 30 Hz gameplay/telemetry bridge cadence
    g_lastTickSampleMs.store(now);

    if (scarlett::abi::IsLoadingScreenActive(base) || !scarlett::abi::IsInGameplay(base)) {
        g_gameplayStableSinceMs.store(0);
        g_gameplayReady.store(false);
        g_nametagOverlay.SetGameplayReady(false);
        g_nametagOverlay.Update({});
        return;
    }

    ULONGLONG stableSince = g_gameplayStableSinceMs.load();
    if (stableSince == 0) {
        g_gameplayStableSinceMs.store(now);
        return;
    }
    if (scarlett::abi::ElapsedMs(now, stableSince) < 2000ULL) return;

    if (!scarlett::abi::IsScreenFadedIn(base)) {
        g_gameplayReady.store(false);
        g_nametagOverlay.SetGameplayReady(false);
        g_nametagOverlay.Update({});
        return;
    }

    g_gameplayReady.store(true);
    g_nametagOverlay.SetGameplayReady(!g_pages.Covers());

    if (g_cleanupPeersRequested.exchange(false)) CleanUpSession(base);

    if (!g_loggedWelcomeToast.exchange(true)) {
        std::string srvName;
        {
            const TickLock lock(g_stateMutex);
            srvName = g_cachedServerName;
        }
        std::string connectedPrefix = std::string("ScarlettNet v2.59.0 ") + scarlett::i18n::Tr("connected", "conectado");
        g_nametagOverlay.ShowToast(
            srvName.empty() ? connectedPrefix : ("ScarlettNet v2.59.0 -> " + srvName),
            4500);
        g_nametagOverlay.PushEvent(
            scarlett::ui::EventKind::Info,
            scarlett::i18n::Tr("Connected (F2: Players \xC2\xB7 Y: Chat \xC2\xB7 F3: Character \xC2\xB7 F11: Shop)",
                               "Conectado (F2: Jugadores \xC2\xB7 Y: Chat \xC2\xB7 F3: Personaje \xC2\xB7 F11: Tienda)"),
            9000);
    }

    if (!g_allowPause.load() && scarlett::abi::IsGamePaused(base)) {
        scarlett::abi::ClearPauseFlags(base);
    }

    scarlett::abi::NativeHandle ped = scarlett::abi::GetLocalPlayerPed(base);
    if (!ped.IsValid()) return;

    if (g_godMode.load() && ped != g_lastGodPed) {
        scarlett::abi::SetEntityInvincible(base, ped, true);
        g_godGiven = true;
        g_lastGodPed = ped;
    }

    if (g_pendingCashRestore.exchange(false)) {
        int32_t targetCash = g_restoreCashValue.load();
        scarlett::abi::SetPedMoney(base, ped, targetCash);
        g_profileRestoredToGame.store(true);
    }

    std::vector<PendingAdminCmd> cmds;
    PendingWorldEnv env{};
    {
        const TickLock lock(g_stateMutex);
        if (!g_pendingCmds.empty()) {
            cmds.swap(g_pendingCmds);
        }
        if (g_pendingEnv.dirty) {
            env = g_pendingEnv;
            g_pendingEnv.dirty = false;
        }
    }

    if (env.dirty) {
        if (!g_scriptGame.ClockHeld()) scarlett::abi::SetClockTime(base, env.hour, env.minute, 0);
        g_currentWorldHour.store(env.hour);
        if (env.timeScale == 0) {
            scarlett::abi::PauseClock(base, true);
            g_clockStopped = true;
        } else if (std::exchange(g_clockStopped, false)) {
            scarlett::abi::PauseClock(base, false);
        }
        g_sky.Take(base, env);
        g_nametagOverlay.SetModeStatus(env.gameMode, env.friendlyFire);
    }
    if (g_scriptGame.WeatherHeld() || g_studioActiveAtomic.load()) g_sky.Forget();
    else g_sky.Step(base, GetTickCount64());

    std::vector<PendingCombatAction> combatActions;
    {
        const TickLock lock(g_stateMutex);
        if (!g_pendingCombatActions.empty()) {
            combatActions.swap(g_pendingCombatActions);
        }
    }
    for (const auto& ca : combatActions) {
        if (ca.isRevive) {
            scarlett::abi::ResurrectPed(base, ped);
            int32_t maxHp = scarlett::abi::GetPedMaxHealth(base, ped);
            if (maxHp <= 0) maxHp = 200;
            scarlett::abi::SetEntityHealth(base, ped, maxHp);
            scarlett::abi::SetPedArmour(base, ped, 50.0f);
            std::string msg = std::string(scarlett::i18n::Tr("Revived by ", "Reanimado por ")) + (ca.peerName.empty() ? "ally" : ca.peerName);
            g_nametagOverlay.ShowToast(msg, 3500);
            g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, msg);
        } else if (ca.damage > 0) {
            if (g_godMode.load()) {
                continue;
            }
            std::string atkName = ca.peerName.empty() ? g_remotePeers.GetPeerDisplayName(ca.attackerId) : ca.peerName;
            if (atkName.empty()) atkName = ca.attackerId;
            bool isUnarmed = (ca.weaponHash == 0 || ca.weaponHash == 0xA2719263U || ca.weaponHash == 0x5595784FU);
            int32_t safeDmg = (std::min)(ca.damage, isUnarmed ? 35 : 150);
            int32_t prevHp = scarlett::abi::GetEntityHealth(base, ped);
            int32_t prevArm = scarlett::abi::GetPedArmour(base, ped);
            scarlett::abi::NativeHandle attPed = g_remotePeers.FindPeerPedById(ca.attackerId);
            scarlett::abi::ApplyDamageToPed(base, ped, safeDmg, attPed, ca.weaponHash, ca.bone);
            int32_t afterHp = scarlett::abi::GetEntityHealth(base, ped);
            int32_t afterArm = scarlett::abi::GetPedArmour(base, ped);
            if (!g_godMode.load() && prevHp > 0 && afterHp == prevHp && afterArm == prevArm) {
                int32_t nextHp = (std::max)(0, prevHp - safeDmg);
                scarlett::abi::SetEntityHealth(base, ped, nextHp);
            }
            g_nametagOverlay.ShowDamageFlash(safeDmg, atkName);
        }
        g_live.Settled(base, ped);
    }

    std::vector<std::string> tickLogs;
    scarlett::abi::Vec3 pos = scarlett::abi::GetEntityCoords(base, ped, true);
    float heading = scarlett::abi::GetEntityHeading(base, ped);
    uint64_t localPedModel = scarlett::abi::GetEntityModel(base, ped);
    scarlett::abi::Vec3 velocity = scarlett::abi::GetEntityVelocity(base, ped);
    scarlett::abi::Vec3 rotation = scarlett::abi::GetEntityRotation(base, ped, 2);
    uint64_t vehModel = 0;
    int32_t localSeat = scarlett::abi::kNoSeat;
    int32_t localNativeSeat = scarlett::abi::kNativeNoSeat;
    uint32_t localVehNetId = 0;
    scarlett::abi::NativeHandle localVehicle{};
    scarlett::abi::Vec3 telemetryPos = pos;
    float telemetryHeading = heading;
    float localVehSteer = 0.0f;
    scarlett::game::Pedals localPedals;
    bool pedalsRead = false;
    float localVehFwdSpeed = 0.0f;
    uint32_t localVehFlags = 0;
    bool localFlies = false;
    bool resetVehTracking = true;
    if (scarlett::abi::IsPedInAnyVehicle(base, ped)) {
        scarlett::abi::NativeHandle veh = scarlett::abi::GetVehiclePedIsIn(base, ped);
        int32_t rawSeat = scarlett::abi::GetSeatPedIsUsing(base, ped);
        if (veh.IsValid() && rawSeat >= -1) {
            resetVehTracking = false;
            localVehicle = veh;
            vehModel = scarlett::abi::GetEntityModel(base, veh);
            telemetryPos = scarlett::abi::GetEntityCoords(base, veh, true);
            telemetryHeading = scarlett::abi::GetEntityHeading(base, veh);
            velocity = scarlett::abi::GetEntityVelocity(base, veh);
            rotation = scarlett::abi::GetEntityRotation(base, veh, 2);
            localNativeSeat = rawSeat;
            localSeat = rawSeat + 1;  // wire: 0=driver, 1=copilot, 2+=passengers
            if (veh.lo != g_lastLocalVehLo || veh.hi != g_lastLocalVehHi) {
                g_lastLocalVehLo = veh.lo;
                g_lastLocalVehHi = veh.hi;
                g_lastLocalRawSeat = rawSeat;
                g_prevVehSampleMs = 0;
                g_smoothLocalSteer = 0.0f;
                uint32_t adoptedNetId = g_remotePeers.TryFindOwnedVehicleNetId(veh);
                if (adoptedNetId != 0) {
                    g_localVehNetId = adoptedNetId;
                } else {
                    uint32_t next = (++g_localVehNetCounter) & 0x0000FFFFu;
                    if (next == 0) next = 1;
                    uint16_t peerTag = 0x5EEDu;
                    {
                        const TickLock lk(g_stateMutex);
                        uint32_t fnv = 2166136261u;
                        for (unsigned char ch : g_localPlayerId) {
                            fnv ^= ch;
                            fnv *= 16777619u;
                        }
                        uint16_t h16 = static_cast<uint16_t>((fnv >> 16) ^ (fnv & 0xFFFFu));
                        if (h16 != 0) peerTag = h16;
                    }
                    g_localVehNetId = (static_cast<uint32_t>(peerTag) << 16) | next;
                }
                char enterBuf[240];
                std::snprintf(
                    enterBuf,
                    sizeof(enterBuf),
                    "[local-veh] ENTER handle=0x%llX:0x%llX model=0x%llX seat=%d netId=0x%08X adopted=%d pos=(%.1f,%.1f,%.1f)",
                    static_cast<unsigned long long>(veh.lo),
                    static_cast<unsigned long long>(veh.hi),
                    static_cast<unsigned long long>(vehModel),
                    rawSeat,
                    g_localVehNetId,
                    adoptedNetId != 0 ? 1 : 0,
                    telemetryPos.x,
                    telemetryPos.y,
                    telemetryPos.z);
                tickLogs.push_back(enterBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "local_veh", "enter", "", vehModel, g_localVehNetId,
                    telemetryPos.x, telemetryPos.y, telemetryPos.z, enterBuf);
            } else {
                if (rawSeat >= 0) {
                    uint32_t adoptedNow = g_remotePeers.TryFindOwnedVehicleNetId(veh);
                    if (adoptedNow != 0 && adoptedNow != g_localVehNetId) {
                        g_localVehNetId = adoptedNow;
                    }
                }
                if (rawSeat != g_lastLocalRawSeat) {
                    char seatBuf[128];
                    std::snprintf(
                        seatBuf,
                        sizeof(seatBuf),
                        "[local-veh] SEAT seat=%d->%d netId=0x%08X",
                        g_lastLocalRawSeat,
                        rawSeat,
                        g_localVehNetId);
                    tickLogs.push_back(seatBuf);
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "local_veh", "seat", "", vehModel, g_localVehNetId,
                        telemetryPos.x, telemetryPos.y, telemetryPos.z, seatBuf);
                    g_lastLocalRawSeat = rawSeat;
                }
            }
            localVehNetId = g_entitySync.Active() ? g_entitySync.NetIdOf(veh, g_localVehNetId) : g_localVehNetId;

            if (rawSeat == -1) {
                scarlett::abi::Vec3 speedVec = scarlett::abi::GetEntitySpeedVector(base, veh, true);
                localVehFwdSpeed = std::isfinite(speedVec.y)
                    ? (std::max)(-120.0f, (std::min)(120.0f, speedVec.y))
                    : 0.0f;
                bool engineOn = scarlett::abi::GetIsVehicleEngineRunning(base, veh);
                bool sirenOn = scarlett::abi::IsVehicleSirenOn(base, veh);

                float inSteer = 0.0f;
                bool inThrottle = false;
                bool inBrake = false;
                bool inHandbrake = false;
                bool toggleLights = false;
                SampleLocalDriverInputs(
                    !g_nametagOverlay.IsInputCaptured() && !scarlett::input::PageHasKeys(),
                    inSteer,
                    inThrottle,
                    inBrake,
                    inHandbrake,
                    toggleLights);
                g_ownLights.Step(base, now, veh, toggleLights, engineOn, tickLogs);

                float dt = 0.05f;
                float yawRate = 0.0f;
                float accel = 0.0f;
                if (g_prevVehSampleMs != 0 && now > g_prevVehSampleMs) {
                    dt = (std::max)(0.01f, (std::min)(0.25f, static_cast<float>(now - g_prevVehSampleMs) / 1000.0f));
                    yawRate = WrapLocalRadians(telemetryHeading - g_prevVehHeading) / dt;
                    accel = (localVehFwdSpeed - g_prevVehFwdSpeed) / dt;
                }
                g_prevVehSampleMs = now;
                g_prevVehHeading = telemetryHeading;
                g_prevVehFwdSpeed = localVehFwdSpeed;

                float kinSteer = (std::fabs(localVehFwdSpeed) > 0.6f)
                    ? (std::max)(-1.0f, (std::min)(1.0f, (yawRate * 2.7f) / (localVehFwdSpeed * 0.70f)))
                    : 0.0f;
                float rawSteer = (std::fabs(inSteer) > 0.08f)
                    ? inSteer
                    : ((std::fabs(localVehFwdSpeed) > 0.6f) ? kinSteer : 0.0f);
                float alpha = (std::max)(0.05f, (std::min)(1.0f, dt * 14.0f));
                g_smoothLocalSteer += (rawSteer - g_smoothLocalSteer) * alpha;
                localVehSteer = g_smoothLocalSteer;

                // What is above only knows the keys of this keyboard. This is what reached the wheels, whatever it was asked with.
                pedalsRead = scarlett::game::ReadPedals(base, veh, localPedals);
                // The server gives an aircraft the speed that an aircraft has. It is asked once for each vehicle.
                static scarlett::abi::NativeHandle s_rode{};
                static bool s_flies = false;
                if (!(s_rode == veh)) { s_rode = veh; s_flies = scarlett::game::Flies(scarlett::game::RideOf(base, veh)); }
                localFlies = s_flies;
                if (engineOn) {
                    localVehFlags |= scarlett::peers::kVehFlagEngineOn;
                }
                if ((inBrake && localVehFwdSpeed > -0.25f) || (localVehFwdSpeed > 1.5f && accel < -3.5f)) {
                    localVehFlags |= scarlett::peers::kVehFlagBrake;
                }
                if (inHandbrake || scarlett::wheel::Wheel::The().TheDesk().Brakes(now)) {
                    localVehFlags |= scarlett::peers::kVehFlagHandbrake;
                }
                if (g_ownLights.Low() || g_ownLights.High()) {
                    localVehFlags |= scarlett::peers::kVehFlagHeadlights;
                }
                if (g_ownLights.High()) {
                    localVehFlags |= scarlett::peers::kVehFlagHighbeams;
                }
                if (sirenOn) {
                    localVehFlags |= scarlett::peers::kVehFlagSiren;
                }
                if (inThrottle || (localVehFwdSpeed > 0.5f && accel > 1.0f)) {
                    localVehFlags |= scarlett::peers::kVehFlagThrottle;
                }
            }
        }
    }
    if (g_entitySync.Active()) {
        scarlett::ent::EntitySync::Driving driving;
        driving.flags = localVehFlags;
        driving.steer = localVehSteer;
        driving.forward = localVehFwdSpeed;
        if (pedalsRead) {
            driving.steer = localPedals.steer;
            driving.flags |= scarlett::game::PackPedals(localPedals);
        }
        g_entitySync.SetDriving(driving);
    }
    if (resetVehTracking) {
        if (g_lastLocalVehLo != 0 || g_lastLocalVehHi != 0) {
            char exitBuf[128];
            std::snprintf(
                exitBuf,
                sizeof(exitBuf),
                "[local-veh] EXIT prevNetId=0x%08X seat=%d pos=(%.1f,%.1f,%.1f)",
                g_localVehNetId,
                g_lastLocalRawSeat,
                pos.x,
                pos.y,
                pos.z);
            tickLogs.push_back(exitBuf);
            scarlett::trace::GlobalSyncTrace().Emit(
                "local_veh", "exit", "", 0ULL, g_localVehNetId,
                pos.x, pos.y, pos.z, "");
        }
        g_lastLocalVehLo = 0;
        g_lastLocalVehHi = 0;
        g_localVehNetId = 0;
        g_lastLocalRawSeat = scarlett::abi::kNativeNoSeat;
        g_prevVehSampleMs = 0;
        g_smoothLocalSteer = 0.0f;
        g_ownLights.Step(base, now, scarlett::abi::NativeHandle{}, false, false, tickLogs);
    }
    uint32_t localWeapon = scarlett::abi::GetCurrentPedWeapon(base, ped);
    bool localShooting = scarlett::abi::IsPedShooting(base, ped);
    const bool localHasFirearm = (localWeapon != 0 && localWeapon != 0xA2719263U && localWeapon != 0x5595784FU);
    const bool freeAim = (localSeat < 0) && localHasFirearm && scarlett::abi::IsPlayerFreeAiming(base, 0);
    const bool aimInputHeld = (localSeat < 0) && localHasFirearm &&
                              !g_nametagOverlay.IsInputCaptured() && SampleLocalAimInputHeld();
    bool localAiming = freeAim || aimInputHeld;
    static bool s_loggedFirstLocalAim = false;
    bool emitFirstAimLog = false;
    char aimBuf[160]{};
    if (localAiming && !s_loggedFirstLocalAim) {
        s_loggedFirstLocalAim = true;
        emitFirstAimLog = true;
        std::snprintf(aimBuf, sizeof(aimBuf),
            "First local aim detected (freeAim=%d, inputHeld=%d, weapon=0x%08X)",
            freeAim ? 1 : 0, aimInputHeld ? 1 : 0, localWeapon);
    }
    float localSpeed2d = std::hypot(velocity.x, velocity.y);
    bool localSprinting = (localSeat < 0) && (localSpeed2d >= 4.6f);
    if (localShooting) {
        g_lastLocalFireMs = now;
    }
    bool recentFire = localShooting || (scarlett::abi::ElapsedMs(now, g_lastLocalFireMs) < 1500ULL);
    int32_t localArmour = scarlett::abi::GetPedArmour(base, ped);
    float localAimX = 0.0f;
    float localAimY = 0.0f;
    float localAimZ = 0.0f;
    bool localHasAimTarget = false;
    if (localAiming || localShooting) {
        scarlett::abi::Vec3 camPos = scarlett::abi::GetGameplayCamCoord(base);
        scarlett::abi::Vec3 camRot = scarlett::abi::GetGameplayCamRot(base, 2);
        float cp = std::cos(camRot.x);
        float fx = -std::sin(camRot.z) * cp;
        float fy = std::cos(camRot.z) * cp;
        float fz = std::sin(camRot.x);
        localAimX = camPos.x + fx * 40.0f;
        localAimY = camPos.y + fy * 40.0f;
        localAimZ = camPos.z + fz * 40.0f;
        localHasAimTarget = std::isfinite(localAimX) && std::isfinite(localAimY) && std::isfinite(localAimZ);

        if (localShooting && localWeapon != 0 && localWeapon != 0xA2719263U &&
            scarlett::abi::ElapsedMs(now, g_lastShotPktMs.load()) >= 100ULL) {
            g_lastShotPktMs.store(now);
            scarlett::abi::Vec3 headPos = scarlett::abi::GetPedBoneCoords(base, ped, scarlett::abi::kBoneHead, 0.0f, 0.0f, 0.0f);
            float sdx = headPos.x - pos.x;
            float sdy = headPos.y - pos.y;
            float sdz = headPos.z - pos.z;
            bool headOk = std::isfinite(headPos.x) && std::isfinite(headPos.y) && std::isfinite(headPos.z) &&
                          (sdx * sdx + sdy * sdy + sdz * sdz) < 9.0f;
            float sx = (headOk ? headPos.x : pos.x) + fx * 0.45f;
            float sy = (headOk ? headPos.y : pos.y) + fy * 0.45f;
            float sz = (headOk ? headPos.z : (pos.z + 0.55f)) + fz * 0.45f;
            float ex = camPos.x + fx * 60.0f;
            float ey = camPos.y + fy * 60.0f;
            float ez = camPos.z + fz * 60.0f;
            const TickLock lock(g_stateMutex);
            if (!g_localPlayerId.empty()) {
                char shotPkt[256];
                std::snprintf(
                    shotPkt, sizeof(shotPkt),
                    "SHOT:%s|%.2f|%.2f|%.2f|%.2f|%.2f|%.2f|0x%08x",
                    g_localPlayerId.c_str(), sx, sy, sz, ex, ey, ez, localWeapon);
                g_outgoingRawUdp.push_back(shotPkt);
            }
        }
    }

    const int32_t activePedTaskTypeId = (curProgAddr != 0 && curProgAddr == cachedPedTaskProg) ? cachedPedTaskId : -1;
    if (emitFirstAimLog) {
        tickLogs.push_back(aimBuf);
    }
    if (!g_pedCatalogReady.load()) {
        StepPedCatalogScan(base, tickLogs);
    }
    if (!cmds.empty()) {
        ExecuteAdminCommandsOnTick(base, ped, pos, heading, activePedTaskTypeId, now, cmds, tickLogs);
    }
    TickPendingModelSpawn(base, ped, activePedTaskTypeId, now, tickLogs);
    g_scriptGame.StepSpawns(base, activePedTaskTypeId, now);

    if (!g_appliedInitialChar.exchange(true)) {
        uint64_t initHash = g_initialCharHash.load();
        if (initHash != 0 && initHash != localPedModel && !g_pendingOpenStudio.load()) {
            StartMorphToModel(base, ped, initHash, "Preset", pos, heading, now);
        }
    }

    if (g_otherSession.exchange(false) && g_charStudio.HasMenu()) {
        g_charStudio.RequestExitToWorld(false);
        g_nametagOverlay.CloseCharacterStudioOverlay();
        tickLogs.push_back("Another server: the Character Studio of the one before is closed");
    }
    // One that is closing ends first: whoever is on the way out would stay there with the one that is asked for now.
    if ((!g_charStudio.IsActive() || g_charStudio.HasMenu()) && g_pendingOpenStudio.exchange(false)) {
        bool isInit = g_pendingStudioIsInitial.load();
        scarlett::studio::StudioSpot cs{}, ws{};
        std::string appBase;
        {
            const TickLock lock(g_stateMutex);
            cs = g_creatorSpawn;
            ws = g_worldSpawn;
            appBase = g_localAppearance.baseType;
        }
        bool isFem = (appBase == "lucia") || (scarlett::abi::GetPlayerCharacterHash(base) == 0xD058819FU);
        g_charStudio.BeginStudio(isInit, cs, ws, pos, heading);
        g_nametagOverlay.OpenCharacterStudio(isInit, isFem);
        tickLogs.push_back(isInit ? "Opening mandatory initial Character Studio (rooftop)" : "Opening Character Studio (rooftop)");
    }

    {
        static ULONGLONG s_nextWornMs = 0;
        bool dressing = false;  // the saved clothes go on one by one: only the result matters to the others
        {
            const TickLock lock(g_stateMutex);
            dressing = !g_localAppearance.restoreQueue.empty() || g_pendingMorph.phase != PlayerMorphPhase::None;
        }
        if (now >= s_nextWornMs && !dressing) {
            s_nextWornMs = now + 1000;
            std::vector<uint64_t> keys;
            const uint64_t model = scarlett::abi::GetEntityModel(base, ped);
            PartOfFrame part("own clothes");
            const bool read = scarlett::abi::CapturePedOutfitItems(base, ped, keys) && !keys.empty();
            const TickLock lock(g_stateMutex);
            if (read || model != g_wornModel) {
                if (keys.size() != g_wornKeys.size() || model != g_wornModel)
                    tickLogs.push_back("[outfit] our character wears " + std::to_string(keys.size()) + " pieces");
                g_wornKeys = std::move(keys);
                g_wornModel = model;
            }
        }
    }

    // Apply saved base protagonist/model & queued outfit items one per tick (30 Hz) to avoid stutter.
    {
        std::string switchBase;
        {
            const TickLock lock(g_stateMutex);
            if (g_localAppearance.pendingBaseSwitch && g_pendingMorph.phase == PlayerMorphPhase::None) {
                g_localAppearance.pendingBaseSwitch = false;
                switchBase = g_localAppearance.baseType;
                g_localAppearance.nextRestoreMs = now + 450;
            }
        }
        if (switchBase == "lucia" || switchBase == "jason") {
            uint32_t wantCh = (switchBase == "lucia") ? 0xD058819FU : 0x072B3FF4U;
            if (scarlett::abi::GetPlayerCharacterHash(base) != wantCh) {
                scarlett::abi::NativeHandle partner = scarlett::abi::GetPartnerPed(base);
                if (partner.IsValid() && partner != ped && scarlett::abi::DoesEntityExist(base, partner)) {
                    UnparkStoryProtagonist(base, partner);
                    scarlett::abi::ChangePlayerToPed(base, partner, false, false, false);
                } else {
                    g_allowPartnerSwapUntilMs.store(now + 5000ULL, std::memory_order_release);
                    scarlett::abi::ChangePlayerPersCharAsync(base, wantCh);
                }
            }
        }

        uint32_t nextRestoreItem = 0;
        bool applyFinishFx = false;
        bool skipQueueForMorph = false;
        float rDirt = 0.0f, rWet = 0.0f;
        {
            const TickLock lock(g_stateMutex);
            if (!g_localAppearance.restoreQueue.empty() && g_pendingMorph.phase == PlayerMorphPhase::None && now >= g_localAppearance.nextRestoreMs) {
                // The saved clothes are of the two leads: another body cannot wear them.
                const uint64_t chosen = g_overrideCharacterModel.empty() ? 0 : ResolveModelHash64(g_overrideCharacterModel);
                if (chosen != 0 && !scarlett::peers::RemotePeerManager::IsLead(chosen)) {
                    tickLogs.push_back("[wardrobe] " + std::to_string(g_localAppearance.restoreQueue.size()) + " saved pieces are not put on: the character is " + g_overrideCharacterModel);
                    g_localAppearance.restoreQueue.clear();
                    skipQueueForMorph = true;
                } else {
                    nextRestoreItem = g_localAppearance.restoreQueue.front();
                    g_localAppearance.restoreQueue.erase(g_localAppearance.restoreQueue.begin());
                    g_localAppearance.nextRestoreMs = now + 450;
                    if (g_localAppearance.restoreQueue.empty()) {
                        applyFinishFx = true;
                        rDirt = g_localAppearance.dirt;
                        rWet = g_localAppearance.wetness;
                    }
                }
            }
        }
        (void)skipQueueForMorph;
        if (nextRestoreItem != 0) {
            uint32_t curChar = scarlett::abi::GetPlayerCharacterHash(base);
            bool isProtag = (curChar == 0x072B3FF4U || curChar == 0xD058819FU);
            int st = 0; uint32_t rc = 0;
            bool ok = EquipLiveItemOrFallback(base, ped, nextRestoreItem, st, rc, !isProtag);
            char qLog[160];
            std::snprintf(qLog, sizeof(qLog),
                "[wardrobe] queue item=0x%08X char=0x%08X ok=%d step=%d fillRc=0x%X",
                nextRestoreItem, curChar, ok ? 1 : 0, st, rc);
            tickLogs.push_back(qLog);
        }
        if (applyFinishFx) {
            scarlett::abi::SetOutfitDirtLevel(base, ped, rDirt);
            scarlett::abi::SetOutfitWetnessLevel(base, ped, rWet);
            g_pendingBroadcastOutfit.store(true);
            g_pendingSendAppearance.store(true);
        }
    }

    std::vector<scarlett::ui::CharActionRequest> charActions;
    g_nametagOverlay.DrainCharacterActions(charActions);
    for (const auto& act : charActions) {
        switch (act.kind) {
            case scarlett::ui::CharActionKind::SelectBaseProtagonist: {
                uint32_t targetChar = (act.intParam == 1) ? 0xD058819FU : 0x072B3FF4U;
                {
                    const TickLock lock(g_stateMutex);
                    g_localAppearance.baseType = (act.intParam == 1) ? "lucia" : "jason";
                    g_localAppearance.modelHash.clear();
                    g_overrideCharacterModel.clear();
                }
                if (g_originalProtagonistPed.IsValid() && g_originalProtagonistPed != ped &&
                    scarlett::abi::DoesEntityExist(base, g_originalProtagonistPed)) {
                    UnparkStoryProtagonist(base, g_originalProtagonistPed);
                }
                uint32_t curChar = scarlett::abi::GetPlayerCharacterHash(base);
                if (curChar != targetChar) {
                    scarlett::abi::NativeHandle partner = scarlett::abi::GetPartnerPed(base);
                    bool usedPartner = false;
                    if (partner.IsValid() && partner != ped && scarlett::abi::DoesEntityExist(base, partner)) {
                        UnparkStoryProtagonist(base, partner);
                        if (scarlett::abi::ChangePlayerToPed(base, partner, false, false, false)) {
                            g_originalProtagonistPed = scarlett::abi::NativeHandle{};
                            g_pendingMorph = PendingPlayerMorph{};
                            CleanupOldMorphedTempPeds(base, partner);
                            usedPartner = true;
                        }
                    }
                    if (!usedPartner) {
                        g_allowPartnerSwapUntilMs.store(now + 5000ULL, std::memory_order_release);
                        scarlett::abi::ChangePlayerPersCharAsync(base, targetChar);
                        g_originalProtagonistPed = scarlett::abi::NativeHandle{};
                        g_pendingMorph = PendingPlayerMorph{};
                    }
                }
                g_pendingSendAppearance.store(true);
                g_nametagOverlay.ShowToast(
                    (act.intParam == 1)
                        ? scarlett::i18n::Tr("Selected Lucia Caminos", "Seleccionada Lucia Caminos")
                        : scarlett::i18n::Tr("Selected Jason Duval", "Seleccionado Jason Duval"),
                    2800);
                break;
            }
            case scarlett::ui::CharActionKind::SwapPartner: {
                if (g_originalProtagonistPed.IsValid() && g_originalProtagonistPed != ped &&
                    scarlett::abi::DoesEntityExist(base, g_originalProtagonistPed)) {
                    UnparkStoryProtagonist(base, g_originalProtagonistPed);
                }
                scarlett::abi::NativeHandle partner = scarlett::abi::GetPartnerPed(base);
                if (partner.IsValid() && partner != ped && scarlett::abi::DoesEntityExist(base, partner)) {
                    UnparkStoryProtagonist(base, partner);
                    if (scarlett::abi::ChangePlayerToPed(base, partner, false, false, false)) {
                        g_originalProtagonistPed = scarlett::abi::NativeHandle{};
                        g_pendingMorph = PendingPlayerMorph{};
                        CleanupOldMorphedTempPeds(base, partner);
                        uint32_t newCh = scarlett::abi::GetPlayerCharacterHash(base);
                        {
                            const TickLock lock(g_stateMutex);
                            g_overrideCharacterModel.clear();
                            g_localAppearance.baseType = (newCh == 0xD058819FU) ? "lucia" : "jason";
                            g_localAppearance.modelHash.clear();
                        }
                        std::string msg = scarlett::i18n::Tr("Swapped protagonist", "Protagonista cambiado");
                        g_nametagOverlay.ShowToast(msg, 3500);
                        g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, msg);
                        tickLogs.push_back("Swapped protagonist via GetPartnerPed + ChangePlayerToPed");
                    } else {
                        g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Protagonist swap declined", "Cambio rechazado"), 3000);
                    }
                } else {
                    uint32_t curChar = scarlett::abi::GetPlayerCharacterHash(base);
                    uint32_t targetChar = (curChar == 0x072B3FF4U) ? 0xD058819FU : 0x072B3FF4U;
                    g_allowPartnerSwapUntilMs.store(now + 5000ULL, std::memory_order_release);
                    uint64_t asyncSwap = scarlett::abi::ChangePlayerPersCharAsync(base, targetChar);
                    g_originalProtagonistPed = scarlett::abi::NativeHandle{};
                    g_pendingMorph = PendingPlayerMorph{};
                    {
                        const TickLock lock(g_stateMutex);
                        g_overrideCharacterModel.clear();
                        g_localAppearance.baseType = (targetChar == 0xD058819FU) ? "lucia" : "jason";
                        g_localAppearance.modelHash.clear();
                    }
                    tickLogs.push_back("Requested ChangePlayerPersCharAsync -> " + std::to_string(targetChar) +
                                       " (async=" + std::to_string(asyncSwap) + ")");
                    g_nametagOverlay.ShowToast(
                        (targetChar == 0xD058819FU)
                            ? scarlett::i18n::Tr("Switching to Lucia...", "Cambiando a Lucia...")
                            : scarlett::i18n::Tr("Switching to Jason...", "Cambiando a Jason..."), 3500);
                }
                break;
            }
            case scarlett::ui::CharActionKind::RestoreOriginal: {
                if (g_originalProtagonistPed.IsValid() &&
                    scarlett::abi::DoesEntityExist(base, g_originalProtagonistPed) &&
                    g_originalProtagonistPed != ped) {
                    UnparkStoryProtagonist(base, g_originalProtagonistPed);
                    scarlett::abi::SetEntityCoordsNoOffset(base, g_originalProtagonistPed, pos.x, pos.y, pos.z);
                    scarlett::abi::SetEntityHeading(base, g_originalProtagonistPed, heading);
                    if (scarlett::abi::ChangePlayerToPed(base, g_originalProtagonistPed, true, false, false)) {
                        g_pendingMorph = PendingPlayerMorph{};
                        g_pendingMorph.phase = PlayerMorphPhase::WaitingSwap;
                        g_pendingMorph.modelHash = scarlett::abi::GetEntityModel(base, g_originalProtagonistPed);
                        g_pendingMorph.label = "Original";
                        g_pendingMorph.startMs = now;
                        g_pendingMorph.lastReqModelMs = now;
                        g_pendingMorph.spawnedPed = g_originalProtagonistPed;
                        g_pendingMorph.oldPed = ped;
                        g_pendingMorph.targetPos = pos;
                        g_pendingMorph.targetHeading = heading;
                        g_pendingMorph.isRestore = true;
                        g_pendingMorph.oldPedSettled = false;
                    } else {
                        ParkStoryProtagonist(base, g_originalProtagonistPed);
                        g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Restore refused by engine", "Error al restaurar"), 3000);
                    }
                } else {
                    g_originalProtagonistPed = scarlett::abi::NativeHandle{};
                    {
                        const TickLock lock(g_stateMutex);
                        g_overrideCharacterModel.clear();
                    }
                    g_nametagOverlay.ShowToast(
                        scarlett::i18n::Tr("Already on original protagonist", "Ya llevas al protagonista original"), 3000);
                }
                break;
            }
            case scarlett::ui::CharActionKind::MorphModel: {
                {
                    const TickLock lock(g_stateMutex);
                    char mhBuf[32];
                    std::snprintf(mhBuf, sizeof(mhBuf), "0x%llX", static_cast<unsigned long long>(act.modelHash));
                    g_localAppearance.baseType = "ped";
                    g_localAppearance.modelHash = mhBuf;
                }
                StartMorphToModel(base, ped, act.modelHash, act.label, pos, heading, now);
                break;
            }
            case scarlett::ui::CharActionKind::MorphNearbyCitizen: {
                scarlett::abi::NativeHandle npc{};
                if (FindClosestHumanNpc(base, ped, pos, npc)) {
                    uint64_t npcModel = scarlett::abi::GetEntityModel(base, npc);
                    StartMorphToModel(base, ped, npcModel, "Citizen NPC", pos, heading, now, npc);
                } else {
                    g_nametagOverlay.ShowToast(
                        scarlett::i18n::Tr("No nearby human NPCs to copy", "No hay NPCs humanos cerca"), 3500);
                }
                break;
            }
            case scarlett::ui::CharActionKind::CopyNearbyOutfit: {
                scarlett::abi::NativeHandle npc{};
                if (FindClosestHumanNpc(base, ped, pos, npc) && CopyOutfitBetweenPeds(base, npc, ped)) {
                    std::string msg = scarlett::i18n::Tr("Copied nearby NPC outfit", "Ropa de NPC copiada");
                    g_nametagOverlay.ShowToast(msg, 3500);
                    tickLogs.push_back("Copied nearby NPC outfit onto player ped");
                } else {
                    g_nametagOverlay.ShowToast(
                        scarlett::i18n::Tr("No nearby compatible NPC outfit", "Sin NPC compatible cerca"), 3500);
                }
                break;
            }
            case scarlett::ui::CharActionKind::EquipWardrobeItem: {
                uint32_t curChar = scarlett::abi::GetPlayerCharacterHash(base);
                uint32_t itemHash = (curChar == 0xD058819FU) ? act.femaleHash : act.maleHash;
                if (itemHash == 0) itemHash = (act.maleHash != 0) ? act.maleHash : act.femaleHash;

                int dressStep = 0;
                uint32_t fillRc = 0;
                bool isProtag = (curChar == 0x072B3FF4U || curChar == 0xD058819FU);
                bool ok = EquipLiveItemOrFallback(base, ped, itemHash, dressStep, fillRc, !isProtag);
                char logBuf[224];
                std::snprintf(
                    logBuf,
                    sizeof(logBuf),
                    "[wardrobe] live dress item=0x%08X char=0x%08X cat=%d ok=%d step=%d fillRc=0x%X label=%s",
                    itemHash,
                    curChar,
                    act.intParam,
                    ok ? 1 : 0,
                    dressStep,
                    fillRc,
                    act.label.c_str());
                tickLogs.push_back(logBuf);

                if (ok && itemHash != 0) {
                    const TickLock lock(g_stateMutex);
                    g_localAppearance.catItems[act.intParam] = itemHash;
                    g_pendingSendAppearance.store(true);
                    if (!g_localPlayerId.empty() && !g_studioActiveAtomic.load()) {
                        std::string csv = BuildOutfitCsvUnlocked(g_localAppearance);
                        if (!csv.empty()) g_outgoingRawUdp.push_back("OUTFIT:" + g_localPlayerId + "|" + csv);
                    }
                }

                g_nametagOverlay.ShowToast(ok
                    ? (std::string(scarlett::i18n::Tr("Equipped: ", "Equipado: ")) + act.label)
                    : scarlett::i18n::Tr("Item not supported on this body", "Prenda no compatible con este cuerpo"), 2200);
                break;
            }
            case scarlett::ui::CharActionKind::KnockOffProp: {
                scarlett::abi::KnockOffPedProp(base, ped, act.intParam == 1, act.intParam == 2, false);
                tickLogs.push_back("Wardrobe action: KnockOffPedProp type=" + std::to_string(act.intParam));
                g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Removed accessory", "Accesorio quitado"), 2500);
                break;
            }
            case scarlett::ui::CharActionKind::ResetProps: {
                scarlett::abi::ResetAllPedPropsVisibility(base, ped);
                tickLogs.push_back("Wardrobe action: ResetAllPedPropsVisibility");
                g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Restored props", "Accesorios restaurados"), 2500);
                break;
            }
            case scarlett::ui::CharActionKind::SetDirt: {
                scarlett::abi::SetOutfitDirtLevel(base, ped, act.floatParam);
                { const TickLock lock(g_stateMutex); g_localAppearance.dirt = act.floatParam; }
                tickLogs.push_back("Wardrobe action: SetOutfitDirtLevel=" + act.label);
                g_nametagOverlay.ShowToast(
                    std::string(scarlett::i18n::Tr("Dirt: ", "Suciedad: ")) + act.label, 2500);
                break;
            }
            case scarlett::ui::CharActionKind::SetWetness: {
                scarlett::abi::SetOutfitWetnessLevel(base, ped, act.floatParam);
                { const TickLock lock(g_stateMutex); g_localAppearance.wetness = act.floatParam; }
                tickLogs.push_back("Wardrobe action: SetOutfitWetnessLevel=" + act.label);
                g_nametagOverlay.ShowToast(
                    std::string(scarlett::i18n::Tr("Wetness: ", "Mojado: ")) + act.label, 2500);
                break;
            }
            case scarlett::ui::CharActionKind::CleanOutfit: {
                scarlett::abi::SetOutfitDirtLevel(base, ped, 0.0f);
                scarlett::abi::SetOutfitWetnessLevel(base, ped, 0.0f);
                scarlett::abi::ResetAllPedPropsVisibility(base, ped);
                {
                    const TickLock lock(g_stateMutex);
                    g_localAppearance.dirt = 0.0f;
                    g_localAppearance.wetness = 0.0f;
                }
                tickLogs.push_back("Wardrobe action: CleanOutfit + ResetProps");
                g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Character cleaned & refreshed", "Personaje limpio y refrescado"), 3000);
                break;
            }
            case scarlett::ui::CharActionKind::RandomizeLook: {
                uint8_t gMask = static_cast<uint8_t>(act.intParam == 2 ? 2 : 1);
                static constexpr uint8_t kRandCats[] = {0, 1, 9, 14, 16, 20};
                ULONGLONG seed = now ^ static_cast<ULONGLONG>(ped.lo);
                const TickLock lock(g_stateMutex);
                g_localAppearance.restoreQueue.clear();
                for (uint8_t rcId : kRandCats) {
                    int n = scarlett::wardrobe::CountItemsInCategory(rcId, gMask);
                    if (n <= 0) continue;
                    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
                    int pick = static_cast<int>((seed >> 32) % static_cast<uint64_t>(n));
                    const auto* e = scarlett::wardrobe::GetItemInCategory(rcId, gMask, pick);
                    if (e && e->hash != 0) {
                        g_localAppearance.catItems[rcId] = e->hash;
                        g_localAppearance.restoreQueue.push_back(e->hash);
                    }
                }
                g_localAppearance.nextRestoreMs = now;
                g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Applying random style...", "Aplicando estilo aleatorio..."), 2500);
                break;
            }
            case scarlett::ui::CharActionKind::RotateCharacter: {
                if (g_charStudio.IsActive()) g_charStudio.AddYawDelta(act.floatParam);
                break;
            }
            case scarlett::ui::CharActionKind::CycleStudioCamera: {
                if (g_charStudio.IsActive()) g_charStudio.CycleCamZone();
                break;
            }
            case scarlett::ui::CharActionKind::SetStudioCamZone: {
                if (g_charStudio.IsActive()) {
                    int z = (std::max)(0, (std::min)(3, act.intParam));
                    g_charStudio.SetCamZone(static_cast<scarlett::wardrobe::StudioCamZone>(z));
                }
                break;
            }
            case scarlett::ui::CharActionKind::EnterRooftopStudio: {
                g_pendingStudioIsInitial.store(false);
                g_pendingOpenStudio.store(true);
                break;
            }
            case scarlett::ui::CharActionKind::ConfirmCharacterStudio:
            case scarlett::ui::CharActionKind::SaveAppearance: {
                bool isConfirmExit = (act.kind == scarlett::ui::CharActionKind::ConfirmCharacterStudio);
                if (g_charStudio.IsActive()) {
                    g_charStudio.RequestExitToWorld(isConfirmExit);
                    g_nametagOverlay.CloseCharacterStudioOverlay();
                }
                g_pendingSaveAppearancePost.store(true);
                g_pendingBroadcastOutfit.store(true);
                g_pendingSendAppearance.store(true);
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("Appearance saved to server!", "\xC2\xA1" "Apariencia guardada en el servidor!"), 3500);
                break;
            }
        }
    }

    TickPendingPlayerMorph(base, ped, pos, heading, activePedTaskTypeId, now, tickLogs);
    TickLeadSwap(base, ped, now, tickLogs);

    if (g_charStudio.IsActive()) {
        g_studioActiveAtomic.store(true);
        g_remotePeers.SetStudioIsolation(true);
        g_charStudio.Tick(base, ped, g_godMode.load(), now, tickLogs);
        std::string curBase;
        { const TickLock lock(g_stateMutex); curBase = g_localAppearance.baseType; }
        bool isFemNow = (curBase == "lucia") || (scarlett::abi::GetPlayerCharacterHash(base) == 0xD058819FU);
        g_nametagOverlay.SetStudioOverlayState(
            g_charStudio.HasMenu(),
            g_charStudio.IsInitialCreation(),
            isFemNow,
            static_cast<int>(g_charStudio.CamZone()));
    } else {
        g_studioActiveAtomic.store(false);
        g_remotePeers.SetStudioIsolation(false);
        g_nametagOverlay.SetStudioOverlayState(
            false,
            false,
            scarlett::abi::GetPlayerCharacterHash(base) == 0xD058819FU,
            0);
        if (g_charStudio.ConsumeWorldRestoreFlag()) {
            g_ambientSync.SetGracePeriod(now + 2000ULL);
            const TickLock lock(g_stateMutex);
            if (g_lastServerEnv.dirty) g_pendingEnv = g_lastServerEnv;
        }
    }

    int32_t localWanted = scarlett::abi::GetPlayerWantedLevel(base, ped);
    const bool suppressedWanted = g_neverWanted.load() || (now < g_clearWantedGraceUntilMs.load());
    if (suppressedWanted) {
        scarlett::abi::SetPoliceIgnorePlayer(base, ped, true);
        if (localWanted > 0) {
            scarlett::abi::ClearPlayerWantedLevel(base, ped);
            scarlett::abi::SetPlayerWantedLevel(base, ped, 0);
            localWanted = 0;
        }
    } else if (g_wasWantedSuppressed.exchange(false)) {
        scarlett::abi::SetPoliceIgnorePlayer(base, ped, false);
    }
    const bool policeForResources = g_entitySync.HasPart(scarlett::live::kPartPolice);
    const int32_t mostStars = g_neverWanted.load() ? 0 : policeForResources ? scarlett::police::ThePolice().Most() : scarlett::police::kMostStars;
    {
        const bool arrested = policeForResources && scarlett::game::IsPlayerBeingArrested(base, ped);
        const scarlett::police::Police::Do act = scarlett::police::ThePolice().Step(localWanted, arrested, mostStars, now);
        if (act.release) {
            scarlett::game::ResetPlayerArrestState(base, ped);
            tickLogs.push_back("[police] the game was arresting this player, with " + std::to_string(localWanted) + " stars: set free");
        }
        // Loose, and with time to walk away: the agents are still there, and would arrest them again as they stand.
        if (act.calm) {
            scarlett::abi::ClearPedTasksImmediately(base, ped);
            scarlett::game::UncuffPed(base, ped);
            g_clearWantedGraceUntilMs.store((std::max)(g_clearWantedGraceUntilMs.load(), now + scarlett::police::kCalmMs));
            g_wasWantedSuppressed.store(true);
        }
        if (act.most >= 0) scarlett::abi::SetMaxWantedLevel(base, act.most);
        if (act.clear) { scarlett::abi::ClearPlayerWantedLevel(base, ped); localWanted = 0; }
        if (act.raise > 0) g_clearWantedGraceUntilMs.store(0);  // a resource wants them wanted
        if (act.raise > 0) { scarlett::abi::SetPlayerWantedLevel(base, ped, act.raise); localWanted = (std::max)(localWanted, act.raise); }
    }

    std::string wantedSource;
    bool viaSharedVeh = false;
    const int32_t remoteWanted = (std::min)(mostStars, g_remotePeers.GetAccompliceWantedLevel(pos, localVehNetId, localWanted, wantedSource, viaSharedVeh));
    if (suppressedWanted) g_remotePeers.SettleSharedWanted(remoteWanted);
    static int32_t s_lastNotifiedWanted = 0;
    static ULONGLONG s_lastNotifiedWantedMs = 0;
    if (localWanted == 0 && remoteWanted == 0) {
        s_lastNotifiedWanted = 0;
    }
    if (!suppressedWanted && remoteWanted > localWanted &&
        scarlett::abi::ElapsedMs(now, g_lastWantedSyncMs.load()) >= 2000ULL) {
        g_lastWantedSyncMs.store(now);
        scarlett::abi::SetPlayerWantedLevel(base, ped, remoteWanted);
        g_remotePeers.SettleSharedWanted(remoteWanted);
        localWanted = remoteWanted;
        if (remoteWanted != s_lastNotifiedWanted ||
            scarlett::abi::ElapsedMs(now, s_lastNotifiedWantedMs) >= 15000ULL) {
            s_lastNotifiedWanted = remoteWanted;
            s_lastNotifiedWantedMs = now;
            char wLog[180];
            std::snprintf(
                wLog,
                sizeof(wLog),
                "Synced shared wanted level -> %d stars (from %s, %s)",
                remoteWanted,
                wantedSource.empty() ? "peer" : wantedSource.c_str(),
                viaSharedVeh ? "vehicle" : "proximity");
            tickLogs.push_back(wLog);
            g_nametagOverlay.ShowToast(
                std::string(scarlett::i18n::Tr("Shared wanted: ", "B\xC3\xBAsqueda compartida: ")) + std::to_string(remoteWanted) + "\xE2\x98\x85", 3500);
            g_nametagOverlay.PushEvent(
                scarlett::ui::EventKind::Wanted,
                (wantedSource.empty() ? scarlett::i18n::Tr("Peer", "Jugador") : wantedSource) +
                std::string(scarlett::i18n::Tr(" triggered ", " activ\xC3\xB3 ")) + std::to_string(remoteWanted) + "\xE2\x98\x85");
        }
    }

    std::string localNameCopy;
    std::string serverTitleCopy;
    std::string selfIdCopy;
    std::string modeCopy;
    {
        const TickLock lock(g_stateMutex);
        localNameCopy = g_localPlayerName;
        serverTitleCopy = g_cachedServerName;
        selfIdCopy = g_localPlayerId;
        modeCopy = g_gameMode;
    }
    const bool pvpAllowed = g_friendlyFire.load() || (modeCopy == "deathmatch");

    const bool localAsyncBusy =
        (g_pendingMorph.phase == PlayerMorphPhase::RequestingModel ||
         g_pendingMorph.phase == PlayerMorphPhase::WaitingSpawn) ||
        g_activeSpawn.active;
    const bool allowPeerSpawns =
        !localAsyncBusy && !g_ambientSync.HasActiveSpawnTask() && !g_entitySync.HasActiveTask();
    std::vector<scarlett::abi::NativeHandle> peerExcluded;
    g_ambientSync.CollectManagedEntityHandles(peerExcluded);
    g_entitySync.CollectHandles(peerExcluded);
    peerExcluded.insert(peerExcluded.end(), g_spawnedVehicles.begin(), g_spawnedVehicles.end());
    if (g_originalProtagonistPed.IsValid()) peerExcluded.push_back(g_originalProtagonistPed);
    
    if (g_parkedLead.IsValid()) peerExcluded.push_back(g_parkedLead);
    for (const auto& tp : g_morphedTempPeds) {
        if (tp.IsValid()) peerExcluded.push_back(tp);
    }

    {
        PartOfFrame part("players, slow");
        g_remotePeers.Tick(
            base, ped, pos, localNameCopy, localPedModel, now, activePedTaskTypeId,
            pvpAllowed, localVehicle, localVehNetId, localWeapon, recentFire, localNativeSeat,
            allowPeerSpawns, peerExcluded);
    }

    if (!g_loggedSpatialStatus.exchange(true)) {
        bool spOk = scarlett::abi::VerifySpatialEnumPrologues(base);
        tickLogs.push_back(spOk
            ? "Spatial enumeration verified (vehicles + peds ready for Area Host)"
            : "Spatial enumeration disabled (prologue mismatch)");
    }

    std::vector<scarlett::abi::NativeHandle> excludedAmbient;
    g_remotePeers.CollectActiveEntityHandles(excludedAmbient);
    excludedAmbient.insert(excludedAmbient.end(), g_spawnedVehicles.begin(), g_spawnedVehicles.end());
    if (g_originalProtagonistPed.IsValid()) excludedAmbient.push_back(g_originalProtagonistPed);
    
    if (g_parkedLead.IsValid()) excludedAmbient.push_back(g_parkedLead);
    for (const auto& tp : g_morphedTempPeds) {
        if (tp.IsValid()) excludedAmbient.push_back(tp);
    }
    scarlett::abi::NativeHandle partnerEx = scarlett::abi::GetPartnerPed(base);
    if (partnerEx.IsValid()) excludedAmbient.push_back(partnerEx);
    {
        scarlett::ent::EntitySync::Frame frame;
        frame.base = base;
        frame.now = scarlett::ent::EntitySync::Clock();
        frame.ped = ped;
        frame.vehicle = localVehicle;
        frame.nativeSeat = localNativeSeat;
        frame.pos = pos;
        frame.weapon = localWeapon;
        frame.studio = g_charStudio.IsActive();
        std::vector<scarlett::abi::NativeHandle> foreign = excludedAmbient;
        g_ambientSync.CollectManagedEntityHandles(foreign);
        PartOfFrame part("traffic");
        g_entitySync.Slow(frame, g_remotePeers.IsPeerOwnCopy(localVehicle), foreign, tickLogs);
    }
    g_entitySync.CollectHandles(excludedAmbient);
    const bool allowAmbientSpawns =
        !g_charStudio.IsActive() && !localAsyncBusy && !g_remotePeers.HasPendingAsyncWork() &&
        !g_entitySync.HasActiveTask();
    std::vector<std::string> outAmbUdp;
    {
        PartOfFrame part("old traffic");
        g_ambientSync.SlowTick(
            base, ped, localVehicle, pos, velocity, localWeapon, selfIdCopy, now,
            activePedTaskTypeId, excludedAmbient, outAmbUdp, tickLogs, allowAmbientSpawns);
    }
    if (!outAmbUdp.empty()) {
        const TickLock lock(g_stateMutex);
        g_outgoingRawUdp.insert(g_outgoingRawUdp.end(), outAmbUdp.begin(), outAmbUdp.end());
    }

    if (localVehicle.IsValid() && localSeat == 0 && localVehNetId != 0 && !selfIdCopy.empty()) {
        PartOfFrame part("own car");
        scarlett::backend::VehicleVisualDamageState curDmg{};
        g_backend.SampleVehicleVisualDamage(localVehicle, curDmg);
        uint32_t deformSum = 0;
        for (uint8_t dz : curDmg.deformZones) deformSum += dz;
        bool changedDmg = (localVehNetId != g_lastSentDmgNetId) ||
                          (curDmg.tyreMask != g_lastSentTyreMask) ||
                          (curDmg.doorMask != g_lastSentDoorMask) ||
                          (curDmg.winMask != g_lastSentWinMask) ||
                          (std::abs(curDmg.engHp - g_lastSentEngHp) > 35) ||
                          (std::abs(curDmg.bodyHp - g_lastSentBodyHp) > 35) ||
                          (std::abs(static_cast<int32_t>(deformSum) - static_cast<int32_t>(g_lastSentDeformSum)) > 24);
        if (changedDmg || scarlett::abi::ElapsedMs(now, g_lastVehDmgSentMs) >= 500ULL) {
            bool sigDmgLog = (localVehNetId != g_lastSentDmgNetId) ||
                             (curDmg.tyreMask != g_lastSentTyreMask) ||
                             (curDmg.doorMask != g_lastSentDoorMask) ||
                             (curDmg.winMask != g_lastSentWinMask) ||
                             (std::abs(curDmg.engHp - g_lastSentEngHp) > 100) ||
                             (std::abs(curDmg.bodyHp - g_lastSentBodyHp) > 100);
            if (sigDmgLog) {
                char txBuf[200];
                std::snprintf(
                    txBuf,
                    sizeof(txBuf),
                    "[veh-dmg-tx] netId=0x%08X eng=%d body=%d tyres=0x%02X doors=0x%02X wins=0x%02X",
                    localVehNetId,
                    curDmg.engHp,
                    curDmg.bodyHp,
                    static_cast<unsigned int>(curDmg.tyreMask),
                    static_cast<unsigned int>(curDmg.doorMask),
                    static_cast<unsigned int>(curDmg.winMask));
                tickLogs.push_back(txBuf);
                scarlett::trace::GlobalSyncTrace().Emit(
                    "veh_dmg", "tx", selfIdCopy, vehModel, localVehNetId,
                    telemetryPos.x, telemetryPos.y, telemetryPos.z, txBuf);
            }
            g_lastVehDmgSentMs = now;
            g_lastSentDmgNetId = localVehNetId;
            g_lastSentEngHp = curDmg.engHp;
            g_lastSentBodyHp = curDmg.bodyHp;
            g_lastSentTyreMask = curDmg.tyreMask;
            g_lastSentDoorMask = curDmg.doorMask;
            g_lastSentWinMask = curDmg.winMask;
            g_lastSentDeformSum = deformSum;
            if (g_snet2.IsConnected()) {
                scarlett::net::VehicleDamageNode vdNode{};
                vdNode.vehNetId = localVehNetId;
                vdNode.engHp = static_cast<int16_t>((std::max)(-32000, (std::min)(32000, curDmg.engHp)));
                vdNode.bodyHp = static_cast<int16_t>((std::max)(-32000, (std::min)(32000, curDmg.bodyHp)));
                vdNode.tyreMask = curDmg.tyreMask;
                vdNode.doorMask = curDmg.doorMask;
                vdNode.winMask = curDmg.winMask;
                std::memcpy(vdNode.deformZones, curDmg.deformZones, sizeof(vdNode.deformZones));
                const TickLock lock(g_stateMutex);
                if (g_outgoingSnet2VehDmg.size() < 8) {
                    g_outgoingSnet2VehDmg.push_back(vdNode);
                }
            } else {
                char dmgPkt[160];
                std::snprintf(
                    dmgPkt, sizeof(dmgPkt), "VEHDMG:%s|0x%08x|%d|%d|%u|%u|%u",
                    selfIdCopy.c_str(), localVehNetId, curDmg.engHp, curDmg.bodyHp,
                    static_cast<unsigned int>(curDmg.tyreMask),
                    static_cast<unsigned int>(curDmg.doorMask),
                    static_cast<unsigned int>(curDmg.winMask));
                const TickLock lock(g_stateMutex);
                g_outgoingRawUdp.push_back(dmgPkt);
            }
        }
    }

    if (localVehicle.IsValid() && localSeat == 0 && localVehNetId != 0 && !selfIdCopy.empty()) {
        PartOfFrame part("own car");
        if (localVehNetId != g_lastSentLookNetId ||
            scarlett::abi::ElapsedMs(now, g_lastVehLookSampleMs) >= 500ULL) {
            g_lastVehLookSampleMs = now;
            uint32_t lookItems[200]{};
            size_t lookCount = 0;
            if (scarlett::abi::ReadVehicleCustomItemsSeh(base, localVehicle, lookItems, 200, lookCount)) {
                uint32_t lookPreset = 0;
                scarlett::abi::ReadVehiclePresetSeh(base, localVehicle, lookPreset);
                uint64_t lookSig = 14695981039346656037ULL;
                lookSig ^= static_cast<uint64_t>(lookCount);
                lookSig *= 1099511628211ULL;
                for (size_t i = 0; i < lookCount; ++i) {
                    lookSig ^= static_cast<uint64_t>(lookItems[i]);
                    lookSig *= 1099511628211ULL;
                }
                lookSig ^= static_cast<uint64_t>(lookPreset);
                lookSig *= 1099511628211ULL;
                if ((localVehNetId != g_lastSentLookNetId || lookSig != g_lastSentLookSig ||
                        scarlett::abi::ElapsedMs(now, g_lastVehLookSentMs) >= 4000ULL) &&
                    !g_entitySync.AsGiven(localVehNetId, std::vector<uint32_t>(lookItems, lookItems + lookCount), lookPreset)) {
                    g_lastSentLookNetId = localVehNetId;
                    g_lastSentLookSig = lookSig;
                    g_lastVehLookSentMs = now;
                    g_entitySync.LookOf(localVehNetId, std::vector<uint32_t>(lookItems, lookItems + lookCount), lookPreset);
                    std::string itemsPlus;
                    if (lookCount == 0) {
                        itemsPlus = "none";
                    } else {
                        itemsPlus = "b64:" + scarlett::syncb64::EncodeU32(
                            std::vector<uint32_t>(lookItems, lookItems + lookCount));
                    }
                    char lookPkt[1400];
                    std::snprintf(lookPkt, sizeof(lookPkt), "VEH_LOOK:%s|0x%08x|%s|%x",
                        selfIdCopy.c_str(), localVehNetId, itemsPlus.c_str(), lookPreset);
                    {
                        char lookTrace[256];
                        std::snprintf(
                            lookTrace,
                            sizeof(lookTrace),
                            "[veh-look] tx %s netId=0x%08X model=0x%llX items=%zu preset=0x%X",
                            selfIdCopy.c_str(),
                            localVehNetId,
                            static_cast<unsigned long long>(vehModel),
                            lookCount,
                            lookPreset);
                        scarlett::trace::GlobalSyncTrace().Emit(
                            "veh_look", "tx", selfIdCopy, vehModel, localVehNetId,
                            telemetryPos.x, telemetryPos.y, telemetryPos.z, lookTrace);
                    }
                    const TickLock lock(g_stateMutex);
                    g_outgoingRawUdp.push_back(lookPkt);
                }
            }
        }
    }

    std::vector<scarlett::peers::PeerHitOut> outgoingHits;
    g_remotePeers.DrainOutgoingHits(outgoingHits);
    if (!outgoingHits.empty() && !selfIdCopy.empty()) {
        int32_t totalHitDmg = 0;
        {
            const TickLock lock(g_stateMutex);
            for (const auto& h : outgoingHits) {
                char hitPkt[192];
                std::snprintf(
                    hitPkt, sizeof(hitPkt), "HIT:%s|%s|0x%08x|%d|%d",
                    selfIdCopy.c_str(), h.victimId.c_str(), h.weaponHash, h.damage, h.bone);
                g_outgoingRawUdp.push_back(hitPkt);
                totalHitDmg += h.damage;
            }
        }
        g_nametagOverlay.ShowHitMarker(totalHitDmg, false);
    }

    bool promptSet = false;
    // A dead player's game soon stops running scripts, so the offer lasts only while it can work.
    // Part of the entity registry: while the server keeps it off, reviving works as it always did.
    const bool limitedRevive = g_entitySync.Active();
    static std::map<std::string, scarlett::ent::ReviveWindow> s_revives;
    if (!limitedRevive) s_revives.clear();
    else {
        std::vector<std::pair<std::string, int32_t>> healths;
        g_remotePeers.CollectHealth(healths);
        std::map<std::string, scarlett::ent::ReviveWindow> next;
        for (const auto& h : healths) {
            scarlett::ent::ReviveWindow& w = next[h.first];
            const auto known = s_revives.find(h.first);
            if (known != s_revives.end()) w = known->second;
            w.See(h.second, now);
            const auto outcome = w.Take();
            if (outcome == scarlett::ent::ReviveWindow::Outcome::Revived) {
                std::string revName = g_remotePeers.GetPeerDisplayName(h.first);
                g_remotePeers.RevivePeerImmediate(base, h.first, revName);
                const std::string revMsg = std::string(scarlett::i18n::Tr("Revived ", "Reanimaste a ")) + revName;
                g_nametagOverlay.ShowToast(revMsg, 3000);
                g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, revMsg);
            } else if (outcome == scarlett::ent::ReviveWindow::Outcome::TooLate) {
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("Too late to revive", "Ya era tarde para reanimar"), 3000);
            }
        }
        s_revives.swap(next);
    }
    if (modeCopy != "deathmatch" && !g_nametagOverlay.IsInputCaptured()) {
        std::string downedId;
        std::string downedName;
        if (g_remotePeers.FindNearbyDownedPeer(pos, 4.0f, downedId, downedName) && (!limitedRevive || s_revives[downedId].Offer(now))) {
            g_nametagOverlay.SetRevivePrompt(
                std::string(scarlett::i18n::Tr("[E] Revive ", "[E] Reanimar a ")) + downedName);
            promptSet = true;
            static bool s_prevE = false;
            static ULONGLONG s_lastReviveMs = 0;
            bool curE = scarlett::input::PlayerKeyDown('E');
            if (curE && !s_prevE && scarlett::abi::ElapsedMs(now, s_lastReviveMs) >= 1500ULL) {
                s_lastReviveMs = now;
                std::string revName;
                if (!limitedRevive) {
                    if (g_remotePeers.RevivePeerImmediate(base, downedId, revName)) {
                        const std::string revMsg = std::string(scarlett::i18n::Tr("Revived ", "Reanimaste a ")) + revName;
                        g_nametagOverlay.ShowToast(revMsg, 3000);
                        g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, revMsg);
                        if (!selfIdCopy.empty()) {
                            const TickLock lock(g_stateMutex);
                            g_outgoingRawUdp.push_back("REVIVE:" + selfIdCopy + "|" + downedId);
                        }
                    }
                } else if (!selfIdCopy.empty()) {
                    s_revives[downedId].Asked(now);
                    tickLogs.push_back("[revive] asked for " + downedId);
                    const TickLock lock(g_stateMutex);
                    g_outgoingRawUdp.push_back("REVIVE:" + selfIdCopy + "|" + downedId);
                }
            }
            s_prevE = curE;
        }
    }
    if (!promptSet && !localVehicle.IsValid() && !g_nametagOverlay.IsInputCaptured()) {
        scarlett::abi::NativeHandle nearVeh{};
        std::string nearPeerName;
        uint32_t nearVehNetId = 0;
        if (g_remotePeers.FindNearbyPeerVehicleForPassenger(base, pos, 5.0f, nearVeh, nearPeerName, nearVehNetId)) {
            g_nametagOverlay.SetRevivePrompt(
                std::string(scarlett::i18n::Tr("[G] Enter as passenger (", "[G] Subir de pasajero (")) + nearPeerName + ")");
            promptSet = true;
            static bool s_prevG = false;
            bool curG = scarlett::input::PlayerKeyDown('G');
            if (curG && !s_prevG && scarlett::abi::ElapsedMs(now, g_lastAutoPassMs.load()) >= 1200ULL) {
                g_lastAutoPassMs.store(now);
                int32_t maxPass = scarlett::abi::GetVehicleMaxNumberOfPassengers(base, nearVeh);
                int32_t freeSeat = scarlett::abi::kNativeNoSeat;
                for (int32_t s = 0; s < maxPass; ++s) {
                    if (scarlett::abi::IsVehicleSeatFree(base, nearVeh, s)) {
                        freeSeat = s;
                        break;
                    }
                }
                if (freeSeat < 0 && maxPass == 0 && scarlett::abi::IsVehicleSeatFree(base, nearVeh, 0)) {
                    freeSeat = 0;
                }
                if (freeSeat >= 0) {
                    if (nearVehNetId != 0) {
                        g_localVehNetId = nearVehNetId;
                    }
                    float vehSpeed = scarlett::abi::GetEntitySpeed(base, nearVeh);
                    if (vehSpeed > 1.5f) {
                        scarlett::abi::TaskWarpPedIntoVehicle(base, ped, nearVeh, freeSeat);
                    } else {
                        scarlett::abi::TaskEnterVehicle(base, ped, nearVeh, 6000, freeSeat, 2.0f, 1);
                    }
                } else {
                    g_nametagOverlay.ShowToast(
                        scarlett::i18n::Tr("Vehicle full", "Veh\xC3\xAD" "culo lleno"), 2500);
                }
            }
            s_prevG = curG;
        }
    }
    if (!promptSet) {
        g_nametagOverlay.SetRevivePrompt("");
    }

    g_voiceEngine.SetInputCaptured(g_nametagOverlay.IsInputCaptured() || g_pages.Any());
    std::vector<std::tuple<std::string, float, float, float>> rawSpeakers;
    g_remotePeers.CollectSpeakerPositions(rawSpeakers);
    std::vector<scarlett::voice::SpeakerPos> voiceSpeakers;
    std::unordered_set<std::string> speakingIds;
    voiceSpeakers.reserve(rawSpeakers.size());
    for (const auto& spTuple : rawSpeakers) {
        scarlett::voice::SpeakerPos sp;
        sp.id = std::get<0>(spTuple);
        sp.x = std::get<1>(spTuple);
        sp.y = std::get<2>(spTuple);
        sp.z = std::get<3>(spTuple);
        if (g_voiceEngine.IsPeerSpeaking(sp.id, now)) {
            speakingIds.insert(sp.id);
        }
        voiceSpeakers.push_back(std::move(sp));
    }
    PartOfFrame labels("labels and list");
    std::vector<scarlett::peers::WorldTagSnapshot> worldTagSnaps;
    g_remotePeers.CollectWorldTagSnapshots(base, pos, speakingIds, worldTagSnaps);
    std::vector<scarlett::d3d12::DrawWorldTag> d3dTags;
    d3dTags.reserve(worldTagSnaps.size());
    if (!DrawsPart(scarlett::script::kHudNames)) worldTagSnaps.clear();
    for (const auto& wt : worldTagSnaps) {
        scarlett::d3d12::DrawWorldTag dtag{};
        dtag.label = wt.label;
        dtag.wx = wt.wx;
        dtag.wy = wt.wy;
        dtag.wz = wt.wz;
        dtag.healthFrac = wt.healthFrac;
        dtag.armourFrac = wt.armourFrac;
        dtag.dead = wt.dead;
        dtag.speaking = wt.speaking;
        d3dTags.push_back(std::move(dtag));
    }
    g_d3d12Overlay.SetWorldTags(std::move(d3dTags));
    float camYawRad = scarlett::abi::GetGameplayCamRot(base, 2).z;
    g_voiceEngine.UpdateSpatialState(pos, camYawRad, voiceSpeakers);
    g_sounds.Listen({pos.x, pos.y, pos.z}, camYawRad);
    g_remotePeers.SetSpeakingPeerIds(std::move(speakingIds));
    bool voiceHudEnabled = true;
    bool voiceHudMuted = false;
    int voiceTalkCh = -1;
    std::string voicePttLabel;
    if (g_nametagOverlay.PadTalks(now)) g_voiceEngine.HoldTalk(now);
    g_voiceEngine.GetLocalHudState(now, voiceHudEnabled, voiceHudMuted, voiceTalkCh, voicePttLabel);
    g_nametagOverlay.SetVoiceHudState(voiceHudEnabled, voiceHudMuted, voiceTalkCh, voicePttLabel);

    std::vector<scarlett::ui::ScoreboardRow> sbRows;
    g_remotePeers.BuildScoreboardRows(localNameCopy, localWanted, pos, sbRows, voiceTalkCh >= 0);
    g_nametagOverlay.UpdateScoreboard(std::move(sbRows), serverTitleCopy);

    uint32_t localCash = scarlett::abi::GetPedMoney(base, ped);
    int32_t localHealth = scarlett::abi::GetEntityHealth(base, ped);
    // The server credits kills from this value: 0 means dead, whatever the game leaves in the health field.
    if (scarlett::abi::IsPedDeadOrDying(base, ped)) localHealth = 0;

    g_localIsDriver.store(localSeat == 0, std::memory_order_relaxed);
    g_localDrivingFast.store(
        localSeat == 0 && (velocity.x * velocity.x + velocity.y * velocity.y) > 1.0f,
        std::memory_order_relaxed);
    g_localCombatFast.store(localAiming || localShooting, std::memory_order_relaxed);
    g_localMovingOnFoot.store(
        localSeat < 0 && (velocity.x * velocity.x + velocity.y * velocity.y) > 0.20f,
        std::memory_order_relaxed);

    static scarlett::rules::MotionTruth s_motion;
    const float motion = s_motion.Factor(
        telemetryPos.x, telemetryPos.y, telemetryPos.z,
        std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z), now);

    const TickLock lock(g_stateMutex);
    if (!tickLogs.empty()) {
        g_pendingTickLogs.insert(g_pendingTickLogs.end(), tickLogs.begin(), tickLogs.end());
    }
    g_localState = LocalSnapshot{
        true,
        telemetryPos.x,
        telemetryPos.y,
        telemetryPos.z,
        telemetryHeading,
        vehModel,
        localPedModel,
        localWanted,
        localCash,
        localHealth,
        velocity.x * motion,
        velocity.y * motion,
        velocity.z * motion,
        localSeat,
        localVehNetId,
        localWeapon,
        rotation.x,
        rotation.y,
        rotation.z,
        localShooting,
        localAiming,
        localSprinting,
        localArmour,
        localVehSteer,
        localVehFwdSpeed * motion,
        localVehFlags | (localFlies ? scarlett::peers::kVehFlagFlies : 0u),
        localAimX,
        localAimY,
        localAimZ,
        localHasAimTarget,
        now,
        static_cast<uint32_t>(static_cast<uint64_t>(scarlett::body::FineMs())) | 1u};  // zero means that it is not said
}

void ApplyWorldJson(const std::string& json) {
    std::string weather = ExtractJsonString(json, "weather");
    const std::string weatherFrom = ExtractJsonString(json, "weatherFrom");
    const int weatherMs = ExtractJsonInt(json, "weatherMs", 0), weatherOver = weatherFrom.empty() ? 0 : (std::max)(0, ExtractJsonInt(json, "weatherOver", 0));
    int hour = ExtractJsonInt(json, "gameHour", ExtractJsonInt(json, "hour", -1));
    int minute = ExtractJsonInt(json, "gameMinute", ExtractJsonInt(json, "minute", 0));
    int scale = ExtractJsonInt(json, "timeScale", 1);
    std::string mode = ToLowerCopy(TrimCopy(ExtractJsonString(json, "gameMode")));
    if (mode.empty()) mode = "freeroam";
    bool ff = ExtractJsonBool(json, "friendlyFire", true);
    double rawTraffic = ExtractJsonDouble(json, "trafficDensity", 1.0);
    double rawPeds = ExtractJsonDouble(json, "pedDensity", 1.0);
    bool randomCops = ExtractJsonBool(json, "randomCops", true);
    bool sharedAmb = ExtractJsonBool(json, "sharedAmbient", true);
    bool voiceEn = ExtractJsonBool(json, "voiceEnabled", true);
    bool liveMenus = ExtractJsonBool(json, "liveMenus", false);
    double rawVoiceRng = ExtractJsonDouble(json, "voiceRange", 35.0);
    double voiceRng = (std::isfinite(rawVoiceRng) && rawVoiceRng > 0.0) ? (std::max)(10.0, (std::min)(120.0, rawVoiceRng)) : 35.0;
    if (weather.empty() || hour < 0) return;

    float tDens = std::isfinite(rawTraffic) ? static_cast<float>((std::max)(0.0, (std::min)(1.5, rawTraffic))) : 1.0f;
    float pDens = std::isfinite(rawPeds) ? static_cast<float>((std::max)(0.0, (std::min)(1.5, rawPeds))) : 1.0f;
    g_targetTrafficDensity.store(tDens);
    g_targetPedDensity.store(pDens);
    g_randomCopsEnabled.store(randomCops);
    g_sharedAmbientEnabled.store(sharedAmb);
    g_ambientSync.SetSharedEnabled(sharedAmb);
    g_voiceEngine.SetServerVoiceState(voiceEn, voiceRng);
    g_friendlyFire.store(ff);
    g_liveMenus.store(liveMenus);
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_gameMode = mode;
    g_lastServerEnv = PendingWorldEnv{true, weather, weatherFrom, GetTickCount64() - static_cast<uint64_t>((std::max)(0, weatherMs)), static_cast<uint64_t>(weatherOver), hour, minute, scale, mode, ff};
    if (!g_studioActiveAtomic.load()) {
        g_pendingEnv = g_lastServerEnv;
    }
}

scarlett::ui::EventKind ParseFeedEventKind(const std::string& kindStr) {
    if (kindStr == "kill") return scarlett::ui::EventKind::Kill;
    if (kindStr == "join") return scarlett::ui::EventKind::Join;
    if (kindStr == "leave") return scarlett::ui::EventKind::Leave;
    if (kindStr == "wanted") return scarlett::ui::EventKind::Wanted;
    if (kindStr == "server") return scarlett::ui::EventKind::Server;
    return scarlett::ui::EventKind::Info;
}

std::string FormatLocalizedEvent(const std::string& kind, const std::string& payload) {
    if (kind == "kill") {
        size_t sep = payload.find('|');
        if (sep != std::string::npos) {
            std::string killer = payload.substr(0, sep);
            std::string victim = payload.substr(sep + 1);
            return killer + scarlett::i18n::Tr(" eliminated ", " elimin\xC3\xB3 a ") + victim;
        }
        return payload;
    }
    if (kind == "join") return payload + scarlett::i18n::Tr(" joined the server", " se uni\xC3\xB3 al servidor");
    if (kind == "leave") return payload + scarlett::i18n::Tr(" disconnected", " se desconect\xC3\xB3");
    return payload;
}

void ProcessTextDatagram(
    const std::string& pkt,
    const std::string& selfId,
    std::string& modeCopy,
    const std::wstring& modDir) {
        if (pkt.rfind("WORLD:", 0) == 0) {
            ApplyWorldJson(pkt.substr(6));
            std::lock_guard<std::mutex> lock(g_stateMutex);
            modeCopy = g_gameMode;
        } else if (pkt.rfind("SYNC:", 0) == 0) {
            scarlett::peers::PeerSyncSample sample{};
            if (ParseSyncPayload(pkt.substr(5), sample) && !sample.id.empty() && sample.id != selfId) {
                g_remotePeers.OnSyncPacket(sample);
            }
        } else if (pkt.rfind("HIT:", 0) == 0) {
            bool pvpOk = g_friendlyFire.load() || (modeCopy == "deathmatch");
            std::string body = pkt.substr(4);
            size_t p1 = body.find('|');
            size_t p2 = (p1 != std::string::npos) ? body.find('|', p1 + 1) : std::string::npos;
            size_t p3 = (p2 != std::string::npos) ? body.find('|', p2 + 1) : std::string::npos;
            if (pvpOk && p1 != std::string::npos && p2 != std::string::npos && p3 != std::string::npos) {
                std::string attacker = body.substr(0, p1);
                std::string victim = body.substr(p1 + 1, p2 - p1 - 1);
                uint32_t wpnHash = static_cast<uint32_t>(std::strtoul(body.substr(p2 + 1, p3 - p2 - 1).c_str(), nullptr, 0));
                int32_t dmg = static_cast<int32_t>(std::strtol(body.substr(p3 + 1).c_str(), nullptr, 10));
                const size_t p4 = body.find('|', p3 + 1);  // an older server does not say where
                const long where = p4 == std::string::npos ? -1 : std::strtol(body.c_str() + p4 + 1, nullptr, 10);
                if (victim == selfId && dmg > 0 && dmg <= 200) {
                    std::string attackerDisplay = g_remotePeers.GetPeerDisplayName(attacker);
                    if (attackerDisplay.empty()) attackerDisplay = attacker;
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    g_pendingCombatActions.push_back(PendingCombatAction{false, dmg, wpnHash, attacker, attackerDisplay, where > 0 && where <= 0xFFFF ? static_cast<int32_t>(where) : -1});
                }
            }
        } else if (pkt.rfind("SHOT:", 0) == 0) {
            std::string body = pkt.substr(5);
            std::vector<std::string> parts;
            size_t st = 0;
            while (st <= body.size()) {
                size_t sp = body.find('|', st);
                if (sp == std::string::npos) {
                    parts.push_back(body.substr(st));
                    break;
                }
                parts.push_back(body.substr(st, sp - st));
                st = sp + 1;
            }
            if (parts.size() >= 8 && !parts[0].empty() && parts[0] != selfId) {
                float sx = static_cast<float>(std::strtod(parts[1].c_str(), nullptr));
                float sy = static_cast<float>(std::strtod(parts[2].c_str(), nullptr));
                float sz = static_cast<float>(std::strtod(parts[3].c_str(), nullptr));
                float ex = static_cast<float>(std::strtod(parts[4].c_str(), nullptr));
                float ey = static_cast<float>(std::strtod(parts[5].c_str(), nullptr));
                float ez = static_cast<float>(std::strtod(parts[6].c_str(), nullptr));
                uint32_t wpnHash = static_cast<uint32_t>(std::strtoul(parts[7].c_str(), nullptr, 0));
                g_remotePeers.OnShotPacket(parts[0], sx, sy, sz, ex, ey, ez, wpnHash, GetTickCount64());
            }
        } else if (pkt.rfind("OUTFIT:", 0) == 0) {
            std::string body = pkt.substr(7);
            size_t sep = body.find('|');
            if (sep != std::string::npos) {
                std::string peerId = body.substr(0, sep);
                std::string itemsCsv = body.substr(sep + 1);
                if (!peerId.empty() && peerId != selfId && !itemsCsv.empty()) {
                    g_remotePeers.OnOutfitPacket(peerId, itemsCsv);
                    size_t itemCount = 1;
                    for (char ch : itemsCsv) {
                        if (ch == ',') ++itemCount;
                    }
                    char outfitTrace[224];
                    std::snprintf(
                        outfitTrace,
                        sizeof(outfitTrace),
                        "[outfit] rx_legacy %s items=%zu",
                        peerId.c_str(),
                        itemCount);
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "peer_outfit", "rx_legacy", peerId, 0ULL, 0U,
                        0.0f, 0.0f, 0.0f, outfitTrace);
                }
            }
        } else if (pkt.rfind("VEH_LOOK:", 0) == 0) {
            std::string body = pkt.substr(9);
            size_t p1 = body.find('|');
            size_t p2 = (p1 != std::string::npos) ? body.find('|', p1 + 1) : std::string::npos;
            size_t p3 = (p2 != std::string::npos) ? body.find('|', p2 + 1) : std::string::npos;
            if (p1 != std::string::npos && p2 != std::string::npos) {
                std::string peerId = body.substr(0, p1);
                uint32_t netId = static_cast<uint32_t>(std::strtoul(body.substr(p1 + 1, p2 - p1 - 1).c_str(), nullptr, 0));
                std::string itemsStr = (p3 != std::string::npos)
                    ? body.substr(p2 + 1, p3 - p2 - 1)
                    : body.substr(p2 + 1);
                uint32_t preset = (p3 != std::string::npos)
                    ? static_cast<uint32_t>(std::strtoul(body.substr(p3 + 1).c_str(), nullptr, 16))
                    : 0U;
                if (!peerId.empty() && peerId != selfId && netId != 0) {
                    std::vector<uint32_t> items;
                    if (itemsStr.rfind("b64:", 0) == 0) {
                        scarlett::syncb64::DecodeU32(itemsStr.substr(4), items, 200);
                    } else if (!itemsStr.empty() && itemsStr != "none") {
                        size_t st = 0;
                        while (st <= itemsStr.size()) {
                            size_t sp = itemsStr.find('+', st);
                            std::string tok = (sp == std::string::npos) ? itemsStr.substr(st) : itemsStr.substr(st, sp - st);
                            if (!tok.empty()) {
                                uint32_t h = static_cast<uint32_t>(std::strtoul(tok.c_str(), nullptr, 0));
                                if (h != 0) items.push_back(h);
                            }
                            if (sp == std::string::npos) break;
                            st = sp + 1;
                        }
                    }
                    g_remotePeers.OnVehicleLookPacket(netId, items, preset);
                    g_entitySync.LookOf(netId, items, preset, peerId == "scarlett");  // nobody is called like that: it is the server
                    char lookTrace[224];
                    std::snprintf(
                        lookTrace,
                        sizeof(lookTrace),
                        "[veh-look] rx %s netId=0x%08X items=%zu preset=0x%X",
                        peerId.c_str(),
                        netId,
                        items.size(),
                        preset);
                    scarlett::trace::GlobalSyncTrace().Emit(
                        "veh_look", "rx", peerId, 0ULL, netId,
                        0.0f, 0.0f, 0.0f, lookTrace);
                }
            }
        } else if (std::string goneId; scarlett::rules::ParsePeerLeft(pkt, goneId)) {
            if (goneId != selfId) g_remotePeers.MarkDeparted(goneId, GetTickCount64());
        } else if (pkt.rfind("REVIVE:", 0) == 0) {
            std::string body = pkt.substr(7);
            size_t sep = body.find('|');
            if (sep != std::string::npos) {
                std::string rescuer = body.substr(0, sep);
                std::string target = body.substr(sep + 1);
                if (target == selfId) {
                    std::string rescuerDisplay = g_remotePeers.GetPeerDisplayName(rescuer);
                    if (rescuerDisplay.empty()) rescuerDisplay = rescuer;
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    g_pendingCombatActions.push_back(PendingCombatAction{true, 0, 0, rescuer, rescuerDisplay});
                    LogLine(modDir, "Received REVIVE from " + rescuerDisplay);
                }
            }
        } else if (pkt.rfind("CHAT:", 0) == 0) {
            std::string body = pkt.substr(5);
            size_t sep = body.find('|');
            std::string formatted = (sep != std::string::npos)
                ? (body.substr(0, sep) + ": " + body.substr(sep + 1))
                : body;
            if (!formatted.empty()) {
                const bool named = sep != std::string::npos;
                if (!g_scripts.OfferLine(named ? body.substr(0, sep) : std::string(), named ? body.substr(sep + 1) : body))
                    g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Chat, formatted, 9000);
                LogLine(modDir, "[chat] " + formatted);
            }
        } else if (pkt.rfind("AREAHOST:", 0) == 0) {
            std::string body = pkt.substr(9);
            size_t p1 = body.find('|');
            size_t p2 = (p1 != std::string::npos) ? body.find('|', p1 + 1) : std::string::npos;
            size_t p3 = (p2 != std::string::npos) ? body.find('|', p2 + 1) : std::string::npos;
            if (p1 != std::string::npos && p2 != std::string::npos && p3 != std::string::npos) {
                bool isHost = (std::strtol(body.substr(0, p1).c_str(), nullptr, 10) != 0);
                std::string hostId = body.substr(p1 + 1, p2 - p1 - 1);
                int followers = static_cast<int>(std::strtol(body.substr(p2 + 1, p3 - p2 - 1).c_str(), nullptr, 10));
                int epoch = static_cast<int>(std::strtol(body.substr(p3 + 1).c_str(), nullptr, 10));
                std::vector<std::string> roleLogs;
                g_ambientSync.OnAreaHostPacket(isHost, hostId, followers, epoch, GetTickCount64(), roleLogs);
                for (const std::string& l : roleLogs) LogLine(modDir, l);
            }
        } else if (pkt.rfind("AMB_VEH:", 0) == 0) {
            g_ambientSync.OnAmbVehPacket(pkt.substr(8), GetTickCount64());
        } else if (pkt.rfind("AMB_PED:", 0) == 0) {
            g_ambientSync.OnAmbPedPacket(pkt.substr(8), GetTickCount64());
        } else if (pkt.rfind("AMB_HIT:", 0) == 0) {
            g_ambientSync.OnAmbHitPacket(pkt.substr(8));
        } else if (pkt.rfind("AMB_CLAIM:", 0) == 0) {
            g_ambientSync.OnAmbClaimPacket(pkt.substr(10), GetTickCount64());
        } else if (pkt.rfind("VEHDMG:", 0) == 0) {
            std::string body = pkt.substr(7);
            std::vector<std::string> parts;
            size_t st = 0;
            while (st <= body.size()) {
                size_t sp = body.find('|', st);
                if (sp == std::string::npos) { parts.push_back(body.substr(st)); break; }
                parts.push_back(body.substr(st, sp - st));
                st = sp + 1;
            }
            if (parts.size() >= 7 && !parts[0].empty() && parts[0] != selfId) {
                uint32_t netId = static_cast<uint32_t>(std::strtoul(parts[1].c_str(), nullptr, 0));
                int32_t engHp = static_cast<int32_t>(std::strtol(parts[2].c_str(), nullptr, 10));
                int32_t bodyHp = static_cast<int32_t>(std::strtol(parts[3].c_str(), nullptr, 10));
                uint8_t tMask = static_cast<uint8_t>(std::strtoul(parts[4].c_str(), nullptr, 10) & 0xFFu);
                uint8_t dMask = static_cast<uint8_t>(std::strtoul(parts[5].c_str(), nullptr, 10) & 0xFFu);
                uint8_t wMask = static_cast<uint8_t>(std::strtoul(parts[6].c_str(), nullptr, 10) & 0xFFu);
                g_remotePeers.OnVehicleDamagePacket(parts[0], netId, engHp, bodyHp, tMask, dMask, wMask, nullptr, "legacy");
            }
        } else if (pkt.rfind("EVENT:", 0) == 0) {
            std::string body = pkt.substr(6);
            size_t sep = body.find('|');
            std::string kind = (sep != std::string::npos) ? body.substr(0, sep) : "info";
            std::string rawText = (sep != std::string::npos) ? body.substr(sep + 1) : body;
            std::string text = FormatLocalizedEvent(kind, rawText);
            if (!text.empty()) {
                g_nametagOverlay.PushEvent(ParseFeedEventKind(kind), text, 8000);
                LogLine(modDir, "[event:" + kind + "] " + text);
            }
        } else if (pkt.rfind("VOICE:", 0) == 0) {
            g_voiceEngine.OnVoicePacket(pkt.substr(6), GetTickCount64());
        } else if (pkt.rfind("VOICEMUTE:", 0) == 0) {
            bool muted = (pkt.substr(10) == "1");
            g_voiceEngine.SetServerMuted(muted);
            g_nametagOverlay.ShowToast(
                muted
                    ? scarlett::i18n::Tr("Voice muted by server admin.", "Voz silenciada por el admin.")
                    : scarlett::i18n::Tr("Voice unmuted by server admin.", "Voz reactivada por el admin."),
                3200);
        }
}

scarlett::net::NetWatch g_netWatch;  // only the network thread

void DrainUdpInbox(SOCKET sock, const std::wstring& modDir, const std::string& relayAddress) {
    if (sock == INVALID_SOCKET) return;
    std::string selfId;
    std::string modeCopy;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        selfId = g_localPlayerId;
        modeCopy = g_gameMode;
    }

    static std::map<std::string, uint32_t> s_lastMvSeq;
    static std::map<std::string, scarlett::net::SenderClock> s_senderClocks;
    static std::map<std::string, ULONGLONG> s_lastMvRecvMs;
    char buf[2048];
    for (int i = 0; i < 128; ++i) {
        sockaddr_in from{};
        int fromLen = sizeof(from);
        int r = recvfrom(sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (r <= 0) break;
        if (r >= 4 && uint8_t(buf[0]) == scarlett::net::kS2Magic0 && uint8_t(buf[1]) == scarlett::net::kS2Magic1) {
            scarlett::net::Snet2InboundResults res{};
            std::vector<std::vector<uint8_t>> replies;
            g_netWatch.Heard(GetTickCount64());
            g_snet2.OnReceiveDatagram(reinterpret_cast<const uint8_t*>(buf), size_t(r), GetTickCount64(), res, replies);
            for (const auto& rep : replies) SendRawUdpBytes(sock, relayAddress, rep.data(), rep.size());
            if (!res.warningLog.empty()) LogLine(modDir, res.warningLog);
            if (res.tofuMismatch) {
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("WARNING: Server security key changed!", "AVISO: La clave del servidor cambi\xC3\xB3!"), 6000);
            }
            if (res.handshakeCompletedNow) {
                s_lastMvSeq.clear();
                s_senderClocks.clear();
                s_lastMvRecvMs.clear();
                g_pendingSendAppearance.store(true);
                g_prevStudioBucketActive = false;  // a new session starts in the server's bucket
                LogLine(modDir, "SNET2 encrypted AEAD session established (Ed25519+X25519+ChaCha20-Poly1305)");
                g_entitySync.OnNewSession();
                g_live.OnNewSession();
                char address[INET_ADDRSTRLEN]{};
                inet_ntop(AF_INET, &from.sin_addr, address, sizeof(address));
                std::string web;
                bool away = false;
                {
                    std::lock_guard<std::mutex> lk(g_udpCfgMutex);
                    web = g_udpCfg.serverUrl;
                    away = g_udpCfg.serverAway;
                }
                g_pages.NewSession(relayAddress, address, PortOfUrl(web), away);
                g_scripts.OnNewSession(relayAddress);
            }
            for (auto& em : res.entityMessages) {
                g_entitySync.OnMessage(em.tag, std::move(em.payload));
            }
            for (auto& sm : res.scriptMessages) if (sm.tag == scarlett::script::kTagLoadScreen) g_pages.OnLoadScreen(sm.payload); else g_scripts.OnMessage(sm.tag, std::move(sm.payload));
            for (auto& lm : res.liveMessages) g_live.OnMessage(lm.tag, std::move(lm.payload));
            for (const auto& mv : res.movements) {
                if (mv.playerId.empty() || mv.playerId == selfId) continue;
                const ULONGLONG nowMv = GetTickCount64();
                auto itRecv = s_lastMvRecvMs.find(mv.playerId);
                const bool staleSession = (itRecv == s_lastMvRecvMs.end()) ||
                    scarlett::abi::ElapsedMs(nowMv, itRecv->second) > 2000ULL;
                uint32_t& prevSeq = s_lastMvSeq[mv.playerId];
                if (!staleSession && mv.sequence != 0 && prevSeq != 0 &&
                    mv.sequence <= prevSeq && (prevSeq - mv.sequence) < 100u) {
                    continue;
                }
                prevSeq = mv.sequence;
                s_lastMvRecvMs[mv.playerId] = nowMv;
                // One that waited on the way is as old as it really is.
                auto sample = MovementNodeToPeerSample(mv);
                const double late = s_senderClocks[mv.playerId].Late(mv.stampMs, scarlett::body::FineMs());
                sample.nowMs -= (std::min)(static_cast<ULONGLONG>(late), static_cast<ULONGLONG>(200));
                g_remotePeers.OnSyncPacket(sample);
            }
            for (const auto& vd : res.vehDamages) {
                g_remotePeers.OnVehicleDamagePacket("snet2", vd.vehNetId, vd.engHp, vd.bodyHp, vd.tyreMask, vd.doorMask, vd.winMask, vd.deformZones, "snet2");
            }
            for (const auto& ap : res.appearances) {
                if (ap.pid.empty() || ap.pid == selfId) continue;
                g_remotePeers.OnAppearanceNode(ap.pid, ap.pedModel, ap.items, ap.worn);
                char outfitTrace[224];
                std::snprintf(
                    outfitTrace,
                    sizeof(outfitTrace),
                    "[outfit] rx_snet2 %s model=0x%llX items=%zu",
                    ap.pid.c_str(),
                    static_cast<unsigned long long>(ap.pedModel),
                    ap.items.size());
                scarlett::trace::GlobalSyncTrace().Emit(
                    "peer_outfit", "rx_snet2", ap.pid, ap.pedModel, 0U,
                    0.0f, 0.0f, 0.0f, outfitTrace);
            }
            for (const auto& ba : res.bucketAssigns) {
                LogLine(modDir, "SNET2 assigned routing bucket " + std::to_string(ba.bucketId));
                if (!ba.weather.empty() || ba.hour >= 0) {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    if (!ba.weather.empty()) { g_lastServerEnv.weather = ba.weather; g_lastServerEnv.weatherFrom.clear(); g_lastServerEnv.weatherOver = 0; }
                    if (ba.hour >= 0) g_lastServerEnv.hour = ba.hour;
                    if (ba.minute >= 0) g_lastServerEnv.minute = ba.minute;
                    g_lastServerEnv.dirty = true;
                    if (!g_studioActiveAtomic.load()) g_pendingEnv = g_lastServerEnv;
                }
            }
            for (const auto& vf : res.voiceFrames) {
                g_voiceEngine.OnSnet2VoiceFrame(vf, GetTickCount64());
            }
            for (const auto& txt : res.textDatagrams) {
                ProcessTextDatagram(txt, selfId, modeCopy, modDir);
            }
            continue;
        }
        // Anything outside the encrypted session is ignored.
    }
}

std::string BuildCmdSignature(const PendingAdminCmd& c) {
    char buf[256];
    std::snprintf(
        buf, sizeof(buf), "%d|%s|%s|%d|%d",
        static_cast<int>(c.kind), c.textVal.c_str(), c.subVal.c_str(), c.intVal, c.flagVal ? 1 : 0);
    return std::string(buf);
}

/// When the server said that it was going to restart. Zero when it did not.
std::atomic<ULONGLONG> g_restartSaidMs{0};

/// What the player reads when the server does not know the session any more and nobody took them out.
const char* SayWhyOut(bool returnsAlone) {
    const ULONGLONG said = g_restartSaidMs.exchange(0), now = GetTickCount64();
    if (said == 0 || now > said + 600000ULL)
        return scarlett::i18n::Tr("Session ended. Join again from the launcher.", "Sesi\xC3\xB3n terminada. Vuelve a entrar desde el launcher.");
    if (!scarlett::launcher::IsOpen())
        return scarlett::i18n::Tr("The server has restarted. Open the Scarlett launcher to go back in.",
                                  "El servidor se ha reiniciado. Abre el launcher de Scarlett para volver a entrar.");
    return returnsAlone ? scarlett::i18n::Tr("The server is restarting. You go back in by yourself.",
                                             "El servidor se est\xC3\xA1 reiniciando. Vuelves a entrar solo.")
                        : scarlett::i18n::Tr("The server has restarted. The launcher asks you whether to go back in.",
                                             "El servidor se ha reiniciado. El launcher te pregunta si quieres volver.");
}

void DispatchPolledCommands(const std::string& body, const std::wstring& modDir) {
    size_t keyPos = body.find("\"commands\"");
    if (keyPos == std::string::npos) return;
    size_t arrStart = body.find('[', keyPos);
    if (arrStart == std::string::npos) return;

    std::vector<PendingAdminCmd> batch;
    bool inStr = false;
    bool escaped = false;
    int depth = 0;
    size_t objStart = std::string::npos;

    for (size_t i = arrStart + 1; i < body.size(); ++i) {
        char c = body[i];
        if (escaped) { escaped = false; continue; }
        if (inStr) {
            if (c == '\\') escaped = true;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') { inStr = true; continue; }
        if (c == ']' && depth == 0) break;
        if (c == '{') {
            if (depth == 0) objStart = i;
            ++depth;
        } else if (c == '}') {
            if (depth > 0) --depth;
            if (depth == 0 && objStart != std::string::npos) {
                std::string cmdJson = body.substr(objStart, i - objStart + 1);
                objStart = std::string::npos;

                std::string type = ExtractJsonString(cmdJson, "type");
                if (type == "teleport") {
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::Teleport;
                    cmd.x = static_cast<float>(std::strtod(ExtractJsonString(cmdJson, "x").c_str(), nullptr));
                    cmd.y = static_cast<float>(std::strtod(ExtractJsonString(cmdJson, "y").c_str(), nullptr));
                    cmd.z = static_cast<float>(std::strtod(ExtractJsonString(cmdJson, "z").c_str(), nullptr));
                    batch.push_back(cmd);
                } else if (type == "set_money") {
                    std::string cashStr = ExtractJsonString(cmdJson, "cash");
                    int32_t cash = !cashStr.empty()
                        ? static_cast<int32_t>(std::strtol(cashStr.c_str(), nullptr, 10))
                        : ExtractJsonInt(cmdJson, "cash", 0);
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::SetMoney;
                    cmd.intVal = (cash < 0) ? 0 : cash;
                    batch.push_back(cmd);
                } else if (type == "announce") {
                    std::string text = ExtractJsonString(cmdJson, "text");
                    if (!text.empty()) {
                        std::string pfx = scarlett::i18n::Tr("Server: ", "Servidor: ");
                        g_nametagOverlay.ShowToast(pfx + text, 6000);
                        g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Server, "[" + std::string(scarlett::i18n::Tr("Server", "Servidor")) + "] " + text, 8500);
                        LogLine(modDir, "Server announce: " + text);
                    }
                } else if (type == "restart") {
                    // Its words come apart, as an announcement. Less than zero is that it was cancelled.
                    const long left = std::strtol(ExtractJsonString(cmdJson, "seconds").c_str(), nullptr, 10);
                    g_restartSaidMs.store(left < 0 ? 0 : GetTickCount64() + static_cast<ULONGLONG>(left) * 1000);
                } else if (type == "wanted") {
                    std::string lvlStr = ExtractJsonString(cmdJson, "level");
                    int32_t lvl = !lvlStr.empty()
                        ? static_cast<int32_t>(std::strtol(lvlStr.c_str(), nullptr, 10))
                        : ExtractJsonInt(cmdJson, "level", 0);
                    if (lvl < 0) lvl = 0;
                    if (lvl > scarlett::police::kMostStars) lvl = scarlett::police::kMostStars;
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::Wanted;
                    cmd.intVal = lvl;
                    batch.push_back(cmd);
                } else if (type == "never_wanted") {
                    std::string enStr = ToLowerCopy(TrimCopy(ExtractJsonString(cmdJson, "enabled")));
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::NeverWanted;
                    cmd.flagVal = (enStr == "true" || enStr == "1" || ExtractJsonBool(cmdJson, "enabled", true));
                    batch.push_back(cmd);
                } else if (type == "clear_vehicles") {
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::ClearVehicles;
                    batch.push_back(cmd);
                } else if (type == "set_character") {
                    std::string mdl = TrimCopy(ExtractJsonString(cmdJson, "model"));
                    if (!mdl.empty()) {
                        PendingAdminCmd cmd{};
                        cmd.kind = CmdKind::SetCharacter;
                        cmd.textVal = mdl;
                        batch.push_back(cmd);
                    }
                } else if (type == "spawn_entity") {
                    std::string ent = TrimCopy(ExtractJsonString(cmdJson, "entity"));
                    std::string warpStr = ToLowerCopy(TrimCopy(ExtractJsonString(cmdJson, "warpInto")));
                    if (!ent.empty()) {
                        PendingAdminCmd cmd{};
                        cmd.kind = CmdKind::SpawnEntity;
                        cmd.textVal = ent;
                        cmd.flagVal = (warpStr == "true" || warpStr == "1" || ExtractJsonBool(cmdJson, "warpInto", false));
                        batch.push_back(cmd);
                    }
                } else if (type == "heal") {
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::Heal;
                    batch.push_back(cmd);
                } else if (type == "godmode") {
                    std::string enStr = ToLowerCopy(TrimCopy(ExtractJsonString(cmdJson, "enabled")));
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::GodMode;
                    cmd.flagVal = (enStr == "true" || enStr == "1" || ExtractJsonBool(cmdJson, "enabled", true));
                    batch.push_back(cmd);
                } else if (type == "repair_vehicle") {
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::RepairVehicle;
                    batch.push_back(cmd);
                } else if (type == "give_item") {
                    std::string itemId = TrimCopy(ExtractJsonString(cmdJson, "itemId"));
                    std::string name = TrimCopy(ExtractJsonString(cmdJson, "name"));
                    std::string qStr = ExtractJsonString(cmdJson, "quantity");
                    int32_t qty = !qStr.empty()
                        ? static_cast<int32_t>(std::strtol(qStr.c_str(), nullptr, 10))
                        : ExtractJsonInt(cmdJson, "quantity", 1);
                    PendingAdminCmd cmd{};
                    cmd.kind = CmdKind::GiveItem;
                    cmd.textVal = name.empty() ? itemId : name;
                    cmd.subVal = itemId;
                    cmd.intVal = (qty > 0) ? qty : 1;
                    batch.push_back(cmd);
                } else if (type == "creator") {
                    double cx = ExtractJsonDouble(cmdJson, "x", 0.0);
                    double cy = ExtractJsonDouble(cmdJson, "y", 0.0);
                    double cz = ExtractJsonDouble(cmdJson, "z", 0.0);
                    if (std::abs(cx) + std::abs(cy) > 1.0) {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        g_creatorSpawn.x = static_cast<float>(cx);
                        g_creatorSpawn.y = static_cast<float>(cy);
                        g_creatorSpawn.z = static_cast<float>(cz);
                    }
                    g_pendingStudioIsInitial.store(true);
                    g_pendingOpenStudio.store(true);
                }
            }
        }
    }

    if (!batch.empty()) {
        // Deduplicate multiple teleports (keep last) and duplicate clicks inside the same poll batch.
        size_t lastTpIdx = std::string::npos;
        for (size_t i = 0; i < batch.size(); ++i) {
            if (batch[i].kind == CmdKind::Teleport) lastTpIdx = i;
        }
        std::vector<PendingAdminCmd> filtered;
        std::vector<std::string> seenSigs;
        filtered.reserve(batch.size());
        for (size_t i = 0; i < batch.size(); ++i) {
            if (batch[i].kind == CmdKind::Teleport && i != lastTpIdx) continue;
            if (batch[i].kind != CmdKind::Teleport) {
                std::string sig = BuildCmdSignature(batch[i]);
                bool dup = false;
                for (const std::string& s : seenSigs) {
                    if (s == sig) { dup = true; break; }
                }
                if (dup) continue;
                seenSigs.push_back(std::move(sig));
            }
            filtered.push_back(batch[i]);
        }

        // Cross-batch guard: the host UI can enqueue the same teleport twice (double click /
        // duplicated waypoint button). Drop identical coordinates inside a 1.2 s window.
        static std::mutex s_tpDedupeMu;
        static float s_lastTpX = 0.0f;
        static float s_lastTpY = 0.0f;
        static float s_lastTpZ = 0.0f;
        static ULONGLONG s_lastTpMs = 0;
        std::vector<PendingAdminCmd> finalBatch;
        finalBatch.reserve(filtered.size());
        {
            std::lock_guard<std::mutex> dedupeLock(s_tpDedupeMu);
            ULONGLONG nowDedupe = GetTickCount64();
            for (const auto& cmd : filtered) {
                if (cmd.kind == CmdKind::Teleport) {
                    bool sameSpot = std::fabs(cmd.x - s_lastTpX) < 0.05f &&
                                    std::fabs(cmd.y - s_lastTpY) < 0.05f &&
                                    std::fabs(cmd.z - s_lastTpZ) < 0.05f;
                    if (sameSpot && (nowDedupe - s_lastTpMs) < 1200) {
                        LogLine(modDir, "Dropped duplicate teleport command within 1.2s");
                        continue;
                    }
                    s_lastTpX = cmd.x;
                    s_lastTpY = cmd.y;
                    s_lastTpZ = cmd.z;
                    s_lastTpMs = nowDedupe;
                }
                finalBatch.push_back(cmd);
            }
        }
        if (finalBatch.empty()) return;

        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_pendingCmds.insert(g_pendingCmds.end(), finalBatch.begin(), finalBatch.end());
    }
}

std::string g_leftToken;  // the session that the player left on purpose, under g_udpCfgMutex

bool WasLeft(const std::string& token) {
    std::lock_guard<std::mutex> lk(g_udpCfgMutex);
    return !g_leftToken.empty() && token == g_leftToken;
}

/// The server is told, so that the others do not see this player standing there for half a minute. A message can be lost: it goes
/// three times, and the ones that arrive late belong to a session that is already closed.
void SayGoodbye(SOCKET udpSock) {
    std::string relay;
    {
        std::lock_guard<std::mutex> lk(g_udpCfgMutex);
        relay = g_udpCfg.relayAddress;
    }
    for (int i = 0; i < 3 && !relay.empty(); ++i) {
        if (i > 0) Sleep(20);
        for (const auto& d : g_snet2.SealMessages({scarlett::net::Tlv{uint8_t(scarlett::net::Tag::Goodbye), {}}}))
            SendRawUdpBytes(udpSock, relay, d.data(), d.size());
    }
}

/// Leaves the server and stays in the game.
void LeaveServer(SOCKET udpSock) {
    if (!g_sessionActive.load()) {
        g_nametagOverlay.ShowToast(scarlett::i18n::Tr("You are not on a server.", "No est\xC3\xA1s en ning\xC3\xBAn servidor."), 3000);
        return;
    }
    SayGoodbye(udpSock);
    {
        std::lock_guard<std::mutex> lk(g_udpCfgMutex);
        g_leftToken = g_udpCfg.sessionToken;
    }
    g_snet2.Reset();
    g_pages.NewSession("");
    g_scripts.OnSessionEnd();
    g_sessionActive.store(false);
    g_cleanupPeersRequested.store(true);
    const std::string key = g_panel.KeyName();
    g_nametagOverlay.ShowToast(
        scarlett::i18n::Tr("You left the server and you are still in your game. To come back or to go to another: ",
                           "Has salido del servidor y sigues en tu partida. Para volver o ir a otro: ") + (key == "NONE" ? std::string("/menu") : key), 7000);
}

/// The game closes in order: what was being tried did not make it fall.
void NothingFell() {
    g_pages.OnExit();
    scarlett::phone::PhoneGlass::OnExit();
    scarlett::picture::PictureStore::The().OnExit();
    scarlett::ownmodel::ModelStore::The().OnExit();
    scarlett::game::ObjectScreens::The().OnExit();
    g_live.OnExit();
    scarlett::Tried::OnExit();
}

void TakeMenuPick(SOCKET udpSock) {
    using scarlett::menu::Pick;
    const Pick pick = scarlett::menu::PauseMenu::TakePick();
    if (pick == Pick::None) return;
    LogLine(ResolveModsDirectory(), pick == Pick::Quit ? "pause menu: close the game" : "pause menu: leave the server");
    if (pick == Pick::Leave) return LeaveServer(udpSock);
    SayGoodbye(udpSock);
    scarlett::wheel::Wheel::The().Stop();  // its motor, and its own spring back
    NothingFell();
    TerminateProcess(GetCurrentProcess(), 0);  // the build of a console has no row to close itself, and no function for it
}

/// The steering wheel, on until the player says no.
void TurnWheel(const std::wstring& modDir, bool on) {
    auto& wheel = scarlett::wheel::Wheel::The();
    if (on == wheel.On()) return;
    const std::wstring off = modDir + kWheelOffFile;
    if (on) { DeleteFileW(off.c_str()); wheel.Start(); } else { scarlett::voice::detail::WriteSmallFile(off, ""); wheel.Stop(); }
    LogLine(modDir, on ? "[wheel] on" : "[wheel] off");
}

/// The orders that this computer does by itself, from the chat or from the console of the panel. They also serve without a server.
bool OwnOrder(SOCKET udpSock, const std::wstring& modDir, const SessionConfig& cfg, const std::string& msg) {
    if (g_panel.Order(msg)) return true;
    if (msg == "/discord on" || msg == "/discord off") {
        const bool on = msg == "/discord on";
        AllowDiscord(modDir, on);
        g_nametagOverlay.ShowToast(on ? scarlett::i18n::Tr("Your Discord shows what the server says about your game", "Tu Discord muestra lo que el servidor dice de tu partida")
                                      : scarlett::i18n::Tr("Your Discord does not show anything from the servers", "Tu Discord no muestra nada de los servidores"), 4000);
        return true;
    }
    if (msg == "/bug" || msg.rfind("/bug ", 0) == 0) {
        SaveBug(modDir, cfg, TrimCopy(msg.substr(4)));
        return true;
    }
    if (msg == "/taskorder on" || msg == "/taskorder off") {
        const bool on = msg == "/taskorder on";
        scarlett::calls::OrderTasks(on);
        LogLine(modDir, std::string("[tasks] ") + (on ? "on, " : "off, ") + std::to_string(scarlett::calls::TasksInOrder()) + " in order so far");
        g_nametagOverlay.ShowToast(on ? scarlett::i18n::Tr("The characters get their tasks in the order of the game", "Los personajes reciben sus tareas en el orden del juego")
                                      : scarlett::i18n::Tr("The characters get their tasks without an order", "Los personajes reciben sus tareas sin orden"), 4000);
        return true;
    }
    if (msg == "/limits" || msg == "/limits on" || msg == "/limits off") {
        scarlett::room::Room& room = scarlett::room::TheRoom();
        if (msg != "/limits") room.Turn(msg == "/limits on");
        g_nametagOverlay.ShowToast(std::string(room.On() ? scarlett::i18n::Tr("The game keeps room for what matters", "El juego guarda sitio para lo importante")
                                                         : scarlett::i18n::Tr("Nobody waits for room in the game", "Nadie espera a que haya sitio en el juego")) + ": " + room.Numbers(false), 8000);
        LogLine(modDir, std::string("[room] ") + (room.On() ? "on, " : "off, ") + room.Numbers(true));
        return true;
    }
    if (msg == "/crashlog on" || msg == "/crashlog off") {
        const bool on = msg == "/crashlog on";
        WriteFalls(modDir, on);
        g_nametagOverlay.ShowToast(on ? scarlett::i18n::Tr("If the game closes by itself, the reason is written down", "Si el juego se cierra solo, se apunta el motivo")
                                      : scarlett::i18n::Tr("Nothing is written down when the game closes by itself", "Ya no se apunta nada cuando el juego se cierra solo"), 4000);
        return true;
    }
    if (msg == "/disconnect") {
        LeaveServer(udpSock);
        return true;
    }
    if (msg.rfind("/blockvoice ", 0) == 0 && msg.size() > 12) {
        std::string targetId = TrimCopy(msg.substr(12));
        g_voiceEngine.SetPlayerBlocked(targetId, true);
        g_nametagOverlay.ShowToast("Voice blocked: " + targetId, 3000);
        return true;
    }
    if (std::vector<std::string> said; scarlett::voice::VoiceOrder(g_voiceEngine, msg, said)) {
        for (const std::string& line : said) g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Chat, line, 9000);
        return true;
    }
    {
        std::string said;
        bool on = scarlett::pads::PadHid::The().On(), changed = false;
        if (scarlett::pads::PadOrder(msg, on, changed, said)) {
            const std::wstring off = modDir + kPadsOffFile;
            if (changed && on) { DeleteFileW(off.c_str()); scarlett::pads::PadHid::The().Start(); }
            else if (changed) { scarlett::voice::detail::WriteSmallFile(off, ""); scarlett::pads::PadHid::The().Stop(); }
            LogLine(modDir, std::string("[pad] ") + (on ? "on, " : "off, ") + std::to_string(scarlett::pads::PadGame::Kept()) + " times kept from the game");
            g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Chat, said, 9000);
            return true;
        }
    }
    {
        std::string said;
        auto& wheel = scarlett::wheel::Wheel::The();
        bool on = wheel.On(), changed = false;
        if (scarlett::wheel::WheelOrder(msg, on, changed, wheel.TheDesk(), said)) {
            if (changed) TurnWheel(modDir, on);
            g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Chat, said, 9000);
            return true;
        }
    }
    if (std::string said; msg.rfind("/names", 0) == 0) {
        scarlett::sight::NameChoices names = g_remotePeers.Names();
        const scarlett::sight::NameChoices before = names;
        if (scarlett::sight::NameOrder(names, msg, said)) {
            g_remotePeers.ChooseNames(names);
            if (!(names == before)) scarlett::voice::detail::WriteSmallFile(modDir + L"\\scarlett_names.txt", names.Text());
            g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Chat, said, 9000);
            return true;
        }
    }
    return false;
}

DWORD WINAPI UdpSyncThread(LPVOID) {
    WSADATA wsa{};
    bool wsaReady = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    SOCKET udpSock = wsaReady ? socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP) : INVALID_SOCKET;
    if (udpSock != INVALID_SOCKET) {
        u_long nonBlocking = 1;
        ioctlsocket(udpSock, FIONBIO, &nonBlocking);
    }

    std::string warnedToken;
    ULONGLONG lastSyncSendMs = 0;
    ULONGLONG lastAppearanceSentMs = 0;
    uint64_t lastAppearancePedModel = 0;
    uint64_t lastAppearanceSig = 0;
    while (g_running.load()) {
        TakeMenuPick(udpSock);
        if (!g_sessionActive.load() || !g_hasUdpCfg.load()) {
            g_netWatch.Reset();
            std::vector<std::string> orders;
            g_nametagOverlay.DrainOutgoingChats(orders);
            for (const std::string& order : orders)
                if (!OwnOrder(udpSock, ResolveModsDirectory(), SessionConfig{}, order)) g_nametagOverlay.ShowToast(scarlett::i18n::Tr("You are not on a server.", "No est\xC3\xA1s en ning\xC3\xBAn servidor."), 3000);
            Sleep(50);
            continue;
        }

        SessionConfig cfg{};
        {
            std::lock_guard<std::mutex> lk(g_udpCfgMutex);
            cfg = g_udpCfg;
        }
        if (cfg.relayAddress.empty() || WasLeft(cfg.sessionToken)) {
            Sleep(50);
            continue;
        }

        std::wstring modDir = ResolveModsDirectory();
        g_snet2.Configure(modDir, cfg.relayAddress, cfg.playerId, cfg.sessionToken, cfg.serverKeyHex);
        DrainUdpInbox(udpSock, modDir, cfg.relayAddress);

        ULONGLONG now = GetTickCount64();
        g_snet2.SetEntityTraffic(g_entitySync.Active());
        for (const auto& s2Pkt : g_snet2.StepHandshakeAndMaintenance(now)) {
            SendRawUdpBytes(udpSock, cfg.relayAddress, s2Pkt.data(), s2Pkt.size());
        }
        bool studioNow = g_studioActiveAtomic.load();
        if (studioNow != g_prevStudioBucketActive && g_snet2.IsConnected()) {
            g_prevStudioBucketActive = studioNow;
            uint32_t fnv = 2166136261u;
            for (unsigned char ch : cfg.playerId) { fnv ^= ch; fnv *= 16777619u; }
            int32_t bkt = studioNow ? static_cast<int32_t>(100000u + (fnv & 0xFFFFu)) : 0;
            g_snet2.SendReliableBucket(bkt);
        }
        if (g_snet2.IsConnected()) {
            g_remotePeers.SetAdaptiveDelayMs(g_snet2.GetAdaptiveRenderDelayMs());
            const auto ping = g_snet2.GetPing();
            const std::string line = g_netWatch.Turn(now, ping.first, ping.second);
            if (!line.empty()) LogLine(modDir, line);
        }
        const int failedNow = g_snet2.HasSessionKey() ? g_snet2.FailedAttempts() : 3;
        if (failedNow >= 3 && warnedToken != cfg.sessionToken) {
            warnedToken = cfg.sessionToken;
            LogLine(modDir, g_snet2.HasSessionKey()
                ? "SNET2 the server does not answer or rejects this session; still retrying"
                : "SNET2 session key missing: join again from the launcher");
            g_nametagOverlay.ShowToast(
                scarlett::i18n::Tr("No connection to the server. If it persists, join again from the launcher.",
                                   "Sin conexi\xC3\xB3n con el servidor. Si sigue, vuelve a entrar desde el launcher."), 8000);
        } else if (failedNow == 0 && g_snet2.IsConnected()) {
            warnedToken.clear();
        }

        std::vector<scarlett::peers::PeerEvent> peerEvents;
        g_remotePeers.DrainEvents(peerEvents);
        for (const auto& ev : peerEvents) {
            std::string formatted = FormatLocalizedEvent(ev.kind, ev.text);
            g_nametagOverlay.PushEvent(ParseFeedEventKind(ev.kind), formatted, 8000);
        }

        std::vector<std::string> outRaw;
        std::vector<scarlett::net::VehicleDamageNode> outSnet2Dmg;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            if (!g_outgoingRawUdp.empty()) {
                outRaw.swap(g_outgoingRawUdp);
            }
            if (!g_outgoingSnet2VehDmg.empty()) {
                outSnet2Dmg.swap(g_outgoingSnet2VehDmg);
            }
        }
        if (g_snet2.IsConnected()) {
            for (const auto& vd : outSnet2Dmg) {
                auto encDmg = g_snet2.SealVehicleDamagePacket(vd);
                if (!encDmg.empty()) SendRawUdpBytes(udpSock, cfg.relayAddress, encDmg.data(), encDmg.size());
            }
        }
        for (const std::string& rawPkt : outRaw) {
            SendUdpPacket(udpSock, cfg.relayAddress, g_snet2, rawPkt);
        }
        std::vector<scarlett::ent::Registry::Out> outEntities = g_entitySync.TakeOutgoing();
        std::vector<scarlett::live::LiveSync::Out> outLive = g_live.TakeOutgoing();
        if ((!outEntities.empty() || !outLive.empty()) && g_snet2.IsConnected()) {
            std::vector<scarlett::net::Tlv> poses;
            const auto send = [&poses](auto& list) {
                for (auto& o : list) {
                    if (o.reliable) g_snet2.SendReliable(o.tag, std::move(o.payload));
                    else poses.push_back(scarlett::net::Tlv{o.tag, std::move(o.payload)});
                }
            };
            send(outEntities);
            send(outLive);
            for (const auto& d : g_snet2.SealMessages(poses)) {
                SendRawUdpBytes(udpSock, cfg.relayAddress, d.data(), d.size());
            }
        }
        for (auto& o : g_scripts.TakeOutgoing()) {
            if (o.hello) g_snet2.SendReliable(scarlett::script::kTagHello, std::move(o.bytes));
            else g_snet2.SendScript(o.bytes);
        }

        std::vector<scarlett::net::VoiceFrame> outOpusFrames;
        g_voiceEngine.DrainOutgoingVoiceFrames(outOpusFrames);
        if (g_snet2.IsConnected()) {
            for (const auto& vf : outOpusFrames) {
                auto encVoice = g_snet2.SealVoiceFramePacket(vf);
                if (!encVoice.empty()) SendRawUdpBytes(udpSock, cfg.relayAddress, encVoice.data(), encVoice.size());
            }
        }
        std::vector<std::string> outVoice;
        g_voiceEngine.DrainOutgoingPackets(outVoice);
        if (!g_snet2.IsConnected() || !g_voiceEngine.IsOpusActive()) {
            for (const std::string& vp : outVoice) {
                SendUdpPacket(udpSock, cfg.relayAddress, g_snet2, vp);
            }
        }

        TellFall();
        if (g_scriptGame.TakeLeave()) LeaveServer(udpSock);
        std::vector<std::string> outChats;
        g_nametagOverlay.DrainOutgoingChats(outChats);
        if (!outChats.empty()) {
            std::string sender = cfg.playerName.empty() ? "Player" : cfg.playerName;
            for (char& ch : sender) {
                if (ch == '|' || ch == '\r' || ch == '\n') ch = '_';
            }
            for (std::string msg : outChats) {
                if (OwnOrder(udpSock, modDir, cfg, msg)) continue;
                if (g_scripts.OfferCommand(msg) || g_scripts.OfferChat(msg)) continue;
                for (char& ch : msg) {
                    if (ch == '|' || ch == '\r' || ch == '\n') ch = ' ';
                }
                if (!g_scripts.OfferLine(sender, msg)) g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Chat, sender + ": " + msg, 9000);
                LogLine(modDir, "[chat] " + sender + ": " + msg);
                SendUdpPacket(udpSock, cfg.relayAddress, g_snet2, "CHAT:" + sender + "|" + msg);
            }
        }

        // The server says how often on foot (25 ms if it does not). In a fight or at the wheel somewhat more often, and standing still less.
        const ULONGLONG onFootMs = static_cast<ULONGLONG>(g_entitySync.FootMs());
        ULONGLONG syncInterval =
            (g_localDrivingFast.load(std::memory_order_relaxed) || g_localCombatFast.load(std::memory_order_relaxed))
                ? onFootMs * 4ULL / 5ULL
                : (g_localMovingOnFoot.load(std::memory_order_relaxed) ? onFootMs : onFootMs * 7ULL / 5ULL);
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            if (g_localState.valid && now - g_localState.sampleMs >= scarlett::rules::kStaleSampleMs &&
                now > g_localState.sampleMs) {
                syncInterval = scarlett::rules::kStaleSendIntervalMs;
            }
        }
        if (now - lastSyncSendMs >= syncInterval) {
            lastSyncSendMs = now;
            LocalSnapshot snap{};
            std::string chosenModelStr;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                snap = g_localState;
                chosenModelStr = g_overrideCharacterModel;
            }
            scarlett::rules::StopIfStale(snap, now);
            if (snap.valid && !g_studioActiveAtomic.load()) {
                std::string safeName = cfg.playerName;
                for (char& ch : safeName) {
                    if (ch == '|' || ch == '\r' || ch == '\n') ch = '_';
                }
                if (safeName.size() > 32) safeName.resize(32);
                uint64_t syncPedModel = snap.pedModel;
                if (syncPedModel == 0) {
                    if (chosenModelStr.empty()) {
                        chosenModelStr = cfg.characterModel;
                    }
                    std::string chosenLow = ToLowerCopy(TrimCopy(chosenModelStr));
                    if (!chosenLow.empty() && chosenLow != "auto") {
                        uint64_t parsed = ResolveModelHash64(chosenModelStr);
                        if (parsed != 0) {
                            syncPedModel = parsed;
                        }
                    }
                }
                if (g_snet2.IsConnected()) {
                    scarlett::net::MovementNode mv{};
                    mv.playerId = cfg.playerId;
                    mv.displayName = safeName;
                    mv.sequence = ++g_snet2MoveSeq;
                    mv.x = snap.x; mv.y = snap.y; mv.z = snap.z;
                    mv.headingRad = snap.heading;
                    mv.velX = snap.velX; mv.velY = snap.velY; mv.velZ = snap.velZ;
                    mv.quatW = std::cos(snap.heading * 0.5f);
                    mv.quatY = std::sin(snap.heading * 0.5f);
                    mv.seat = snap.seat;
                    mv.vehNetId = snap.vehNetId;
                    mv.vehModel = snap.vehicleModel;
                    mv.pedModel = syncPedModel;
                    mv.weaponHash = snap.weaponHash;
                    mv.health = snap.health;
                    mv.armour = snap.armour;
                    mv.combatFlags = (snap.isShooting ? 1u : 0u) | (snap.isAiming ? 2u : 0u) | (snap.isSprinting ? 4u : 0u);
                    mv.vehSteer = snap.vehSteer;
                    mv.vehFwdSpeed = snap.vehFwdSpeed;
                    mv.vehFlags = snap.vehFlags;
                    mv.bucketId = 0;
                    mv.wantedLevel = static_cast<uint8_t>(std::clamp(snap.wantedLevel, 0, scarlett::police::kMostStars));
                    mv.hasRot3 = true;
                    mv.rotPitch = snap.rotPitch;
                    mv.rotRoll = snap.rotRoll;
                    mv.rotYaw = snap.rotYaw;
                    mv.hasAimTarget = snap.hasAimTarget;
                    mv.aimX = snap.aimX;
                    mv.aimY = snap.aimY;
                    mv.aimZ = snap.aimZ;
                    mv.stampMs = snap.stampMs;
                    auto encMv = g_snet2.SealMovementPacket(mv);
                    SendRawUdpBytes(udpSock, cfg.relayAddress, encMv.data(), encMv.size());
                }
                {
                    std::vector<uint32_t> appItems;
                    std::vector<uint64_t> appWorn;
                    std::string appCsv;
                    {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        appItems = BuildOutfitItemsUnlocked(g_localAppearance);
                        appCsv = BuildOutfitCsvUnlocked(g_localAppearance);
                        if (g_wornModel == syncPedModel) appWorn = g_wornKeys;
                    }
                    // A saved piece that is not on the character must not be seen by the others either.
                    if (!appWorn.empty()) {
                        appItems.erase(std::remove_if(appItems.begin(), appItems.end(), [&](uint32_t h) {
                            return std::none_of(appWorn.begin(), appWorn.end(), [&](uint64_t k) { return static_cast<uint32_t>(k) == h; });
                        }), appItems.end());
                    }
                    uint64_t appSig = syncPedModel;
                    for (uint64_t k : appWorn) {
                        appSig ^= k;
                        appSig *= 1099511628211ULL;
                    }
                    for (uint32_t ih : appItems) {
                        appSig ^= static_cast<uint64_t>(ih);
                        appSig *= 1099511628211ULL;
                    }
                    const bool wantAppSend =
                        g_pendingSendAppearance.exchange(false) ||
                        (syncPedModel != 0 && syncPedModel != lastAppearancePedModel) ||
                        (appSig != lastAppearanceSig) ||
                        (now - lastAppearanceSentMs >= 15000ULL);
                    if (wantAppSend && !cfg.playerId.empty() && (syncPedModel != 0 || !appItems.empty())) {
                        lastAppearanceSentMs = now;
                        lastAppearancePedModel = syncPedModel;
                        lastAppearanceSig = appSig;
                        {
                            char appTrace[224];
                            std::snprintf(
                                appTrace,
                                sizeof(appTrace),
                                "[outfit] tx %s model=0x%llX items=%zu worn=%zu snet2=%d",
                                cfg.playerId.c_str(),
                                static_cast<unsigned long long>(syncPedModel),
                                appItems.size(),
                                appWorn.size(),
                                g_snet2.IsConnected() ? 1 : 0);
                            scarlett::trace::GlobalSyncTrace().Emit(
                                "peer_outfit", "tx", cfg.playerId, syncPedModel, 0U,
                                snap.x, snap.y, snap.z, appTrace);
                        }
                        if (g_snet2.IsConnected()) {
                            g_snet2.SendReliableAppearance(cfg.playerId, syncPedModel, appItems, appWorn);
                        } else if (!appCsv.empty()) {
                            SendUdpPacket(udpSock, cfg.relayAddress, g_snet2, "OUTFIT:" + cfg.playerId + "|" + appCsv);
                        }
                    }
                }
                static int s_mirrorFlag = -1;
                if (s_mirrorFlag < 0) {
                    char mEnv[16]{};
                    DWORD mLen = GetEnvironmentVariableA("SCARLETT_MIRROR", mEnv, sizeof(mEnv));
                    s_mirrorFlag = (mLen == 1 && mEnv[0] == '1') ? 1 : 0;
                }
                if (s_mirrorFlag == 1) {
                    scarlett::net::MovementNode mir{};
                    mir.playerId = "mirror-local";
                    mir.displayName = "Mirror";
                    mir.sequence = g_snet2MoveSeq;
                    mir.x = snap.x + 3.5; mir.y = snap.y; mir.z = snap.z;
                    mir.headingRad = snap.heading;
                    mir.velX = snap.velX; mir.velY = snap.velY; mir.velZ = snap.velZ;
                    mir.pedModel = syncPedModel;
                    mir.weaponHash = snap.weaponHash;
                    mir.health = snap.health;
                    mir.armour = snap.armour;
                    mir.combatFlags = (snap.isShooting ? 1u : 0u) | (snap.isAiming ? 2u : 0u) | (snap.isSprinting ? 4u : 0u);
                    g_remotePeers.OnSyncPacket(MovementNodeToPeerSample(mir));
                }
                if (!g_loggedFirstSync.exchange(true)) {
                    char firstBuf[160];
                    std::snprintf(firstBuf, sizeof(firstBuf),
                        "First local telemetry sent: X=%.2f, Y=%.2f, Z=%.2f, model=0x%llX",
                        snap.x, snap.y, snap.z,
                        static_cast<unsigned long long>(snap.pedModel));
                    LogLine(modDir, firstBuf);
                }
            }
        }

        DrainUdpInbox(udpSock, modDir, cfg.relayAddress);
        Sleep(g_localIsDriver.load(std::memory_order_relaxed) ? 5 : 8);
    }

    if (udpSock != INVALID_SOCKET) closesocket(udpSock);
    if (wsaReady) WSACleanup();
    return 0;
}

/// A file of a resource, asked by its digest to the server of this session. Whoever asks checks what arrives.
static bool FetchBlob(const std::string& sha, uint64_t maxBytes, std::vector<uint8_t>& out) {
    std::string server;
    {
        std::lock_guard<std::mutex> lk(g_udpCfgMutex);
        server = g_udpCfg.serverUrl;
    }
    if (server.empty()) return false;
    if (server.back() == '/') server.pop_back();
    return HttpDownload(server + "/api/resources/blob/" + sha, maxBytes, out);
}

/// The panel, and where what it shows and changes really is.
scarlett::panel::Panel::Plugin PanelNeeds(const std::wstring& modDir) {
    scarlett::panel::Panel::Plugin p;
    p.directory = modDir;
    p.version = scarlett::net::Snet2ClientSession::kClientTag;
    p.files = scarlett::panel::FromModule(g_module);
    p.log = [modDir](const std::string& line) { LogLine(modDir, line); };
    p.tell = [](const std::string& line) { g_nametagOverlay.ShowToast(line, 6000); };
    p.may = [] { return g_pages.InFront() && !g_pages.Covers() && !g_nametagOverlay.IsInputCaptured() && !scarlett::input::PageHasKeys(); };
    p.down = [](int code) { return g_pages.InFront() && (scarlett::input::RawGetAsyncKeyState(code) & 0x8000) != 0; };
    p.ask = [](std::string order) { return g_launcherLine.Ask(std::move(order)); };
    p.heard = [] {
        std::vector<scarlett::panel::Heard> out;
        for (auto& a : g_launcherLine.Take()) out.push_back({a.heard, std::move(a.text)});
        return out;
    };
    p.server = [] {
        if (!g_sessionActive.load()) return std::string();
        std::lock_guard<std::mutex> lk(g_udpCfgMutex);
        return g_udpCfg.serverName.empty() ? g_udpCfg.serverUrl : g_udpCfg.serverName;
    };
    p.keys = [] {
        std::vector<scarlett::panel::ScriptKey> out;
        for (auto& k : g_scripts.KeyOffers()) out.push_back({std::move(k.id), std::move(k.label), std::move(k.key)});
        return out;
    };
    p.bind = [](const std::string& id, const std::string& key) { g_scripts.OfferKey(id, key); };
    p.run = [](const std::string& line) { g_nametagOverlay.WriteChat(line); };
    p.microphones = [] {
        std::vector<scarlett::panel::Microphone> out;
        for (auto& m : g_voiceEngine.Microphones()) out.push_back({std::move(m.id), std::move(m.name), m.chosen});
        return out;
    };
    p.choose = [](const std::string& id) { g_voiceEngine.ChooseMicrophone(id); };
    p.clean = [] { return g_voiceEngine.Clean(); };
    p.setClean = [](bool on) { return g_voiceEngine.SetClean(on); };
    p.level = [] { g_voiceEngine.WatchLevel(GetTickCount64()); return g_voiceEngine.MicLevel(); };
    p.wheel = [] {
        auto& wheel = scarlett::wheel::Wheel::The();
        return wheel.On() ? wheel.TheDesk().State(GetTickCount64()) : std::string("off");
    };
    p.wheelMoves = [] { return scarlett::wheel::Wheel::The().TheDesk().Moves(); };
    p.toWheel = [modDir](const std::string& what, const std::string& value) {
        if (what == "on") TurnWheel(modDir, value == "1");
        else scarlett::wheel::Wheel::The().TheDesk().Order(what, value);
    };
    return p;
}

/// The steering wheel: where its numbers are kept, and what of ours it has to respect.
void OpenWheel(const std::wstring& modDir, bool on) {
    scarlett::wheel::Desk::Plugin p;
    p.load = [modDir] { std::string text; scarlett::voice::detail::ReadSmallFile(modDir + L"\\scarlett_wheel.txt", text); return text; };
    p.save = [modDir](const std::string& text) { scarlett::voice::detail::WriteSmallFile(modDir + L"\\scarlett_wheel.txt", text); };
    p.holds = [] { return scarlett::pads::PadGame::HoldsNow(); };
    p.tell = [](const std::string& line) { g_nametagOverlay.ShowToast(line, 7000); };
    // The code of the maker of each motor runs inside of the game.
    p.mayPush = [modDir] {
        static scarlett::Tried tried;
        return tried.Begin(modDir, L"scarlett_wheel.trial", scarlett::net::Snet2ClientSession::kClientTag, GetTickCount64());
    };
    auto& wheel = scarlett::wheel::Wheel::The();
    wheel.Open(std::move(p));
    scarlett::pads::PadGame::Also = [](uint64_t now, const scarlett::pads::Holds& h, const void* receiver, bool said, scarlett::pads::GameState& s, bool& pause) {
        return scarlett::wheel::IntoGame(scarlett::wheel::Wheel::The().TheDesk(), now, h, receiver, said, s, pause);
    };
    if (on) wheel.Start();
}

DWORD WINAPI WorkerThread(LPVOID) {
    std::wstring modDir = ResolveModsDirectory();
    { std::lock_guard<std::mutex> lock(g_logMutex); g_logFile.Close(); }
    scarlett::trace::ArchiveSessionLog(modDir, L"scarlett_net", L".log", scarlett::trace::SyncTraceLogger::kSessionsKept);
    if (scarlett::ForgetIfClosed(modDir)) LogLine(modDir, "the launcher closed the game the last time: that does not count as a fall");
    scarlett::trace::GlobalSyncTrace().Configure(modDir);
    scarlett::trace::WorldLog::Global().Configure(modDir);
    if (GetFileAttributesW((modDir + L"\\scarlett_crashlog_off.txt").c_str()) == INVALID_FILE_ATTRIBUTES) {
        g_fell = scarlett::crash::LastFallIn(modDir);  // before this time writes its own
        WriteFalls(modDir, true);
    }
    g_crashDir = modDir;
    g_crashThread = CreateThread(nullptr, 0, CrashThread, nullptr, 0, nullptr);
    scarlett::input::Install();
    g_remotePeers.SetGameBackend(&g_backend);
    g_remotePeers.SetAmbientBridge(
        [](uintptr_t b, uint64_t m, float x, float y, float z, scarlett::abi::NativeHandle& outH, uint32_t& outId) {
            return g_ambientSync.TryAdoptVehicleForPeer(b, m, x, y, z, 12.0f, outH, outId);
        },
        [](uintptr_t b, uint64_t m, float x, float y, float z, scarlett::abi::NativeHandle keepH, ULONGLONG tNow) {
            g_ambientSync.EvictDuplicateAmbientNear(b, m, x, y, z, 6.5f, keepH, tNow);
        });
    g_entitySync.Configure(
        &g_backend,
        [](uintptr_t b, uint64_t m, float x, float y, float z, scarlett::abi::NativeHandle keepH) {
            g_ambientSync.EvictDuplicateAmbientNear(b, m, x, y, z, 6.5f, keepH, GetTickCount64());
        },
        [](scarlett::abi::NativeHandle h) { g_ambientSync.Forget(h); });
    g_remotePeers.SetVehicleRegistry([](uint32_t netId, scarlett::abi::NativeHandle& out) {
        return g_entitySync.ResolveVehicle(netId, out);
    });
    g_voiceEngine.SetModDir(modDir);
    if (const auto& opus = g_voiceEngine.Opus(); opus.IsLoaded()) g_sounds.Use({opus.decCreate, opus.decDestroy, opus.decode});
    if (std::string text; scarlett::voice::detail::ReadSmallFile(modDir + L"\\scarlett_sounds.txt", text)) g_sounds.Choose(static_cast<float>(std::atoi(text.c_str())) / 100.0f);
    g_voiceEngine.SetAlso([](int32_t* l, int32_t* r, int count) { return g_sounds.Pull(l, r, count); });
    g_nametagOverlay.SetListener([](const std::string& line) { g_panel.Lines().Push(line, "told"); });
    if (std::string text; scarlett::voice::detail::ReadSmallFile(modDir + L"\\scarlett_names.txt", text)) g_remotePeers.ChooseNames(scarlett::sight::NameChoices::Read(text));
    g_nametagOverlay.SetInFrame([] { return g_d3d12Overlay.PagesInFrame(); });
    g_d3d12Overlay.SetOwn(&g_nametagOverlay.Picture());
    g_d3d12Overlay.SetCustomRenderer([](void*, scarlett::d3d12::OverlayCanvas& c, int, int) {
        return g_nametagOverlay.CompositeOntoRgba(c.MutableData(), c.Width(), c.Height()) || c.IsDirty();
    }, nullptr);
    wchar_t d3dHookEnv[8] = {};
    const bool enableD3dHook = (GetEnvironmentVariableW(L"SCARLETT_D3D12_HOOK", d3dHookEnv, 8) > 0 && d3dHookEnv[0] == L'1');
    if (enableD3dHook) {
        g_d3d12Overlay.SetCanvas(true);
        g_d3d12Overlay.Install();
    }
    {
        wchar_t windowEnv[8] = {};
        scarlett::nui::Desk::Plugin plugin;
        plugin.version = scarlett::net::Snet2ClientSession::kClientTag;
        plugin.log = [modDir](const std::string& line) { LogLine(modDir, line); };
        plugin.busy = [] { return g_nametagOverlay.IsInputCaptured(); };
        plugin.pad = [] {
            ScarlettXInputState st{};
            scarlett::nui::PadState out;
            const auto way = [](SHORT v) { return float(v) / 32768.0f; };
            if (PollPad(st)) out = {st.Gamepad.wButtons, st.Gamepad.bLeftTrigger > 60, st.Gamepad.bRightTrigger > 60, way(st.Gamepad.sThumbLX), way(st.Gamepad.sThumbLY), way(st.Gamepad.sThumbRX), way(st.Gamepad.sThumbRY)};
            return out;
        };
        plugin.world = [] { return g_gameplayReady.load(); };
        plugin.runs = [] { return g_sawFirstTick.load(); };
        plugin.fetch = FetchBlob;
        wchar_t runner[MAX_PATH]{};
        GetModuleFileNameW(nullptr, runner, MAX_PATH - 1);
        plugin.keys = std::wstring(runner).substr(0, std::wstring(runner).rfind(L'\\') + 1) + L"bindings.ini";
        plugin.window = GetEnvironmentVariableW(L"SCARLETT_PAGES_WINDOW", windowEnv, 8) > 0 && windowEnv[0] == L'1';
        g_pages.Start(modDir, std::move(plugin));
    }
    g_launcherLine.Start();
    g_panel.Open(PanelNeeds(modDir));
    g_voiceEngine.Start();
    LogLine(modDir, std::string("ScarlettNet.asi v2.59.0 loaded (Layer 1-5 D3D12=") +
        (enableD3dHook ? "ON" : "OFF") + " + grcViewport + NUI + libopus 48kHz + SNET2 + AmbientFix)");
    {
        std::string why;
        LogLine(modDir, g_scriptEngine.Load(modDir, why) ? "script engine ready: it runs when the server turns client scripts on" : "script engine: " + why);
        g_scripts.Open(modDir, FetchBlob);
        if (GetFileAttributesW((modDir + L"\\scarlett_discord_off.txt").c_str()) != INVALID_FILE_ATTRIBUTES) g_discord.Allow(false);
        g_scriptGame.SetVoice({
            [](const std::string& id) {
                if (!id.empty()) return g_voiceEngine.IsPeerSpeaking(id, GetTickCount64());
                bool on = false, muted = false;
                int channel = -1;
                std::string key;
                g_voiceEngine.GetLocalHudState(GetTickCount64(), on, muted, channel, key);
                return channel >= 0;
            },
            [](double metres) { g_voiceEngine.SetScriptRange(metres); },
            [](double metres) { g_voiceEngine.SetTalkRange(metres); },
            [] { return g_voiceEngine.UsualRange(); },
            [](const std::string& id, double volume) {
                if (volume >= 0.0) g_voiceEngine.SetPlayerVolume(id, static_cast<float>(volume));
                return static_cast<double>(g_voiceEngine.PlayerVolume(id));
            },
            &g_sounds,
            [modDir](int percent) { scarlett::voice::detail::WriteSmallFile(modDir + L"\\scarlett_sounds.txt", std::to_string(percent)); }});
        // Kept in a file, as the others: on until the player says no.
        const auto isOn = [modDir](const wchar_t* off) { return GetFileAttributesW((modDir + off).c_str()) == INVALID_FILE_ATTRIBUTES; };
        const auto keep = [modDir](const wchar_t* off) {
            return [file = modDir + off](bool on) {
                if (on) DeleteFileW(file.c_str());
                else if (HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); f != INVALID_HANDLE_VALUE) CloseHandle(f);
            };
        };
        if (isOn(kPadsOffFile)) scarlett::pads::PadHid::The().Start();
        OpenWheel(modDir, isOn(kWheelOffFile));
        g_scriptGame.SetPhotos(&scarlett::photo::FramePhoto::The(), isOn(L"\\scarlett_photos_off.txt"), keep(L"\\scarlett_photos_off.txt"));
        g_scriptGame.SetScreens(isOn(L"\\scarlett_screens_off.txt"), keep(L"\\scarlett_screens_off.txt"));
        g_scriptGame.SetHooks(ScriptHooks());
        g_nametagOverlay.SetSuggester([](const std::string& text) {
            std::vector<scarlett::ui::NametagOverlay::ChatSuggestion> out;
            const std::string word = text.substr(0, text.find(' '));
            if (word.size() > 1 && std::string("/mic").rfind(word, 0) == 0)
                out.push_back({"/mic", scarlett::i18n::Tr("[number] Which microphone is used for your voice", "[n\xC3\xBAmero] Qu\xC3\xA9 micr\xC3\xB3""fono usa tu voz")});
            if (word.size() > 1 && std::string("/clean").rfind(word, 0) == 0)
                out.push_back({"/clean", scarlett::i18n::Tr("[on|off] Takes the noise of your microphone away", "[on|off] Quita el ruido de tu micr\xC3\xB3""fono")});
            if (word.size() > 1 && std::string("/pad").rfind(word, 0) == 0)
                out.push_back({"/pad", scarlett::i18n::Tr("[on|off] PlayStation and Switch gamepads in our menus", "[on|off] Mandos de PlayStation y Switch en nuestros men\xC3\xBAs")});
            if (word.size() > 1 && std::string("/wheel").rfind(word, 0) == 0)
                out.push_back({"/wheel", scarlett::i18n::Tr("[on|off|force 0-100] Your steering wheel, and how strong it pushes", "[on|off|force 0-100] Tu volante, y cu\xC3\xA1nta fuerza hace")});
            if (word.size() > 1 && std::string("/menu").rfind(word, 0) == 0)
                out.push_back({"/menu", scarlett::i18n::Tr("[on|off] Servers, settings, keys and console. With off, its key does nothing", "[on|off] Servidores, ajustes, teclas y consola. Con off, su tecla no hace nada")});
            if (word.size() > 1 && std::string("/bug").rfind(word, 0) == 0)
                out.push_back({"/bug", scarlett::i18n::Tr("[what happened] Saves a report with the last seconds of the log", "[qu\xC3\xA9 ha pasado] Guarda un informe con los \xC3\xBAltimos segundos del registro")});
            for (auto& hint : g_scripts.Suggest(text, 6)) {
                std::string rest;
                for (const std::string& word : hint.words) rest += "[" + word + "] ";
                out.push_back({hint.name, rest + hint.help});
            }
            return out;
        });
    }
    {
        std::string selfCheckDetail;
        SelfCheckSyncWire(selfCheckDetail);
        LogLine(modDir, selfCheckDetail);
        std::string c2, w2;
        scarlett::net::crypto::SelfCheckSnet2Crypto(c2);
        scarlett::net::SelfCheckSnet2Wire(w2);
        LogLine(modDir, c2 + " | " + w2);
    }

    g_udpWorker = CreateThread(nullptr, 0, UdpSyncThread, nullptr, 0, nullptr);

    int tick = 0;
    std::string activeSessionToken;
    std::string endedToken;
    SessionConfig lastCfg{};
    ULONGLONG lastCfgMs = 0;
    bool fetchedProfileForToken = false;
    bool liveMenusLogged = false;
    while (g_running.load()) {
        scarlett::trace::WorldLog::Global().Flush();
        if (!g_backend.IsTickHookInstalled()) {
            uintptr_t base = scarlett::hook::LocateGameBase();
            if (base != 0) {
                g_gameBase.store(base);
                std::string aobSummary;
                g_backend.Initialize(base, modDir, aobSummary);
                g_d3d12Overlay.SetViewportSource(base, g_backend.ResolvedRvas());
                LogLine(modDir, aobSummary);
                scarlett::live::Cells cells{};
                if (scarlett::live::Locate(base, cells)) g_worldKeeper.Use(cells);
                LogLine(modDir, std::string("live menus: ") + (g_worldKeeper.Ready() ? "available" : "not in this build, the menu stays blocked"));
                if (g_keeperThread == nullptr && g_worldKeeper.Ready())
                    g_keeperThread = CreateThread(nullptr, 0, WorldKeeperThread, nullptr, 0, nullptr);
                if (g_backend.InstallTickHook(OnGameTick)) {
                    g_nametagOverlay.Start();
                    LogLine(modDir, std::string(g_backend.BackendName()) + " hooked RAGE script_tick (W^X=" +
                                    (g_backend.IsTickHookWxProtected() ? "OK" : "OFF") + ")");
                    LogLine(modDir, scarlett::tasks::Install(base) ? "[tasks] given in the order of the game: " + std::to_string(scarlett::tasks::List().size()) + " functions"
                                                                   : std::string("[tasks] another build: given without an order"));
                }
            }
        }

        modDir = ResolveModsDirectory();
        {
            DWORD exc = 0;
            uintptr_t excRva = 0;
            for (const scarlett::calls::Fault& f : scarlett::calls::TakeFaults()) LogLine(modDir, scarlett::calls::Told(f, NameOfCall(f.call.rva)));
            if (g_backend.ConsumeTickException(exc, excRva)) {
                char excBuf[128];
                std::snprintf(excBuf, sizeof(excBuf),
                    "TickHook SEH caught exception: 0x%08lX at rva=0x%llX (bridge disarmed)",
                    exc, static_cast<unsigned long long>(excRva));
                LogLine(modDir, excBuf);
                if (const uintptr_t call = g_backend.FailedCall()) LogLine(modDir, "[fault] it was inside " + NameOfCall(call));
            }
        }
        if (g_sawFirstTick.load() && !g_loggedFirstTick.exchange(true)) {
            LogLine(modDir, "First script_tick observed");
        }
        if (g_gameplayReady.load() && !g_loggedGameplayReady.exchange(true)) {
            LogLine(modDir, "Gameplay faded in & ready (bridge armed)");
        }
        if (g_hasPedTaskLog.exchange(false)) {
            std::string msg;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                msg = g_pedTaskLogMsg;
            }
            if (!msg.empty()) {
                LogLine(modDir, msg);
            }
        }
        if (g_gameplayReady.load() && g_pedTaskTypeId.load() < 0 && g_remotePeers.HasPendingSpawns()) {
            const ULONGLONG stableSince = g_gameplayStableSinceMs.load();
            if (stableSince != 0 && (GetTickCount64() - stableSince) >= 6000 && !g_loggedPedTaskDiag.exchange(true)) {
                scarlett::abi::PedTaskTypeInfo diag{};
                {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    diag = g_lastScanDiag;
                }
                char diagBuf[448];
                std::snprintf(
                    diagBuf,
                    sizeof(diagBuf),
                    "Task<Ped> scan summary (none matched yet): total=%u redir=%u kinds=[%u,%u,%u,%u,%u,%u,%u,%u] taskLike=[%u,%u,%u,%u,%u,%u,%u,%u] taskI64(%d,gc=0x%llX,pay=0x%X,al=%u,pad=%u)",
                    diag.totalTypesScanned,
                    diag.redirectedCount,
                    diag.kindCounts[0],
                    diag.kindCounts[1],
                    diag.kindCounts[2],
                    diag.kindCounts[3],
                    diag.kindCounts[4],
                    diag.kindCounts[5],
                    diag.kindCounts[6],
                    diag.kindCounts[7],
                    diag.taskLikeByKind[0],
                    diag.taskLikeByKind[1],
                    diag.taskLikeByKind[2],
                    diag.taskLikeByKind[3],
                    diag.taskLikeByKind[4],
                    diag.taskLikeByKind[5],
                    diag.taskLikeByKind[6],
                    diag.taskLikeByKind[7],
                    diag.sawTaskInt64 ? 1 : 0,
                    static_cast<unsigned long long>(diag.taskInt64Gc),
                    static_cast<unsigned int>(diag.taskInt64Pay),
                    static_cast<unsigned int>(diag.taskInt64Al),
                    static_cast<unsigned int>(diag.taskInt64Pad));
                LogLine(modDir, diagBuf);
            }
        }

        auto drainAllLogs = [&]() {
            std::vector<std::string> drained;
            g_remotePeers.DrainLogs(drained);
            g_nametagOverlay.DrainLogs(drained);
            g_voiceEngine.DrainLogs(drained);
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                if (!g_pendingTickLogs.empty()) {
                    drained.insert(drained.end(), g_pendingTickLogs.begin(), g_pendingTickLogs.end());
                    g_pendingTickLogs.clear();
                }
            }
            g_worldKeeper.TakeLines(drained);
            for (std::string& line : scarlett::room::TheRoom().TakeLines()) drained.push_back(std::move(line));
            scarlett::menu::PauseMenu::TakeLines(drained);
            scarlett::phone::PhoneApps::TakeLines(drained);
            scarlett::pads::PadHid::The().TakeLines(drained);
            scarlett::wheel::Wheel::The().TheDesk().TakeLines(drained);
            for (std::string& line : g_scriptGame.TakeLines()) drained.push_back(std::move(line));
            if (std::string line = g_scriptGame.Stuck(GetTickCount64()); !line.empty()) drained.push_back(std::move(line));
            for (const std::string& line : drained) {
                LogLine(modDir, line);
            }
        };
        drainAllLogs();

        // Also without a server: the menu of the servers opens there too.
        static bool s_padsTried = false;
        if (!s_padsTried && g_gameplayReady.load()) {
            s_padsTried = true;
            LogLine(modDir, "[pad] " + scarlett::pads::PadGame::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag, g_gameBase.load(), GetTickCount64()));
        }

        SessionConfig cfg{};
        bool haveCfg = LoadSessionConfig(modDir, cfg);
        const ULONGLONG readMs = GetTickCount64();
        if (haveCfg) {
            lastCfg = cfg;
            lastCfgMs = readMs;
        } else if (lastCfgMs != 0 && scarlett::abi::ElapsedMs(readMs, lastCfgMs) < 2000ULL &&
            GetFileAttributesW((modDir + L"\\scarlett_session.json").c_str()) != INVALID_FILE_ATTRIBUTES) {
            // It is there, but somebody has it open for a moment. That is not leaving the server.
            cfg = lastCfg;
            haveCfg = true;
        }
        scarlett::menu::PauseMenu::Say(haveCfg && g_sessionActive.load() && !WasLeft(cfg.sessionToken), scarlett::i18n::Now());
        if (haveCfg && (endedToken.empty() || cfg.sessionToken != endedToken) && !WasLeft(cfg.sessionToken)) {
            {
                std::lock_guard<std::mutex> lk(g_udpCfgMutex);
                g_udpCfg = cfg;
            }
            g_hasUdpCfg.store(true);
            g_sessionActive.store(true);
            g_voiceEngine.Configure(
                cfg.voiceEnabled,
                cfg.voicePushToTalk,
                cfg.keyVoicePtt,
                cfg.keyVoiceRadio,
                cfg.voiceVolume,
                cfg.voiceRangeMeters,
                cfg.playerId);
            g_allowPause.store(cfg.allowPause);
            g_pages.Guard(cfg.homeGuard);
            g_pages.Letters(cfg.textSize);
            const bool liveMenus = g_liveMenus.load() && g_worldKeeper.Ready();
            scarlett::input::SetAntiPauseActive(g_gameplayReady.load() && !cfg.allowPause && !liveMenus);
            if (liveMenus != liveMenusLogged) {
                liveMenusLogged = liveMenus;
                LogLine(modDir, liveMenus ? "live menus: ON (the menu opens, the world goes on)" : "live menus: OFF");
                // Its rows come with the menu that can be opened on a server, and then they stay until the game closes.
                static bool s_rowsTried = false;
                if (liveMenus && !s_rowsTried) {
                    s_rowsTried = true;
                    LogLine(modDir, scarlett::menu::PauseMenu::Install(g_gameBase.load()) ? "pause menu: ready to add our rows"
                                                                                        : "pause menu: not in this build, it stays as the game has it");
                }
            }
            // The icons of the resources in the phone of the game. Once: if this is another build, its phone stays as it is.
            static bool s_phoneTried = false;
            if (!s_phoneTried && g_gameplayReady.load()) {
                s_phoneTried = true;
                const std::string why = scarlett::phone::PhoneApps::Install(g_gameBase.load());
                scarlett::phone::PhoneGlass::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag);
                scarlett::picture::PictureStore::The().Open(modDir, scarlett::net::Snet2ClientSession::kClientTag);
                scarlett::plates::PlateIcons::The().Open(modDir, scarlett::net::Snet2ClientSession::kClientTag);
                scarlett::ownmodel::ModelStore::The().Open(modDir, scarlett::net::Snet2ClientSession::kClientTag);
                scarlett::game::ObjectScreens::The().Open(modDir, scarlett::net::Snet2ClientSession::kClientTag);
                g_live.OpenBodies(modDir, scarlett::net::Snet2ClientSession::kClientTag);
                LogLine(modDir, "[guards] " + scarlett::guards::Guards::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag, g_gameBase.load(), GetTickCount64()));
                LogLine(modDir, "[crashcam] " + scarlett::crashcam::CrashCamera::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag, g_gameBase.load(), GetTickCount64()));
                LogLine(modDir, "[lights] " + scarlett::lights::StreetLights::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag, g_gameBase.load(), GetTickCount64()));
                LogLine(modDir, "[hud] " + scarlett::hud::GameHud::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag, g_gameBase.load(), GetTickCount64()));
                LogLine(modDir, "[story] " + scarlett::story::StoryScripts::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag, g_gameBase.load(), GetTickCount64()));
                LogLine(modDir, "[shops] " + scarlett::shops::Meals::Open(modDir, scarlett::net::Snet2ClientSession::kClientTag, g_gameBase.load(), GetTickCount64()));
                LogLine(modDir, why.empty() ? "[phone] ready for the icons of the resources" : "[phone] WARNING the phone of the game stays as it is: " + why);
            }
            if (const std::string scripts = scarlett::story::TheTurns().Told(); !scripts.empty())
                LogLine(modDir, "[story] scripts with a turn: " + scripts + (scarlett::story::TheGate().MissionsClosed() ? ". No mission begins" : ". Missions may begin"));
            static const char* s_doors = nullptr;
            if (const char* doors = scarlett::doors::TheDesk().State(); doors != nullptr && doors != s_doors) LogLine(modDir, std::string("[doors] ") + (s_doors = doors));
            // The story asks again and again for the same one.
            static uint32_t s_refused = 0, s_lastRefused = 0;
            static ULONGLONG s_refusedMs = 0;
            if (const uint32_t refused = scarlett::story::TheGate().Refused(), last = scarlett::story::TheGate().LastRefused();
                refused != s_refused && (last != s_lastRefused || GetTickCount64() >= s_refusedMs)) {
                s_refused = refused;
                s_lastRefused = last;
                s_refusedMs = GetTickCount64() + 60000;
                char line[120];
                std::snprintf(line, sizeof(line), "[story] the game wanted to begin the script %08X and it was not let (%u so far, %u asked to end)", last, refused, scarlett::story::StoryScripts::Ended());
                LogLine(modDir, line);
            }
            if (scarlett::input::ConsumeBlockedPauseNotify()) {
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("Online: Pause disabled (F10 for settings)",
                                       "Online: Pausa desactivada (F10 para ajustes)"), 3000);
            }
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                g_localPlayerId = cfg.playerId;
                g_localPlayerName = cfg.playerName;
                g_cachedServerName = cfg.serverName;
            }
            std::string cfgCharLow = ToLowerCopy(TrimCopy(cfg.characterModel));
            if (!cfgCharLow.empty() && cfgCharLow != "auto") {
                g_initialCharHash.store(ResolveModelHash64(cfg.characterModel));
            } else {
                g_initialCharHash.store(0);
            }

            if (tick == 0) {
                LogLine(modDir, "Session active -> " + cfg.serverName + (cfg.allowPause ? " (pause=allowed)" : " (anti-pause=ON)"));
            }

            LocalSnapshot snap{};
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                snap = g_localState;
            }

            std::string baseUrl = cfg.serverUrl;
            if (!baseUrl.empty() && baseUrl.back() == '/') baseUrl.pop_back();

            if (cfg.sessionToken != activeSessionToken) {
                if (!activeSessionToken.empty()) g_otherSession.store(true);
                activeSessionToken = cfg.sessionToken;
                fetchedProfileForToken = false;
                g_profileRestoredToGame.store(false);
            }

            if (!fetchedProfileForToken && !cfg.sessionToken.empty()) {
                DWORD pStatus = 0;
                std::string pBody;
                if (HttpGetUrl(baseUrl + "/api/player/profile?token=" + UrlEncodeSimple(cfg.sessionToken), pStatus, pBody) &&
                    pStatus == 200 && ExtractJsonBool(pBody, "ok", false)) {
                    int64_t rCash = ExtractJsonInt64(pBody, "money", 5000);
                    int64_t rBank = ExtractJsonInt64(pBody, "bank", 15000);
                    double rx = ExtractJsonDouble(pBody, "posX", 0.0);
                    double ry = ExtractJsonDouble(pBody, "posY", 0.0);
                    double rz = ExtractJsonDouble(pBody, "posZ", 0.0);
                    std::vector<std::string> vehicles = ExtractJsonStringArray(pBody, "ownedVehicles");
                    bool hasPos = (std::abs(rx) + std::abs(ry) + std::abs(rz)) > 1.0;

                    g_econCash.store(rCash);
                    g_econBank.store(rBank);
                    g_hasSavedPos.store(hasPos);
                    {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        g_ownedVehicles = vehicles;
                        g_savedPosX = static_cast<float>(rx);
                        g_savedPosY = static_cast<float>(ry);
                        g_savedPosZ = static_cast<float>(rz);
                    }
                    g_nametagOverlay.UpdateEconomyState(rCash, rBank, vehicles, hasPos);
                    g_restoreCashValue.store(static_cast<int32_t>(std::clamp<int64_t>(rCash, 0, 2000000000LL)));
                    g_pendingCashRestore.store(true);
                    fetchedProfileForToken = true;

                    char profLog[160];
                    std::snprintf(profLog, sizeof(profLog),
                        "Restored online profile: cash=$%lld, bank=$%lld, vehicles=%zu, savedPos=%d",
                        static_cast<long long>(rCash), static_cast<long long>(rBank),
                        vehicles.size(), hasPos ? 1 : 0);
                    LogLine(modDir, profLog);
                    int srvProto = ExtractJsonInt(pBody, "protocolVersion", 0);
                    std::string srvVer = ExtractJsonString(pBody, "serverVersion");
                    if (srvProto < 6) {
                        std::string vLabel = srvVer.empty() ? "<v1.17.0" : ("v" + srvVer);
                        LogLine(modDir, "WARNING: Server is outdated (" + vLabel + ", protocolVersion=" +
                                        std::to_string(srvProto) + " < 6). Update ScarlettServer to v1.17.0+ for Initial Creator, AreaHost NPC sync & Voice.");
                        g_nametagOverlay.ShowToast(
                            scarlett::i18n::Tr(
                                "Outdated server host (<v1.17): update ScarlettServer!",
                                "\xC2\xA1Host antiguo (<v1.17): actualiza ScarlettServer!"),
                            7000);
                    }
                    bool charCreated = ExtractJsonBool(pBody, "characterCreated", true);
                    bool reqCreator = ExtractJsonBool(pBody, "requireCreator", false);
                    std::string cSpawnJson = ExtractJsonObjectBlock(pBody, "creatorSpawn");
                    std::string wSpawnJson = ExtractJsonObjectBlock(pBody, "worldSpawn");
                    std::string appJson = ExtractJsonObjectBlock(pBody, "appearance");
                    if (!cSpawnJson.empty()) {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        g_creatorSpawn.x = static_cast<float>(ExtractJsonDouble(cSpawnJson, "x", 1752.0));
                        g_creatorSpawn.y = static_cast<float>(ExtractJsonDouble(cSpawnJson, "y", -199.9));
                        g_creatorSpawn.z = static_cast<float>(ExtractJsonDouble(cSpawnJson, "z", 52.0));
                        g_creatorSpawn.headingRad = static_cast<float>(ExtractJsonDouble(cSpawnJson, "heading", 2.6));
                    }
                    if (!wSpawnJson.empty()) {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        g_worldSpawn.x = static_cast<float>(ExtractJsonDouble(wSpawnJson, "x", 1124.5));
                        g_worldSpawn.y = static_cast<float>(ExtractJsonDouble(wSpawnJson, "y", -1480.2));
                        g_worldSpawn.z = static_cast<float>(ExtractJsonDouble(wSpawnJson, "z", 4.2));
                        g_worldSpawn.headingRad = static_cast<float>(ExtractJsonDouble(wSpawnJson, "heading", 0.0));
                    }
                    if (!appJson.empty()) {
                        std::string bType = ToLowerCopy(TrimCopy(ExtractJsonString(appJson, "baseType")));
                        std::string mHash = ExtractJsonString(appJson, "modelHash");
                        std::vector<std::string> appItems = ExtractJsonStringArray(appJson, "items");
                        float aDirt = static_cast<float>(ExtractJsonDouble(appJson, "dirt", 0.0));
                        float aWet = static_cast<float>(ExtractJsonDouble(appJson, "wetness", 0.0));
                        {
                            std::lock_guard<std::mutex> lock(g_stateMutex);
                            if (!bType.empty()) g_localAppearance.baseType = bType;
                            g_localAppearance.modelHash = mHash;
                            g_localAppearance.dirt = aDirt;
                            g_localAppearance.wetness = aWet;
                            g_localAppearance.restoreQueue.clear();
                            g_localAppearance.catItems.clear();
                            int slotIdx = 0;
                            for (const std::string& hexStr : appItems) {
                                uint32_t ih = static_cast<uint32_t>(std::strtoul(hexStr.c_str(), nullptr, 0));
                                if (ih != 0) {
                                    g_localAppearance.catItems[100 + slotIdx++] = ih;
                                    g_localAppearance.restoreQueue.push_back(ih);
                                }
                            }
                            if (!mHash.empty() && bType == "ped") {
                                g_overrideCharacterModel = mHash;
                                g_initialCharHash.store(ResolveModelHash64(mHash));
                            } else if (charCreated && (bType == "lucia" || bType == "jason")) {
                                g_localAppearance.pendingBaseSwitch = true;
                            }
                        }
                        if (!appItems.empty()) {
                            g_pendingBroadcastOutfit.store(true);
                        }
                        g_pendingSendAppearance.store(true);
                    }
                    if (!charCreated && reqCreator) {
                        g_pendingStudioIsInitial.store(true);
                        g_pendingOpenStudio.store(true);
                        LogLine(modDir, "Profile requires initial character creation -> queued Rooftop Studio");
                    } else {
                        g_nametagOverlay.ShowToast(
                            std::string(scarlett::i18n::Tr("Profile loaded ($", "Perfil cargado ($")) +
                            std::to_string(rCash) + scarlett::i18n::Tr(" cash)", " mano)"), 3500);
                    }
                }
            }

            if (g_pendingSaveAppearancePost.exchange(false) && !cfg.sessionToken.empty()) {
                std::string baseTypeCopy, modelHashCopy;
                std::vector<uint32_t> saveItems;
                float sDirt = 0.0f, sWet = 0.0f;
                {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    baseTypeCopy = g_localAppearance.baseType;
                    modelHashCopy = g_localAppearance.modelHash;
                    sDirt = g_localAppearance.dirt;
                    sWet = g_localAppearance.wetness;
                    for (const auto& kv : g_localAppearance.catItems) {
                        if (kv.second != 0) saveItems.push_back(kv.second);
                    }
                }
                std::string itemsJson = "[";
                for (size_t i = 0; i < saveItems.size(); ++i) {
                    if (i > 0) itemsJson += ",";
                    char hbuf[24];
                    std::snprintf(hbuf, sizeof(hbuf), "\"0x%08X\"", saveItems[i]);
                    itemsJson += hbuf;
                }
                itemsJson += "]";
                char appPost[1600];
                std::snprintf(
                    appPost, sizeof(appPost),
                    "{\"sessionToken\":\"%s\",\"baseType\":\"%s\",\"modelHash\":\"%s\",\"items\":%s,\"dirt\":%.2f,\"wetness\":%.2f,\"completed\":true}",
                    EscapeJsonSimple(cfg.sessionToken).c_str(),
                    EscapeJsonSimple(baseTypeCopy).c_str(),
                    EscapeJsonSimple(modelHashCopy).c_str(),
                    itemsJson.c_str(),
                    sDirt,
                    sWet);
                DWORD aStatus = 0;
                std::string aBody;
                if (HttpPostJsonUrl(baseUrl + "/api/player/appearance", appPost, aStatus, aBody) && aStatus == 200) {
                    LogLine(modDir, "Saved character appearance to server (" + std::to_string(saveItems.size()) + " items)");
                } else {
                    LogLine(modDir, "WARNING: Failed to save appearance HTTP=" + std::to_string(aStatus));
                }
            }

            if (g_pendingBroadcastOutfit.exchange(false)) {
                g_pendingSendAppearance.store(true);
                std::lock_guard<std::mutex> lock(g_stateMutex);
                if (!g_localPlayerId.empty()) {
                    std::string csv = BuildOutfitCsvUnlocked(g_localAppearance);
                    if (!csv.empty()) g_outgoingRawUdp.push_back("OUTFIT:" + g_localPlayerId + "|" + csv);
                }
            }

            std::vector<scarlett::ui::ShopActionRequest> shopActions;
            g_nametagOverlay.DrainShopActions(shopActions);
            for (const auto& sAct : shopActions) {
                if (sAct.kind == scarlett::ui::ShopActionKind::TeleportSavedPos) {
                    if (g_hasSavedPos.load()) {
                        float tx = 0.0f, ty = 0.0f, tz = 0.0f;
                        {
                            std::lock_guard<std::mutex> lock(g_stateMutex);
                            tx = g_savedPosX;
                            ty = g_savedPosY;
                            tz = g_savedPosZ;
                        }
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        g_pendingCmds.push_back(PendingAdminCmd{CmdKind::Teleport, tx, ty, tz});
                    } else {
                        g_nametagOverlay.ShowToast(
                            scarlett::i18n::Tr("No saved position yet", "A\xC3\xBAn no hay posici\xC3\xB3n guardada"), 3000);
                    }
                } else if (sAct.kind == scarlett::ui::ShopActionKind::BankDeposit ||
                           sAct.kind == scarlett::ui::ShopActionKind::BankWithdraw) {
                    const char* actName = (sAct.kind == scarlett::ui::ShopActionKind::BankDeposit) ? "deposit" : "withdraw";
                    char bJson[384];
                    std::snprintf(bJson, sizeof(bJson),
                        "{\"sessionToken\":\"%s\",\"action\":\"%s\",\"amount\":%lld}",
                        EscapeJsonSimple(cfg.sessionToken).c_str(),
                        actName,
                        static_cast<long long>(sAct.amount));
                    DWORD bStatus = 0;
                    std::string bBody;
                    if (HttpPostJsonUrl(baseUrl + "/api/economy/bank", bJson, bStatus, bBody) && bStatus == 200) {
                        bool ok = ExtractJsonBool(bBody, "ok", false);
                        std::string code = ExtractJsonString(bBody, "code");
                        int64_t nextCash = ExtractJsonInt64(bBody, "cash", g_econCash.load());
                        int64_t nextBank = ExtractJsonInt64(bBody, "bank", g_econBank.load());
                        g_econCash.store(nextCash);
                        g_econBank.store(nextBank);

                        std::vector<std::string> ownedCopy;
                        {
                            std::lock_guard<std::mutex> lock(g_stateMutex);
                            ownedCopy = g_ownedVehicles;
                        }
                        g_nametagOverlay.UpdateEconomyState(nextCash, nextBank, std::move(ownedCopy), g_hasSavedPos.load());

                        if (ok) {
                            g_restoreCashValue.store(static_cast<int32_t>(std::clamp<int64_t>(nextCash, 0, 2000000000LL)));
                            g_pendingCashRestore.store(true);
                            std::string bMsg = (sAct.kind == scarlett::ui::ShopActionKind::BankDeposit)
                                ? (std::string(scarlett::i18n::Tr("Deposited $", "Ingresado $")) + std::to_string(sAct.amount))
                                : (std::string(scarlett::i18n::Tr("Withdrew $", "Retirado $")) + std::to_string(sAct.amount));
                            g_nametagOverlay.ShowToast(bMsg, 3000);
                            g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, bMsg);
                        } else if (code == "insufficient_cash") {
                            g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Not enough cash in hand", "Efectivo insuficiente"), 3000);
                        } else if (code == "insufficient_bank") {
                            g_nametagOverlay.ShowToast(scarlett::i18n::Tr("Insufficient bank funds", "Saldo bancario insuficiente"), 3000);
                        }
                    }
                } else {
                    char buyJson[512];
                    std::snprintf(buyJson, sizeof(buyJson),
                        "{\"sessionToken\":\"%s\",\"itemId\":\"%s\"}",
                        EscapeJsonSimple(cfg.sessionToken).c_str(),
                        EscapeJsonSimple(sAct.itemId).c_str());
                    DWORD buyStatus = 0;
                    std::string buyBody;
                    if (HttpPostJsonUrl(baseUrl + "/api/economy/buy", buyJson, buyStatus, buyBody) && buyStatus == 200) {
                        bool ok = ExtractJsonBool(buyBody, "ok", false);
                        bool alreadyOwned = ExtractJsonBool(buyBody, "alreadyOwned", false);
                        bool isVeh = ExtractJsonBool(buyBody, "isVehicle", sAct.kind == scarlett::ui::ShopActionKind::BuyOrSpawnVehicle);
                        int64_t nextCash = ExtractJsonInt64(buyBody, "cash", g_econCash.load());
                        int64_t nextBank = ExtractJsonInt64(buyBody, "bank", g_econBank.load());
                        std::vector<std::string> vehicles = ExtractJsonStringArray(buyBody, "ownedVehicles");

                        g_econCash.store(nextCash);
                        g_econBank.store(nextBank);
                        {
                            std::lock_guard<std::mutex> lock(g_stateMutex);
                            g_ownedVehicles = vehicles;
                        }
                        g_nametagOverlay.UpdateEconomyState(nextCash, nextBank, vehicles, g_hasSavedPos.load());

                        if (ok) {
                            g_restoreCashValue.store(static_cast<int32_t>(std::clamp<int64_t>(nextCash, 0, 2000000000LL)));
                            g_pendingCashRestore.store(true);

                            PendingAdminCmd execCmd{};
                            if (isVeh) {
                                execCmd.kind = CmdKind::SpawnEntity;
                                execCmd.textVal = sAct.itemId;
                                execCmd.flagVal = true;
                            } else {
                                execCmd.kind = CmdKind::GiveItem;
                                execCmd.textVal = sAct.itemId;
                                execCmd.intVal = 1;
                            }
                            {
                                std::lock_guard<std::mutex> lock(g_stateMutex);
                                g_pendingCmds.push_back(std::move(execCmd));
                            }

                            std::string msg = alreadyOwned
                                ? (std::string(scarlett::i18n::Tr("Garage: ", "Garaje: ")) + sAct.label)
                                : (std::string(scarlett::i18n::Tr("Purchased: ", "Comprado: ")) + sAct.label);
                            g_nametagOverlay.ShowToast(msg, 3500);
                            g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, msg);
                            LogLine(modDir, "Shop action succeeded -> " + sAct.itemId + (alreadyOwned ? " (garage)" : " (bought)"));
                        } else {
                            g_nametagOverlay.ShowToast(
                                scarlett::i18n::Tr("Insufficient funds", "Fondos insuficientes"), 3000);
                        }
                    }
                }
            }

            if (tick % 20 == 0) {  // HTTP poll every 1s (20 * 50ms)
                DWORD status = 0;
                std::string body;
                if (HttpGetUrl(baseUrl + "/api/commands/poll?token=" + UrlEncodeSimple(cfg.sessionToken), status, body)) {
                    if (status == 401) {
                        // Kicked, expired or the server restarted. Stay out until the launcher writes a new session.
                        const bool kicked = body.find("\"kicked\":true") != std::string::npos;
                        endedToken = cfg.sessionToken;
                        LogLine(modDir, kicked ? "Kicked from server: " + ExtractJsonString(body, "reason")
                                               : std::string("Session no longer valid on the server"));
                        AppendFileLine(modDir + L"\\scarlett_events.jsonl", body);
                        g_snet2.Reset();
                        g_nametagOverlay.ShowToast(
                            kicked ? scarlett::i18n::Tr("You were removed from the server.", "Has sido expulsado del servidor.")
                                   : SayWhyOut(cfg.returnsAlone), 8000);
                    } else if (status == 200 && body.find("\"id\"") != std::string::npos) {
                        LogLine(modDir, "Commands received: " + body);
                        AppendFileLine(modDir + L"\\scarlett_events.jsonl", body);
                        DispatchPolledCommands(body, modDir);
                    }
                }
            }

            if (tick % 200 == 0) {  // HTTP world state & live auto-save every 10s
                DWORD wStatus = 0;
                std::string wBody;
                if (HttpGetUrl(baseUrl + "/api/world/state", wStatus, wBody) && wStatus == 200) {
                    ApplyWorldJson(wBody);
                }
                if (tick > 0 && g_gameplayReady.load() && g_profileRestoredToGame.load() && snap.valid) {
                    char liveJson[448];
                    std::snprintf(liveJson, sizeof(liveJson),
                        "{\"sessionToken\":\"%s\",\"cash\":%u,\"health\":%d,\"x\":%.2f,\"y\":%.2f,\"z\":%.2f}",
                        EscapeJsonSimple(cfg.sessionToken).c_str(),
                        snap.cash, snap.health, snap.x, snap.y, snap.z);
                    DWORD lStatus = 0;
                    std::string lBody;
                    if (HttpPostJsonUrl(baseUrl + "/api/player/live", liveJson, lStatus, lBody) && lStatus == 200) {
                        int64_t nextCash = ExtractJsonInt64(lBody, "cash", g_econCash.load());
                        int64_t nextBank = ExtractJsonInt64(lBody, "bank", g_econBank.load());
                        g_econCash.store(nextCash);
                        g_econBank.store(nextBank);
                        bool hasPos = (std::abs(snap.x) + std::abs(snap.y) + std::abs(snap.z)) > 1.0f;
                        g_hasSavedPos.store(hasPos);
                        std::vector<std::string> ownedCopy;
                        {
                            std::lock_guard<std::mutex> lock(g_stateMutex);
                            g_savedPosX = snap.x;
                            g_savedPosY = snap.y;
                            g_savedPosZ = snap.z;
                            ownedCopy = g_ownedVehicles;
                        }
                        g_nametagOverlay.UpdateEconomyState(nextCash, nextBank, std::move(ownedCopy), hasPos);
                    }
                }
            }
            ++tick;
            drainAllLogs();
        } else {
            g_hasUdpCfg.store(false);
            g_godMode.store(false);
            g_neverWanted.store(false);  // what one server gave does not go to the next one
            g_studioActiveAtomic.store(false);
            g_pendingOpenStudio.store(false);
            g_nametagOverlay.CloseCharacterStudioOverlay();
            g_voiceEngine.Configure(false, true, "V", "B", 100, 35.0, "");
            g_voiceEngine.SetServerMuted(false);
            if (g_sessionActive.exchange(false)) {
                g_pages.NewSession("");
                g_scripts.OnSessionEnd();
                g_cleanupPeersRequested.store(true);
            }
            scarlett::input::SetAntiPauseActive(false);
            g_liveMenus.store(false);
            liveMenusLogged = false;
            activeSessionToken.clear();
            fetchedProfileForToken = false;
            g_profileRestoredToGame.store(false);
            Sleep(500);
            continue;
        }

        Sleep(50);
    }

    scarlett::trace::WorldLog::Global().Flush();
    scarlett::wheel::Wheel::The().Stop();
    if (g_udpWorker != nullptr) {
        WaitForSingleObject(g_udpWorker, 1500);
        CloseHandle(g_udpWorker);
        g_udpWorker = nullptr;
    }
    if (g_keeperThread != nullptr) {
        WaitForSingleObject(g_keeperThread, 1500);
        CloseHandle(g_keeperThread);
        g_keeperThread = nullptr;
    }
    if (g_crashThread != nullptr) {
        WaitForSingleObject(g_crashThread, 1500);
        CloseHandle(g_crashThread);
        g_crashThread = nullptr;
    }
    scarlett::input::Uninstall();
    g_voiceEngine.Stop();
    g_discord.Stop();
    g_panel.Stop();
    g_launcherLine.Stop();
    g_pages.Stop();
    g_d3d12Overlay.Shutdown();
    g_nametagOverlay.Stop();
    g_remotePeers.SetAmbientBridge(nullptr, nullptr);
    g_remotePeers.SetGameBackend(nullptr);
    g_backend.Shutdown();
    LogLine(modDir, "ScarlettNet.asi v2.59.0 unloaded cleanly.");
    return 0;
}

}  // namespace

extern "C" __declspec(dllexport) int __stdcall ScarlettNet_GetStatus(char* buffer, int capacity) {
    if (buffer == nullptr || capacity <= 0) return 0;
    std::lock_guard<std::mutex> lock(g_statusMutex);
    int len = static_cast<int>(g_lastStatus.size());
    if (len >= capacity) len = capacity - 1;
    std::memcpy(buffer, g_lastStatus.data(), len);
    buffer[len] = '\0';
    return len;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = hModule;
        DisableThreadLibraryCalls(hModule);
        g_running.store(true);
        g_worker = CreateThread(nullptr, 0, WorkerThread, nullptr, 0, nullptr);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_running.store(false);
        scarlett::crash::Close();
        NothingFell();
        if (g_worker != nullptr) {
            WaitForSingleObject(g_worker, 1500);
            CloseHandle(g_worker);
            g_worker = nullptr;
        }
        if (g_udpWorker != nullptr) {
            WaitForSingleObject(g_udpWorker, 1500);
            CloseHandle(g_udpWorker);
            g_udpWorker = nullptr;
        }
        if (g_crashThread != nullptr) {
            WaitForSingleObject(g_crashThread, 1000);
            CloseHandle(g_crashThread);
            g_crashThread = nullptr;
        }
        scarlett::input::Uninstall();
        g_voiceEngine.Stop();
    g_discord.Stop();
        g_d3d12Overlay.Shutdown();
        g_nametagOverlay.Stop();
        g_remotePeers.SetGameBackend(nullptr);
        g_backend.Shutdown();
    }
    return TRUE;
}
