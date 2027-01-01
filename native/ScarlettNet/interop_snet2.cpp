// SPDX-License-Identifier: Apache-2.0
// Development tool: connects the plugin's own SNET2 client to a running ScarlettServer, without the game.
// Usage: interop_snet2 <mods dir with scarlett_session.key> <host:port> <playerId> <token> <seconds> [drive]
// With "drive" it registers a car, drives in circles and measures how the registered cars of the others move.
// Build: cl /nologo /O2 /EHsc /MT /std:c++17 interop_snet2.cpp ws2_32.lib bcrypt.lib
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "EntityRules.h"
#include "Snet2Protocol.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

namespace {

/// The part of a game that matters here: a car that turns, and copies that take a moment to exist.
class Driver {
public:
    explicit Driver(const std::string& id) { rules_.SetSelf(id); }

    bool On() const { return rules_.CurrentMode() != scarlett::ent::Mode::Off; }
    void OnConnected(ULONGLONG now) { rules_.OnNewSession(now); }
    void OnMessage(const scarlett::net::Tlv& m, ULONGLONG now) { rules_.OnMessage(m.tag, m.payload.data(), m.payload.size(), now); }

    void Step(ULONGLONG now, std::vector<scarlett::ent::Registry::Out>& out) {
        using namespace scarlett::ent;
        const double dt = last_ == 0 ? 0.0 : (now - last_) / 1000.0;
        last_ = now;
        const bool on = rules_.CurrentMode() != Mode::Off;
        if (on != wasOn_) std::printf("MODE %d\n", static_cast<int>(rules_.CurrentMode()));
        wasOn_ = on;
        yaw_ += kSpeed / kRadius * dt;
        x_ += -std::sin(yaw_) * kSpeed * dt;
        y_ += std::cos(yaw_) * kSpeed * dt;
        road_.push_back({x_, y_});
        if (on && car_ == 0 && !asked_) {
            SpawnReq q;
            q.model = 0xE35F4C932B2E9C3FULL;
            q.x = x_; q.y = y_; q.heading = yaw_;
            q.health = 1000;
            rules_.RequestSpawn(q);
            asked_ = true;
        }
        for (const auto& a : rules_.TakeAnswers()) {
            std::printf("PERMIT %d 0x%08X\n", static_cast<int>(a.permit.result), a.permit.netId);
            car_ = a.permit.netId;
        }
        for (const auto& r : rules_.TakeRemoved()) seen_.erase(r.copy.netId);
        for (auto& kv : rules_.Copies()) {
            Registry::Copy& c = kv.second;
            if (rules_.Mine(c)) {
                c.pose.x = x_; c.pose.y = y_; c.pose.yaw = yaw_;
                c.pose.vx = -std::sin(yaw_) * kSpeed; c.pose.vy = std::cos(yaw_) * kSpeed;
                continue;
            }
            Seen& s = seen_[kv.first];
            if (s.since == 0) s.since = now;
            if (!c.ready && now - s.since > 150) rules_.Ready(kv.first);
            Pose p;
            if (!c.ready || !c.playback.At(now, p)) continue;
            if (s.frames++ > 0 && dt > 0.0) {
                const double jump = std::hypot(p.x - s.x, p.y - s.y) - p.Speed() * dt;
                if (s.frames > 120) worstJump_ = (std::max)(worstJump_, jump);
            }
            s.x = p.x; s.y = p.y;
            if (s.frames <= 120 || !p.Moving()) continue;
            double off = 1e9;
            for (const auto& r : road_) off = (std::min)(off, std::hypot(p.x - r.first, p.y - r.second));
            worstOff_ = (std::max)(worstOff_, off);
            ++moving_;
        }
        rules_.Step(now, out);
    }

    void Fill(scarlett::net::MovementNode& mv) const {
        mv.x = x_; mv.y = y_; mv.headingRad = static_cast<float>(yaw_);
        mv.velX = static_cast<float>(-std::sin(yaw_) * kSpeed);
        mv.velY = static_cast<float>(std::cos(yaw_) * kSpeed);
        mv.seat = 0;
        mv.vehNetId = car_;
        mv.vehModel = 0xE35F4C932B2E9C3FULL;
    }

    bool Report() const {
        std::printf("DRIVE copies=%zu moving_frames=%d worst_off_road=%.2f worst_jump=%.2f\n", seen_.size(), moving_, worstOff_, worstJump_);
        return car_ != 0 && moving_ > 200 && worstOff_ < 0.6 && worstJump_ < 0.6;
    }

private:
    static constexpr double kSpeed = 15.0, kRadius = 60.0;
    struct Seen { ULONGLONG since = 0; int frames = 0; double x = 0.0, y = 0.0; };
    scarlett::ent::Registry rules_{1000};
    std::map<uint32_t, Seen> seen_;
    std::vector<std::pair<double, double>> road_;
    ULONGLONG last_ = 0;
    double x_ = 0.0, y_ = 0.0, yaw_ = 0.0, worstOff_ = 0.0, worstJump_ = 0.0;
    uint32_t car_ = 0;
    int moving_ = 0;
    bool asked_ = false, wasOn_ = false;
};

}  // namespace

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
    session.Configure(std::wstring(dir.begin(), dir.end()), endpoint, argv[3], argv[4], argc > 7 ? argv[7] : "");  // the key that the launcher said
    if (!session.HasSessionKey()) { std::printf("NOKEY\n"); return 3; }

    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(std::atoi(argv[5])) * 1000ULL;
    const bool drive = argc > 6 && std::string(argv[6]) == "drive";
    Driver driver(argv[3]);
    uint32_t moveSeq = 0;
    int failed = 0;
    bool wasConnected = false;
    while (GetTickCount64() < end) {
        const ULONGLONG now = GetTickCount64();
        session.SetEntityTraffic(driver.On());
        for (const auto& p : session.StepHandshakeAndMaintenance(now)) send(p);
        char buf[2048];
        int r = 0;
        while ((r = recvfrom(sock, buf, sizeof(buf), 0, nullptr, nullptr)) > 0) {
            scarlett::net::Snet2InboundResults res{};
            std::vector<std::vector<uint8_t>> replies;
            session.OnReceiveDatagram(reinterpret_cast<const uint8_t*>(buf), size_t(r), now, res, replies);
            for (const auto& rep : replies) send(rep);
            if (res.handshakeCompletedNow) {
                driver.OnConnected(now);
                session.SendReliableAppearance(argv[3], 0x1234, {1, 2, 3});
                send(session.SealLegacyTextTunnel("CHAT:forged|hello from native"));
            }
            for (const auto& m : res.entityMessages) driver.OnMessage(m, now);
            for (const auto& t : res.textDatagrams) if (!drive) std::printf("TEXT %s\n", t.c_str());
            for (const auto& m : res.movements) if (!drive) std::printf("MOVE %s %.1f\n", m.playerId.c_str(), m.x);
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
            if (drive) {
                std::vector<scarlett::ent::Registry::Out> out;
                driver.Step(now, out);
                driver.Fill(mv);
                std::vector<scarlett::net::Tlv> poses;
                for (auto& o : out) {
                    if (o.reliable) session.SendReliable(o.tag, std::move(o.payload));
                    else poses.push_back(scarlett::net::Tlv{o.tag, std::move(o.payload)});
                }
                for (const auto& d : session.SealMessages(poses)) send(d);
            }
            send(session.SealMovementPacket(mv));
        }
        Sleep(drive ? 15 : 25);
    }
    const bool good = !drive || driver.Report();
    closesocket(sock);
    WSACleanup();
    return good ? 0 : 4;
}
