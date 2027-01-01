// SPDX-License-Identifier: Apache-2.0
// Clean-room HTTP/UDP transport, JSON helpers, and SYNC v5 wire codec for ScarlettNet.
#pragma once

#include "GameAbi.h"
#include "RemotePeerTypes.h"
#include "Snet2Protocol.h"

#include <winhttp.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::transport {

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
    uint64_t sampleMs = 0;  // when the game produced it; 0 = never
    uint32_t stampMs = 0;   // the same with the fine clock, for the others
};

inline std::wstring Utf8ToWide(const std::string& input) {
    if (input.empty()) return L"";
    int needed = MultiByteToWideChar(CP_UTF8, 0, input.c_str(), -1, nullptr, 0);
    if (needed <= 1) return L"";
    std::wstring out(needed - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, input.c_str(), -1, out.data(), needed);
    return out;
}

inline std::string TrimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

inline std::string ToLowerCopy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

inline std::string ToUpperCopy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

inline std::string UrlEncodeSimple(const std::string& value) {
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

inline std::string EscapeJsonSimple(const std::string& s) {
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

inline std::string ExtractJsonString(const std::string& json, const char* key) {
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

inline bool ExtractJsonBool(const std::string& json, const char* key, bool fallback) {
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

inline int ExtractJsonInt(const std::string& json, const char* key, int fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    return static_cast<int>(std::strtol(json.c_str() + pos + 1, nullptr, 10));
}

inline int64_t ExtractJsonInt64(const std::string& json, const char* key, int64_t fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    return static_cast<int64_t>(std::strtoll(json.c_str() + pos + 1, nullptr, 10));
}

inline double ExtractJsonDouble(const std::string& json, const char* key, double fallback) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    return std::strtod(json.c_str() + pos + 1, nullptr);
}

inline std::vector<std::string> ExtractJsonStringArray(const std::string& json, const char* key) {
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

inline std::string ExtractJsonObjectBlock(const std::string& json, const char* key) {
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

/// The port of an address of the web, also when it is not written. 0 when it is not one.
inline int PortOfUrl(const std::string& url) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    return WinHttpCrackUrl(Utf8ToWide(url).c_str(), 0, 0, &uc) ? int(uc.nPort) : 0;
}

inline bool HttpRequestUrl(
    const wchar_t* method,
    const std::string& fullUrl,
    const std::string* jsonBody,
    DWORD& outStatus,
    std::string& outBody) {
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

    HINTERNET hSession = WinHttpOpen(L"ScarlettNet/2.25", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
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
    if (WinHttpSendRequest(hReq, headers, headersLen, bodyPtr, bodyLen, bodyLen, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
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

inline bool HttpGetUrl(const std::string& fullUrl, DWORD& outStatus, std::string& outBody) {
    return HttpRequestUrl(L"GET", fullUrl, nullptr, outStatus, outBody);
}

inline bool HttpPostJsonUrl(const std::string& fullUrl, const std::string& jsonBody, DWORD& outStatus, std::string& outBody) {
    return HttpRequestUrl(L"POST", fullUrl, &jsonBody, outStatus, outBody);
}

inline void SendRawUdpBytes(SOCKET sock, const std::string& relayAddress, const uint8_t* bytes, size_t len) {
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
    sendto(sock, reinterpret_cast<const char*>(bytes), static_cast<int>(len), 0,
           reinterpret_cast<const sockaddr*>(&target), sizeof(target));
}

inline void SendUdpPacket(
    SOCKET sock,
    const std::string& relayAddress,
    scarlett::net::Snet2ClientSession& snet2,
    const std::string& pkt) {
    if (pkt.empty()) return;
    // Nothing leaves in clear: without an encrypted session the message is dropped.
    auto enc = snet2.SealLegacyTextTunnel(pkt);
    if (!enc.empty()) SendRawUdpBytes(sock, relayAddress, enc.data(), enc.size());
}

inline bool ParseSyncPayload(const std::string& payload, scarlett::peers::PeerSyncSample& out) {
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
        // Only the driver owns vehicle dynamics; passengers and on-foot peers must not
        // override the shared vehicle state with stale or zeroed steering/engine flags.
        out.hasVehDynamics = (out.seat == 0);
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

inline std::string BuildSyncPacket(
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
        snap.x, snap.y, snap.z, snap.heading,
        static_cast<unsigned long long>(snap.vehicleModel),
        static_cast<unsigned long long>(syncPedModel),
        safeName.c_str(),
        snap.wantedLevel,
        tickMs,
        snap.velX, snap.velY, snap.velZ,
        quatW, quatY,
        snap.seat, snap.vehNetId, snap.weaponHash, snap.health,
        snap.rotPitch, snap.rotRoll, snap.rotYaw,
        combatFlags, snap.armour,
        snap.vehSteer, snap.vehFwdSpeed, snap.vehFlags,
        outAimX, outAimY, outAimZ);
    return std::string(syncBuf);
}

inline bool SelfCheckSyncWire(std::string& detail) {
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
         !decoded.hasVehDynamics &&
         decoded.hasAimTarget &&
         std::fabs(decoded.aimX - probe.aimX) < 0.15f &&
         std::fabs(decoded.aimY - probe.aimY) < 0.15f &&
         std::fabs(decoded.aimZ - probe.aimZ) < 0.15f;
    LocalSnapshot driverProbe = probe;
    driverProbe.seat = 0;
    std::string driverPacket = BuildSyncPacket("self-check-driver", "SelfCheck", driverProbe, driverProbe.pedModel);
    scarlett::peers::PeerSyncSample driverDecoded{};
    bool driverOk = driverPacket.rfind("SYNC:", 0) == 0 &&
        ParseSyncPayload(driverPacket.substr(5), driverDecoded) &&
        driverDecoded.seat == 0 && driverDecoded.hasVehDynamics;
    ok = ok && driverOk;
    detail = ok ? "SYNC v5 wire self-check OK" : "SYNC v5 wire self-check FAILED";
    return ok;
}

inline scarlett::peers::PeerSyncSample MovementNodeToPeerSample(const scarlett::net::MovementNode& m) {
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

}  // namespace scarlett::transport
