// SPDX-License-Identifier: Apache-2.0
// The sounds that are open: they are read and looked at in a thread of their own, because the one of the game does not wait for the disk.
// The same file is only once, however many times it sounds.
#pragma once

#include "SoundFile.h"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace scarlett::sound {

class Shelf {
public:
    /// The content with that digest, from any thread.
    using Open = std::function<bool(const std::string& sha, uint64_t bytes, std::vector<uint8_t>& out)>;
    struct Ready { int64_t ticket = 0; std::shared_ptr<const Clip> clip; std::string why; };
    static constexpr size_t kMostBytes = 64u << 20, kMostWaiting = 64;

    Shelf() = default;
    Shelf(const Shelf&) = delete;
    Shelf& operator=(const Shelf&) = delete;
    /// As in PackageStore: when the process ends its threads are already gone.
    ~Shelf() { if (thread_.joinable()) thread_.detach(); }

    void Use(Open open) { open_ = std::move(open); }
    bool Want(int64_t ticket, std::string sha, uint64_t bytes) {
        std::lock_guard<std::mutex> lock(mu_);
        if (jobs_.size() >= kMostWaiting) return false;
        jobs_.push_back({ticket, std::move(sha), bytes});
        try { if (!thread_.joinable()) thread_ = std::thread([this] { Work(); }); }
        catch (const std::system_error&) { jobs_.pop_back(); return false; }
        wake_.notify_one();
        return true;
    }
    std::vector<Ready> Take() { std::lock_guard<std::mutex> lock(mu_); return std::exchange(ready_, {}); }
    /// Out of the server: what is not sounding is let go.
    void Clear() { std::lock_guard<std::mutex> lock(mu_); jobs_.clear(); ready_.clear(); kept_.clear(); }

private:
    struct Job { int64_t ticket; std::string sha; uint64_t bytes; };
    struct Kept { std::shared_ptr<const Clip> clip; uint64_t used = 0; };
    std::mutex mu_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::vector<Ready> ready_;
    std::map<std::string, Kept> kept_;
    uint64_t turn_ = 0;
    Open open_;
    std::thread thread_;

    void Work() {
        std::unique_lock<std::mutex> lock(mu_);
        for (;;) {
            if (jobs_.empty()) { wake_.wait(lock); continue; }
            const Job job = std::move(jobs_.front());
            jobs_.pop_front();
            Ready r;
            r.ticket = job.ticket;
            if (const auto it = kept_.find(job.sha); it != kept_.end()) { it->second.used = ++turn_; r.clip = it->second.clip; ready_.push_back(std::move(r)); continue; }
            lock.unlock();
            std::vector<uint8_t> data;
            auto clip = std::make_shared<Clip>();
            if (job.bytes > kMostFileBytes) r.why = "it is bigger than " + std::to_string(kMostFileBytes >> 20) + " MB";
            else if (!open_ || !open_(job.sha, job.bytes, data)) r.why = "it is not in this computer yet";
            else r.why = Read(data, *clip);
            lock.lock();
            if (r.why.empty() && !Room(clip->Bytes())) r.why = "there are too many big sounds open at once";
            if (r.why.empty()) { r.clip = clip; kept_[job.sha] = {clip, ++turn_}; }
            ready_.push_back(std::move(r));
        }
    }
    /// The ones that nobody hears go first, from the oldest.
    bool Room(size_t bytes) {
        size_t all = bytes;
        for (const auto& k : kept_) all += k.second.clip->Bytes();
        while (all > kMostBytes) {
            auto old = kept_.end();
            for (auto it = kept_.begin(); it != kept_.end(); ++it) if (it->second.clip.use_count() == 1 && (old == kept_.end() || it->second.used < old->second.used)) old = it;
            if (old == kept_.end()) return false;
            all -= old->second.clip->Bytes();
            kept_.erase(old);
        }
        return true;
    }
};

}  // namespace scarlett::sound
