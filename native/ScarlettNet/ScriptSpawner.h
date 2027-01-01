// SPDX-License-Identifier: Apache-2.0
// Vehicles, objects and people that a script asks for. The game takes several frames to make each one, and keeps the result in a cell
// that it uses again later: the answer is only good if it is an entity that nobody has and with the model that was asked for.
#pragma once

#include "GameCalls.h"
#include "GameRoom.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace scarlett::script {

enum class SpawnKind : uint8_t { Vehicle, Ped, Object };

struct SpawnOrder { SpawnKind kind = SpawnKind::Vehicle; uint64_t model = 0; float x = 0, y = 0, z = 0, heading = 0; bool shared = false; };
struct SpawnAnswer { enum State : uint8_t { Waiting, Made, Failed } state = Waiting; abi::NativeHandle entity{}; std::string why; };

class Spawner {
public:
    using Made = std::vector<std::pair<SpawnOrder, abi::NativeHandle>>;
    static constexpr size_t kMaxWaiting = 32;
    static constexpr uint64_t kPatienceMs = 8000, kKeepMs = 30000;

    /// Zero when there are too many.
    uint64_t Ask(const SpawnOrder& order, uint64_t now) {
        if (jobs_.size() >= kMaxWaiting) return 0;
        Job j;
        j.order = order;
        j.since = now;
        jobs_.emplace(++last_, std::move(j));
        return last_;
    }

    /// An answer is given once.
    SpawnAnswer Answer(uint64_t ticket) {
        const auto it = jobs_.find(ticket);
        if (it == jobs_.end()) return Fail("it is not known");
        SpawnAnswer a = it->second.answer;
        if (a.state != SpawnAnswer::Waiting) jobs_.erase(it);
        return a;
    }

    /// Nobody waits for it any more: what comes out of it is deleted.
    void Drop(uint64_t ticket) {
        const auto it = jobs_.find(ticket);
        if (it != jobs_.end()) it->second.dropped = true;
    }

    /// From the script of the game that may create, which is not every one: without its type nothing begins.
    void Step(uintptr_t base, int32_t taskType, uint64_t now, const std::function<bool(abi::NativeHandle)>& taken, Made& made) {
        for (auto it = jobs_.begin(); it != jobs_.end();) {
            Job& j = it->second;
            if (j.answer.state == SpawnAnswer::Waiting) Advance(j, base, taskType, now, taken, made);
            const bool late = j.answer.state != SpawnAnswer::Waiting && now > j.since + kKeepMs;
            if (j.answer.state != SpawnAnswer::Waiting && (j.dropped || late)) {
                if (j.answer.state == SpawnAnswer::Made) Delete(base, j.order.kind, j.answer.entity);
                it = jobs_.erase(it);
            } else ++it;
        }
    }

    size_t Waiting() const { return jobs_.size(); }
    void Clear() { for (auto& kv : jobs_) kv.second.dropped = true; }

    static void Delete(uintptr_t base, SpawnKind kind, abi::NativeHandle h) {
        if (!h.IsValid() || !abi::DoesEntityExist(base, h)) return;
        if (kind == SpawnKind::Vehicle) abi::SafeDeleteVehicle(base, h);
        else if (kind == SpawnKind::Ped) abi::SafeDeletePed(base, h);
        else { alignas(16) abi::NativeHandle gone = h; game::DeleteObject(base, &gone); }
    }

private:
    struct Job { SpawnOrder order; SpawnAnswer answer; uint64_t since = 0, task = 0; int tries = 0; bool dropped = false, full = false; };

    static SpawnAnswer Fail(std::string why) { SpawnAnswer a; a.state = SpawnAnswer::Failed; a.why = std::move(why); return a; }

    static void Advance(Job& j, uintptr_t base, int32_t taskType, uint64_t now, const std::function<bool(abi::NativeHandle)>& taken, Made& made) {
        const SpawnOrder& o = j.order;
        if (j.dropped && j.task == 0) { j.answer = Fail("nobody waits for it"); return; }
        if (now > j.since + kPatienceMs) { j.answer = Fail(j.task ? "the game did not make it" : j.full ? "the game has no room for more" : "the game did not load its model"); return; }
        if (j.task == 0) {
            const room::Room& room = room::TheRoom();
            j.full = !(o.kind == SpawnKind::Vehicle ? room.ForCar(room::For::Script) : o.kind == SpawnKind::Ped ? room.ForPerson(room::For::Script) : room.ForThing(room::For::Script));
            if (j.full) return;
            abi::RequestModel64(base, o.model);
            if (taskType < 0 || !abi::HasModelLoaded64(base, o.model)) return;
            if (o.kind == SpawnKind::Vehicle) j.task = abi::CreateVehicleAsync(base, o.model, o.x, o.y, o.z, o.heading, taskType);
            else if (o.kind == SpawnKind::Ped) j.task = abi::CreatePedOutfitAsync(base, o.model, o.x, o.y, o.z, o.heading, taskType);
            else j.task = abi::CreateObjectAsync(base, o.model, o.x, o.y, o.z, taskType);
            if (j.task == 0) j.answer = Fail("the game does not make that model as this kind of thing");
            return;
        }
        abi::NativeHandle h{};
        uint8_t state = 0;
        if (!abi::ReadCompletedPedTask(base, j.task, h, state)) {
            if (state == 6 || state == 7) j.answer = Fail("the game refused it");
            return;
        }
        if (!h.IsValid() || taken(h) || !abi::DoesEntityExist(base, h) || abi::GetEntityModel(base, h) != o.model) {
            // The cell already held the answer of somebody else.
            j.task = 0;
            if (++j.tries >= 3) j.answer = Fail("the game lost it");
            return;
        }
        abi::SetEntityAsMissionEntity(base, h, true, true);
        if (o.kind == SpawnKind::Object) abi::SetEntityHeading(base, h, o.heading);
        j.answer.state = SpawnAnswer::Made;
        j.answer.entity = h;
        if (!j.dropped) made.emplace_back(o, h);
    }

    std::map<uint64_t, Job> jobs_;
    uint64_t last_ = 0;
};

}  // namespace scarlett::script
