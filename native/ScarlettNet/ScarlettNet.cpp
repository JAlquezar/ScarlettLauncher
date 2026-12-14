// SPDX-License-Identifier: Apache-2.0
// Original clean-room native runtime & RAGE 9 gameplay bridge for Scarlett Launcher.
// Zero dependencies on third-party mod SDKs (no VISE Luau / Menyoo code).

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>

#include "AmbientSync.h"
#include "AobScanner.h"
#include "CharacterStudio.h"
#include "GameAbi.h"
#include "InputBlocker.h"
#include "NametagOverlay.h"
#include "NativeI18n.h"
#include "PedCatalog.h"
#include "RemotePeers.h"
#include "Snet2Protocol.h"
#include "TickHook.h"
#include "VoiceEngine.h"
#include "WardrobeCatalog.h"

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

struct SessionConfig {
    std::string serverUrl;
    std::string serverName;
    std::string sessionToken;
    std::string playerId;
    std::string playerName;
    std::string relayAddress;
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
    bool allowPause = false;
    bool voiceEnabled = true;
    bool voicePushToTalk = true;
    std::string keyVoicePtt = "V";
    std::string keyVoiceRadio = "B";
    int voiceVolume = 100;
    double voiceRangeMeters = 35.0;
};

struct LocalSnapshot {
    bool valid = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float heading = 0.0f;
    uint64_t vehicleModel = 0;
    uint64_t pedModel = 0;
    int32_t wantedLevel = 0;
    uint32_t cash = 0;
    int32_t health = 200;
    float velX = 0.0f;
    float velY = 0.0f;
    float velZ = 0.0f;
    int32_t seat = -1;
    uint32_t vehNetId = 0;
    uint32_t weaponHash = 0;
    float rotPitch = 0.0f;
    float rotRoll = 0.0f;
    float rotYaw = 0.0f;
    bool isShooting = false;
    bool isAiming = false;
    bool isSprinting = false;
    int32_t armour = 0;
    float vehSteer = 0.0f;
    float vehFwdSpeed = 0.0f;
    uint32_t vehFlags = 0;
    float aimX = 0.0f;
    float aimY = 0.0f;
    float aimZ = 0.0f;
    bool hasAimTarget = false;
};

struct PendingWorldEnv {
    bool dirty = false;
    std::string weather = "clear";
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

struct PendingModelSpawn {
    bool active = false;
    std::string name;
    uint64_t modelHash = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float heading = 0.0f;
    ULONGLONG startMs = 0;
    uint64_t asyncTaskPtr = 0;
    bool isVehicle = false;
    bool triedObjectFallback = false;
    bool warpInto = false;
};

enum class PlayerMorphPhase {
    None,
    RequestingModel,
    WaitingSpawn,
    WaitingSwap,
};

struct PendingPlayerMorph {
    PlayerMorphPhase phase = PlayerMorphPhase::None;
    uint64_t modelHash = 0;
    std::string label;
    ULONGLONG startMs = 0;
    ULONGLONG lastReqModelMs = 0;
    uint64_t asyncTaskPtr = 0;
    scarlett::abi::NativeHandle spawnedPed{};
    scarlett::abi::NativeHandle oldPed{};
    scarlett::abi::NativeHandle copyOutfitFromPed{};
    scarlett::abi::Vec3 targetPos{};
    float targetHeading = 0.0f;
    bool isRestore = false;
    bool oldPedSettled = false;
};

HMODULE g_module = nullptr;
HANDLE g_worker = nullptr;
HANDLE g_udpWorker = nullptr;
std::atomic<bool> g_running{false};
std::atomic<bool> g_allowPause{false};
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

scarlett::hook::ScriptTickHook g_tickHook;
scarlett::peers::RemotePeerManager g_remotePeers;
scarlett::ambient::AmbientSyncManager g_ambientSync;
scarlett::ui::NametagOverlay g_nametagOverlay;
scarlett::voice::VoiceEngine g_voiceEngine;
scarlett::studio::CharacterStudio g_charStudio;
scarlett::net::Snet2ClientSession g_snet2;
uint32_t g_snet2MoveSeq = 0;
bool g_prevStudioBucketActive = false;

struct LocalAppearanceState {
    std::string baseType = "jason";
    std::string modelHash;
    std::map<int, uint32_t> catItems;
    std::vector<uint32_t> restoreQueue;
    float dirt = 0.0f;
    float wetness = 0.0f;
    ULONGLONG nextRestoreMs = 0;
    bool pendingBaseSwitch = false;
};

scarlett::studio::StudioSpot g_creatorSpawn{-822.0f, -676.0f, 82.26f, 3.14159265f};
scarlett::studio::StudioSpot g_worldSpawn{1124.5f, -1480.2f, 4.2f, 0.0f};
LocalAppearanceState g_localAppearance{};
PendingWorldEnv g_lastServerEnv{};
std::atomic<bool> g_studioActiveAtomic{false};
std::atomic<bool> g_pendingOpenStudio{false};
std::atomic<bool> g_pendingStudioIsInitial{false};
std::atomic<bool> g_pendingSaveAppearancePost{false};
std::atomic<bool> g_pendingBroadcastOutfit{false};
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

std::string ExtractJsonObjectBlock(const std::string& json, const char* key) {
    std::string pat = std::string("\"") + key + "\"";
    size_t kPos = json.find(pat);
    if (kPos == std::string::npos) return "";
    size_t braceStart = json.find('{', kPos + pat.size());
    if (braceStart == std::string::npos) return "";
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    for (size_t i = braceStart; i < json.size(); ++i) {
        char c = json[i];
        if (esc) { esc = false; continue; }
        if (inStr) {
            if (c == '\\') esc = true;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') { inStr = true; continue; }
        if (c == '{') ++depth;
        else if (c == '}') {
            if (--depth == 0) return json.substr(braceStart, i - braceStart + 1);
        }
    }
    return "";
}

std::string BuildOutfitCsvUnlocked(const LocalAppearanceState& app) {
    std::string csv;
    int count = 0;
    for (const auto& kv : app.catItems) {
        if (kv.second == 0) continue;
        if (!csv.empty()) csv.push_back(',');
        char buf[16];
        std::snprintf(buf, sizeof(buf), "0x%08X", kv.second);
        csv += buf;
        if (++count >= 24) break;
    }
    return csv;
}

bool EquipLiveItemOrFallback(
    uintptr_t base,
    scarlett::abi::NativeHandle ped,
    uint32_t itemHash,
    int& outStep,
    uint32_t& outFillRc,
    bool allowCollectionFallback = true) {
    outStep = 0;
    outFillRc = 0;
    if (!base || !ped.IsValid() || itemHash == 0) return false;
    if (scarlett::abi::DressPedLiveItem(base, ped, itemHash, outStep, outFillRc)) return true;
    if (!allowCollectionFallback) return false;
    uint32_t coll = scarlett::abi::RequestOutfitCollection(base);
    if (!scarlett::abi::IsValidOutfitCollection(coll)) return false;
    scarlett::abi::CopyPedOutfitToCollection(base, ped, coll);
    bool ok = false;
    if (scarlett::abi::InsertOutfitCollectionItem(base, coll, itemHash)) {
        ok = scarlett::abi::ForceApplyOutfitAndOverridesFromCollection(base, coll, ped);
        if (!ok) ok = scarlett::abi::ForceApplyOutfitFromCollection(base, coll, ped);
    }
    scarlett::abi::ReleaseOutfitCollection(base, coll);
    return ok;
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
std::string g_lastAttackerName;
ULONGLONG g_lastAttackerMs = 0;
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
std::vector<scarlett::abi::NativeHandle> g_morphedTempPeds;
std::vector<scarlett::abi::NativeHandle> g_spawnedVehicles;
std::atomic<uint32_t> g_localVehNetCounter{0};
uint32_t g_localVehNetId = 0;
uint64_t g_lastLocalVehLo = 0;
uint64_t g_lastLocalVehHi = 0;
scarlett::abi::NativeHandle g_lastGodPed{};
ULONGLONG g_lastLocalFireMs = 0;
ULONGLONG g_prevVehSampleMs = 0;
float g_prevVehHeading = 0.0f;
float g_prevVehFwdSpeed = 0.0f;
float g_smoothLocalSteer = 0.0f;
int32_t g_localLightMode = 0;  // 0=auto, 1=on, 2=highbeam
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
uint32_t g_lastSentDmgNetId = 0;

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

static bool PollFirstXInput(ScarlettXInputState& outSt) {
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
    if (!s_xiGetState) return false;
    for (DWORD padIdx = 0; padIdx < 4; ++padIdx) {
        ScarlettXInputState st{};
        if (s_xiGetState(padIdx, &st) == 0) {
            outSt = st;
            return true;
        }
    }
    return false;
}

static bool SampleLocalAimInputHeld() {
    HWND fg = GetForegroundWindow();
    DWORD fgPid = 0;
    if (fg) GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid != GetCurrentProcessId()) return false;
    if ((scarlett::input::RawGetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) return true;
    ScarlettXInputState st{};
    return PollFirstXInput(st) && st.Gamepad.bLeftTrigger > 60;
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
    if (PollFirstXInput(st)) {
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

void SetStatus(const std::string& status) {
    std::lock_guard<std::mutex> lock(g_statusMutex);
    g_lastStatus = status;
}

void LogLine(const std::wstring& dir, const std::string& msg) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "[%02u:%02u:%02u] ", st.wHour, st.wMinute, st.wSecond);
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        AppendFileLine(dir + L"\\scarlett_net.log", std::string(buf) + msg);
    }
    SetStatus(msg);
}

std::string ExtractJsonString(const std::string& json, const char* key) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return "";
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return "";
    size_t startQuote = json.find('"', pos + 1);
    if (startQuote == std::string::npos) return "";
    std::string out;
    for (size_t i = startQuote + 1; i < json.size(); ++i) {
        char c = json[i];
        if (c == '\\' && i + 1 < json.size()) {
            char next = json[++i];
            out.push_back(next == 'n' ? '\n' : next);
            continue;
        }
        if (c == '"') break;
        out.push_back(c);
    }
    return out;
}

bool ExtractJsonBool(const std::string& json, const char* key, bool fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    std::string tail = json.substr(pos + 1, 16);
    if (tail.find("true") != std::string::npos) return true;
    if (tail.find("false") != std::string::npos) return false;
    return fallback;
}

int ExtractJsonInt(const std::string& json, const char* key, int fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    return static_cast<int>(std::strtol(json.c_str() + pos + 1, nullptr, 10));
}

int64_t ExtractJsonInt64(const std::string& json, const char* key, int64_t fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    return static_cast<int64_t>(std::strtoll(json.c_str() + pos + 1, nullptr, 10));
}

double ExtractJsonDouble(const std::string& json, const char* key, double fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    return std::strtod(json.c_str() + pos + 1, nullptr);
}

std::vector<std::string> ExtractJsonStringArray(const std::string& json, const char* key) {
    std::vector<std::string> out;
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return out;
    pos = json.find('[', pos + needle.size());
    if (pos == std::string::npos) return out;
    size_t end = json.find(']', pos + 1);
    if (end == std::string::npos) return out;
    size_t i = pos + 1;
    while (i < end) {
        size_t q1 = json.find('"', i);
        if (q1 == std::string::npos || q1 >= end) break;
        size_t q2 = json.find('"', q1 + 1);
        if (q2 == std::string::npos || q2 >= end) break;
        if (q2 > q1 + 1) {
            out.push_back(json.substr(q1 + 1, q2 - q1 - 1));
        }
        i = q2 + 1;
    }
    return out;
}

std::string EscapeJsonSimple(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (static_cast<unsigned char>(c) >= 0x20) {
            out.push_back(c);
        }
    }
    return out;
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
    outCfg.transportMode = ExtractJsonString(raw, "transportMode");
    outCfg.language = ExtractJsonString(raw, "language");
    outCfg.characterModel = ExtractJsonString(raw, "characterModel");
    outCfg.keyChat = ExtractJsonString(raw, "keyChat");
    outCfg.keyScoreboard = ExtractJsonString(raw, "keyScoreboard");
    outCfg.keyCharacter = ExtractJsonString(raw, "keyCharacter");
    outCfg.keyShop = ExtractJsonString(raw, "keyShop");
    outCfg.padChat = ExtractJsonString(raw, "padChat");
    outCfg.padScoreboard = ExtractJsonString(raw, "padScoreboard");
    outCfg.padCharacter = ExtractJsonString(raw, "padCharacter");
    outCfg.padShop = ExtractJsonString(raw, "padShop");
    outCfg.allowPause = ExtractJsonBool(raw, "allowPause", false);
    outCfg.voiceEnabled = ExtractJsonBool(raw, "voiceEnabled", true);
    outCfg.voicePushToTalk = ExtractJsonBool(raw, "voicePushToTalk", true);
    outCfg.keyVoicePtt = ExtractJsonString(raw, "keyVoicePtt");
    if (outCfg.keyVoicePtt.empty()) outCfg.keyVoicePtt = "V";
    outCfg.keyVoiceRadio = ExtractJsonString(raw, "keyVoiceRadio");
    if (outCfg.keyVoiceRadio.empty()) outCfg.keyVoiceRadio = "B";
    outCfg.voiceVolume = ExtractJsonInt(raw, "voiceVolume", 100);
    double vRange = ExtractJsonDouble(raw, "voiceRangeMeters", 35.0);
    outCfg.voiceRangeMeters = (std::isfinite(vRange) && vRange > 0.0) ? vRange : 35.0;
    scarlett::i18n::SetLanguageFromCode(outCfg.language);
    g_nametagOverlay.SetInputBinds(
        outCfg.keyChat, outCfg.keyScoreboard, outCfg.keyCharacter, outCfg.keyShop,
        outCfg.padChat, outCfg.padScoreboard, outCfg.padCharacter, outCfg.padShop);
    return !outCfg.serverUrl.empty() && !outCfg.sessionToken.empty();
}

std::string UrlEncodeSimple(const std::string& value) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0x0F]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

bool HttpRequestUrl(const wchar_t* method, const std::string& fullUrl, const std::string* jsonBody, DWORD& outStatus, std::string& outBody) {
    outStatus = 0;
    outBody.clear();
    std::wstring wUrl = Utf8ToWide(fullUrl);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {};
    wchar_t path[1024] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(wUrl.c_str(), 0, 0, &uc)) return false;

    HINTERNET hSession = WinHttpOpen(L"ScarlettNet/0.14", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 2500, 2500, 2500, 3500);
    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, method, path, nullptr, nullptr, nullptr, flags);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    LPCWSTR headers = (jsonBody != nullptr) ? L"Content-Type: application/json\r\n" : nullptr;
    DWORD headersLen = (headers != nullptr) ? static_cast<DWORD>(wcslen(headers)) : 0;
    LPVOID bodyPtr = (jsonBody != nullptr && !jsonBody->empty()) ? const_cast<char*>(jsonBody->data()) : nullptr;
    DWORD bodyLen = (jsonBody != nullptr) ? static_cast<DWORD>(jsonBody->size()) : 0;

    bool ok = false;
    if (WinHttpSendRequest(hReq, headers, headersLen, bodyPtr, bodyLen, bodyLen, 0) && WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD statusSize = sizeof(outStatus);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &outStatus, &statusSize, nullptr);
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
            std::string chunk(avail, '\0');
            DWORD read = 0;
            if (!WinHttpReadData(hReq, chunk.data(), avail, &read) || read == 0) break;
            chunk.resize(read);
            outBody.append(chunk);
        }
        ok = true;
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool HttpGetUrl(const std::string& fullUrl, DWORD& outStatus, std::string& outBody) {
    return HttpRequestUrl(L"GET", fullUrl, nullptr, outStatus, outBody);
}

bool HttpPostJsonUrl(const std::string& fullUrl, const std::string& jsonBody, DWORD& outStatus, std::string& outBody) {
    return HttpRequestUrl(L"POST", fullUrl, &jsonBody, outStatus, outBody);
}

std::string TrimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::string ToLowerCopy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string ToUpperCopy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::vector<std::string> ResolveWeaponCandidates(const std::string& raw) {
    std::string norm = ToLowerCopy(TrimCopy(raw));
    for (char& c : norm) {
        if (c == ' ' || c == '-') c = '_';
    }
    if (norm == "pistol" || norm == "pistola") {
        return {"WEAPON_PISTOL_M1899", "WEAPON_PISTOL_SEMIAUTO", "WEAPON_PISTOL_VOLCANIC", "WEAPON_PISTOL", "WEAPON_COMBATPISTOL", "WEAPON_APPISTOL"};
    }
    if (norm == "combatpistol" || norm == "combat_pistol") {
        return {"WEAPON_COMBATPISTOL", "WEAPON_PISTOL_SEMIAUTO", "WEAPON_PISTOL_M1899", "WEAPON_PISTOL"};
    }
    if (norm == "appistol" || norm == "ap_pistol") {
        return {"WEAPON_APPISTOL", "WEAPON_PISTOL_SEMIAUTO", "WEAPON_PISTOL"};
    }
    if (norm == "carbine" || norm == "carabina" || norm == "m4" || norm == "rifle" || norm == "ak" || norm == "ak47" || norm == "assault_rifle") {
        return {"WEAPON_RIFLE_CARBINE", "WEAPON_CARBINERIFLE", "WEAPON_ASSAULTRIFLE", "WEAPON_REPEATER_CARBINE", "WEAPON_REPEATER_WINCHESTER"};
    }
    if (norm == "shotgun" || norm == "escopeta" || norm == "pump") {
        return {"WEAPON_SHOTGUN_PUMP", "WEAPON_SHOTGUN_SEMIAUTO", "WEAPON_SHOTGUN_REPEATING", "WEAPON_SHOTGUN_DOUBLEBARREL", "WEAPON_PUMPSHOTGUN"};
    }
    if (norm == "smg" || norm == "mp5" || norm == "microsmg" || norm == "uzi") {
        return {"WEAPON_SMG", "WEAPON_MICROSMG", "WEAPON_REPEATER_EVANS", "WEAPON_PISTOL_SEMIAUTO"};
    }
    if (norm == "sniper" || norm == "francotirador") {
        return {"WEAPON_SNIPERRIFLE", "WEAPON_SNIPERRIFLE_CARCANO", "WEAPON_SNIPERRIFLE_ROLLINGBLOCK", "WEAPON_RIFLE_BOLTACTION", "WEAPON_RIFLE_SPRINGFIELD"};
    }
    if (norm == "rpg" || norm == "bazooka") {
        return {"WEAPON_RPG", "WEAPON_THROWN_DYNAMITE", "WEAPON_MINIGUN"};
    }
    if (norm == "minigun") return {"WEAPON_MINIGUN"};
    if (norm == "knife" || norm == "cuchillo" || norm == "melee_knife") return {"WEAPON_MELEE_KNIFE"};
    if (norm == "extinguisher" || norm == "fireextinguisher" || norm == "fire_extinguisher") return {"WEAPON_FIREEXTINGUISHER"};
    if (norm == "petrolcan" || norm == "jerrycan" || norm == "gascan") return {"WEAPON_PETROLCAN"};
    if (norm == "snowball") return {"WEAPON_SNOWBALL"};
    if (norm == "bat" || norm == "bate") return {"WEAPON_BAT", "WEAPON_MELEE_CLEAVER"};
    if (norm.rfind("weapon_", 0) == 0) return {ToUpperCopy(norm)};
    return {"WEAPON_" + ToUpperCopy(norm), ToUpperCopy(norm)};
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
                              g_ambientSync.IsManagedAmbientEntity(ent);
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

bool CopyOutfitBetweenPeds(uintptr_t base, scarlett::abi::NativeHandle src, scarlett::abi::NativeHandle dst) {
    if (!base || !src.IsValid() || !dst.IsValid()) return false;
    uint32_t coll = scarlett::abi::RequestOutfitCollection(base);
    if (!scarlett::abi::IsValidOutfitCollection(coll)) return false;
    bool copied = scarlett::abi::CopyPedOutfitToCollection(base, src, coll);
    bool applied = false;
    if (copied) {
        applied = scarlett::abi::ForceApplyOutfitAndOverridesFromCollection(base, coll, dst);
        if (!applied) {
            applied = scarlett::abi::ForceApplyOutfitFromCollection(base, coll, dst);
        }
    }
    scarlett::abi::ReleaseOutfitCollection(base, coll);
    return applied;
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

void ParkStoryProtagonist(uintptr_t base, scarlett::abi::NativeHandle ped) {
    if (!base || !ped.IsValid() || !scarlett::abi::DoesEntityExist(base, ped)) return;
    scarlett::abi::ClearPedTasksImmediately(base, ped);
    scarlett::abi::SetBlockingOfNonTemporaryEvents(base, ped, true);
    scarlett::abi::FreezeEntityPosition(base, ped, true);
    scarlett::abi::SetEntityInvincible(base, ped, true);
    scarlett::abi::SetEntityCollision(base, ped, false, false, false);
    scarlett::abi::SetEntityVisible(base, ped, false);
}

void UnparkStoryProtagonist(uintptr_t base, scarlett::abi::NativeHandle ped) {
    if (!base || !ped.IsValid() || !scarlett::abi::DoesEntityExist(base, ped)) return;
    scarlett::abi::SetBlockingOfNonTemporaryEvents(base, ped, false);
    scarlett::abi::FreezeEntityPosition(base, ped, false);
    scarlett::abi::SetEntityInvincible(base, ped, false);
    scarlett::abi::SetEntityCollision(base, ped, true, true, false);
    scarlett::abi::SetEntityVisible(base, ped, true);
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
    scarlett::abi::NativeHandle copyOutfitSrc = {}) {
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

    g_nametagOverlay.ShowToast(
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
            g_ambientSync.IsManagedAmbientEntity(newPed)) {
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
        g_nametagOverlay.ShowToast(toastMsg, 3500);
        g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, toastMsg);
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
                g_ambientSync.SetGracePeriod(now + 4000ULL);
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
                    scarlett::abi::SetMaxWantedLevel(base, 5);
                    scarlett::abi::SetPoliceIgnorePlayer(base, ped, false);
                    scarlett::abi::SetPlayerWantedLevel(base, ped, cmd.intVal);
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
                    scarlett::abi::SetMaxWantedLevel(base, 5);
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

                std::vector<std::string> candidates = ResolveWeaponCandidates(rawName);
                std::string matchedWeapon;
                uint32_t wHash = 0;
                for (const std::string& cand : candidates) {
                    uint32_t h = scarlett::abi::JoaatLower(cand.c_str());
                    if (scarlett::abi::IsWeaponValid(base, h)) {
                        wHash = h;
                        matchedWeapon = cand;
                        break;
                    }
                }
                if (wHash == 0) {
                    std::string trimmed = TrimCopy(rawName);
                    uint32_t directHash = scarlett::abi::JoaatLower(trimmed.c_str());
                    if (scarlett::abi::IsWeaponValid(base, directHash)) {
                        wHash = directHash;
                        matchedWeapon = trimmed;
                    }
                }

                if (wHash != 0) {
                    if (activePedTaskTypeId < 0) {
                        tickLogs.push_back("Give weapon skipped: waiting for Task<Ped> scrProgram (" + matchedWeapon + ")");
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

void OnGameTick(uintptr_t base, void* scrVmContext) {
    if (!g_running.load() || !g_sessionActive.load()) return;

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
            g_ambientSync.HasPendingSpawns();
        const ULONGLONG staleProgMs = urgentAsyncPending ? 400ULL : 1500ULL;
        const bool needInitial = (g_pedTaskTypeId.load() < 0);
        const bool progSwitchedLongAgo =
            (!needInitial && curProgAddr != cachedProg &&
             scarlett::abi::ElapsedMs(now, g_lastMatchingProgMs.load()) >= staleProgMs);
        if ((needInitial || progSwitchedLongAgo) && g_lastScannedProgram.load() != curProgAddr) {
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
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    g_pedTaskLogMsg = buf;
                }
                g_pedTaskProgram.store(curProgAddr);
                g_pedTaskTypeId.store(info.typeId);
                g_lastMatchingProgMs.store(now);
                g_hasPedTaskLog.store(true);
            } else {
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
        std::vector<std::string> fastLogs;
        if (!g_ambientSync.HasActiveSpawnTask()) {
            TrySubmitPendingAsyncOnMatchingProgram(base, cachedPedTaskId, now, fastLogs);
        }
        const bool localAsyncBusy =
            (g_pendingMorph.phase == PlayerMorphPhase::RequestingModel ||
             g_pendingMorph.phase == PlayerMorphPhase::WaitingSpawn) ||
            g_activeSpawn.active;
        const bool allowPeerSpawns = !localAsyncBusy && !g_ambientSync.HasActiveSpawnTask();
        scarlett::abi::NativeHandle fastPed = scarlett::abi::GetLocalPlayerPed(base);
        if (fastPed.IsValid()) {
            scarlett::abi::Vec3 fastPos = scarlett::abi::GetEntityCoords(base, fastPed, true);
            uint64_t fastModel = scarlett::abi::GetEntityModel(base, fastPed);
            g_remotePeers.TrySubmitPendingSpawnsOnMatchingProgram(
                base, fastPed, fastPos, fastModel, now, cachedPedTaskId, allowPeerSpawns);
        }
        const bool allowAmbientSpawns =
            !g_charStudio.IsActive() && !localAsyncBusy && !g_remotePeers.HasPendingAsyncWork();
        if (allowAmbientSpawns) {
            g_ambientSync.TrySubmitSpawnsOnMatchingProgram(base, now, cachedPedTaskId, allowAmbientSpawns);
        }
        if (!fastLogs.empty()) {
            std::unique_lock<std::mutex> lock(g_stateMutex, std::try_to_lock);
            if (lock.owns_lock()) {
                g_pendingTickLogs.insert(g_pendingTickLogs.end(), fastLogs.begin(), fastLogs.end());
            }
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
        if (!g_allowPause.load()) {
            scarlett::abi::SetThisScriptCanBePaused(base, false);
            if (scarlett::abi::IsGamePaused(base)) {
                scarlett::abi::ClearPauseFlags(base);
            }
        }

        // ScarlettSync Phase 2 & 3: apply server-authoritative population multipliers (or force 0.0
        // when this client is an Area Host follower or inside Character Creator Studio).
        const bool ambSuppress = g_ambientSync.ShouldSuppressLocalAmbient(now) || g_studioActiveAtomic.load();
        const float tDens = ambSuppress ? 0.0f : g_targetTrafficDensity.load();
        const float pDens = ambSuppress ? 0.0f : g_targetPedDensity.load();
        if (tDens < 0.999f || tDens > 1.001f) {
            scarlett::abi::SetVehicleDensityMultiplierThisFrame(base, tDens);
            scarlett::abi::SetRandomVehicleDensityMultiplierThisFrame(base, tDens);
            scarlett::abi::SetParkedVehicleDensityMultiplierThisFrame(base, tDens);
        }
        if (pDens < 0.999f || pDens > 1.001f) {
            scarlett::abi::SetPedDensityMultiplierThisFrame(base, pDens);
            scarlett::abi::SetScenarioPedDensityMultiplierThisFrame(base, pDens);
        }
        const bool wantCops = g_randomCopsEnabled.load() && !g_neverWanted.load() && !ambSuppress;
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
            std::vector<scarlett::abi::NativeHandle> ambExcludedForPeers;
            g_ambientSync.CollectManagedEntityHandles(ambExcludedForPeers);
            ambExcludedForPeers.insert(ambExcludedForPeers.end(), g_spawnedVehicles.begin(), g_spawnedVehicles.end());
            if (g_originalProtagonistPed.IsValid()) ambExcludedForPeers.push_back(g_originalProtagonistPed);
            for (const auto& tp : g_morphedTempPeds) {
                if (tp.IsValid()) ambExcludedForPeers.push_back(tp);
            }
            g_remotePeers.PollPendingAsyncFast(
                base, fastPed, fastVeh, fastModel64, fastNativeSeat, now, ambExcludedForPeers);
            std::string fastSelfId;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                fastSelfId = g_localPlayerId;
            }
            std::vector<scarlett::abi::NativeHandle> fastExcluded;
            g_remotePeers.CollectActiveEntityHandles(fastExcluded);
            fastExcluded.insert(fastExcluded.end(), g_spawnedVehicles.begin(), g_spawnedVehicles.end());
            if (g_originalProtagonistPed.IsValid()) fastExcluded.push_back(g_originalProtagonistPed);
            for (const auto& tp : g_morphedTempPeds) {
                if (tp.IsValid()) fastExcluded.push_back(tp);
            }
            std::vector<std::string> fastAmbUdp;
            g_ambientSync.FastTick(base, fastPed, fastVeh, now, fastSelfId, fastAmbUdp, fastExcluded);
            if (!fastAmbUdp.empty()) {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                g_outgoingRawUdp.insert(g_outgoingRawUdp.end(), fastAmbUdp.begin(), fastAmbUdp.end());
            }
            std::vector<scarlett::ui::NametagItem> fastNametags;
            g_remotePeers.TickVisualsFast(base, fastPos, now, fastNametags);
            g_nametagOverlay.Update(std::move(fastNametags));

            if (!scarlett::abi::IsPedInAnyVehicle(base, fastPed) &&
                scarlett::abi::ElapsedMs(now, g_lastAutoPassMs.load()) >= 1200ULL) {
                scarlett::abi::NativeHandle enteringVeh = scarlett::abi::GetVehiclePedIsEntering(base, fastPed);
                std::string drvName;
                if (enteringVeh.IsValid() && g_remotePeers.FindDriverOccupiedPeerVehicle(enteringVeh, drvName)) {
                    int32_t trySeat = scarlett::abi::GetSeatPedIsTryingToEnter(base, fastPed);
                    if (trySeat == -1) {
                        g_lastAutoPassMs.store(now);
                        int32_t freeSeat = scarlett::abi::kNativeNoSeat;
                        int32_t maxPass = scarlett::abi::GetVehicleMaxNumberOfPassengers(base, enteringVeh);
                        for (int32_t s = 0; s < maxPass; ++s) {
                            if (scarlett::abi::IsVehicleSeatFree(base, enteringVeh, s)) {
                                freeSeat = s;
                                break;
                            }
                        }
                        scarlett::abi::ClearPedTasksImmediately(base, fastPed);
                        if (freeSeat >= 0) {
                            scarlett::abi::TaskEnterVehicle(base, fastPed, enteringVeh, 6000, freeSeat, 2.0f, 1);
                            g_nametagOverlay.ShowToast(
                                std::string(scarlett::i18n::Tr("Entering as passenger (", "Subiendo de pasajero (")) + drvName + ")", 2500);
                        } else {
                            g_nametagOverlay.ShowToast(
                                scarlett::i18n::Tr("Vehicle full", "Veh\xC3\xAD" "culo lleno"), 2500);
                        }
                    }
                }
            } else if (scarlett::abi::IsPedInAnyVehicle(base, fastPed) &&
                       scarlett::abi::ElapsedMs(now, g_lastAutoPassMs.load()) >= 600ULL) {
                scarlett::abi::NativeHandle curVeh = scarlett::abi::GetVehiclePedIsIn(base, fastPed);
                if (curVeh.IsValid() && scarlett::abi::GetSeatPedIsUsing(base, fastPed) == -1) {
                    std::string drvName;
                    if (g_remotePeers.EnforceLocalPassengerSeat(base, fastPed, curVeh, drvName)) {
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
    g_nametagOverlay.SetGameplayReady(true);

    if (g_cleanupPeersRequested.exchange(false)) {
        g_remotePeers.CleanupAll(base);
        g_ambientSync.CleanupAll(base);
        CleanupOldMorphedTempPeds(base, scarlett::abi::GetLocalPlayerPed(base));
        g_pendingMorph = PendingPlayerMorph{};
        g_spawnedVehicles.clear();
        g_nametagOverlay.Update({});
    }

    if (!g_loggedWelcomeToast.exchange(true)) {
        std::string srvName;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            srvName = g_cachedServerName;
        }
        std::string connectedPrefix = scarlett::i18n::Tr("ScarlettNet v2.22.1 connected", "ScarlettNet v2.22.1 conectado");
        g_nametagOverlay.ShowToast(
            srvName.empty() ? connectedPrefix : ("ScarlettNet v2.22.1 -> " + srvName),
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
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (!g_pendingCmds.empty()) {
            cmds.swap(g_pendingCmds);
        }
        if (g_pendingEnv.dirty) {
            env = g_pendingEnv;
            g_pendingEnv.dirty = false;
        }
    }

    if (env.dirty) {
        scarlett::abi::SetClockTime(base, env.hour, env.minute, 0);
        g_currentWorldHour.store(env.hour);
        if (env.timeScale == 0) {
            scarlett::abi::PauseClock(base, true);
        }
        scarlett::abi::SetWeatherType(base, env.weather.c_str());
        g_nametagOverlay.SetModeStatus(env.gameMode, env.friendlyFire);
    }

    std::vector<PendingCombatAction> combatActions;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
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
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                g_lastAttackerName = atkName;
                g_lastAttackerMs = now;
            }
            bool isUnarmed = (ca.weaponHash == 0 || ca.weaponHash == 0xA2719263U || ca.weaponHash == 0x5595784FU);
            int32_t safeDmg = (std::min)(ca.damage, isUnarmed ? 35 : 150);
            int32_t prevHp = scarlett::abi::GetEntityHealth(base, ped);
            int32_t prevArm = scarlett::abi::GetPedArmour(base, ped);
            scarlett::abi::NativeHandle attPed = g_remotePeers.FindPeerPedById(ca.attackerId);
            scarlett::abi::ApplyDamageToPed(base, ped, safeDmg, attPed, ca.weaponHash);
            int32_t afterHp = scarlett::abi::GetEntityHealth(base, ped);
            int32_t afterArm = scarlett::abi::GetPedArmour(base, ped);
            if (!g_godMode.load() && prevHp > 0 && afterHp == prevHp && afterArm == prevArm) {
                int32_t nextHp = (std::max)(0, prevHp - safeDmg);
                scarlett::abi::SetEntityHealth(base, ped, nextHp);
            }
            g_nametagOverlay.ShowDamageFlash(safeDmg, atkName);
        }
    }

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
    float localVehFwdSpeed = 0.0f;
    uint32_t localVehFlags = 0;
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
                        std::lock_guard<std::mutex> lk(g_stateMutex);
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
            }
            localVehNetId = g_localVehNetId;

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
                    !g_nametagOverlay.IsInputCaptured(),
                    inSteer,
                    inThrottle,
                    inBrake,
                    inHandbrake,
                    toggleLights);
                if (toggleLights) {
                    g_localLightMode = (g_localLightMode + 1) % 3;
                }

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

                if (engineOn) {
                    localVehFlags |= scarlett::peers::kVehFlagEngineOn;
                }
                if ((inBrake && localVehFwdSpeed > -0.25f) || (localVehFwdSpeed > 1.5f && accel < -3.5f)) {
                    localVehFlags |= scarlett::peers::kVehFlagBrake;
                }
                if (inHandbrake) {
                    localVehFlags |= scarlett::peers::kVehFlagHandbrake;
                }
                int32_t worldHour = g_currentWorldHour.load();
                bool wantLights = (g_localLightMode == 1 || g_localLightMode == 2) ||
                                  (g_localLightMode == 0 && engineOn && (worldHour >= 19 || worldHour < 6));
                if (wantLights) {
                    localVehFlags |= scarlett::peers::kVehFlagHeadlights;
                }
                if (g_localLightMode == 2) {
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
    if (resetVehTracking) {
        g_lastLocalVehLo = 0;
        g_lastLocalVehHi = 0;
        g_localVehNetId = 0;
        g_prevVehSampleMs = 0;
        g_smoothLocalSteer = 0.0f;
    }
    uint32_t localWeapon = scarlett::abi::GetCurrentPedWeapon(base, ped);
    bool localShooting = scarlett::abi::IsPedShooting(base, ped);
    const bool localHasFirearm = (localWeapon != 0 && localWeapon != 0xA2719263U && localWeapon != 0x5595784FU);
    const bool freeAim = (localSeat < 0) && scarlett::abi::IsPlayerFreeAiming(base, 0);
    const bool targetAny = (localSeat < 0) && scarlett::abi::IsPlayerTargettingAnything(base, 0);
    const bool aimInputHeld = (localSeat < 0) && localHasFirearm &&
                              !g_nametagOverlay.IsInputCaptured() && SampleLocalAimInputHeld();
    bool localAiming = freeAim || targetAny || aimInputHeld;
    static bool s_loggedFirstLocalAim = false;
    bool emitFirstAimLog = false;
    char aimBuf[160]{};
    if (localAiming && !s_loggedFirstLocalAim) {
        s_loggedFirstLocalAim = true;
        emitFirstAimLog = true;
        std::snprintf(aimBuf, sizeof(aimBuf),
            "First local aim detected (freeAim=%d, targetAny=%d, inputHeld=%d, weapon=0x%08X)",
            freeAim ? 1 : 0, targetAny ? 1 : 0, aimInputHeld ? 1 : 0, localWeapon);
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
            std::lock_guard<std::mutex> lock(g_stateMutex);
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
    std::vector<std::string> tickLogs;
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

    if (!g_appliedInitialChar.exchange(true)) {
        uint64_t initHash = g_initialCharHash.load();
        if (initHash != 0 && initHash != localPedModel && !g_pendingOpenStudio.load()) {
            StartMorphToModel(base, ped, initHash, "Preset", pos, heading, now);
        }
    }

    if (g_pendingOpenStudio.exchange(false)) {
        bool isInit = g_pendingStudioIsInitial.load();
        scarlett::studio::StudioSpot cs{}, ws{};
        std::string appBase;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            cs = g_creatorSpawn;
            ws = g_worldSpawn;
            appBase = g_localAppearance.baseType;
        }
        bool isFem = (appBase == "lucia") || (scarlett::abi::GetPlayerCharacterHash(base) == 0xD058819FU);
        g_charStudio.BeginStudio(isInit, cs, ws, pos, heading);
        g_nametagOverlay.OpenCharacterStudio(isInit, isFem);
        tickLogs.push_back(isInit ? "Opening mandatory initial Character Studio (rooftop)" : "Opening Character Studio (rooftop)");
    }

    // Apply saved base protagonist/model & queued outfit items one per tick (30 Hz) to avoid stutter.
    {
        std::string switchBase;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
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
                    scarlett::abi::ChangePlayerPersCharAsync(base, wantCh);
                }
            }
        }

        uint32_t nextRestoreItem = 0;
        bool applyFinishFx = false;
        bool skipQueueForMorph = false;
        float rDirt = 0.0f, rWet = 0.0f;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            if (!g_localAppearance.restoreQueue.empty() && g_pendingMorph.phase == PlayerMorphPhase::None && now >= g_localAppearance.nextRestoreMs) {
                if (!g_overrideCharacterModel.empty()) {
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
        }
    }

    std::vector<scarlett::ui::CharActionRequest> charActions;
    g_nametagOverlay.DrainCharacterActions(charActions);
    for (const auto& act : charActions) {
        switch (act.kind) {
            case scarlett::ui::CharActionKind::SelectBaseProtagonist: {
                uint32_t targetChar = (act.intParam == 1) ? 0xD058819FU : 0x072B3FF4U;
                {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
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
                        scarlett::abi::ChangePlayerPersCharAsync(base, targetChar);
                        g_originalProtagonistPed = scarlett::abi::NativeHandle{};
                        g_pendingMorph = PendingPlayerMorph{};
                    }
                }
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
                            std::lock_guard<std::mutex> lock(g_stateMutex);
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
                    uint64_t asyncSwap = scarlett::abi::ChangePlayerPersCharAsync(base, targetChar);
                    g_originalProtagonistPed = scarlett::abi::NativeHandle{};
                    g_pendingMorph = PendingPlayerMorph{};
                    {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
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
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        g_overrideCharacterModel.clear();
                    }
                    g_nametagOverlay.ShowToast(
                        scarlett::i18n::Tr("Already on original protagonist", "Ya llevas al protagonista original"), 3000);
                }
                break;
            }
            case scarlett::ui::CharActionKind::MorphModel: {
                {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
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
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    g_localAppearance.catItems[act.intParam] = itemHash;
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
                { std::lock_guard<std::mutex> lock(g_stateMutex); g_localAppearance.dirt = act.floatParam; }
                tickLogs.push_back("Wardrobe action: SetOutfitDirtLevel=" + act.label);
                g_nametagOverlay.ShowToast(
                    std::string(scarlett::i18n::Tr("Dirt: ", "Suciedad: ")) + act.label, 2500);
                break;
            }
            case scarlett::ui::CharActionKind::SetWetness: {
                scarlett::abi::SetOutfitWetnessLevel(base, ped, act.floatParam);
                { std::lock_guard<std::mutex> lock(g_stateMutex); g_localAppearance.wetness = act.floatParam; }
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
                    std::lock_guard<std::mutex> lock(g_stateMutex);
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
                std::lock_guard<std::mutex> lock(g_stateMutex);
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
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("Appearance saved to server!", "\xC2\xA1" "Apariencia guardada en el servidor!"), 3500);
                break;
            }
        }
    }

    TickPendingPlayerMorph(base, ped, pos, heading, activePedTaskTypeId, now, tickLogs);

    if (g_charStudio.IsActive()) {
        g_studioActiveAtomic.store(true);
        g_remotePeers.SetStudioIsolation(true);
        g_charStudio.Tick(base, ped, g_godMode.load(), now, tickLogs);
        std::string curBase;
        { std::lock_guard<std::mutex> lock(g_stateMutex); curBase = g_localAppearance.baseType; }
        bool isFemNow = (curBase == "lucia") || (scarlett::abi::GetPlayerCharacterHash(base) == 0xD058819FU);
        g_nametagOverlay.SetStudioOverlayState(
            true,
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
            g_ambientSync.SetGracePeriod(now + 5000ULL);
            std::lock_guard<std::mutex> lock(g_stateMutex);
            if (g_lastServerEnv.dirty) g_pendingEnv = g_lastServerEnv;
        }
    }

    int32_t localWanted = scarlett::abi::GetPlayerWantedLevel(base, ped);
    const bool suppressedWanted = g_neverWanted.load() || (now < g_clearWantedGraceUntilMs.load());
    if (suppressedWanted) {
        scarlett::abi::SetPoliceIgnorePlayer(base, ped, true);
        if (g_neverWanted.load()) {
            scarlett::abi::SetMaxWantedLevel(base, 0);
        }
        if (localWanted > 0) {
            scarlett::abi::ClearPlayerWantedLevel(base, ped);
            scarlett::abi::SetPlayerWantedLevel(base, ped, 0);
            localWanted = 0;
        }
    } else if (g_wasWantedSuppressed.exchange(false)) {
        scarlett::abi::SetMaxWantedLevel(base, 5);
        scarlett::abi::SetPoliceIgnorePlayer(base, ped, false);
    }

    std::string wantedSource;
    bool viaSharedVeh = false;
    int32_t remoteWanted = g_remotePeers.GetAccompliceWantedLevel(pos, localVehNetId, wantedSource, viaSharedVeh);
    static int32_t s_lastNotifiedWanted = 0;
    static ULONGLONG s_lastNotifiedWantedMs = 0;
    if (localWanted == 0 && remoteWanted == 0) {
        s_lastNotifiedWanted = 0;
    }
    if (!suppressedWanted && remoteWanted > localWanted &&
        scarlett::abi::ElapsedMs(now, g_lastWantedSyncMs.load()) >= 2000ULL) {
        g_lastWantedSyncMs.store(now);
        scarlett::abi::SetMaxWantedLevel(base, (std::max)(5, remoteWanted));
        scarlett::abi::SetPlayerWantedLevel(base, ped, remoteWanted);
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
        std::lock_guard<std::mutex> lock(g_stateMutex);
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
    const bool allowPeerSpawns = !localAsyncBusy && !g_ambientSync.HasActiveSpawnTask();
    std::vector<scarlett::abi::NativeHandle> peerExcluded;
    g_ambientSync.CollectManagedEntityHandles(peerExcluded);
    peerExcluded.insert(peerExcluded.end(), g_spawnedVehicles.begin(), g_spawnedVehicles.end());
    if (g_originalProtagonistPed.IsValid()) peerExcluded.push_back(g_originalProtagonistPed);
    for (const auto& tp : g_morphedTempPeds) {
        if (tp.IsValid()) peerExcluded.push_back(tp);
    }

    g_remotePeers.Tick(
        base, ped, pos, localNameCopy, localPedModel, now, activePedTaskTypeId,
        pvpAllowed, localVehicle, localVehNetId, localWeapon, recentFire, localNativeSeat,
        allowPeerSpawns, peerExcluded);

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
    for (const auto& tp : g_morphedTempPeds) {
        if (tp.IsValid()) excludedAmbient.push_back(tp);
    }
    scarlett::abi::NativeHandle partnerEx = scarlett::abi::GetPartnerPed(base);
    if (partnerEx.IsValid()) excludedAmbient.push_back(partnerEx);
    const bool allowAmbientSpawns =
        !g_charStudio.IsActive() && !localAsyncBusy && !g_remotePeers.HasPendingAsyncWork();
    std::vector<std::string> outAmbUdp;
    g_ambientSync.SlowTick(
        base, ped, localVehicle, pos, velocity, localWeapon, selfIdCopy, now,
        activePedTaskTypeId, excludedAmbient, outAmbUdp, tickLogs, allowAmbientSpawns);
    if (!outAmbUdp.empty()) {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_outgoingRawUdp.insert(g_outgoingRawUdp.end(), outAmbUdp.begin(), outAmbUdp.end());
    }

    if (localVehicle.IsValid() && localSeat == 0 && localVehNetId != 0 && !selfIdCopy.empty()) {
        int32_t curEng = static_cast<int32_t>(scarlett::abi::GetVehicleEngineHealth(base, localVehicle));
        int32_t curBody = static_cast<int32_t>(scarlett::abi::GetVehicleBodyHealth(base, localVehicle));
        uint8_t curTyres = 0;
        for (int32_t w = 0; w < 6; ++w) {
            if (scarlett::abi::IsVehicleTyreBurst(base, localVehicle, w, false)) {
                curTyres |= static_cast<uint8_t>(1u << w);
            }
        }
        bool changedDmg = (localVehNetId != g_lastSentDmgNetId) ||
                          (curTyres != g_lastSentTyreMask) ||
                          (std::abs(curEng - g_lastSentEngHp) > 35) ||
                          (std::abs(curBody - g_lastSentBodyHp) > 35);
        if (changedDmg || scarlett::abi::ElapsedMs(now, g_lastVehDmgSentMs) >= 500ULL) {
            g_lastVehDmgSentMs = now;
            g_lastSentDmgNetId = localVehNetId;
            g_lastSentEngHp = curEng;
            g_lastSentBodyHp = curBody;
            g_lastSentTyreMask = curTyres;
            char dmgPkt[128];
            std::snprintf(dmgPkt, sizeof(dmgPkt), "VEHDMG:%s|0x%08x|%d|%d|%u|0|0",
                selfIdCopy.c_str(), localVehNetId, curEng, curBody, static_cast<unsigned int>(curTyres));
            std::lock_guard<std::mutex> lock(g_stateMutex);
            g_outgoingRawUdp.push_back(dmgPkt);
        }
    }

    std::vector<scarlett::peers::PeerHitOut> outgoingHits;
    g_remotePeers.DrainOutgoingHits(outgoingHits);
    if (!outgoingHits.empty() && !selfIdCopy.empty()) {
        int32_t totalHitDmg = 0;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            for (const auto& h : outgoingHits) {
                char hitPkt[192];
                std::snprintf(
                    hitPkt, sizeof(hitPkt), "HIT:%s|%s|0x%08x|%d",
                    selfIdCopy.c_str(), h.victimId.c_str(), h.weaponHash, h.damage);
                g_outgoingRawUdp.push_back(hitPkt);
                totalHitDmg += h.damage;
            }
        }
        g_nametagOverlay.ShowHitMarker(totalHitDmg, false);
    }

    bool promptSet = false;
    if (modeCopy != "deathmatch" && !g_nametagOverlay.IsInputCaptured()) {
        std::string downedId;
        std::string downedName;
        if (g_remotePeers.FindNearbyDownedPeer(pos, 4.0f, downedId, downedName)) {
            g_nametagOverlay.SetRevivePrompt(
                std::string(scarlett::i18n::Tr("[E] Revive ", "[E] Reanimar a ")) + downedName);
            promptSet = true;
            static bool s_prevE = false;
            static ULONGLONG s_lastReviveMs = 0;
            bool curE = (scarlett::input::RawGetAsyncKeyState('E') & 0x8000) != 0;
            if (curE && !s_prevE && scarlett::abi::ElapsedMs(now, s_lastReviveMs) >= 1500ULL) {
                s_lastReviveMs = now;
                std::string revName;
                if (g_remotePeers.RevivePeerImmediate(base, downedId, revName)) {
                    std::string revMsg = std::string(scarlett::i18n::Tr("Revived ", "Reanimaste a ")) + revName;
                    g_nametagOverlay.ShowToast(revMsg, 3000);
                    g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Info, revMsg);
                    if (!selfIdCopy.empty()) {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        g_outgoingRawUdp.push_back("REVIVE:" + selfIdCopy + "|" + downedId);
                    }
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
            bool curG = (scarlett::input::RawGetAsyncKeyState('G') & 0x8000) != 0;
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

    g_voiceEngine.SetInputCaptured(g_nametagOverlay.IsInputCaptured());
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
    float camYawRad = scarlett::abi::GetGameplayCamRot(base, 2).z;
    g_voiceEngine.UpdateSpatialState(pos, camYawRad, voiceSpeakers);
    g_remotePeers.SetSpeakingPeerIds(std::move(speakingIds));
    bool voiceHudEnabled = true;
    bool voiceHudMuted = false;
    int voiceTalkCh = -1;
    std::string voicePttLabel;
    g_voiceEngine.GetLocalHudState(now, voiceHudEnabled, voiceHudMuted, voiceTalkCh, voicePttLabel);
    g_nametagOverlay.SetVoiceHudState(voiceHudEnabled, voiceHudMuted, voiceTalkCh, voicePttLabel);

    std::vector<scarlett::ui::ScoreboardRow> sbRows;
    g_remotePeers.BuildScoreboardRows(localNameCopy, localWanted, pos, sbRows, voiceTalkCh >= 0);
    g_nametagOverlay.UpdateScoreboard(std::move(sbRows), serverTitleCopy);

    uint32_t localCash = scarlett::abi::GetPedMoney(base, ped);
    int32_t localHealth = scarlett::abi::GetEntityHealth(base, ped);
    static bool s_wasLocalDead = false;
    bool isDeadNow = (localHealth <= 0) || scarlett::abi::IsPedDeadOrDying(base, ped);
    if (isDeadNow && !s_wasLocalDead) {
        std::string killerName;
        ULONGLONG atkMs = 0;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            killerName = g_lastAttackerName;
            atkMs = g_lastAttackerMs;
        }
        if (!killerName.empty() && now >= atkMs && (now - atkMs) <= 15000) {
            std::string victimLabel = localNameCopy.empty() ? scarlett::i18n::Tr("Player", "Jugador") : localNameCopy;
            std::string killPayload = killerName + "|" + victimLabel;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                g_outgoingRawUdp.push_back("EVENT:kill|" + killPayload);
            }
            g_nametagOverlay.PushEvent(
                scarlett::ui::EventKind::Kill,
                killerName + scarlett::i18n::Tr(" eliminated ", " elimin\xC3\xB3 a ") + victimLabel,
                8000);
        }
    }
    s_wasLocalDead = isDeadNow;

    std::lock_guard<std::mutex> lock(g_stateMutex);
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
        velocity.x,
        velocity.y,
        velocity.z,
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
        localVehFwdSpeed,
        localVehFlags,
        localAimX,
        localAimY,
        localAimZ,
        localHasAimTarget};
}

void SendRawUdpBytes(SOCKET sock, const std::string& relayAddress, const uint8_t* bytes, size_t len) {
    if (sock == INVALID_SOCKET || relayAddress.empty() || !bytes || len == 0) return;

    static std::mutex s_udpAddrMu;
    static std::string s_cachedRelay;
    static sockaddr_in s_cachedAddr{};
    static bool s_hasCachedAddr = false;

    sockaddr_in target{};
    bool ready = false;
    {
        std::lock_guard<std::mutex> lock(s_udpAddrMu);
        if (!s_hasCachedAddr || s_cachedRelay != relayAddress) {
            size_t colon = relayAddress.rfind(':');
            if (colon == std::string::npos) return;
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            addrinfo* res = nullptr;
            if (getaddrinfo(relayAddress.substr(0, colon).c_str(), relayAddress.substr(colon + 1).c_str(), &hints, &res) == 0 &&
                res != nullptr && res->ai_addrlen >= sizeof(sockaddr_in)) {
                std::memcpy(&s_cachedAddr, res->ai_addr, sizeof(sockaddr_in));
                s_cachedRelay = relayAddress;
                s_hasCachedAddr = true;
            }
            if (res) freeaddrinfo(res);
        }
        if (s_hasCachedAddr) {
            target = s_cachedAddr;
            ready = true;
        }
    }
    if (!ready) return;
    sendto(sock, reinterpret_cast<const char*>(bytes), static_cast<int>(len), 0, reinterpret_cast<const sockaddr*>(&target), sizeof(target));
}

void SendUdpPacket(SOCKET sock, const std::string& relayAddress, const std::string& pkt) {
    if (pkt.empty()) return;
    if (g_snet2.IsConnected()) {
        auto enc = g_snet2.SealLegacyTextTunnel(pkt);
        if (!enc.empty()) {
            SendRawUdpBytes(sock, relayAddress, enc.data(), enc.size());
            return;
        }
    }
    SendRawUdpBytes(sock, relayAddress, reinterpret_cast<const uint8_t*>(pkt.data()), pkt.size());
}

void ApplyWorldJson(const std::string& json) {
    std::string weather = ExtractJsonString(json, "weather");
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
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_gameMode = mode;
    g_lastServerEnv = PendingWorldEnv{true, weather, hour, minute, scale, mode, ff};
    if (!g_studioActiveAtomic.load()) {
        g_pendingEnv = g_lastServerEnv;
    }
}

bool ParseSyncPayload(const std::string& payload, scarlett::peers::PeerSyncSample& out) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= payload.size()) {
        size_t sep = payload.find('|', start);
        if (sep == std::string::npos) {
            parts.push_back(payload.substr(start));
            break;
        }
        parts.push_back(payload.substr(start, sep - start));
        start = sep + 1;
    }
    if (parts.size() < 4 || parts[0].empty()) return false;

    auto toFloat = [](const std::string& s) {
        return s.empty() ? 0.0f : static_cast<float>(std::strtod(s.c_str(), nullptr));
    };
    auto toU64 = [](const std::string& s) {
        return s.empty() ? 0ULL : std::strtoull(s.c_str(), nullptr, 0);
    };

    out = scarlett::peers::PeerSyncSample{};
    out.id = parts[0];
    out.x = toFloat(parts[1]);
    out.y = toFloat(parts[2]);
    out.z = toFloat(parts[3]);
    out.headingRad = (parts.size() >= 5) ? toFloat(parts[4]) : 0.0f;
    out.vehModel = (parts.size() >= 6) ? toU64(parts[5]) : 0ULL;
    out.pedModel = (parts.size() >= 7) ? toU64(parts[6]) : 0ULL;
    out.displayName = (parts.size() >= 8) ? parts[7] : "";
    out.wantedLevel = (parts.size() >= 9 && !parts[8].empty())
        ? static_cast<int32_t>(std::strtol(parts[8].c_str(), nullptr, 10))
        : 0;

    // Phase 5 wire extension (append-only, backwards compatible with old clients).
    if (parts.size() >= 13) {
        out.velX = toFloat(parts[10]);
        out.velY = toFloat(parts[11]);
        out.velZ = toFloat(parts[12]);
        out.hasWireVelocity = true;
    }
    if (parts.size() >= 17) {
        out.quatW = toFloat(parts[13]);
        out.quatX = toFloat(parts[14]);
        out.quatY = toFloat(parts[15]);
        out.quatZ = toFloat(parts[16]);
    }
    if (parts.size() >= 18) {
        out.seat = parts[17].empty() ? scarlett::abi::kNoSeat
                                     : static_cast<int32_t>(std::strtol(parts[17].c_str(), nullptr, 10));
        out.hasVehicleFields = true;
    }
    if (parts.size() >= 19) {
        out.vehNetId = static_cast<uint32_t>(std::strtoul(parts[18].c_str(), nullptr, 0));
    }
    if (parts.size() >= 20) {
        out.weaponHash = static_cast<uint32_t>(std::strtoul(parts[19].c_str(), nullptr, 0));
    }
    if (parts.size() >= 21) {
        out.health = static_cast<int32_t>(std::strtol(parts[20].c_str(), nullptr, 10));
    }
    if (parts.size() >= 24) {
        out.rotPitch = toFloat(parts[21]);
        out.rotRoll = toFloat(parts[22]);
        out.rotYaw = toFloat(parts[23]);
        out.hasRot3 = true;
    }
    if (parts.size() >= 25) {
        uint32_t flags = static_cast<uint32_t>(std::strtoul(parts[24].c_str(), nullptr, 0));
        out.isShooting = (flags & 1u) != 0;
        out.isAiming = (flags & 2u) != 0;
        out.isSprinting = (flags & 4u) != 0;
    }
    if (parts.size() >= 26) {
        out.armour = static_cast<int32_t>(std::strtol(parts[25].c_str(), nullptr, 10));
    }
    if (parts.size() >= 29) {
        out.vehSteer = toFloat(parts[26]);
        out.vehFwdSpeed = toFloat(parts[27]);
        out.vehFlags = static_cast<uint32_t>(std::strtoul(parts[28].c_str(), nullptr, 0));
        out.hasVehDynamics = true;
    }
    if (parts.size() >= 32 && (out.isAiming || out.isShooting)) {
        out.aimX = toFloat(parts[29]);
        out.aimY = toFloat(parts[30]);
        out.aimZ = toFloat(parts[31]);
        out.hasAimTarget = (std::fabs(out.aimX) + std::fabs(out.aimY) + std::fabs(out.aimZ)) > 0.5f;
    }
    out.nowMs = GetTickCount64();
    return true;
}

// ScarlettSync Phase 1+5: single source of truth for the SYNC v5 wire format (append-only).
std::string BuildSyncPacket(
    const std::string& playerId,
    const std::string& safeName,
    const LocalSnapshot& snap,
    uint64_t syncPedModel) {
    float halfHeading = snap.heading * 0.5f;
    float quatW = std::cos(halfHeading);
    float quatY = std::sin(halfHeading);
    unsigned long long tickMs = static_cast<unsigned long long>(GetTickCount64());
    uint32_t combatFlags = (snap.isShooting ? 1u : 0u) |
                           (snap.isAiming ? 2u : 0u) |
                           (snap.isSprinting ? 4u : 0u);
    float outAimX = snap.hasAimTarget ? snap.aimX : 0.0f;
    float outAimY = snap.hasAimTarget ? snap.aimY : 0.0f;
    float outAimZ = snap.hasAimTarget ? snap.aimZ : 0.0f;
    char syncBuf[768];
    std::snprintf(
        syncBuf,
        sizeof(syncBuf),
        "SYNC:%s|%.2f|%.2f|%.2f|%.2f|0x%llx|0x%llx|%s|%d|%llu|%.3f|%.3f|%.3f|%.5f|0.00000|%.5f|0.00000|%d|0x%08x|0x%08x|%d|%.2f|%.2f|%.2f|%u|%d|%.3f|%.2f|%u|%.1f|%.1f|%.1f",
        playerId.c_str(),
        snap.x,
        snap.y,
        snap.z,
        snap.heading,
        static_cast<unsigned long long>(snap.vehicleModel),
        static_cast<unsigned long long>(syncPedModel),
        safeName.c_str(),
        snap.wantedLevel,
        tickMs,
        snap.velX,
        snap.velY,
        snap.velZ,
        quatW,
        quatY,
        snap.seat,
        snap.vehNetId,
        snap.weaponHash,
        snap.health,
        snap.rotPitch,
        snap.rotRoll,
        snap.rotYaw,
        combatFlags,
        snap.armour,
        snap.vehSteer,
        snap.vehFwdSpeed,
        snap.vehFlags,
        outAimX,
        outAimY,
        outAimZ);
    return std::string(syncBuf);
}

// Boot-time round-trip proof of the extended wire; its result lands in scarlett_net.log.
bool SelfCheckSyncWire(std::string& detail) {
    LocalSnapshot probe{};
    probe.valid = true;
    probe.x = 12.5f;
    probe.y = -7.25f;
    probe.z = 3.75f;
    probe.heading = 1.25f;
    probe.vehicleModel = 0x1234567890ULL;
    probe.pedModel = 0xABCDEFULL;
    probe.wantedLevel = 2;
    probe.velX = 4.5f;
    probe.velY = -1.5f;
    probe.velZ = 0.25f;
    probe.seat = 1;
    probe.vehNetId = 0x5EED0042u;
    probe.weaponHash = 0x1D073A89u;
    probe.health = 173;
    probe.rotPitch = 4.5f;
    probe.rotRoll = -2.25f;
    probe.rotYaw = 71.5f;
    probe.isShooting = true;
    probe.isAiming = true;
    probe.isSprinting = true;
    probe.armour = 64;
    probe.vehSteer = -0.45f;
    probe.vehFwdSpeed = 18.5f;
    probe.vehFlags = scarlett::peers::kVehFlagEngineOn |
                     scarlett::peers::kVehFlagBrake |
                     scarlett::peers::kVehFlagHeadlights;
    probe.aimX = 42.5f;
    probe.aimY = -18.5f;
    probe.aimZ = 5.5f;
    probe.hasAimTarget = true;

    std::string packet = BuildSyncPacket("self-check", "SelfCheck", probe, probe.pedModel);
    scarlett::peers::PeerSyncSample decoded{};
    bool ok = packet.rfind("SYNC:", 0) == 0 && ParseSyncPayload(packet.substr(5), decoded);
    ok = ok && decoded.id == "self-check" &&
         std::fabs(decoded.x - probe.x) < 0.01f &&
         std::fabs(decoded.headingRad - probe.heading) < 0.01f &&
         decoded.vehModel == probe.vehicleModel &&
         decoded.pedModel == probe.pedModel &&
         decoded.seat == 1 &&
         decoded.vehNetId == 0x5EED0042u &&
         decoded.weaponHash == 0x1D073A89u &&
         decoded.health == 173 &&
         std::fabs(decoded.rotPitch - probe.rotPitch) < 0.02f &&
         decoded.isShooting &&
         decoded.isAiming &&
         decoded.isSprinting &&
         decoded.armour == 64 &&
         std::fabs(decoded.vehSteer - probe.vehSteer) < 0.01f &&
         std::fabs(decoded.vehFwdSpeed - probe.vehFwdSpeed) < 0.05f &&
         decoded.vehFlags == probe.vehFlags &&
         decoded.hasRot3 &&
         decoded.hasWireVelocity &&
         decoded.hasVehicleFields &&
         decoded.hasVehDynamics &&
         decoded.hasAimTarget &&
         std::fabs(decoded.aimX - probe.aimX) < 0.15f &&
         std::fabs(decoded.aimY - probe.aimY) < 0.15f &&
         std::fabs(decoded.aimZ - probe.aimZ) < 0.15f;
    detail = ok ? "SYNC v5 wire self-check OK" : "SYNC v5 wire self-check FAILED";
    return ok;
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
    if (kind == "join") {
        if (payload.find(' ') == std::string::npos) {
            return payload + scarlett::i18n::Tr(" joined the server", " se uni\xC3\xB3 al servidor");
        }
        return payload;
    }
    if (kind == "leave") {
        if (payload.find(' ') == std::string::npos) {
            return payload + scarlett::i18n::Tr(" disconnected", " se desconect\xC3\xB3");
        }
        return payload;
    }
    return payload;
}

static scarlett::peers::PeerSyncSample MovementNodeToPeerSample(const scarlett::net::MovementNode& m) {
    scarlett::peers::PeerSyncSample s{};
    s.id = m.playerId;
    s.displayName = m.displayName;
    s.x = static_cast<float>(m.x);
    s.y = static_cast<float>(m.y);
    s.z = static_cast<float>(m.z);
    s.headingRad = static_cast<float>(m.headingRad);
    s.velX = static_cast<float>(m.velX);
    s.velY = static_cast<float>(m.velY);
    s.velZ = static_cast<float>(m.velZ);
    s.hasWireVelocity = true;
    s.quatW = m.quatW; s.quatX = m.quatX; s.quatY = m.quatY; s.quatZ = m.quatZ;
    s.vehModel = m.vehModel;
    s.pedModel = m.pedModel;
    s.wantedLevel = m.wantedLevel;
    s.seat = m.seat;
    s.vehNetId = m.vehNetId;
    s.hasVehicleFields = true;
    s.weaponHash = m.weaponHash;
    s.health = m.health;
    s.armour = m.armour;
    s.isShooting = (m.combatFlags & 1u) != 0;
    s.isAiming = (m.combatFlags & 2u) != 0;
    s.isSprinting = (m.combatFlags & 4u) != 0;
    s.hasRot3 = m.hasRot3;
    s.rotPitch = m.rotPitch;
    s.rotRoll = m.rotRoll;
    s.rotYaw = m.rotYaw;
    s.hasAimTarget = m.hasAimTarget;
    s.aimX = m.aimX;
    s.aimY = m.aimY;
    s.aimZ = m.aimZ;
    s.vehSteer = m.vehSteer;
    s.vehFwdSpeed = m.vehFwdSpeed;
    s.vehFlags = m.vehFlags;
    s.hasVehDynamics = (m.seat == 0);
    s.nowMs = GetTickCount64();
    return s;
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
                if (victim == selfId && dmg > 0 && dmg <= 200) {
                    std::string attackerDisplay = g_remotePeers.GetPeerDisplayName(attacker);
                    if (attackerDisplay.empty()) attackerDisplay = attacker;
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    g_pendingCombatActions.push_back(PendingCombatAction{false, dmg, wpnHash, attacker, attackerDisplay});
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
                }
            }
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
                g_remotePeers.OnVehicleDamagePacket(parts[0], netId, engHp, bodyHp, tMask, dMask, wMask);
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
    char buf[2048];
    for (int i = 0; i < 128; ++i) {
        sockaddr_in from{};
        int fromLen = sizeof(from);
        int r = recvfrom(sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (r <= 0) break;
        if (r >= 4 && uint8_t(buf[0]) == scarlett::net::kS2Magic0 && uint8_t(buf[1]) == scarlett::net::kS2Magic1) {
            scarlett::net::Snet2InboundResults res{};
            std::vector<std::vector<uint8_t>> replies;
            g_snet2.OnReceiveDatagram(reinterpret_cast<const uint8_t*>(buf), size_t(r), GetTickCount64(), res, replies);
            for (const auto& rep : replies) SendRawUdpBytes(sock, relayAddress, rep.data(), rep.size());
            if (!res.warningLog.empty()) LogLine(modDir, res.warningLog);
            if (res.tofuMismatch) {
                g_nametagOverlay.ShowToast(
                    scarlett::i18n::Tr("WARNING: Server security key changed!", "AVISO: La clave del servidor cambi\xC3\xB3!"), 6000);
            }
            if (res.handshakeCompletedNow) {
                s_lastMvSeq.clear();
                LogLine(modDir, "SNET2 encrypted AEAD session established (Ed25519+X25519+ChaCha20-Poly1305)");
            }
            for (const auto& mv : res.movements) {
                if (mv.playerId.empty() || mv.playerId == selfId) continue;
                uint32_t& prevSeq = s_lastMvSeq[mv.playerId];
                if (mv.sequence != 0 && prevSeq != 0 && mv.sequence <= prevSeq && (prevSeq - mv.sequence) < 100u) continue;
                prevSeq = mv.sequence;
                g_remotePeers.OnSyncPacket(MovementNodeToPeerSample(mv));
            }
            for (const auto& vd : res.vehDamages) {
                g_remotePeers.OnVehicleDamagePacket("snet2", vd.vehNetId, vd.engHp, vd.bodyHp, vd.tyreMask, vd.doorMask, vd.winMask);
            }
            for (const auto& ap : res.appearances) {
                if (ap.pid.empty() || ap.pid == selfId || ap.items.empty()) continue;
                std::string csv;
                for (size_t k = 0; k < ap.items.size(); ++k) {
                    if (k > 0) csv.push_back(',');
                    char hx[20];
                    std::snprintf(hx, sizeof(hx), "0x%x", ap.items[k]);
                    csv += hx;
                }
                g_remotePeers.OnOutfitPacket(ap.pid, csv);
            }
            for (const auto& ba : res.bucketAssigns) {
                LogLine(modDir, "SNET2 assigned routing bucket " + std::to_string(ba.bucketId));
                if (!ba.weather.empty() || ba.hour >= 0) {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    if (!ba.weather.empty()) g_lastServerEnv.weather = ba.weather;
                    if (ba.hour >= 0) g_lastServerEnv.hour = ba.hour;
                    if (ba.minute >= 0) g_lastServerEnv.minute = ba.minute;
                    g_lastServerEnv.dirty = true;
                    if (!g_studioActiveAtomic.load()) g_pendingEnv = g_lastServerEnv;
                }
            }
            for (const auto& txt : res.textDatagrams) {
                ProcessTextDatagram(txt, selfId, modeCopy, modDir);
            }
            continue;
        }
        buf[r] = '\0';
        std::string pkt(buf, r);
        ProcessTextDatagram(pkt, selfId, modeCopy, modDir);
    }
}

std::string BuildCmdSignature(const PendingAdminCmd& c) {
    char buf[256];
    std::snprintf(
        buf, sizeof(buf), "%d|%s|%s|%d|%d",
        static_cast<int>(c.kind), c.textVal.c_str(), c.subVal.c_str(), c.intVal, c.flagVal ? 1 : 0);
    return std::string(buf);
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
                } else if (type == "wanted") {
                    std::string lvlStr = ExtractJsonString(cmdJson, "level");
                    int32_t lvl = !lvlStr.empty()
                        ? static_cast<int32_t>(std::strtol(lvlStr.c_str(), nullptr, 10))
                        : ExtractJsonInt(cmdJson, "level", 0);
                    if (lvl < 0) lvl = 0;
                    if (lvl > 5) lvl = 5;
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

DWORD WINAPI UdpSyncThread(LPVOID) {
    WSADATA wsa{};
    bool wsaReady = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    SOCKET udpSock = wsaReady ? socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP) : INVALID_SOCKET;
    if (udpSock != INVALID_SOCKET) {
        u_long nonBlocking = 1;
        ioctlsocket(udpSock, FIONBIO, &nonBlocking);
    }

    ULONGLONG lastHelloMs = 0;
    ULONGLONG lastSyncSendMs = 0;
    while (g_running.load()) {
        if (!g_sessionActive.load() || !g_hasUdpCfg.load()) {
            Sleep(50);
            continue;
        }

        SessionConfig cfg{};
        {
            std::lock_guard<std::mutex> lk(g_udpCfgMutex);
            cfg = g_udpCfg;
        }
        if (cfg.relayAddress.empty()) {
            Sleep(50);
            continue;
        }

        std::wstring modDir = ResolveModsDirectory();
        g_snet2.Configure(modDir, cfg.relayAddress, cfg.playerId, cfg.sessionToken);
        DrainUdpInbox(udpSock, modDir, cfg.relayAddress);

        ULONGLONG now = GetTickCount64();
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
        }
        if (g_snet2.IsLegacyFallback() && (now - lastHelloMs >= 5000)) {
            lastHelloMs = now;
            SendRawUdpBytes(udpSock, cfg.relayAddress,
                reinterpret_cast<const uint8_t*>(("HELLO:" + cfg.sessionToken).data()),
                6 + cfg.sessionToken.size());
        }

        std::vector<scarlett::peers::PeerEvent> peerEvents;
        g_remotePeers.DrainEvents(peerEvents);
        for (const auto& ev : peerEvents) {
            std::string formatted = FormatLocalizedEvent(ev.kind, ev.text);
            g_nametagOverlay.PushEvent(ParseFeedEventKind(ev.kind), formatted, 8000);
            if (ev.broadcastUdp) {
                SendUdpPacket(udpSock, cfg.relayAddress, "EVENT:" + ev.kind + "|" + ev.text);
            }
        }

        std::vector<std::string> outRaw;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            if (!g_outgoingRawUdp.empty()) {
                outRaw.swap(g_outgoingRawUdp);
            }
        }
        for (const std::string& rawPkt : outRaw) {
            SendUdpPacket(udpSock, cfg.relayAddress, rawPkt);
        }

        std::vector<std::string> outVoice;
        g_voiceEngine.DrainOutgoingPackets(outVoice);
        for (const std::string& vp : outVoice) {
            SendUdpPacket(udpSock, cfg.relayAddress, vp);
        }

        std::vector<std::string> outChats;
        g_nametagOverlay.DrainOutgoingChats(outChats);
        if (!outChats.empty()) {
            std::string sender = cfg.playerName.empty() ? "Player" : cfg.playerName;
            for (char& ch : sender) {
                if (ch == '|' || ch == '\r' || ch == '\n') ch = '_';
            }
            for (std::string msg : outChats) {
                for (char& ch : msg) {
                    if (ch == '|' || ch == '\r' || ch == '\n') ch = ' ';
                }
                g_nametagOverlay.PushEvent(scarlett::ui::EventKind::Chat, sender + ": " + msg, 9000);
                LogLine(modDir, "[chat] " + sender + ": " + msg);
                SendUdpPacket(udpSock, cfg.relayAddress, "CHAT:" + sender + "|" + msg);
            }
        }

        if (now - lastSyncSendMs >= 30) {
            lastSyncSendMs = now;
            LocalSnapshot snap{};
            std::string chosenModelStr;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                snap = g_localState;
                chosenModelStr = g_overrideCharacterModel;
            }
            if (snap.valid && !g_studioActiveAtomic.load()) {
                std::string safeName = cfg.playerName;
                for (char& ch : safeName) {
                    if (ch == '|' || ch == '\r' || ch == '\n') ch = '_';
                }
                if (safeName.size() > 32) safeName.resize(32);
                if (chosenModelStr.empty()) {
                    chosenModelStr = cfg.characterModel;
                }
                uint64_t syncPedModel = snap.pedModel;
                std::string chosenLow = ToLowerCopy(TrimCopy(chosenModelStr));
                if (!chosenLow.empty() && chosenLow != "auto") {
                    uint64_t parsed = ResolveModelHash64(chosenModelStr);
                    if (parsed != 0) {
                        syncPedModel = parsed;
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
                    mv.wantedLevel = static_cast<uint8_t>((std::max)(0, (std::min)(5, snap.wantedLevel)));
                    mv.hasRot3 = true;
                    mv.rotPitch = snap.rotPitch;
                    mv.rotRoll = snap.rotRoll;
                    mv.rotYaw = snap.rotYaw;
                    mv.hasAimTarget = snap.hasAimTarget;
                    mv.aimX = snap.aimX;
                    mv.aimY = snap.aimY;
                    mv.aimZ = snap.aimZ;
                    auto encMv = g_snet2.SealMovementPacket(mv);
                    SendRawUdpBytes(udpSock, cfg.relayAddress, encMv.data(), encMv.size());
                } else {
                    SendUdpPacket(udpSock, cfg.relayAddress, BuildSyncPacket(cfg.playerId, safeName, snap, syncPedModel));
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
        Sleep(8);
    }

    if (udpSock != INVALID_SOCKET) closesocket(udpSock);
    if (wsaReady) WSACleanup();
    return 0;
}

DWORD WINAPI WorkerThread(LPVOID) {
    std::wstring modDir = ResolveModsDirectory();
    scarlett::input::Install();
    g_voiceEngine.Start();
    LogLine(modDir, "ScarlettNet.asi v2.24.0 loaded (SNET2 Encrypted UDP + Character Studio + Full PedCatalog + AOB 7/7 + ScarlettVoice + ScarlettSync)");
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
    bool fetchedProfileForToken = false;
    while (g_running.load()) {
        if (!g_tickHook.IsInstalled()) {
            uintptr_t base = scarlett::hook::LocateGameBase();
            if (base != 0) {
                g_gameBase.store(base);
                scarlett::aob::ResolvedCoreRvas aobRvas{};
                std::string aobSummary;
                scarlett::aob::ResolveCoreSymbols(base, aobRvas, aobSummary);
                LogLine(modDir, aobSummary);
                if (g_tickHook.Install(base, OnGameTick)) {
                    g_nametagOverlay.Start();
                    LogLine(modDir, "Game Build 1.0.2.1 detected -> RAGE script_tick thunk (0x03DE2540) hooked cleanly");
                }
            }
        }

        modDir = ResolveModsDirectory();
        {
            DWORD exc = 0;
            uintptr_t excRva = 0;
            if (g_tickHook.ConsumeException(exc, excRva)) {
                char excBuf[128];
                std::snprintf(excBuf, sizeof(excBuf),
                    "TickHook SEH caught exception: 0x%08lX at rva=0x%llX (bridge disarmed)",
                    exc, static_cast<unsigned long long>(excRva));
                LogLine(modDir, excBuf);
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
            for (const std::string& line : drained) {
                LogLine(modDir, line);
            }
        };
        drainAllLogs();

        SessionConfig cfg{};
        if (LoadSessionConfig(modDir, cfg)) {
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
            scarlett::input::SetAntiPauseActive(g_gameplayReady.load() && !cfg.allowPause);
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
                    if (status == 401 && body.find("\"kicked\":true") != std::string::npos) {
                        LogLine(modDir, "Kicked from server: " + ExtractJsonString(body, "reason"));
                        AppendFileLine(modDir + L"\\scarlett_events.jsonl", body);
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
            g_studioActiveAtomic.store(false);
            g_nametagOverlay.CloseCharacterStudioOverlay();
            g_voiceEngine.Configure(false, true, "V", "B", 100, 35.0, "");
            g_voiceEngine.SetServerMuted(false);
            if (g_sessionActive.exchange(false)) {
                g_cleanupPeersRequested.store(true);
            }
            scarlett::input::SetAntiPauseActive(false);
            activeSessionToken.clear();
            fetchedProfileForToken = false;
            g_profileRestoredToGame.store(false);
            Sleep(500);
            continue;
        }

        Sleep(50);
    }

    if (g_udpWorker != nullptr) {
        WaitForSingleObject(g_udpWorker, 1500);
        CloseHandle(g_udpWorker);
        g_udpWorker = nullptr;
    }
    scarlett::input::Uninstall();
    g_voiceEngine.Stop();
    g_nametagOverlay.Stop();
    g_tickHook.Uninstall();
    LogLine(modDir, "ScarlettNet.asi v2.22.1 unloaded cleanly.");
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
        scarlett::input::Uninstall();
        g_voiceEngine.Stop();
        g_nametagOverlay.Stop();
        g_tickHook.Uninstall();
    }
    return TRUE;
}
