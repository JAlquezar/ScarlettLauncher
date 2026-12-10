// SPDX-License-Identifier: Apache-2.0
// Original clean-room native runtime & RAGE 9 gameplay bridge for Scarlett Launcher.
// Zero dependencies on third-party mod SDKs (no VISE Luau / Menyoo code).

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>

#include "GameAbi.h"
#include "NametagOverlay.h"
#include "RemotePeers.h"
#include "TickHook.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace {

struct SessionConfig {
    std::string serverUrl;
    std::string serverName;
    std::string sessionToken;
    std::string playerId;
    std::string playerName;
    std::string relayAddress;
    std::string transportMode;
    bool allowPause = false;
};

struct LocalSnapshot {
    bool valid = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float heading = 0.0f;
    uint64_t vehicleModel = 0;
    uint64_t pedModel = 0;
};

struct PendingWorldEnv {
    bool dirty = false;
    std::string weather = "clear";
    int hour = 12;
    int minute = 0;
    int timeScale = 1;
};

struct PendingTeleport {
    bool dirty = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

HMODULE g_module = nullptr;
HANDLE g_worker = nullptr;
std::atomic<bool> g_running{false};
std::atomic<bool> g_allowPause{false};
std::atomic<bool> g_sessionActive{false};
std::atomic<bool> g_cleanupPeersRequested{false};
std::atomic<bool> g_sawFirstTick{false};
std::atomic<bool> g_loggedFirstTick{false};
std::atomic<bool> g_gameplayReady{false};
std::atomic<bool> g_loggedGameplayReady{false};
std::atomic<bool> g_loggedFirstSync{false};
std::atomic<uintptr_t> g_gameBase{0};
std::atomic<uintptr_t> g_pedTaskProgram{0};
std::atomic<uintptr_t> g_lastScannedProgram{0};
std::atomic<int32_t> g_pedTaskTypeId{-1};
std::atomic<bool> g_hasPedTaskLog{false};
std::atomic<bool> g_loggedPedTaskDiag{false};
std::atomic<ULONGLONG> g_lastTickSampleMs{0};
std::atomic<ULONGLONG> g_gameplayStableSinceMs{0};
std::atomic<ULONGLONG> g_lastMatchingProgMs{0};

scarlett::hook::ScriptTickHook g_tickHook;
scarlett::peers::RemotePeerManager g_remotePeers;
scarlett::ui::NametagOverlay g_nametagOverlay;

std::mutex g_statusMutex;
std::string g_lastStatus = "ScarlettNet idle";

std::mutex g_stateMutex;
std::string g_localPlayerId;
std::string g_pedTaskLogMsg;
scarlett::abi::PedTaskTypeInfo g_lastScanDiag{};
LocalSnapshot g_localState{};
PendingWorldEnv g_pendingEnv{};
PendingTeleport g_pendingTp{};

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
    AppendFileLine(dir + L"\\scarlett_net.log", std::string(buf) + msg);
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
    outCfg.allowPause = ExtractJsonBool(raw, "allowPause", false);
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

bool HttpGetUrl(const std::string& fullUrl, DWORD& outStatus, std::string& outBody) {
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

    HINTERNET hSession = WinHttpOpen(L"ScarlettNet/0.12", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 2500, 2500, 2500, 3500);
    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, nullptr, nullptr, flags);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    bool ok = false;
    if (WinHttpSendRequest(hReq, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(hReq, nullptr)) {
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

        const bool needInitial = (g_pedTaskTypeId.load() < 0);
        const bool progSwitchedLongAgo =
            (!needInitial && curProgAddr != cachedProg && (now - g_lastMatchingProgMs.load()) >= 1500);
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

    ULONGLONG prev = g_lastTickSampleMs.load();
    if (now - prev < 50) return;  // 20 Hz gameplay bridge cadence
    g_lastTickSampleMs.store(now);

    if (scarlett::abi::IsLoadingScreenActive(base) || !scarlett::abi::IsInGameplay(base)) {
        g_gameplayStableSinceMs.store(0);
        g_gameplayReady.store(false);
        g_nametagOverlay.Update({});
        return;
    }

    ULONGLONG stableSince = g_gameplayStableSinceMs.load();
    if (stableSince == 0) {
        g_gameplayStableSinceMs.store(now);
        return;
    }
    if (now - stableSince < 2000) return;

    if (!scarlett::abi::IsScreenFadedIn(base)) {
        g_gameplayReady.store(false);
        g_nametagOverlay.Update({});
        return;
    }

    g_gameplayReady.store(true);

    if (g_cleanupPeersRequested.exchange(false)) {
        g_remotePeers.CleanupAll(base);
        g_nametagOverlay.Update({});
    }

    if (!g_allowPause.load() && scarlett::abi::IsGamePaused(base)) {
        scarlett::abi::ClearPauseFlags(base);
    }

    scarlett::abi::NativeHandle ped = scarlett::abi::GetLocalPlayerPed(base);
    if (!ped.IsValid()) return;

    PendingTeleport tp{};
    PendingWorldEnv env{};
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (g_pendingTp.dirty) { tp = g_pendingTp; g_pendingTp.dirty = false; }
        if (g_pendingEnv.dirty) { env = g_pendingEnv; g_pendingEnv.dirty = false; }
    }

    if (tp.dirty) {
        scarlett::abi::NativeHandle target = scarlett::abi::IsPedInAnyVehicle(base, ped)
            ? scarlett::abi::GetVehiclePedIsIn(base, ped)
            : ped;
        if (!target.IsValid()) target = ped;
        scarlett::abi::SetEntityCoordsNoOffset(base, target, tp.x, tp.y, tp.z);
    }

    if (env.dirty) {
        scarlett::abi::SetClockTime(base, env.hour, env.minute, 0);
        if (env.timeScale == 0) {
            scarlett::abi::PauseClock(base, true);
        }
        scarlett::abi::SetWeatherType(base, env.weather.c_str());
    }

    scarlett::abi::Vec3 pos = scarlett::abi::GetEntityCoords(base, ped, true);
    float heading = scarlett::abi::GetEntityHeading(base, ped);
    uint64_t localPedModel = scarlett::abi::GetEntityModel(base, ped);
    uint64_t vehModel = 0;
    if (scarlett::abi::IsPedInAnyVehicle(base, ped)) {
        scarlett::abi::NativeHandle veh = scarlett::abi::GetVehiclePedIsIn(base, ped);
        if (veh.IsValid()) vehModel = scarlett::abi::GetEntityModel(base, veh);
    }

    const int32_t activePedTaskTypeId = (curProgAddr != 0 && curProgAddr == cachedPedTaskProg) ? cachedPedTaskId : -1;
    std::vector<scarlett::ui::NametagItem> nametags;
    g_remotePeers.Tick(base, ped, pos, localPedModel, now, activePedTaskTypeId, nametags);
    g_nametagOverlay.Update(std::move(nametags));

    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_localState = LocalSnapshot{true, pos.x, pos.y, pos.z, heading, vehModel, localPedModel};
}

void SendUdpPacket(SOCKET sock, const std::string& relayAddress, const std::string& pkt) {
    if (sock == INVALID_SOCKET || relayAddress.empty() || pkt.empty()) return;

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
    sendto(sock, pkt.data(), static_cast<int>(pkt.size()), 0, reinterpret_cast<const sockaddr*>(&target), sizeof(target));
}

void ApplyWorldJson(const std::string& json) {
    std::string weather = ExtractJsonString(json, "weather");
    int hour = ExtractJsonInt(json, "gameHour", ExtractJsonInt(json, "hour", -1));
    int minute = ExtractJsonInt(json, "gameMinute", ExtractJsonInt(json, "minute", 0));
    int scale = ExtractJsonInt(json, "timeScale", 1);
    if (weather.empty() || hour < 0) return;

    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingEnv = PendingWorldEnv{true, weather, hour, minute, scale};
}

bool ParseSyncPayload(
    const std::string& payload,
    std::string& peerId,
    float& x,
    float& y,
    float& z,
    float& hdg,
    uint64_t& veh,
    uint64_t& pedModel,
    std::string& displayName) {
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

    peerId = parts[0];
    x = static_cast<float>(std::strtod(parts[1].c_str(), nullptr));
    y = static_cast<float>(std::strtod(parts[2].c_str(), nullptr));
    z = static_cast<float>(std::strtod(parts[3].c_str(), nullptr));
    hdg = (parts.size() >= 5 && !parts[4].empty()) ? static_cast<float>(std::strtod(parts[4].c_str(), nullptr)) : 0.0f;
    veh = (parts.size() >= 6 && !parts[5].empty()) ? std::strtoull(parts[5].c_str(), nullptr, 0) : 0ULL;
    pedModel = (parts.size() >= 7 && !parts[6].empty()) ? std::strtoull(parts[6].c_str(), nullptr, 0) : 0ULL;
    displayName = (parts.size() >= 8) ? parts[7] : "";
    return true;
}

void DrainUdpInbox(SOCKET sock) {
    if (sock == INVALID_SOCKET) return;
    std::string selfId;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        selfId = g_localPlayerId;
    }

    char buf[2048];
    sockaddr_in from{};
    int fromLen = sizeof(from);
    for (int i = 0; i < 24; ++i) {
        int r = recvfrom(sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (r <= 0) break;
        buf[r] = '\0';
        std::string pkt(buf, r);
        if (pkt.rfind("WORLD:", 0) == 0) {
            ApplyWorldJson(pkt.substr(6));
        } else if (pkt.rfind("SYNC:", 0) == 0) {
            std::string peerId;
            std::string displayName;
            float x = 0.0f, y = 0.0f, z = 0.0f, hdg = 0.0f;
            uint64_t veh = 0;
            uint64_t pedModel = 0;
            if (ParseSyncPayload(pkt.substr(5), peerId, x, y, z, hdg, veh, pedModel, displayName) && peerId != selfId) {
                g_remotePeers.OnSyncPacket(peerId, x, y, z, hdg, veh, GetTickCount64(), pedModel, displayName);
            }
        }
    }
}

void MaybeQueueCommandTeleport(const std::string& body) {
    if (body.find("\"teleport\"") == std::string::npos) return;
    float x = static_cast<float>(std::strtod(ExtractJsonString(body, "x").c_str(), nullptr));
    float y = static_cast<float>(std::strtod(ExtractJsonString(body, "y").c_str(), nullptr));
    float z = static_cast<float>(std::strtod(ExtractJsonString(body, "z").c_str(), nullptr));
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingTp = PendingTeleport{true, x, y, z};
}

DWORD WINAPI WorkerThread(LPVOID) {
    std::wstring modDir = ResolveModsDirectory();
    LogLine(modDir, "ScarlettNet.asi v2.2.0 loaded (1-ped Task<Ped>, PvP, distinct models, 3D nametags)");

    WSADATA wsa{};
    bool wsaReady = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    SOCKET udpSock = wsaReady ? socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP) : INVALID_SOCKET;
    if (udpSock != INVALID_SOCKET) {
        u_long nonBlocking = 1;
        ioctlsocket(udpSock, FIONBIO, &nonBlocking);
    }

    int tick = 0;
    while (g_running.load()) {
        if (!g_tickHook.IsInstalled()) {
            uintptr_t base = scarlett::hook::LocateGameBase();
            if (base != 0) {
                g_gameBase.store(base);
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

        std::vector<std::string> peerLogs;
        g_remotePeers.DrainLogs(peerLogs);
        for (const std::string& line : peerLogs) {
            LogLine(modDir, line);
        }

        SessionConfig cfg{};
        if (LoadSessionConfig(modDir, cfg)) {
            g_sessionActive.store(true);
            g_allowPause.store(cfg.allowPause);
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                g_localPlayerId = cfg.playerId;
            }

            if (tick == 0) {
                LogLine(modDir, "Session active -> " + cfg.serverName + (cfg.allowPause ? " (pause=allowed)" : " (anti-pause=ON)"));
            }

            if (tick % 200 == 0 && !cfg.relayAddress.empty()) {
                SendUdpPacket(udpSock, cfg.relayAddress, "HELLO:" + cfg.sessionToken);
            }

            LocalSnapshot snap{};
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                snap = g_localState;
            }
            if (snap.valid && !cfg.relayAddress.empty()) {
                std::string safeName = cfg.playerName;
                for (char& ch : safeName) {
                    if (ch == '|' || ch == '\r' || ch == '\n') ch = '_';
                }
                if (safeName.size() > 32) safeName.resize(32);

                char syncBuf[320];
                std::snprintf(syncBuf, sizeof(syncBuf), "SYNC:%s|%.2f|%.2f|%.2f|%.2f|0x%llx|0x%llx|%s",
                    cfg.playerId.c_str(), snap.x, snap.y, snap.z, snap.heading,
                    static_cast<unsigned long long>(snap.vehicleModel),
                    static_cast<unsigned long long>(snap.pedModel),
                    safeName.c_str());
                SendUdpPacket(udpSock, cfg.relayAddress, syncBuf);
                if (!g_loggedFirstSync.exchange(true)) {
                    char firstBuf[160];
                    std::snprintf(firstBuf, sizeof(firstBuf),
                        "First local telemetry sent: X=%.2f, Y=%.2f, Z=%.2f, model=0x%llX",
                        snap.x, snap.y, snap.z,
                        static_cast<unsigned long long>(snap.pedModel));
                    LogLine(modDir, firstBuf);
                }
            }
            DrainUdpInbox(udpSock);

            std::string baseUrl = cfg.serverUrl;
            if (!baseUrl.empty() && baseUrl.back() == '/') baseUrl.pop_back();

            if (tick % 40 == 0) {  // HTTP poll every 2s (40 * 50ms)
                DWORD status = 0;
                std::string body;
                if (HttpGetUrl(baseUrl + "/api/commands/poll?token=" + UrlEncodeSimple(cfg.sessionToken), status, body)) {
                    if (status == 401 && body.find("\"kicked\":true") != std::string::npos) {
                        LogLine(modDir, "Kicked from server: " + ExtractJsonString(body, "reason"));
                        AppendFileLine(modDir + L"\\scarlett_events.jsonl", body);
                    } else if (status == 200 && body.find("\"id\"") != std::string::npos) {
                        LogLine(modDir, "Commands received: " + body);
                        AppendFileLine(modDir + L"\\scarlett_events.jsonl", body);
                        MaybeQueueCommandTeleport(body);
                    }
                }
            }

            if (tick % 200 == 0) {  // HTTP world state fallback every 10s
                DWORD wStatus = 0;
                std::string wBody;
                if (HttpGetUrl(baseUrl + "/api/world/state", wStatus, wBody) && wStatus == 200) {
                    ApplyWorldJson(wBody);
                }
            }
            ++tick;
        } else {
            if (g_sessionActive.exchange(false)) {
                g_cleanupPeersRequested.store(true);
            }
            Sleep(500);
            continue;
        }

        Sleep(50);
    }

    g_nametagOverlay.Stop();
    g_tickHook.Uninstall();
    if (udpSock != INVALID_SOCKET) closesocket(udpSock);
    if (wsaReady) WSACleanup();
    LogLine(modDir, "ScarlettNet.asi v2.2.0 unloaded cleanly.");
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
        g_nametagOverlay.Stop();
        g_tickHook.Uninstall();
    }
    return TRUE;
}
