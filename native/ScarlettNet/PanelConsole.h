// SPDX-License-Identifier: Apache-2.0
// The last lines of the log, for the console of the panel. Any thread leaves them; nothing here touches the disk.
#pragma once

#include "PanelText.h"

#include <windows.h>

#include <deque>
#include <mutex>
#include <string>

namespace scarlett::panel {

class Console {
public:
    static constexpr size_t kLines = 800, kLongest = 1200, kAtOnce = 200;

    /// @param kind  "log", or "told" for what the player was told on the screen
    void Push(const std::string& text, const char* kind = "log") {
        SYSTEMTIME t{};
        GetLocalTime(&t);
        char at[16];
        std::snprintf(at, sizeof(at), "%02u:%02u:%02u", t.wHour, t.wMinute, t.wSecond);
        std::lock_guard<std::mutex> lock(mu_);
        lines_.push_back({at, kind, text.substr(0, kLongest)});
        ++last_;
        if (lines_.size() > kLines) lines_.pop_front();
    }

    /// The ones after that number, as a list for the page. Nothing when there are none.
    std::string After(uint64_t& seen) const {
        std::lock_guard<std::mutex> lock(mu_);
        const uint64_t first = last_ - lines_.size();
        if (seen < first || seen > last_) seen = first;
        if (seen == last_) return {};
        std::string out = "[";
        for (size_t n = 0; seen < last_ && n < kAtOnce; ++n, ++seen) {
            const Entry& e = lines_[size_t(seen - first)];
            out += std::string(n > 0 ? "," : "") + "[\"" + e.at + "\",\"" + e.kind + "\"," + Quote(e.text) + "]";
        }
        return out + "]";
    }

private:
    struct Entry { std::string at, kind, text; };
    mutable std::mutex mu_;
    std::deque<Entry> lines_;
    uint64_t last_ = 0;
};

}  // namespace scarlett::panel
