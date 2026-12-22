// SPDX-License-Identifier: Apache-2.0
// Development tool: connects the plugin's own SNET2 client to a running ScarlettServer, without the game.
// Usage: interop_snet2 <mods dir with scarlett_session.key> <host:port> <playerId> <token> <seconds>
// Build: cl /nologo /O2 /EHsc /MT /std:c++17 interop_snet2.cpp ws2_32.lib bcrypt.lib
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "Snet2Protocol.h"

#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::string detail;
    const bool selfCheck = scarlett::net::SelfCheckSnet2Wire(detail);
    std::printf("SELFCHECK %s\n", detail.c_str());
    if (!selfCheck) return 1;
    if (argc < 6) return 0;

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 2;
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nonBlocking = 1;
    ioctlsocket(sock, FIONBIO, &nonBlocking);
    const std::string endpoint = argv[2];
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(std::atoi(endpoint.substr(endpoint.rfind(':') + 1).c_str())));
    inet_pton(AF_INET, endpoint.substr(0, endpoint.rfind(':')).c_str(), &to.sin_addr);
    auto send = [&](const std::vector<uint8_t>& b) {
        if (!b.empty()) sendto(sock, reinterpret_cast<const char*>(b.data()), int(b.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
    };

    const std::string dir = argv[1];
    scarlett::net::Snet2ClientSession session;
    session.Configure(std::wstring(dir.begin(), dir.end()), endpoint, argv[3], argv[4]);
    if (!session.HasSessionKey()) { std::printf("NOKEY\n"); return 3; }

    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(std::atoi(argv[5])) * 1000ULL;
    uint32_t moveSeq = 0;
    int failed = 0;
    bool wasConnected = false;
    while (GetTickCount64() < end) {
        const ULONGLONG now = GetTickCount64();
        for (const auto& p : session.StepHandshakeAndMaintenance(now)) send(p);
        char buf[2048];
        int r = 0;
        while ((r = recvfrom(sock, buf, sizeof(buf), 0, nullptr, nullptr)) > 0) {
            scarlett::net::Snet2InboundResults res{};
            std::vector<std::vector<uint8_t>> replies;
            session.OnReceiveDatagram(reinterpret_cast<const uint8_t*>(buf), size_t(r), now, res, replies);
            for (const auto& rep : replies) send(rep);
            if (res.handshakeCompletedNow) {
                session.SendReliableAppearance(argv[3], 0x1234, {1, 2, 3});
                send(session.SealLegacyTextTunnel("CHAT:forged|hello from native"));
            }
            for (const auto& t : res.textDatagrams) std::printf("TEXT %s\n", t.c_str());
            for (const auto& m : res.movements) std::printf("MOVE %s %.1f\n", m.playerId.c_str(), m.x);
        }
        if (session.IsConnected() != wasConnected) {
            wasConnected = !wasConnected;
            std::printf(wasConnected ? "CONNECTED\n" : "DISCONNECTED\n");
        }
        if (session.FailedAttempts() > failed) std::printf("RETRY %d\n", failed = session.FailedAttempts());
        if (session.IsConnected()) {
            scarlett::net::MovementNode mv{};
            mv.playerId = "forged-id";
            mv.displayName = "Forged";
            mv.sequence = ++moveSeq;
            mv.x = 12.0;
            mv.health = 200;
            send(session.SealMovementPacket(mv));
        }
        Sleep(25);
    }
    closesocket(sock);
    WSACleanup();
    return 0;
}
