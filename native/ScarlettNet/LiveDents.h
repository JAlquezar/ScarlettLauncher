// SPDX-License-Identifier: Apache-2.0
// The dents of the vehicles. Whoever simulates a vehicle looks now and then at how its body is and tells it when it changed; the
// copies are bent until they are equal, and repaired when their original was. What a copy gets on its own does not stay.
#pragma once

#include "GameShape.h"
#include "LiveCars.h"
#include "LiveShape.h"

#include <memory>

namespace scarlett::live {

class Dents {
public:
    static constexpr uint64_t kDrivenMs = 500, kNearMs = 1500, kFarMs = 6000, kBetweenReadsMs = 60, kBetweenWritesMs = 100, kSettleMs = 1000, kStrangeMs = 3000, kPieceMs = 25, kBetweenFixesMs = 15000;
    static constexpr double kNearMeters = 60.0, kNewsMm = 5.0, kStrangeMm = 12.0;
    static constexpr int kTries = 4, kFixes = 3;

    struct Stats { uint32_t told = 0, heard = 0, bent = 0, repaired = 0, failed = 0; };

    /// One vehicle in each call at the most: the one that has waited longest.
    void Sample(uintptr_t base, uint64_t now, const abi::Vec3& me, const std::vector<CarView>& cars, std::vector<ShapePart>& out) {
        Car* due = nullptr;
        const CarView* which = nullptr;
        for (const CarView& v : cars) {
            if (!v.mine || !v.vehicle.IsValid()) continue;
            Car& c = Of(v, now, true);
            if (v.driven) c.news = false;
            if (c.news || now < c.nextMs || (due != nullptr && c.nextMs >= due->nextMs)) continue;
            due = &c;
            which = &v;
        }
        if (due == nullptr || now < readMs_ || now < tellMs_) return;
        readMs_ = now + kBetweenReadsMs;
        due->nextMs = now + (which->driven ? kDrivenMs : Near(base, me, which->vehicle) ? kNearMs : kFarMs);
        Shape s;
        if (abi::IsEntityDead(base, which->vehicle) || !Read(base, which->vehicle, s)) return;
        if (Shape::Apart(s, due->known) <= kNewsMm && Shape::SameLost(s, due->known)) return;
        due->known = s;
        due->version = due->version == 0 ? FirstSeq(now) : due->version + 1;
        // The server takes so many pieces a second, and one that it refuses is a car that stays smooth for the rest.
        for (ShapePart& p : Split(which->netId, due->version, s)) { out.push_back(std::move(p)); tellMs_ = (std::max)(tellMs_, now) + kPieceMs; }
        ++stats_.told;
    }

    void Tell(const ShapePart& p, uint64_t now) {
        Car& c = cars_[p.netId];
        c.seenMs = now;
        Shape s;
        if (!c.join.Add(p, s)) return;
        // It has something again that it had lost, or it is like new: somebody repaired the real one.
        c.mended = c.heard && ((s.Whole() && !c.known.Whole()) || Shape::MoreLost(c.known, s));
        c.known = std::move(s);
        c.heard = c.news = true;
        c.done = c.repaired = false;
        c.tries = c.fixes = 0;
        c.nextMs = now;
        ++stats_.heard;
    }

    /// @param repaired copies that have just been made whole: doors, windows and the rest have to be given again
    void Play(uintptr_t base, uint64_t now, const abi::Vec3& me, const std::vector<CarView>& cars, std::vector<uint32_t>& repaired) {
        for (const CarView& v : cars) {
            if (!v.vehicle.IsValid()) continue;
            if (v.mine) { Inherit(base, now, v, repaired); continue; }
            Car& c = Of(v, now, false);
            c.news = false;
            if (now < c.nextMs || now < writeMs_ || abi::IsEntityDead(base, v.vehicle)) continue;
            if (!c.done) { writeMs_ = now + kBetweenWritesMs; Bend(base, now, v, c, repaired); }
            else if (now >= readMs_) { readMs_ = now + kBetweenReadsMs; Watch(base, now, me, v, c, repaired); }
        }
        for (auto it = cars_.begin(); it != cars_.end();) it = now - it->second.seenMs > 30000 ? cars_.erase(it) : std::next(it);
    }

    void Clear() { cars_.clear(); }
    Stats& Numbers() { return stats_; }

private:
    struct Car {
        NativeHandle vehicle{};
        bool mine = false, heard = false;
        Shape known;                       // what everybody knows of it
        uint32_t version = 0;
        ShapeJoin join;
        // Copies
        bool done = false, repaired = false, based = false, mended = false;
        bool news = false;                 // of one that waited alone and that is moved from here now
        bool owed = false;                 // it lacks something that its original has, and it was not a good moment to repair it
        Shape base;                        // how it stayed after bending it: the game moves the points a little by itself
        uint64_t seenMs = 0, nextMs = 0, strangeMs = 0, fixedMs = 0;
        int tries = 0, fixes = 0;
    };

    Car& Of(const CarView& v, uint64_t now, bool mine) {
        Car& c = cars_[v.netId];
        c.seenMs = now;
        if (c.vehicle != v.vehicle || c.mine != mine) {
            // Another body, or another one in charge. A new copy that nobody has bent has nothing to be done.
            c.done = mine || (c.vehicle == v.vehicle ? c.done : !c.heard);
            c.based = c.repaired = c.owed = false;
            c.tries = c.fixes = 0;
            c.strangeMs = 0;
            c.nextMs = now + kSettleMs;
        }
        c.vehicle = v.vehicle;
        c.mine = mine;
        return c;
    }

    static bool Near(uintptr_t base, const abi::Vec3& me, NativeHandle h) { return Apart(abi::GetEntityCoords(base, h, true), me.x, me.y, me.z) < kNearMeters; }

    bool Read(uintptr_t base, NativeHandle h, Shape& s) {
        if (!game::ReadBodywork(base, h, *raw_)) return false;
        s = Shape{};
        s.points.resize(raw_->points);
        for (uint32_t i = 0; i < raw_->points; ++i) {
            const float* p = raw_->at[i];
            for (int k = 0; k < 3; ++k) if (!(std::fabs(p[k]) < 32.0f)) return false;
            s.points[i] = Shape::Point{Mm(p[0]), Mm(p[1]), Mm(p[2])};
        }
        s.groups.assign(raw_->group, raw_->group + raw_->groups);
        s.loose.assign(raw_->part, raw_->part + raw_->loose);
        return true;
    }
    static int16_t Mm(float v) { return static_cast<int16_t>(std::lround(v * 1000.0f)); }

    bool Write(uintptr_t base, NativeHandle h, const Shape& s) {
        raw_->points = static_cast<uint32_t>(s.points.size());
        raw_->groups = static_cast<uint32_t>(s.groups.size());
        raw_->loose = static_cast<uint32_t>(s.loose.size());
        for (size_t i = 0; i < s.points.size(); ++i) {
            const Shape::Point& p = s.points[i];
            float* at = raw_->at[i];
            at[0] = at[3] = p.x * 0.001f; at[1] = p.y * 0.001f; at[2] = p.z * 0.001f;
        }
        std::copy(s.groups.begin(), s.groups.end(), raw_->group);
        std::copy(s.loose.begin(), s.loose.end(), raw_->part);
        return game::WriteBodywork(base, h, *raw_);
    }

    /// A copy bumps into things that only exist here, and loses parts that its original keeps. It gets them back, but making a
    /// vehicle whole and breaking it again is seen: only at rest, and not again and again.
    static bool MayFix(uintptr_t base, uint64_t now, const CarView& v, const Car& c) {
        const abi::Vec3 s = abi::GetEntityVelocity(base, v.vehicle);
        return (c.fixedMs == 0 || now - c.fixedMs >= kBetweenFixesMs) && std::hypot(s.x, s.y) < 1.0f;
    }

    void Repair(uintptr_t base, uint64_t now, const CarView& v, Car& c, std::vector<uint32_t>& repaired) {
        c.fixedMs = now;
        c.mended = c.owed = false;
        abi::SetVehicleFixed(base, v.vehicle);
        repaired.push_back(v.netId);
        ++stats_.repaired;
    }

    void Bend(uintptr_t base, uint64_t now, const CarView& v, Car& c, std::vector<uint32_t>& repaired) {
        const auto finish = [&] { c.done = true; c.based = false; c.strangeMs = 0; c.nextMs = now + kSettleMs; };
        Shape is;
        const bool read = Read(base, v.vehicle, is);
        c.owed = read && !c.repaired && (c.known.Whole() ? !is.Whole() : Shape::MoreLost(is, c.known));
        if (c.owed && (c.mended || MayFix(base, now, v, c))) {
            Repair(base, now, v, c, repaired);
            c.repaired = true;
            c.nextMs = now + 200;          // the game needs a moment to put everything back
            return;
        }
        if (c.known.points.empty() || (read && Shape::Apart(is, c.known) <= kNewsMm && Shape::SameLost(is, c.known))) { finish(); return; }
        if (Write(base, v.vehicle, c.known)) { ++stats_.bent; finish(); return; }
        ++stats_.failed;
        if (++c.tries >= kTries) finish();
        else c.nextMs = now + 1000ull * c.tries;
    }

    /// One that waited alone is like new in the game of whoever makes it again. What has happened to it here since then counts more.
    void Inherit(uintptr_t base, uint64_t now, const CarView& v, std::vector<uint32_t>& repaired) {
        const auto it = cars_.find(v.netId);
        if (it == cars_.end() || !it->second.news || v.driven) return;
        Car& c = Of(v, now, true);
        if (now < c.nextMs || now < writeMs_) return;
        writeMs_ = now + kBetweenWritesMs;
        Shape is;
        if (abi::IsEntityDead(base, v.vehicle) || (Read(base, v.vehicle, is) && Shape::MoreLost(is, c.known))) { c.news = false; return; }
        c.done = false;
        c.repaired = true;  // it is only bent
        Bend(base, now, v, c, repaired);
        c.news = !c.done;
    }

    /// A bump that only this game saw. If its original has it too, the news arrives before the time is over.
    void Watch(uintptr_t base, uint64_t now, const abi::Vec3& me, const CarView& v, Car& c, std::vector<uint32_t>& repaired) {
        const bool close = Near(base, me, v.vehicle);
        c.nextMs = now + (close ? kNearMs : kFarMs);
        Shape is;
        if (!close || !Read(base, v.vehicle, is)) return;
        if (c.owed && MayFix(base, now, v, c)) {
            Repair(base, now, v, c, repaired);
            c.done = false;
            c.repaired = true;
            c.nextMs = now + 200;
            return;
        }
        if (!c.based) { c.base = is; c.based = true; return; }
        if (Shape::Apart(is, c.base) <= kStrangeMm && !Shape::MoreLost(is, c.base)) { c.strangeMs = 0; return; }
        if (c.strangeMs == 0) { c.strangeMs = now; return; }
        if (now - c.strangeMs < kStrangeMs) return;
        c.strangeMs = 0;
        const bool whole = c.known.points.empty() || Shape::MoreLost(is, c.known);
        if (whole && !MayFix(base, now, v, c)) return;
        if (++c.fixes > kFixes) { c.base = is; return; }  // something here bends it again and again
        c.based = false;
        c.nextMs = now + kSettleMs;
        if (whole) Repair(base, now, v, c, repaired);
        if (!c.known.points.empty()) { c.done = false; c.repaired = true; c.nextMs = now + 200; }
    }

    std::unique_ptr<game::Bodywork> raw_ = std::make_unique<game::Bodywork>();
    std::map<uint32_t, Car> cars_;
    Stats stats_;
    uint64_t readMs_ = 0, writeMs_ = 0, tellMs_ = 0;
};

}  // namespace scarlett::live
