// SPDX-License-Identifier: Apache-2.0
// Client side of the entity contract, without the game: who owns what, what has to be sent and how a copy moves.
// Same rules as EntityClient.cs in ScarlettServer, which the server's simulator runs under loss and delay.
#pragma once

#include "EntityWire.h"
#include "Turns.h"

#include <array>
#include <cstddef>
#include <map>
#include <unordered_map>

namespace scarlett::ent {

inline double WrapPi(double a) {
    a = std::fmod(a + detail::kTwoPi / 2.0, detail::kTwoPi);
    if (a < 0.0) a += detail::kTwoPi;
    return a - detail::kTwoPi / 2.0;
}

inline double WrapDegrees(double a) { return WrapPi(a * detail::kTwoPi / 360.0) * 360.0 / detail::kTwoPi; }

/// Plays the poses of a copy at the pace at which its owner recorded them.
/// The arrival time jumps with the network; the sender's clock, included in each pose, does not.
class PosePlayback {
public:
    static constexpr double kMinDelayMs = 30.0;  // with 20 poses a second it is 60 anyway; more of them are of use only if it goes down
    static constexpr double kMaxDelayMs = 300.0;
    static constexpr double kMaxAheadMs = 250.0;
    static constexpr double kRestGapMs = 400.0;
    static constexpr uint64_t kLostClockMs = 30000;

    void Clear() { count_ = 0; next_ = 0; hasClock_ = false; jitterMs_ = 0.0; stepMs_ = 0.0; }
    bool Empty() const { return count_ == 0; }
    double DelayMs() const {
        return (std::max)(kMinDelayMs, (std::min)(kMaxDelayMs, stepMs_ * 1.2 + jitterMs_ * 2.5));
    }

    void Add(const Pose& pose, uint16_t sentMs, uint64_t nowMs) {
        double sent = static_cast<double>(sentMs);
        // The clock has 16 bits. After half a turn without news nobody knows which one is newer, and all of them were thrown away.
        if (hasClock_ && nowMs > addedMs_ + kLostClockMs) Clear();
        addedMs_ = nowMs;
        if (hasClock_) {
            const int16_t step = static_cast<int16_t>(static_cast<uint16_t>(sentMs - lastSent16_));
            sent = lastSent_ + step;
            if (step <= 0) return;
        }
        const double offset = static_cast<double>(nowMs) - sent;
        if (!hasClock_ || std::fabs(offset - offset_) > 3000.0) {
            count_ = 0;
            next_ = 0;
            offset_ = offset;
            jitterMs_ = 0.0;
            stepMs_ = 0.0;
        } else {
            // The fastest packets tell the real distance between both clocks.
            if (offset < offset_) offset_ = offset;
            else offset_ += (std::min)(offset - offset_, 1.0) * 0.05;
            jitterMs_ += ((offset - offset_) - jitterMs_) * 0.1;
            const double step = sent - lastSent_;
            if (step < kRestGapMs) stepMs_ = stepMs_ == 0.0 ? step : stepMs_ + (step - stepMs_) * 0.1;
        }
        hasClock_ = true;
        lastSent16_ = sentMs;
        lastSent_ = sent;
        ring_[next_] = Sample{pose, sent};
        next_ = (next_ + 1) % ring_.size();
        if (count_ < ring_.size()) ++count_;
    }

    /// Pose to show now. Between samples it interpolates; without news it goes on for a moment and then stops.
    bool At(uint64_t nowMs, Pose& out) const {
        if (count_ == 0) return false;
        const double t = static_cast<double>(nowMs) - offset_ - DelayMs();
        const Sample& last = Get(count_ - 1);
        if (t >= last.sent) {
            const double ahead = t - last.sent;
            const double used = (std::min)(ahead, kMaxAheadMs) / 1000.0;
            out = last.pose;
            out.x += out.vx * used;
            out.y += out.vy * used;
            out.z += out.vz * used;
            if (ahead > kMaxAheadMs) { out.vx = out.vy = out.vz = 0.0; out.forward = 0.0f; }
            return true;
        }
        size_t i = count_ - 1;
        while (i > 0 && Get(i - 1).sent > t) --i;
        if (i == 0) { out = Get(0).pose; return true; }
        const Sample& a = Get(i - 1);
        const Sample& b = Get(i);
        double from = a.sent;
        // A parked car speaks once per second. When it starts, the wait before is not part of the movement.
        if (b.sent - a.sent > kRestGapMs && !a.pose.Moving()) from = b.sent - 100.0;
        const double k = t <= from ? 0.0 : (t - from) / (b.sent - from);
        out = Mix(a.pose, b.pose, k);
        return true;
    }

private:
    struct Sample { Pose pose; double sent = 0.0; };

    const Sample& Get(size_t i) const { return ring_[(next_ + ring_.size() - count_ + i) % ring_.size()]; }

    static Pose Mix(const Pose& a, const Pose& b, double k) {
        Pose p = b;
        p.x = a.x + (b.x - a.x) * k;
        p.y = a.y + (b.y - a.y) * k;
        p.z = a.z + (b.z - a.z) * k;
        if ((std::max)(std::fabs(a.pitch), std::fabs(b.pitch)) < 45.0) {
            p.yaw = a.yaw + WrapPi(b.yaw - a.yaw) * k;
            p.pitch = a.pitch + WrapDegrees(b.pitch - a.pitch) * k;
            p.roll = a.roll + WrapDegrees(b.roll - a.roll) * k;
        } else {
            // In a loop, or on its nose, each angle on its own would go a long way round.
            constexpr double kDeg = detail::kTwoPi / 360.0;
            const turns::Angles m = turns::Mix({a.pitch * kDeg, a.roll * kDeg, a.yaw}, {b.pitch * kDeg, b.roll * kDeg, b.yaw}, k);
            p.yaw = m.yaw; p.pitch = m.pitch / kDeg; p.roll = m.roll / kDeg;
        }
        p.vx = a.vx + (b.vx - a.vx) * k;
        p.vy = a.vy + (b.vy - a.vy) * k;
        p.vz = a.vz + (b.vz - a.vz) * k;
        const float f = static_cast<float>(k);
        p.steer = a.steer + (b.steer - a.steer) * f;
        p.forward = a.forward + (b.forward - a.forward) * f;
        return p;
    }

    std::array<Sample, 32> ring_{};
    size_t next_ = 0, count_ = 0;
    bool hasClock_ = false;
    uint16_t lastSent16_ = 0;
    uint64_t addedMs_ = 0;  // when the last one arrived, also those that are not used
    double lastSent_ = 0.0, offset_ = 0.0, jitterMs_ = 0.0, stepMs_ = 0.0;
};

/// Distance from which a copy is placed at once. A fixed 6 m is only 180 ms of delay at 34 m/s.
inline double SnapMeters(double speed) { return (std::max)(6.0, speed * 0.4); }
/// Largest correction added to the speed of a copy, in m/s.
inline double PullLimit(double speed) { return (std::max)(12.0, speed * 0.5); }

/// Notices a copy that ignores the speed it is given. In P1 an adopted parked car did it for 3.5 s.
class MotionWatch {
public:
    static constexpr uint64_t kWindowMs = 400;
    static constexpr double kMinAskedMeters = 1.5;
    static constexpr double kMinObeyed = 0.2;
    /// A new vehicle has no physics until the ground under it is ready. Judging it earlier made copies again for nothing.
    static constexpr uint64_t kSettleMs = 1500;

    void Reset() { since_ = 0; }

    bool Ignores(double x, double y, double z, double vx, double vy, double vz, uint64_t nowMs) {
        if (since_ == 0 || nowMs - last_ > 250) return Start(x, y, z, nowMs);
        const double dt = static_cast<double>(nowMs - last_) / 1000.0;
        last_ = nowMs;
        ax_ += vx * dt; ay_ += vy * dt; az_ += vz * dt;
        if (nowMs - since_ < kWindowMs) return false;
        const double asked = std::sqrt(ax_ * ax_ + ay_ * ay_ + az_ * az_);
        bool ignores = false;
        if (asked >= kMinAskedMeters) {
            const double along = ((x - x_) * ax_ + (y - y_) * ay_ + (z - z_) * az_) / asked;
            ignores = along < asked * kMinObeyed;
        }
        Start(x, y, z, nowMs);
        return ignores;
    }

private:
    bool Start(double x, double y, double z, uint64_t nowMs) {
        since_ = last_ = nowMs;
        x_ = x; y_ = y; z_ = z;
        ax_ = ay_ = az_ = 0.0;
        return false;
    }
    uint64_t since_ = 0, last_ = 0;
    double x_ = 0.0, y_ = 0.0, z_ = 0.0, ax_ = 0.0, ay_ = 0.0, az_ = 0.0;
};

/// A copy that is far from the player may take the speed it is given and stay where it is: the game gives it no physics there,
/// and another copy does the same (S1: 22 of 22 were beyond 120 m). It is carried instead: placed at its pose on every frame
/// until it moves by itself or comes near. Nobody sees it at that distance, and close to the player it is never done.
class FarCarry {
public:
    static constexpr double kNearMeters = 25.0;
    static constexpr uint64_t kWindowMs = 150;
    static constexpr double kMinAskedMeters = 0.4;
    static constexpr double kMinObeyed = 0.2;   // to begin
    static constexpr double kFreeObeyed = 0.5;  // to stop
    static constexpr int kFreeFrames = 3;

    bool On() const { return on_; }
    void Reset() { on_ = false; since_ = 0; free_ = 0; }

    /// Once per frame, before moving it: where the game has it, the speed that it is about to be given and how far it is.
    bool Update(double x, double y, double z, double vx, double vy, double vz, double meters, uint64_t nowMs) {
        if (meters < kNearMeters) { Reset(); return false; }
        if (since_ == 0 || nowMs - last_ > 250) { Start(x, y, z, vx, vy, vz, nowMs); return on_; }
        const double dt = static_cast<double>(nowMs - last_) / 1000.0;
        last_ = nowMs;
        ax_ += lvx_ * dt; ay_ += lvy_ * dt; az_ += lvz_ * dt;
        lvx_ = vx; lvy_ = vy; lvz_ = vz;
        const double asked = std::sqrt(ax_ * ax_ + ay_ * ay_ + az_ * az_);
        const double along = asked > 0.0 ? ((x - x_) * ax_ + (y - y_) * ay_ + (z - z_) * az_) / asked : 0.0;
        if (on_) {
            // It was placed on the frame before, so whatever it has moved since then it has moved alone.
            if (asked >= 0.05) free_ = along >= asked * kFreeObeyed ? free_ + 1 : 0;
            if (free_ >= kFreeFrames) Reset();
            return on_;
        }
        if (nowMs - since_ < kWindowMs) return false;
        on_ = asked >= kMinAskedMeters && along < asked * kMinObeyed;
        Start(x, y, z, vx, vy, vz, nowMs);
        return on_;
    }

    /// Where it has just been put, with which speed.
    void Placed(double x, double y, double z, double vx, double vy, double vz) {
        x_ = x; y_ = y; z_ = z;
        ax_ = ay_ = az_ = 0.0;
        lvx_ = vx; lvy_ = vy; lvz_ = vz;
    }

private:
    void Start(double x, double y, double z, double vx, double vy, double vz, uint64_t nowMs) {
        since_ = last_ = nowMs;
        Placed(x, y, z, vx, vy, vz);
    }
    bool on_ = false;
    int free_ = 0;
    uint64_t since_ = 0, last_ = 0;
    double x_ = 0.0, y_ = 0.0, z_ = 0.0, ax_ = 0.0, ay_ = 0.0, az_ = 0.0, lvx_ = 0.0, lvy_ = 0.0, lvz_ = 0.0;
};

/// Waits between attempts to create a copy. "invalid-model" may only mean that it has not been streamed yet.
class CreateRetry {
public:
    static constexpr int kAttempts = 6;
    bool Due(uint64_t nowMs) const { return nowMs >= next_; }
    /// Returns false when it is time to give up.
    bool Failed(uint64_t nowMs) {
        ++fails_;
        next_ = nowMs + (std::min)(8000ULL, 500ULL << (std::min)(fails_ - 1, 4));
        return fails_ < kAttempts;
    }
    int Fails() const { return fails_; }

private:
    int fails_ = 0;
    uint64_t next_ = 0;
};

/// How far something is, counting on where both will be in a moment. On a highway what comes from far away is here in two seconds,
/// and what is beside this player is already behind. (dx, dy) is where it is seen from here, and (vx, vy) how it moves seen from here.
inline double NearSoon(double dx, double dy, double vx, double vy) {
    constexpr double kSeconds = 2.0, kSlow = 5.0;
    const double fast = vx * vx + vy * vy, coming = -(dx * vx + dy * vy);
    if (fast < kSlow * kSlow) return std::hypot(dx, dy);
    const double when = coming <= 0.0 ? kSeconds : (std::min)(kSeconds, coming / fast);
    return std::hypot(dx + vx * when, dy + vy * when);
}

class Registry {
public:
    struct Copy {
        uint32_t netId = 0;
        Kind kind = Kind::Vehicle;
        Origin origin = Origin::Player;
        uint64_t model = 0;
        std::string owner;
        uint32_t epoch = 0, lastSequence = 0, nextSequence = 0;
        Pose pose;
        int32_t health = 1000;
        uint32_t stateFlags = 0, scenario = 0, linked = 0;
        std::vector<Seat> seats;
        Bytes metadata;
        VehicleDamage damage;
        bool hasDamage = false, trailer = false;
        bool ready = false, confirmed = true;
        bool detailsChanged = false;
        bool brisk = false;          // it goes fast and somebody may be near: told as often as the car of a player
        int restSent = 0;            // poses sent since it stopped
        int newsLeft = 0;            // times that changed details are still to be repeated
        int lookLeft = 0;            // the same with what it wears, which is hardly ever told again
        uint32_t lookVersion = 0;    // another one each time that its owner says that it wears something else
        uint64_t lastPoseMs = 0, lastSentMs = 0, lastDetailsMs = 0;
        uint64_t lateMs = 0;         // that the last one waited for a frame, so the next one waits less
        uint64_t heardMs = 0;        // when this game knew of it
        PosePlayback playback;
    };
    struct Out { uint8_t tag = 0; Bytes payload; bool reliable = false; };
    enum class Gone { Ended, Reset };
    struct Removed { Copy copy; bool mine = false; Gone why = Gone::Ended; uint8_t reason = 0; };
    /// For the log only: one appeared (no reason) or changed hands.
    struct News { uint32_t netId = 0; std::string before; uint8_t reason = 0; bool appeared = false; };
    struct Answer { SpawnReq request; SpawnPermit permit; };

    // A stop is told at the usual pace a few times: without it the others would see the car go past for a second.
    static constexpr int kStopPoses = 3;
    // Who sits where and what is broken, told again and again: a message may get lost, and three in a row too. Without it a driver
    // stands on its car until the next regular details. The first ones follow each other closely.
    static constexpr int kNewsTimes = 6, kCloseNews = 3;
    static constexpr Rates kUsualRates{40, 20, 10};
    static constexpr uint64_t kParkedPoseMs = 1000;
    static constexpr uint64_t kDetailsMs = 2000, kChangedDetailsMs = 200, kLaterNewsMs = 500, kConfirmMs = 5000;

    explicit Registry(uint32_t firstRequest = 1) : nextRequest_(firstRequest) {}

    void SetSelf(const std::string& id) { self_ = id; }
    const std::string& Self() const { return self_; }
    Mode CurrentMode() const { return mode_; }
    uint32_t Generation() const { return generation_; }
    bool ShareAmbient() const { return shareAmbient_; }
    int CellSize() const { return cellSize_; }
    const std::vector<Cell>& OwnCells() const { return cells_; }
    std::map<uint32_t, Copy>& Copies() { return copies_; }
    const std::map<uint32_t, Copy>& Copies() const { return copies_; }

    Copy* Find(uint32_t netId) {
        auto it = copies_.find(netId);
        return it == copies_.end() ? nullptr : &it->second;
    }
    bool Mine(const Copy& c) const { return SameId(c.owner, self_); }

    bool OwnsCellAt(double x, double y) const {
        const Cell c{static_cast<int16_t>(std::floor(x / cellSize_)), static_cast<int16_t>(std::floor(y / cellSize_))};
        return std::find(cells_.begin(), cells_.end(), c) != cells_.end();
    }

    /// After a new connection the server repeats what is still valid. The rest is removed a few seconds later.
    void OnNewSession(uint64_t nowMs) {
        for (auto& kv : copies_) kv.second.confirmed = false;
        out_.clear();
        states_.clear();
        // Same number: if the first one did arrive, the server answers with the vehicle it already made.
        for (const auto& kv : requests_) Emit(Msg::SpawnReq, Encode(kv.second), true);
        rulesSeen_ = false;
        confirmUntilMs_ = nowMs + kConfirmMs;
    }

    void OnMessage(uint8_t tag, const uint8_t* data, size_t size, uint64_t nowMs) {
        switch (static_cast<Msg>(tag)) {
            case Msg::Rules: { Rules m; if (Decode(data, size, m)) ApplyRules(m); break; }
            case Msg::Create: { Create m; if (Decode(data, size, m)) ApplyCreate(m, nowMs); break; }
            case Msg::Despawn: {
                uint32_t id = 0;
                uint8_t reason = 0;
                if (DecodeDespawn(data, size, id, reason)) Remove(id, Gone::Ended, reason);
                break;
            }
            case Msg::Transfer: { Transfer m; if (Decode(data, size, m)) ApplyTransfer(m); break; }
            case Msg::SpawnPermit: { SpawnPermit m; if (Decode(data, size, m)) ApplyPermit(m, nowMs); break; }
            case Msg::Snapshot: { Snapshot m; if (Decode(data, size, m)) ApplyPose(m, nowMs); break; }
            case Msg::Damage: {
                Damage m;
                if (!Decode(data, size, m)) break;
                const Copy* c = Find(m.netId);
                if (c != nullptr && Mine(*c)) hits_.push_back(m);
                break;
            }
            default: break;
        }
    }

    uint32_t RequestSpawn(SpawnReq req) {
        req.requestId = ++nextRequest_;
        requests_[req.requestId] = req;
        Emit(Msg::SpawnReq, Encode(req), true);
        return req.requestId;
    }
    size_t PendingRequests() const { return requests_.size(); }

    void Claim(uint32_t netId, ClaimReason reason) {
        Emit(Msg::ClaimReq, EncodeClaim(netId, ++nextRequest_, reason, 0), true);
    }
    void SendDamage(const Damage& d) { Emit(Msg::Damage, Encode(d), true); }

    /// The game has it now.
    void Ready(uint32_t netId) {
        Copy* c = Find(netId);
        if (c == nullptr || c->ready) return;
        c->ready = true;
        states_.push_back(StateItem{netId, c->epoch, StateKind::Ready});
    }
    /// The game removed it (too far away, destroyed) or could not create it.
    void Report(uint32_t netId, StateKind state) {
        auto it = copies_.find(netId);
        if (it == copies_.end()) return;
        states_.push_back(StateItem{netId, it->second.epoch, state});
        copies_.erase(it);
    }

    /// Its pose goes out in this frame, so it has to be read now. An older one would arrive with a wrong time.
    /// A game sends only when it draws. At 21 frames per second, waiting each time for the whole 50 ms meant every second frame: 10
    /// poses a second instead of 20. What one waited too long counts for the next one, so the pace is right on average.
    bool PoseDue(const Copy& c, uint64_t nowMs) const { return c.lastSentMs == 0 || nowMs - c.lastSentMs + c.lateMs >= PoseEvery(c); }
    const Rates& Pace() const { return rates_; }

    /// One frame. Fills what has to be sent. Without "poses" it only sends notices and requests.
    void Step(uint64_t nowMs, std::vector<Out>& out, bool poses = true) {
        if (confirmUntilMs_ != 0 && nowMs >= confirmUntilMs_) {
            confirmUntilMs_ = 0;
            if (!rulesSeen_) mode_ = Mode::Off;
            std::vector<uint32_t> old;
            for (const auto& kv : copies_) if (!kv.second.confirmed) old.push_back(kv.first);
            for (uint32_t id : old) Remove(id, Gone::Ended);
        }
        for (auto& kv : copies_) {
            Copy& c = kv.second;
            if (poses && c.ready && c.confirmed && Mine(c)) SendPoseIfDue(c, nowMs);
        }
        for (size_t i = 0; i < states_.size(); i += kMaxStates) Emit(Msg::State, Encode(states_, i), true);
        states_.clear();
        for (Out& o : out_) out.push_back(std::move(o));
        out_.clear();
    }

    std::vector<Removed> TakeRemoved() { return Take(removed_); }
    std::vector<Answer> TakeAnswers() { return Take(answers_); }
    std::vector<Damage> TakeHits() { return Take(hits_); }
    std::vector<uint32_t> TakeDenied() { return Take(denied_); }
    std::vector<News> TakeNews() { return Take(news_); }

    static bool SameId(const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) if (Lower(a[i]) != Lower(b[i])) return false;
        return true;
    }

private:
    static char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

    template <typename T>
    static std::vector<T> Take(std::vector<T>& from) {
        std::vector<T> out;
        out.swap(from);
        return out;
    }

    void Emit(Msg tag, Bytes payload, bool reliable) {
        out_.push_back(Out{static_cast<uint8_t>(tag), std::move(payload), reliable});
    }

    void Tell(News n) { if (news_.size() < 4000) news_.push_back(std::move(n)); }

    void Remove(uint32_t netId, Gone why, uint8_t reason = 0) {
        auto it = copies_.find(netId);
        if (it == copies_.end()) return;
        const bool mine = Mine(it->second);
        removed_.push_back(Removed{std::move(it->second), mine, why, reason});
        copies_.erase(it);
    }

    uint64_t PoseEvery(const Copy& c) const {
        if (!c.pose.Moving() && c.restSent >= kStopPoses) return kParkedPoseMs;
        return 1000u / static_cast<uint64_t>(c.origin == Origin::Ambient && !c.brisk ? rates_.traffic : rates_.cars);
    }

    void SendPoseIfDue(Copy& c, uint64_t nowMs) {
        const uint64_t sinceDetails = nowMs - c.lastDetailsMs;
        if (c.detailsChanged) { c.newsLeft = kNewsTimes; c.detailsChanged = false; }
        const uint64_t pace = c.newsLeft >= kNewsTimes - kCloseNews + 1 ? kChangedDetailsMs : kLaterNewsMs;
        const bool news = c.newsLeft > 0 && (c.lastDetailsMs == 0 || sinceDetails >= pace);
        if (!news && !PoseDue(c, nowMs)) return;
        const uint64_t every = PoseEvery(c), passed = c.lastSentMs == 0 ? every : nowMs - c.lastSentMs + c.lateMs;
        c.lateMs = passed <= every ? 0 : (std::min)(passed - every, (std::min)(every * 9 / 10, uint64_t{100}));
        c.lastSentMs = nowMs;
        c.restSent = c.pose.Moving() ? 0 : c.restSent + 1;
        const bool details = news || c.lastDetailsMs == 0 || sinceDetails >= kDetailsMs;
        Snapshot s;
        s.netId = c.netId;
        s.epoch = c.epoch;
        s.sequence = ++c.nextSequence;
        s.sentMs = static_cast<uint16_t>(nowMs);
        s.pose = c.pose;
        s.health = c.health;
        s.stateFlags = c.stateFlags;
        s.scenario = c.scenario;
        s.linked = c.linked;
        if (details) {
            c.lastDetailsMs = nowMs;
            if (c.newsLeft > 0) --c.newsLeft;
            if (c.lookLeft > 0) {
                --c.lookLeft;
                s.hasMetadata = true;
                s.metadata = c.metadata;
            }
            if (c.kind == Kind::Vehicle) {
                s.hasSeats = true;
                s.seats = c.seats;
                s.hasDamage = c.hasDamage;
                s.damage = c.damage;
            }
        }
        Emit(Msg::Snapshot, Encode(s), false);
    }

    void ApplyRules(const Rules& r) {
        if (r.generation != generation_ || r.mode == Mode::Off) {
            std::vector<uint32_t> all;
            for (const auto& kv : copies_) all.push_back(kv.first);
            for (uint32_t id : all) Remove(id, Gone::Reset);
            requests_.clear();
            states_.clear();
        }
        rulesSeen_ = true;
        mode_ = r.mode;
        generation_ = r.generation;
        if (mode_ != Mode::Off) states_.push_back(StateItem{0, generation_, StateKind::Ready});  // accepts the offer
        shareAmbient_ = (r.flags & kRulesShareAmbient) != 0;
        cells_ = r.cells;
        const auto fit = [](int hz, int usual, int most) { return hz <= 0 ? usual : (std::max)(5, (std::min)(most, hz)); };
        rates_ = Rates{fit(r.rates.foot, kUsualRates.foot, 60), fit(r.rates.cars, kUsualRates.cars, 60), fit(r.rates.traffic, kUsualRates.traffic, 30)};
        if (r.cellSize > 0) cellSize_ = r.cellSize;
    }

    void ApplyCreate(const Create& m, uint64_t nowMs) {
        Copy* c = Find(m.netId);
        if (c == nullptr) {
            c = &copies_[m.netId];
            c->netId = m.netId;
            c->kind = m.kind;
            c->model = m.model;
            c->heardMs = nowMs;
            Tell(News{m.netId, {}, 0, true});
        } else if (c->ready) {
            // The server forgot that we have it, for example after a new connection.
            states_.push_back(StateItem{m.netId, (std::max)(c->epoch, m.epoch), StateKind::Ready});
        }
        c->confirmed = true;
        // A pose can overtake this message and bring a newer owner. The entity is still valid.
        if (m.epoch < c->epoch) return;
        const bool kept = Mine(*c) && c->epoch == m.epoch;
        c->origin = m.origin;
        SetOwner(*c, m.owner, m.epoch);
        if (kept) return;
        c->pose = m.pose;
        c->health = m.health;
        c->stateFlags = m.stateFlags;
        c->scenario = m.scenario;
        c->linked = m.linked;
        c->trailer = m.trailer;
        if (c->metadata != m.metadata) ++c->lookVersion;
        c->metadata = m.metadata;
        c->seats = PedsOnly(m.seats);
        c->hasDamage = m.hasDamage;
        c->damage = m.damage;
        c->lastPoseMs = nowMs;
    }

    void ApplyTransfer(const Transfer& t) {
        if (t.reason == TransferReason::Denied) denied_.push_back(t.netId);
        Copy* c = Find(t.netId);
        if (c == nullptr) {
            // Our "gone" crossed with this change, so the server discarded it as old. Say it again.
            if (t.reason != TransferReason::Denied) states_.push_back(StateItem{t.netId, t.epoch, StateKind::Gone});
            return;
        }
        if (t.epoch < c->epoch) return;
        c->origin = t.origin;
        if (!SameId(c->owner, t.owner)) Tell(News{t.netId, c->owner, static_cast<uint8_t>(t.reason), false});
        SetOwner(*c, t.owner, t.epoch);
    }

    void SetOwner(Copy& c, const std::string& owner, uint32_t epoch) {
        if (c.epoch != epoch) {
            c.lastSequence = 0;
            c.nextSequence = 0;
            c.lastSentMs = 0;
            c.lastDetailsMs = 0;
            c.playback.Clear();  // another clock
        }
        c.epoch = epoch;
        c.owner = owner;
    }

    void ApplyPermit(const SpawnPermit& p, uint64_t nowMs) {
        auto it = requests_.find(p.requestId);
        if (it == requests_.end()) return;
        const SpawnReq req = it->second;
        requests_.erase(it);
        if (p.result == Permit::Granted) {
            Copy c;
            c.netId = p.netId;
            c.kind = req.kind;
            c.model = req.model;
            c.origin = req.origin;
            c.owner = self_;
            c.epoch = p.epoch;
            c.pose.x = req.x;
            c.pose.y = req.y;
            c.pose.z = req.z;
            c.pose.yaw = req.heading;
            c.health = req.health;
            c.metadata = req.metadata;
            c.trailer = (req.flags & kSpawnTrailer) != 0;
            c.ready = true;
            c.heardMs = nowMs;
            c.lastPoseMs = nowMs;
            copies_[p.netId] = std::move(c);
        }
        answers_.push_back(Answer{req, p});
    }

    void ApplyPose(const Snapshot& s, uint64_t nowMs) {
        Copy* c = Find(s.netId);
        if (c == nullptr || s.epoch < c->epoch || (Mine(*c) && s.epoch == c->epoch)) return;
        // The server already checked it: the notice of the new owner is still on its way.
        if (s.epoch > c->epoch) SetOwner(*c, "?", s.epoch);
        if (s.sequence <= c->lastSequence) return;
        c->lastSequence = s.sequence;
        c->pose = s.pose;
        c->health = s.health;
        c->stateFlags = s.stateFlags;
        c->scenario = s.scenario;
        c->linked = s.linked;
        if (s.hasSeats) c->seats = PedsOnly(s.seats);
        if (s.hasMetadata && c->metadata != s.metadata) { ++c->lookVersion; c->metadata = s.metadata; }
        if (s.hasDamage) { c->hasDamage = true; c->damage = s.damage; }
        c->lastPoseMs = nowMs;
        c->playback.Add(s.pose, s.sentMs, nowMs);
    }

    static std::vector<Seat> PedsOnly(const std::vector<Seat>& seats) {
        std::vector<Seat> out;
        for (const Seat& s : seats) if (s.occupant == 1) out.push_back(s);
        return out;
    }

    std::string self_;
    Mode mode_ = Mode::Off;
    uint32_t generation_ = 0;
    bool shareAmbient_ = false, rulesSeen_ = false;
    int cellSize_ = 160;
    std::vector<Cell> cells_;
    Rates rates_ = kUsualRates;
    std::map<uint32_t, Copy> copies_;
    std::map<uint32_t, SpawnReq> requests_;
    std::vector<Out> out_;
    std::vector<StateItem> states_;
    std::vector<Removed> removed_;
    std::vector<Answer> answers_;
    std::vector<Damage> hits_;
    std::vector<uint32_t> denied_;
    std::vector<News> news_;
    uint32_t nextRequest_ = 0;
    uint64_t confirmUntilMs_ = 0;
};

/// What to do with something that this game generated on its own.
enum class LocalUse { Leave, Register, Remove };

struct LocalSeen {
    bool registered = false;     // already in the table
    bool busy = false;           // a player inside, or a script needs it
    bool apart = false;          // a train or an animal: each game keeps its own
    bool ownCell = false;
    bool empty = false;          // in this dimension there has to be nothing of its kind
    double meters = 0.0;
};

/// Only the holder of a map cell registers what its game creates there. The others make room for the copies.
/// Without anybody near to see it, nothing is registered and nothing is removed.
inline LocalUse DecideLocal(bool shareAmbient, const LocalSeen& s, double registerMeters, double removeMeters) {
    if (s.empty && !s.registered && !s.busy) return s.meters <= removeMeters ? LocalUse::Remove : LocalUse::Leave;
    if (!shareAmbient || s.registered || s.busy || s.apart) return LocalUse::Leave;
    if (s.ownCell) return s.meters <= registerMeters ? LocalUse::Register : LocalUse::Leave;
    return s.meters <= removeMeters ? LocalUse::Remove : LocalUse::Leave;
}

/// The game makes more than can be shared: on a highway it wanted 250 cars and there was room for 90. What did not fit was seen by
/// one player only, and cost its frames. So the game is asked for fewer while something is waiting for room, and for all of them again
/// when nothing is.
class Crowd {
public:
    static constexpr double kLeast = 0.35, kDown = 0.06, kUp = 0.03;
    static constexpr int kMany = 4;
    static constexpr uint64_t kEveryMs = 1000;

    /// @param waiting how many of this game are near and have no room in the server.
    void Step(int waiting, uint64_t nowMs) {
        if (nowMs < nextMs_) return;
        nextMs_ = nowMs + kEveryMs;
        if (waiting >= kMany) share_ = (std::max)(kLeast, share_ - kDown);
        else if (waiting == 0) share_ = (std::min)(1.0, share_ + kUp);
    }
    void Forget() { share_ = 1.0; }
    /// Of what the game would make by itself.
    double Share() const { return share_; }

private:
    double share_ = 1.0;
    uint64_t nextMs_ = 0;
};

/// A player can be revived only while the game still runs scripts for the dead player.
class ReviveWindow {
public:
    static constexpr uint64_t kOfferMs = 3500;       // the server accepts up to 4 s
    static constexpr uint64_t kAnswerMs = 2500;
    enum class Outcome { None, Revived, TooLate };

    void See(int32_t health, uint64_t nowMs) {
        const bool dead = health <= 0;
        if (dead && !dead_) diedMs_ = nowMs;
        if (!dead && dead_ && askedMs_ != 0) outcome_ = Outcome::Revived;
        dead_ = dead;
        if (!dead) askedMs_ = 0;
        else if (askedMs_ != 0 && nowMs - askedMs_ > kAnswerMs) { askedMs_ = 0; outcome_ = Outcome::TooLate; }
    }
    bool Offer(uint64_t nowMs) const { return dead_ && askedMs_ == 0 && nowMs - diedMs_ <= kOfferMs; }
    void Asked(uint64_t nowMs) { askedMs_ = nowMs; }
    Outcome Take() { const Outcome o = outcome_; outcome_ = Outcome::None; return o; }

private:
    bool dead_ = false;
    uint64_t diedMs_ = 0, askedMs_ = 0;
    Outcome outcome_ = Outcome::None;
};

}  // namespace scarlett::ent
