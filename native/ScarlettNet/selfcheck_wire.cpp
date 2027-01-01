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

/// The same rules as in Snet2ReliableWindowTests.cs of the server: when a message that nobody confirms goes again.
static bool LaneTriesAgainInTime() {
    const auto first = [](const Tlv& f) { return f.payload[1] == 1; };
    const auto retries = [&](int messages) {
        ReliableLane lane(0);
        lane.SetBounded(true);
        for (int i = 0; i < messages; ++i) lane.Enqueue(1, {1});
        std::vector<ULONGLONG> at;
        for (ULONGLONG now = 1000; now <= 6000; now += 5) for (const Tlv& f : lane.PollOutgoing(now, 40)) if (first(f)) at.push_back(now - 1000);
        return at;
    };
    const std::vector<ULONGLONG> few = retries(1), many = retries(32);  // 360 ms: what is waited before knowing the other side
    if (few.size() < 7 || many.size() < 4) return false;
    for (int i = 0; i < 5; ++i) if (few[i] != 360ULL * i) return false;
    if (few[6] - few[5] <= 360 || many[3] - many[2] <= many[2] - many[1]) return false;

    ReliableLane sender(0), receiver(0);
    for (uint8_t i = 0; i < 4; ++i) sender.Enqueue(1, {i});
    const std::vector<Tlv> sent = sender.PollOutgoing(1000);
    if (sent.size() != 4) return false;
    Tlv ack{};
    for (size_t i = 1; i < 4; ++i) {
        if (!receiver.OnIncomingFrame(sent[i].payload.data(), sent[i].payload.size(), ack).empty()) return false;
        sender.OnIncomingAck(ack.payload.data(), ack.payload.size(), 1121);
        if (sender.PollOutgoing(1121).size() != (i == 3 ? 1u : 0u)) return false;  // two may be only out of order
    }
    sender.OnIncomingAck(ack.payload.data(), ack.payload.size(), 1126);
    return sender.PollOutgoing(1126).empty() && receiver.OnIncomingFrame(sent[0].payload.data(), sent[0].payload.size(), ack).size() == 4;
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

// The list that the game keeps: alone, and when the launcher says which server it is.
bool ServerKeyIsKept() {
    using scarlett::net::crypto::CheckServerKey;
    using scarlett::net::crypto::ToHex;
    using scarlett::net::crypto::TofuStatus;
    wchar_t temp[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, temp) == 0) return false;
    const std::wstring dir = std::wstring(temp) + L"scarlett-keys-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring file = dir + L"\\scarlett_known_servers.json";
    CreateDirectoryW(dir.c_str(), nullptr);
    DeleteFileW(file.c_str());
    uint8_t a[32]{}, b[32]{};
    a[0] = 1;
    b[0] = 2;
    const std::string hexB = ToHex(b, 32), one = "10.0.0.1:27019", two = "10.0.0.2:27019";
    bool ok = CheckServerKey(dir, one, a, "") == TofuStatus::PinnedNew && CheckServerKey(dir, two, a, "") == TofuStatus::PinnedNew &&
              CheckServerKey(dir, one, a, "") == TofuStatus::Matched && CheckServerKey(dir, one, b, "") == TofuStatus::Mismatch;
    // The launcher waits for another one: no, and nothing is kept.
    ok = ok && CheckServerKey(dir, one, a, hexB) == TofuStatus::Mismatch && CheckServerKey(dir, one, a, "") == TofuStatus::Matched;
    // The player said yes to the new one in the launcher: it takes the place of the other, and only there.
    ok = ok && CheckServerKey(dir, one, b, hexB) == TofuStatus::PinnedNew && CheckServerKey(dir, one, b, "") == TofuStatus::Matched &&
         CheckServerKey(dir, one, a, "") == TofuStatus::Mismatch && CheckServerKey(dir, two, a, "") == TofuStatus::Matched;
    DeleteFileW(file.c_str());
    RemoveDirectoryW(dir.c_str());
    return ok;
}

int main() {
    std::string detail;
    const bool wire = SelfCheckSnet2Wire(detail);
    std::printf("%s wire: %s\n", wire ? "OK  " : "FAIL", wire ? "shared vectors" : detail.c_str());
    const bool crypto = scarlett::net::crypto::SelfCheckSnet2Crypto(detail);
    std::printf("%s crypto: %s\n", crypto ? "OK  " : "FAIL", crypto ? "published vectors, AES-256-GCM included" : detail.c_str());
    const bool lane = LaneSurvivesLoss() && LaneTriesAgainInTime();
    std::printf("%s lane: 400 messages in order with 40%% loss both ways\n", lane ? "OK  " : "FAIL");
    const bool look = AppearanceVector();
    std::printf("%s appearance: with and without what the character wears\n", look ? "OK  " : "FAIL");
    const bool bye = Goodbye();
    std::printf("%s goodbye: the same message as the server waits for\n", bye ? "OK  " : "FAIL");
    const bool keys = ServerKeyIsKept();
    std::printf("%s server key: the one that the launcher says, or the one that was kept\n", keys ? "OK  " : "FAIL");
    const bool all = wire && crypto && lane && look && bye && keys;
    std::printf(all ? "selfcheck_wire: OK\n" : "selfcheck_wire: FAILED\n");
    return all ? 0 : 1;
}
