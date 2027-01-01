// SPDX-License-Identifier: Apache-2.0
// The movements of the resources that this computer has read. A long one takes a while, so it is done in a thread of its own; the game only asks.
#pragma once

#include "MotionFile.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

namespace scarlett::motion {

class Shelf {
public:
    /// The content with that digest, from any thread.
    using Open = std::function<bool(const std::string& sha, uint64_t bytes, std::vector<uint8_t>& out)>;
    static constexpr size_t kMostBytes = 96u << 20, kMostWaiting = 64;
    /// Without one and without a reason, it is being read.
    struct Said { std::shared_ptr<const Motion> motion; std::string why; };

    Shelf() = default;
    Shelf(const Shelf&) = delete;
    Shelf& operator=(const Shelf&) = delete;
    /// As in SoundShelf.h: when the process ends its threads are already gone.
    ~Shelf() { if (thread_.joinable()) thread_.detach(); }

    void Use(Open open) { open_ = std::move(open); }

    Said Ask(const std::string& sha, uint64_t bytes) {
        std::lock_guard<std::mutex> lock(mu_);
        if (const auto it = kept_.find(sha); it != kept_.end()) {
            it->second.used = ++turn_;
            return it->second.said;
        }
        if (bytes > kMostText) return {nullptr, "it is bigger than " + std::to_string(kMostText >> 20) + " MB"};
        if (jobs_.size() >= kMostWaiting) return {nullptr, "too many movements were asked for at once"};
        kept_[sha].used = ++turn_;
        jobs_.push_back({sha, bytes});
        try { if (!thread_.joinable()) thread_ = std::thread([this] { Work(); }); }
        catch (const std::system_error&) { jobs_.pop_back(); kept_.erase(sha); return {nullptr, "this computer cannot read it now"}; }
        wake_.notify_one();
        return {};
    }
    /// Out of the server.
    void Clear() { std::lock_guard<std::mutex> lock(mu_); jobs_.clear(); kept_.clear(); }

private:
    struct Job { std::string sha; uint64_t bytes; };
    struct Kept { Said said; uint64_t used = 0; };

    void Work() {
        std::unique_lock<std::mutex> lock(mu_);
        for (;;) {
            if (jobs_.empty()) { wake_.wait(lock); continue; }
            const Job job = std::move(jobs_.front());
            jobs_.pop_front();
            lock.unlock();
            Said said;
            std::vector<uint8_t> data;
            if (!open_ || !open_(job.sha, job.bytes, data)) said.why = "it is not in this computer yet";
            else said.motion = Motion::Read({reinterpret_cast<const char*>(data.data()), data.size()}, said.why);
            lock.lock();
            const auto it = kept_.find(job.sha);
            if (it == kept_.end()) continue;  // nobody waits for it any more
            if (said.motion && !Room(said.motion->Bytes())) said = {nullptr, "there are too many long movements open at once"};
            it->second.said = std::move(said);
        }
    }
    /// The ones that nobody uses go first, from the oldest.
    bool Room(size_t bytes) {
        size_t all = bytes;
        for (const auto& k : kept_) if (k.second.said.motion) all += k.second.said.motion->Bytes();
        while (all > kMostBytes) {
            auto old = kept_.end();
            for (auto it = kept_.begin(); it != kept_.end(); ++it)
                if (it->second.said.motion && it->second.said.motion.use_count() == 1 && (old == kept_.end() || it->second.used < old->second.used)) old = it;
            if (old == kept_.end()) return false;
            all -= old->second.said.motion->Bytes();
            kept_.erase(old);
        }
        return true;
    }

    std::mutex mu_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::map<std::string, Kept> kept_;
    uint64_t turn_ = 0;
    Open open_;
    std::thread thread_;
};

}  // namespace scarlett::motion
