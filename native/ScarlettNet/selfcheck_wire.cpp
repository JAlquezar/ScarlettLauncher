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

/// The same bytes as in LiveWireTests.cs of the server.
static bool AppearanceVector() {
    namespace wire = scarlett::net::wire;
    const std::vector<uint8_t> with{2, 'p', '1', 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 1, 0xDD, 0xCC, 0xBB, 0xAA, 1, 0x27, 0x91, 0x4C, 0xB5, 2, 0, 0, 0};
    const std::vector<uint8_t> old(with.begin(), with.begin() + 16);
    const std::vector<uint32_t> items{0xAABBCCDDu};
    const std::vector<uint64_t> worn{0x00000002B54C9127ULL};
    bool ok = wire::EncodeAppearance("p1", 0x1122334455667788ULL, items, worn) == with && wire::EncodeAppearance("p1", 0x1122334455667788ULL, items) == old;
    std::string pid;
    uint64_t model = 0;
    std::vector<uint32_t> i;
    std::vector<uint64_t> w;
    ok = ok && wire::TryDecodeAppearance(with.data(), with.size(), pid, model, i, w) && pid == "p1" && model == 0x1122334455667788ULL && i == items && w == worn;
    ok = ok && wire::TryDecodeAppearance(old.data(), old.size(), pid, model, i, w) && i == items && w.empty();
    for (size_t n = 0; n < with.size(); ++n) if (n != old.size()) ok = ok && !wire::TryDecodeAppearance(with.data(), n, pid, model, i, w);
    return ok && wire::EncodeAppearance(std::string(64, 'x'), 1, std::vector<uint32_t>(40, 1), std::vector<uint64_t>(90, 1)).size() == 1 + 64 + 8 + 1 + 32 * 4 + 1 + 64 * 8;
}

/// Same tag and content as Goodbye_RemovesThePlayerAtOnce in UdpSessionSecurityTests.cs.
static bool Goodbye() {
    const uint8_t bytes[] = {5, 0, 0};
    const std::vector<Tlv> read = wire::ParseTlvs(bytes, sizeof(bytes));
    return uint8_t(Tag::Goodbye) == 5 && read.size() == 1 && read[0].tag == 5 && read[0].payload.empty();
}

int main() {
    std::string detail;
    const bool wire = SelfCheckSnet2Wire(detail);
    std::printf("%s wire: %s\n", wire ? "OK  " : "FAIL", wire ? "shared vectors" : detail.c_str());
    const bool crypto = scarlett::net::crypto::SelfCheckSnet2Crypto(detail);
    std::printf("%s crypto: %s\n", crypto ? "OK  " : "FAIL", crypto ? "published vectors, AES-256-GCM included" : detail.c_str());
    const bool lane = LaneSurvivesLoss();
    std::printf("%s lane: 400 messages in order with 40%% loss both ways\n", lane ? "OK  " : "FAIL");
    const bool look = AppearanceVector();
    std::printf("%s appearance: with and without what the character wears\n", look ? "OK  " : "FAIL");
    const bool bye = Goodbye();
    std::printf("%s goodbye: the same message as the server waits for\n", bye ? "OK  " : "FAIL");
    const bool all = wire && crypto && lane && look && bye;
    std::printf(all ? "selfcheck_wire: OK\n" : "selfcheck_wire: FAILED\n");
    return all ? 0 : 1;
}
