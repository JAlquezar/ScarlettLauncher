// SPDX-License-Identifier: Apache-2.0
// Original clean-room native runtime bridge for Scarlett Launcher.
// Zero dependencies on third-party mod SDKs (no VISE Luau / Menyoo code).

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

struct SessionConfig {
    std::string serverUrl;
    std::string serverName;
    std::string sessionToken;
    std::string playerId;
    std::string playerName;
    std::string relayAddress;
    std::string transportMode;
};

HMODULE g_module = nullptr;
HANDLE g_worker = nullptr;
std::atomic<bool> g_running{false};
std::mutex g_statusMutex;
std::string g_lastStatus = "ScarlettNet idle";

std::wstring GetModuleDirectory() {
    wchar_t path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(g_module, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return L".";
    }
    std::wstring ws(path, len);
    size_t pos = ws.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : ws.substr(0, pos);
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
            if (next == 'n') out.push_back('\n');
            else out.push_back(next);
            continue;
        }
        if (c == '"') break;
        out.push_back(c);
    }
    return out;
}

bool LoadSessionConfig(const std::wstring& dir, SessionConfig& outCfg) {
    std::wstring path = dir + L"\\scarlett_session.json";
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, path.c_str(), L"rb") != 0 || fp == nullptr) {
        return false;
    }
    std::string raw;
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        raw.append(buf, n);
    }
    fclose(fp);

    outCfg.serverUrl = ExtractJsonString(raw, "serverUrl");
    outCfg.serverName = ExtractJsonString(raw, "serverName");
    outCfg.sessionToken = ExtractJsonString(raw, "sessionToken");
    outCfg.playerId = ExtractJsonString(raw, "playerId");
    outCfg.playerName = ExtractJsonString(raw, "playerName");
    outCfg.relayAddress = ExtractJsonString(raw, "relayAddress");
    outCfg.transportMode = ExtractJsonString(raw, "transportMode");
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

    if (!WinHttpCrackUrl(wUrl.c_str(), 0, 0, &uc)) {
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"ScarlettNet/0.11", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 3000, 3000, 3000, 4000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, nullptr, nullptr, flags);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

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

void SendUdpKeepalive(SOCKET sock, const std::string& relayAddress, const std::string& token) {
    if (sock == INVALID_SOCKET || relayAddress.empty() || token.empty()) return;
    size_t colon = relayAddress.rfind(':');
    if (colon == std::string::npos) return;

    std::string host = relayAddress.substr(0, colon);
    std::string portStr = relayAddress.substr(colon + 1);
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || res == nullptr) {
        return;
    }

    std::string pkt = "HELLO:" + token;
    sendto(sock, pkt.data(), static_cast<int>(pkt.size()), 0, res->ai_addr, static_cast<int>(res->ai_addrlen));
    freeaddrinfo(res);
}

DWORD WINAPI WorkerThread(LPVOID) {
    std::wstring modDir = GetModuleDirectory();
    LogLine(modDir, "ScarlettNet.asi loaded (clean-room C++17 bridge v0.11.0)");

    WSADATA wsa{};
    bool wsaReady = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    SOCKET udpSock = wsaReady ? socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP) : INVALID_SOCKET;

    int tick = 0;
    while (g_running.load()) {
        SessionConfig cfg{};
        if (LoadSessionConfig(modDir, cfg)) {
            if (tick == 0) {
                LogLine(modDir, "Session active -> " + cfg.serverName + " (" + cfg.serverUrl + ")");
            }

            std::string pollUrl = cfg.serverUrl;
            if (!pollUrl.empty() && pollUrl.back() == '/') pollUrl.pop_back();
            pollUrl += "/api/commands/poll?token=" + UrlEncodeSimple(cfg.sessionToken);

            DWORD status = 0;
            std::string body;
            if (HttpGetUrl(pollUrl, status, body)) {
                if (status == 401 && body.find("\"kicked\":true") != std::string::npos) {
                    LogLine(modDir, "Kicked from server: " + ExtractJsonString(body, "reason"));
                    AppendFileLine(modDir + L"\\scarlett_events.jsonl", body);
                } else if (status == 200 && body.find("\"id\"") != std::string::npos) {
                    LogLine(modDir, "Commands received: " + body);
                    AppendFileLine(modDir + L"\\scarlett_events.jsonl", body);
                }
            }

            if (tick % 6 == 0 && !cfg.relayAddress.empty()) {
                SendUdpKeepalive(udpSock, cfg.relayAddress, cfg.sessionToken);
            }
            ++tick;
        }

        for (int i = 0; i < 25 && g_running.load(); ++i) {
            Sleep(100);
        }
    }

    if (udpSock != INVALID_SOCKET) closesocket(udpSock);
    if (wsaReady) WSACleanup();
    LogLine(modDir, "ScarlettNet.asi unloaded cleanly.");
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
    }
    return TRUE;
}
