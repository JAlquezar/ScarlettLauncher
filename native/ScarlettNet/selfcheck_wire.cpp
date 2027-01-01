// SPDX-License-Identifier: Apache-2.0
// Runs the vectors shared with ScarlettServer and the checks of the reliable lane, without the game.
#include <winsock2.h>
#include <windows.h>

#include "Snet2Protocol.h"

#include <algorithm>
#include <cstdio>
#include <map>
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

/// In a line that loses, a small message does not wait a whole trip for each loss. Without it, one of each hundred took 660 and 1680 ms.
static bool LaneDoesNotWaitForEachLoss() {
    struct Trip { ULONGLONG half, slow; double times; };
    const auto trip = [](int lossPermille, int delayMs, size_t bytes) {
        std::mt19937 rng(7);
        const auto upTo = [&](int n) { return static_cast<int>(rng() % static_cast<uint32_t>(n)); };
        ReliableLane tx(0), rx(0);
        tx.SetBounded(true);
        rx.SetBounded(true);
        std::multimap<ULONGLONG, std::pair<bool, std::vector<uint8_t>>> way;
        const auto go = [&](bool ack, std::vector<uint8_t> data, ULONGLONG now) { if (upTo(1000) >= lossPermille) way.emplace(now + delayMs + upTo(30), std::make_pair(ack, std::move(data))); };
        std::vector<ULONGLONG> at, took;
        int frames = 0;
        for (ULONGLONG now = 1000; took.size() < 3000 && now < 2000000; now += 10) {
            if (now % 200 == 0 && at.size() < 3000) { at.push_back(now); tx.Enqueue(1, std::vector<uint8_t>(bytes, 1)); }
            if (now % 1000 == 0) tx.NoteLoss(lossPermille, now);
            for (Tlv& f : tx.PollOutgoing(now)) { ++frames; go(false, std::move(f.payload), now); }
            while (!way.empty() && way.begin()->first <= now) {
                const auto next = std::move(way.begin()->second);
                way.erase(way.begin());
                if (next.first) { tx.OnIncomingAck(next.second.data(), next.second.size(), now); continue; }
                Tlv ack{};
                for (size_t n = rx.OnIncomingFrame(next.second.data(), next.second.size(), ack).size(); n != 0; --n) took.push_back(now - at[took.size()]);
                go(true, ack.payload, now);
            }
        }
        if (took.size() < 3000) return Trip{99999, 99999, 99};
        std::sort(took.begin(), took.end());
        return Trip{took[1500], took[2970], frames / 3000.0};
    };
    const Trip home = trip(100, 100, 40), bad = trip(200, 150, 40), good = trip(0, 100, 40), big = trip(200, 100, 600);
    std::printf("lane: 10%% loss %llu/%llu ms x%.2f, 20%% loss %llu/%llu ms x%.2f, no loss x%.2f, big x%.2f\n", home.half, home.slow, home.times, bad.half, bad.slow, bad.times, good.times, big.times);
    return home.half < 160 && home.slow < 450 && bad.half < 210 && bad.slow < 700 && bad.times < 3.6 && good.times <= 1.01 && big.times < 1.9;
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

/// The same players as in NetSavingTests.cs of the server.
static MovementNode Walker() {
    MovementNode n;
    n.playerId = "0123456789abcdef0123456789abcdef"; n.sequence = 70000; n.x = -1234.566; n.y = 4321.1; n.z = 33.25; n.headingRad = 3.0;
    n.velX = 1.5; n.velY = -2.25; n.velZ = 0.5; n.pedModel = 0x1122334455667788ull; n.weaponHash = 50; n.health = 150; n.armour = 25; n.combatFlags = 6;
    n.displayName = "Someone"; n.wantedLevel = 2; n.hasRot3 = true; n.rotYaw = 170; n.hasAimTarget = true; n.aimX = -1200; n.aimY = 4300.5f; n.aimZ = 34; n.stampMs = 123456;
    return n;
}
static MovementNode Driver() {
    MovementNode n = Walker();
    n.sequence = 70001; n.seat = 0; n.vehNetId = 0xE0000003u; n.vehModel = 0x8877665544332211ull; n.vehSteer = -0.5f; n.vehFwdSpeed = 31.25f; n.vehFlags = 9;
    n.rotPitch = 1.5f; n.rotRoll = -2.25f; n.hasAimTarget = false; n.health = 200; n.armour = 0; n.combatFlags = 0; n.weaponHash = 0; n.wantedLevel = 0;
    return n;
}

static bool ShortMovements() {
    bool ok = true;
    const auto check = [&](bool good, const char* what) {
        if (!good) std::printf("FAIL short movement: %s\n", what);
        ok = ok && good;
    };
    static const char* const kShared[] = {
#include "motion_vectors.inc"
    };
    const auto hex = [](const std::vector<uint8_t>& b) { return scarlett::net::crypto::ToHex(b.data(), b.size()); };
    const auto walk = motion::Encode(Walker(), 513, 7), drive = motion::Encode(Driver(), 513, 7);
    if (hex(walk) != kShared[0] || hex(drive) != kShared[1]) std::printf("  %s\n  %s\n", hex(walk).c_str(), hex(drive).c_str());
    check(hex(walk) == kShared[0], "the bytes of somebody on foot");
    check(hex(drive) == kShared[1], "the bytes of somebody that drives");
    std::vector<uint8_t> card;
    for (const char* p = kShared[2]; *p; p += 2) card.push_back(static_cast<uint8_t>(std::stoul(std::string(p, 2), nullptr, 16)));

    CardBook book;
    MovementNode n;
    check(!book.Read(walk.data(), walk.size(), n), "without its card it waits");
    book.Saw(Walker());
    book.Learn(card.data(), card.size());
    check(book.Read(walk.data(), walk.size(), n) && n.sequence == 70000 && n.playerId == Walker().playerId && n.displayName == "Someone" && n.pedModel == Walker().pedModel && n.vehModel == 0, "whose it is");
    check(n.health == 150 && n.armour == 25 && n.weaponHash == 50 && n.combatFlags == 6 && n.wantedLevel == 2 && n.seat == -1, "how it is");
    check(std::fabs(n.x + 1234.566) < 0.0011 && std::fabs(n.aimX + 1200) < 0.02 && std::fabs(n.velY + 2.25) < 0.006 && std::fabs(n.headingRad - 3) < 0.0002, "where it is");
    check(book.Read(drive.data(), drive.size(), n) && n.sequence == 70001 && n.seat == 0 && n.vehNetId == 0xE0000003u && n.vehModel == Driver().vehModel && std::fabs(n.vehSteer + 0.5f) < 0.001f &&
          std::fabs(n.rotYaw - 170) < 0.01f && n.hasRot3 && !n.hasAimTarget, "what it drives");
    for (size_t k = 0; k < walk.size(); ++k) check(!book.Read(walk.data(), k, n), "a piece of it");
    std::mt19937 rng(4);
    for (int i = 0; i < 100000; ++i) {
        auto b = i % 2 ? walk : drive;
        for (int k = 0; k < 4; ++k) b[2 + rng() % (b.size() - 2)] = static_cast<uint8_t>(rng());
        if (book.Read(b.data(), b.size(), n)) ok = ok && std::isfinite(n.x) && n.health >= 0;
    }
    MovementNode whole;
    const auto wire = wire::EncodeMovement(Walker());
    check(wire::TryDecodeMovement(wire.data(), wire.size(), whole) && whole.stampMs == 123456 && whole.hasAimTarget, "the whole one also says when");
    return ok;
}

/// Somebody that walks at 5 m/s, and whose movements arrive with up to 60 ms of difference.
static bool LateOnesAreAsOldAsTheyAre() {
    SenderClock clock;
    std::mt19937 rng(8);
    double worst = 0, before = 0;
    for (int i = 0; i < 2000; ++i) {
        const double said = 4294900000.0 + i * 33, waited = i % 7 == 0 ? rng() % 60 : rng() % 6;
        const double arrived = 1000 + i * 33 * 1.0001 + 25 + waited;
        const double late = clock.Late((static_cast<uint32_t>(static_cast<uint64_t>(said)) & 0xFFFF) | 1u, arrived);
        if (i < 50) continue;
        worst = (std::max)(worst, std::fabs(late - waited) * 5 / 1000);
        before = (std::max)(before, waited * 5 / 1000);
    }
    std::printf("  the place of a late movement: %.0f mm of error, and %.0f without the clock of its player\n", worst * 1000, before * 1000);
    return worst < 0.05 && clock.Late(0, 99) == 0;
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
    const bool lane = LaneSurvivesLoss() && LaneTriesAgainInTime() && LaneDoesNotWaitForEachLoss();
    std::printf("%s lane: 400 messages in order with 40%% loss both ways\n", lane ? "OK  " : "FAIL");
    const bool look = AppearanceVector();
    std::printf("%s appearance: with and without what the character wears\n", look ? "OK  " : "FAIL");
    const bool bye = Goodbye();
    std::printf("%s goodbye: the same message as the server waits for\n", bye ? "OK  " : "FAIL");
    const bool brief = ShortMovements();
    std::printf("%s short movements: the same bytes as the server, and whole again\n", brief ? "OK  " : "FAIL");
    const bool clock = LateOnesAreAsOldAsTheyAre();
    std::printf("%s clock of the others: a late movement does not pull the copy back\n", clock ? "OK  " : "FAIL");
    const bool keys = ServerKeyIsKept();
    std::printf("%s server key: the one that the launcher says, or the one that was kept\n", keys ? "OK  " : "FAIL");
    const bool all = wire && crypto && lane && look && bye && brief && clock && keys;
    std::printf(all ? "selfcheck_wire: OK\n" : "selfcheck_wire: FAILED\n");
    return all ? 0 : 1;
}
