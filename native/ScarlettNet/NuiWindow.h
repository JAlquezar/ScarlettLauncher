// SPDX-License-Identifier: Apache-2.0
// The pages in a window over the game, for when they cannot go inside its frame: while it loads, or if the way in fails.
// The clicks go through it and it never comes to the front. One thread makes it and moves it.
#pragma once

#include "NuiPicture.h"

namespace scarlett::nui {

class PageWindow {
public:
    PageWindow() = default;
    ~PageWindow() { Destroy(); }
    PageWindow(const PageWindow&) = delete;
    PageWindow& operator=(const PageWindow&) = delete;

    /// Draws what is new, right above the game and below whatever covers it.
    bool Draw(PictureSource& source, HWND game) {
        RECT r{};
        POINT at{0, 0};
        if (!game || IsIconic(game) || !IsWindowVisible(game) || !GetClientRect(game, &r) || r.right <= 0 || !ClientToScreen(game, &at) || !Make()) { Hide(); return false; }
        bool fresh = false, any = false;
        RECT dirty{};
        source.Borrow([&](const PictureReader& p, uint32_t generation) {
            if (!Canvas(p, generation)) return;
            any = true;
            LONG top = LONG(height_), bottom = 0;
            for (uint32_t s = 0; s < StripsOf(height_); ++s) {
                if (!p.StripIsNew(s, seen_)) continue;
                const uint32_t from = s * kStripRows, to = (std::min)(height_, from + kStripRows);
                std::memcpy(bits_ + size_t(from) * width_ * 4, p.Pixels() + size_t(from) * p.Head()->stride, size_t(to - from) * width_ * 4);
                top = (std::min)(top, LONG(from));
                bottom = (std::max)(bottom, LONG(to));
            }
            seen_ = p.Number();
            fresh = bottom > top;
            dirty = {0, top, LONG(width_), bottom};
        });
        if (!any) { Hide(); return false; }
        if (fresh || !shown_ || at.x != at_.x || at.y != at_.y) {
            SIZE size{LONG(width_), LONG(height_)};
            POINT zero{0, 0};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            UPDATELAYEREDWINDOWINFO u{};
            u.cbSize = sizeof(u);
            u.pptDst = &at;
            u.psize = &size;
            u.hdcSrc = dc_;
            u.pptSrc = &zero;
            u.pblend = &blend;
            u.dwFlags = ULW_ALPHA;
            if (shown_ && fresh) u.prcDirty = &dirty;
            UpdateLayeredWindowIndirect(window_, &u);
            at_ = at;
        }
        const HWND above = GetWindow(game, GW_HWNDPREV);
        if (!shown_ || above != window_) SetWindowPos(window_, above && above != window_ ? above : HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
        shown_ = true;
        return true;
    }
    void Hide() { if (shown_) { ShowWindow(window_, SW_HIDE); shown_ = false; } }
    bool Shown() const { return shown_; }
    HWND Handle() const { return window_; }
    void Destroy() {
        if (window_) DestroyWindow(window_);
        window_ = nullptr;
        shown_ = false;
        if (dc_) DeleteDC(dc_);
        if (bitmap_) DeleteObject(bitmap_);
        dc_ = nullptr;
        bitmap_ = nullptr;
        bits_ = nullptr;
        generation_ = ~0u;
    }
    static void Pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }

private:
    bool Make() {
        if (window_) return true;
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"ScarlettPages";
        RegisterClassW(&wc);
        window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        return window_ != nullptr;
    }
    bool Canvas(const PictureReader& p, uint32_t generation) {
        if (bits_ && generation == generation_) return true;
        if (dc_) DeleteDC(dc_);
        if (bitmap_) DeleteObject(bitmap_);
        width_ = p.Head()->width;
        height_ = p.Head()->height;
        BITMAPINFO b{};
        b.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(width_), -LONG(height_), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        dc_ = CreateCompatibleDC(nullptr);
        bitmap_ = CreateDIBSection(dc_, &b, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits_), nullptr, 0);
        if (!bitmap_) return false;
        SelectObject(dc_, bitmap_);
        generation_ = generation;
        seen_ = 0;
        return true;
    }

    HWND window_ = nullptr;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    uint8_t* bits_ = nullptr;
    uint32_t width_ = 0, height_ = 0, seen_ = 0, generation_ = ~0u;
    POINT at_{};
    bool shown_ = false;
};

}  // namespace scarlett::nui
