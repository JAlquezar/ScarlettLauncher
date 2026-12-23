// SPDX-License-Identifier: Apache-2.0
// Runs the vectors shared with ScarlettServer and the checks of the reliable lane, without the game.
#include <winsock2.h>
#include <windows.h>

#include "Snet2Protocol.h"

#include <cstdio>
#include <random>

#pragma comment(lib, "bcrypt.lib")

using namespace scarlett::net;

/// Loses acknowledgements on purpose. Before the window of 32 the lane stopped forever.
static bool LaneSurvivesLoss() {
    std::mt19937 rng(3);
    std::uniform_int_distribution<int> percent(0, 99);
    ReliableLane sender(0), receiver(0);
    sender.SetBounded(true);
    receiver.SetBounded(true);
    for (int i = 0; i < 400; ++i) sender.Enqueue(1, {static_cast<uint8_t>(i), static_cast<uint8_t>(i >> 8)});
    int next = 0;
    for (ULONGLONG now = 1000; now < 400000 && next < 400; now += 20) {
        for (const Tlv& frame : sender.PollOutgoing(now, 10)) {
            if (percent(rng) < 40) continue;
            Tlv ack{};
            for (const Tlv& got : receiver.OnIncomingFrame(frame.payload.data(), frame.payload.size(), ack)) {
                if (got.payload[0] + got.payload[1] * 256 != next++) return false;
            }
            if (percent(rng) >= 40) sender.OnIncomingAck(ack.payload.data(), ack.payload.size(), now);
        }
    }
    return next == 400;
}

int main() {
    std::string detail;
    const bool wire = SelfCheckSnet2Wire(detail);
    std::printf("%s wire: %s\n", wire ? "OK  " : "FAIL", wire ? "shared vectors" : detail.c_str());
    const bool crypto = scarlett::net::crypto::SelfCheckSnet2Crypto(detail);
    std::printf("%s crypto: %s\n", crypto ? "OK  " : "FAIL", crypto ? "published vectors, AES-256-GCM included" : detail.c_str());
    const bool lane = LaneSurvivesLoss();
    std::printf("%s lane: 400 messages in order with 40%% loss both ways\n", lane ? "OK  " : "FAIL");
    std::printf(wire && crypto && lane ? "selfcheck_wire: OK\n" : "selfcheck_wire: FAILED\n");
    return wire && crypto && lane ? 0 : 1;
}
