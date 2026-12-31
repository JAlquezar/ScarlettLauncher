// SPDX-License-Identifier: Apache-2.0
// What the plugin draws by itself (names, notices, menus) on its way to the frame of the game. Its own window stays under a game that shows its
// frames without Windows in between, so nobody saw it; inside of the frame it is always seen, under the pages of the resources.
#pragma once

#include "NuiPicture.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

namespace scarlett::ui {

class OwnPicture final : public nui::PictureSource {
public:
    static constexpr ULONGLONG kLastsMs = 400;  // the thread that draws says it again each 33 ms: if it stops, nothing stays painted

    /// @param pixels  BGRA with the colour already multiplied, a row after the other
    void Show(const uint32_t* pixels, int width, int height) {
        if (!pixels || width <= 0 || height <= 0) return;
        const uint32_t w = uint32_t(width), h = uint32_t(height);
        if (!writer_.Attached() || w != width_ || h != height_) {
            std::lock_guard<std::mutex> lock(mu_);  // whoever reads has it in their hands only with the lock
            room_.assign(nui::PictureBytes(w, h) + 64, 0);
            auto* head = reinterpret_cast<nui::PictureHead*>((reinterpret_cast<uintptr_t>(room_.data()) + 63) & ~uintptr_t(63));
            nui::FormatPicture(head, w, h);
            writer_.Attach(head);
            reader_.Attach(head);
            width_ = w;
            height_ = h;
            ++generation_;
        }
        writer_.Publish(reinterpret_cast<const uint8_t*>(pixels), size_t(w) * 4);
        until_.store(GetTickCount64() + kLastsMs, std::memory_order_release);
    }
    void Clear() { until_.store(0, std::memory_order_release); }
    bool Seen() const { return GetTickCount64() < until_.load(std::memory_order_acquire); }

    bool Borrow(const std::function<void(const nui::PictureReader&, uint32_t)>& use) override {
        if (!Seen()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        if (!reader_.Attached()) return false;
        reader_.Take();
        use(reader_, generation_);
        return true;
    }

private:
    std::mutex mu_;
    std::vector<uint8_t> room_;
    nui::PictureWriter writer_;  // only the thread that draws
    nui::PictureReader reader_;
    uint32_t width_ = 0, height_ = 0, generation_ = 0;
    std::atomic<ULONGLONG> until_{0};
};

}  // namespace scarlett::ui
