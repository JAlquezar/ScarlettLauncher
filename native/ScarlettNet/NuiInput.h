// SPDX-License-Identifier: Apache-2.0
// The keyboard and the mouse, from the window of the game to the page that holds them. The game never loses its place in
// front: its messages are read on the way, in its own thread. The emergency key is looked at here and in another thread.
#pragma once

#include "InputBlocker.h"
#include "NuiFocus.h"
#include "NuiLink.h"
#include "NuiPhoneKeys.h"

#include <atomic>
#include <functional>

namespace scarlett::nui {

/// Shift and Escape together: the player takes the control back, whatever the page or its resource want.
constexpr int kEmergencyKey = VK_ESCAPE, kEmergencyWith = VK_SHIFT;

/// The window of the game: the biggest one of this process that is not ours.
/// Coordinates in the unit of the window of the game, whatever the scale of each monitor and whatever thread asks.
class InUnitsOf {
public:
    explicit InUnitsOf(HWND w) : was_(w ? SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(w)) : nullptr) {}
    ~InUnitsOf() { if (was_) SetThreadDpiAwarenessContext(was_); }
    InUnitsOf(const InUnitsOf&) = delete;
    InUnitsOf& operator=(const InUnitsOf&) = delete;

private:
    DPI_AWARENESS_CONTEXT was_;
};

inline HWND FindGameWindow() {
    struct Search { DWORD pid; HWND best; int64_t area; } s{GetCurrentProcessId(), nullptr, 0};
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        auto& f = *reinterpret_cast<Search*>(l);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        wchar_t name[64] = {};
        RECT r{};
        if (pid != f.pid || !IsWindowVisible(h) || GetClassNameW(h, name, 63) == 0 || wcsncmp(name, L"Scarlett", 8) == 0 || (GetWindowLongPtrW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_LAYERED)) != 0 || !GetClientRect(h, &r)) return TRUE;
        const int64_t area = int64_t(r.right) * r.bottom;
        if (area > f.area) { f.area = area; f.best = h; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&s));
    return s.best;
}

class Input {
public:
    explicit Input(Pages& pages) : pages_(pages) { self_ = this; }
    ~Input() { Detach(); if (self_ == this) self_ = nullptr; }
    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    /// The thread of the pages, now and then: the window may be another one after a change of mode.
    bool Attach(HWND game) {
        std::lock_guard<std::mutex> lock(mu_);
        if (game == game_.load() && hook_) return true;
        Unhook();
        if (!game) return false;
        thread_ = GetWindowThreadProcessId(game, nullptr);
        hook_ = SetWindowsHookExW(WH_GETMESSAGE, &Input::Hook, nullptr, thread_);
        if (hook_) game_ = game;
        if (hook_ && asked_.Any()) Apply(asked_);  // it was asked for while there was no window
        return hook_ != nullptr;
    }
    void Detach() { std::lock_guard<std::mutex> lock(mu_); Unhook(); }
    bool Attached() const { return hook_ != nullptr; }
    /// The cursor of the page is still shown: only the thread of the window can take it away, and for that it has to be listened to.
    bool Owes() const { return pageCursor_.load(); }
    HWND Game() const { return game_.load(); }

    /// Any thread. What the pages hold from now on.
    void Set(const Hold& h) { std::lock_guard<std::mutex> lock(mu_); asked_ = h; Apply(h); }
    bool Any() const { return (flags_.load(std::memory_order_acquire) & 3u) != 0; }
    bool KeysReachGame() const { const uint32_t f = flags_.load(std::memory_order_acquire); return (f & 1u) == 0 || (f & 20u) != 0; }

    /// The keys of the phone. Which ones they are only changes while no page uses them, so that none stays down.
    void Use(const PhoneKeys& keys) {
        std::lock_guard<std::mutex> lock(mu_);
        if ((flags_.load() & 16u) != 0) Apply(Hold{});
        for (size_t vk = 0; vk < keys.to.size(); ++vk) input::detail::g_phoneKeys[vk].store(keys.to[vk], std::memory_order_relaxed);
        Apply(asked_);
    }

    /// Any thread, and it needs nobody else: neither the scripts nor the process of the pages.
    void TakeBack() {
        Set(Hold{});
        released_.store(true, std::memory_order_release);
    }
    bool TakeReleased() { return released_.exchange(false, std::memory_order_acq_rel); }
    /// If the thread of the window were stopped, the key would still be seen here.
    void Watch(bool inFront) {
        const bool down = inFront && (input::RawGetAsyncKeyState(kEmergencyKey) & 0x8000) != 0 && (input::RawGetAsyncKeyState(kEmergencyWith) & 0x8000) != 0;
        if (down && !watched_ && Any()) TakeBack();
        watched_ = down;
        if (!inFront && front_) LetGo();
        front_ = inFront;
    }

    /// Any thread. The page is seen in that part of the window and nowhere else: the mouse does not leave it, and its cursor is drawn by
    /// whoever draws the page. Nothing, and it goes everywhere again.
    void Cage(const Cut& c) {
        if (cage_.exchange(c.Packed(), std::memory_order_acq_rel) == c.Packed()) return;
        if (HWND g = game_.load()) PostMessageW(g, WM_NULL, 0, 0);
    }
    bool Caged() const { return caged_.load(std::memory_order_acquire) != 0; }

    /// Whether the wheel moved since the last time that somebody asked.
    bool TakeWheel(bool up) { return wheel_[up ? 1 : 0].exchange(false, std::memory_order_relaxed); }

    bool PointerAt(int& x, int& y) const {
        POINT p{};
        HWND g = game_.load();
        const InUnitsOf units(g);
        if (!g || !input::detail::Real().where(&p) || !ScreenToClient(g, &p)) return false;
        x = p.x;
        y = p.y;
        return true;
    }
    void MovePointer(double x, double y) const {
        RECT r{};
        HWND g = game_.load();
        const InUnitsOf units(g);
        if (!g || !GetClientRect(g, &r)) return;
        POINT p{LONG(x * r.right), LONG(y * r.bottom)};
        if (ClientToScreen(g, &p)) input::detail::Real().place(p.x, p.y);
    }

    // ---- The gamepad, in the thread of the pages: it does what the mouse and the keyboard would.

    /// What of the page is for the gamepad. Nothing while the game hears it too, except in the phone, where each one hears a part.
    void ForPad(bool& keys, bool& pointer) const {
        const uint32_t f = flags_.load(std::memory_order_acquire);
        keys = (f & 5u) == 1u;
        pointer = (f & 6u) == 2u;
    }
    /// In heights of what is seen of the page.
    void PadMove(float x, float y) {
        int atX = 0, atY = 0;
        const Cut room = Room();
        if (!room.Any() || !PointerAt(atX, atY)) return;
        const float high = float(room.bottom - room.top);
        restX_ += x * high;
        restY_ += y * high;
        const int stepX = int(restX_), stepY = int(restY_);  // the part of a pixel is for the next time
        restX_ -= float(stepX);
        restY_ -= float(stepY);
        if (stepX == 0 && stepY == 0) return;
        const int toX = std::clamp(atX + stepX, room.left, room.right - 1), toY = std::clamp(atY + stepY, room.top, room.bottom - 1);
        const HWND g = game_.load();
        const InUnitsOf units(g);
        POINT p{toX, toY};
        if (g && ClientToScreen(g, &p)) input::detail::Real().place(p.x, p.y);
        pages_.Mouse(WM_MOUSEMOVE, padDown_ ? MK_LBUTTON : 0, 0, toX, toY);
    }
    void PadClick(bool down) {
        int x = 0, y = 0;
        if (!PointerAt(x, y)) return;
        if (down) pages_.Mouse(WM_MOUSEMOVE, 0, 0, x, y);  // the page may not know yet where it is
        padDown_ = down;
        pages_.Mouse(down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0, 0, x, y);
    }
    void PadWheel(float turn) {
        int x = 0, y = 0;
        restWheel_ += turn;
        const int whole = int(restWheel_);
        if (whole == 0 || !PointerAt(x, y)) return;
        restWheel_ -= float(whole);
        pages_.Mouse(WM_MOUSEWHEEL, 0, uint32_t(whole), x, y);
    }
    void PadKey(uint32_t vk, bool down, bool again) {
        const uint64_t place = uint64_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) & 0xFFu) << 16 | (vk >= VK_LEFT && vk <= VK_DOWN ? 1ull << 24 : 0ull) | 1ull;
        pages_.Key(down ? WM_KEYDOWN : WM_KEYUP, vk, down ? place | (again ? 1ull << 30 : 0ull) : place | 3ull << 30, 0);
        if (down && vk == VK_RETURN) pages_.Key(WM_CHAR, L'\r', place, 0);  // this is what touches a button
    }

    /// One message of the window of the game, on its way. Public for the checks, that have a window of their own.
    void OnMessage(MSG& m) {
        const uint32_t f = flags_.load(std::memory_order_acquire);
        Cursor((f & 2u) != 0);
        if (pageCursor_) Keep(m.message == WM_MOUSEMOVE);
        if (m.message == WM_MOUSEWHEEL && (f & 2u) == 0) wheel_[GET_WHEEL_DELTA_WPARAM(m.wParam) > 0 ? 1 : 0].store(true, std::memory_order_relaxed);
        if (m.message >= WM_KEYFIRST && m.message <= WM_KEYLAST) { if (!OnPhoneKey(m, f)) OnKey(m, (f & 1u) != 0, (f & 4u) != 0); }
        else if (m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSELAST) {
            if ((f & 2u) != 0) OnMouse(m, (f & 4u) != 0);
            else if ((f & 12u) == 8u) m.message = WM_NULL;
        }
    }

private:
    /// The part of the window where the pointer can be.
    Cut Room() const {
        if (const Cut c = Cut::From(caged_.load(std::memory_order_acquire)); c.Any()) return c;
        const auto [w, h] = pages_.Size();
        return Cut{0, 0, w, h};
    }
    void Unhook() {
        if (hook_) UnhookWindowsHookEx(hook_);
        hook_ = nullptr;
        game_ = nullptr;
        if (caged_.exchange(0) != 0) input::detail::Real().clip(nullptr);
        Apply(Hold{});
    }
    /// Without a way to give it the keys, a page cannot take them from the game.
    void Apply(const Hold& h) {
        const Hold use = hook_ ? h : Hold{};
        const uint32_t was = flags_.load();
        if (use.keyboard && !use.phone && !use.writing && ((was & 1u) == 0 || (was & 48u) != 0)) {
            for (int vk = 8; vk < 256; ++vk) early_[vk].store((input::RawGetAsyncKeyState(vk) & 0x8000) != 0);
            since_.store(GetTickCount());
        }
        flags_.store((use.keyboard ? 1u : 0u) | (use.pointer ? 2u : 0u) | (use.keep ? 4u : 0u) | (use.quiet ? 8u : 0u) | (use.phone ? 16u : 0u) | (use.writing ? 32u : 0u), std::memory_order_release);
        input::SetPageHold(!use.GameKeys(), !use.GamePointer(), use.pointer, use.phone);
        if (HWND g = game_.load()) PostMessageW(g, WM_NULL, 0, 0);  // the cursor changes in the thread of the window
    }

    static LRESULT CALLBACK Hook(int code, WPARAM removed, LPARAM message) {
        if (code == HC_ACTION && removed == PM_REMOVE && self_) self_->OnMessage(*reinterpret_cast<MSG*>(message));
        return CallNextHookEx(nullptr, code, removed, message);
    }

    static uint32_t Modifiers() {
        return (GetKeyState(VK_SHIFT) < 0 ? uint32_t(kShift) : 0u) | (GetKeyState(VK_CONTROL) < 0 ? uint32_t(kCtrl) : 0u) | (GetKeyState(VK_MENU) < 0 ? uint32_t(kAlt) : 0u) | ((GetKeyState(VK_CAPITAL) & 1) != 0 ? uint32_t(kCaps) : 0u);
    }

    /// While the page is in the phone of the game. Returns whether there is nothing more to do with the message.
    bool OnPhoneKey(MSG& m, uint32_t flags) {
        const bool down = m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN, up = m.message == WM_KEYUP || m.message == WM_SYSKEYUP;
        if (!down && !up) return (flags & 16u) != 0;  // a letter: its key was already for one or for the other
        const uint32_t vk = uint32_t(m.wParam) & 0xFF;
        const bool again = (m.lParam >> 30 & 1) != 0;
        if (up && as_[vk] != 0) {  // it was another one for the page, that may already be somewhere else
            PadKey(as_[vk].exchange(0), false, false);
            m.message = WM_NULL;
            return true;
        }
        if ((flags & 32u) != 0) {
            // Who begins to write while they walk still has W down: neither is it a letter, nor does it stay down for the game.
            if (down && again && !sent_[vk] && as_[vk] == 0) { m.message = WM_NULL; return true; }
            return up && !sent_[vk];
        }
        if ((flags & 16u) == 0) return false;
        if (down && vk == uint32_t(kEmergencyKey) && GetKeyState(kEmergencyWith) < 0) return false;
        if (sent_[vk]) { if (down) m.message = WM_NULL; return down; }  // it began as a letter, and it ends as one
        const uint8_t as = input::detail::g_phoneKeys[vk].load(std::memory_order_relaxed);
        if (as == 0 || up) return true;
        if (as != PhoneKeys::kNobody) {
            const bool arrow = as >= VK_LEFT && as <= VK_DOWN;
            // Enter and Escape, once: with Enter down nothing is paid twice. What was down before is not for the page either.
            if (!again) { as_[vk] = as; PadKey(as, true, false); } else if (arrow && as_[vk] != 0) PadKey(as, true, true);
        }
        m.message = WM_NULL;
        return true;
    }

    void OnKey(MSG& m, bool held, bool keep) {
        const bool down = m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN, up = m.message == WM_KEYUP || m.message == WM_SYSKEYUP;
        const uint32_t vk = uint32_t(m.wParam) & 0xFF;
        if (down && vk == uint32_t(kEmergencyKey) && GetKeyState(kEmergencyWith) < 0 && Any()) {
            TakeBack();
            m.message = WM_NULL;
            return;
        }
        // What was pressed for the page is finished for the page, although it already let go.
        if (up && sent_[vk].exchange(false)) { pages_.Key(m.message, m.wParam, uint64_t(m.lParam), Modifiers()); if (!held || !keep) { m.message = WM_NULL; return; } }
        if (!held) { if (down && input::detail::g_stale[vk].load()) m.message = WM_NULL; return; }
        if (down && vk == VK_F4 && GetKeyState(VK_MENU) < 0) return;  // closing the game is always possible
        // It was down before the page had the keyboard, as the key that opened it: what Windows repeats is not something that they write. Nor is
        // the first message of that key, if the window was late to read it.
        const int32_t after = int32_t(m.time - since_.load());  // the clock of the messages goes in steps of some milliseconds
        if (down && !sent_[vk] && ((m.lParam >> 30 & 1) != 0 || after < 0 || (after == 0 && early_[vk]))) { if (!keep) m.message = WM_NULL; return; }
        if (down) sent_[vk] = true;
        if (!up) pages_.Key(m.message, m.wParam, uint64_t(m.lParam), Modifiers());
        if (keep) return;
        if (down) TranslateMessage(&m);  // the letter, with its accents, comes in another message
        m.message = WM_NULL;
    }

    void OnMouse(MSG& m, bool keep) {
        POINT p{short(LOWORD(m.lParam)), short(HIWORD(m.lParam))};
        const HWND game = game_.load();
        const bool wheel = m.message == WM_MOUSEWHEEL || m.message == WM_MOUSEHWHEEL;
        if (wheel) ScreenToClient(game ? game : m.hwnd, &p);
        const uint32_t extra = wheel ? uint32_t(int32_t(GET_WHEEL_DELTA_WPARAM(m.wParam))) : m.message >= WM_XBUTTONDOWN && m.message <= WM_XBUTTONDBLCLK ? uint32_t(HIWORD(m.wParam)) : 0u;
        pages_.Mouse(m.message, uint32_t(LOWORD(m.wParam)), extra, p.x, p.y);
        if (m.message == WM_MOUSEMOVE) input::detail::Real().set(Caged() ? nullptr : LoadCursorW(nullptr, MAKEINTRESOURCEW(pages_.Pointer() ? pages_.Pointer() : 32512)));
        if (!keep) m.message = WM_NULL;
    }

    /// In the thread of the window, while a page has the pointer. Windows lets the mouse out when another program comes to the front.
    void Keep(bool moved) {
        const uint64_t want = cage_.load(std::memory_order_acquire), had = caged_.load(std::memory_order_acquire);
        if (want == had && (want == 0 || !moved)) return;
        const HWND g = game_.load();
        const InUnitsOf units(g);
        auto& real = input::detail::Real();
        if (want == 0) {
            caged_.store(0, std::memory_order_release);
            real.clip(nullptr);
            real.set(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            return;
        }
        const Cut c = Cut::From(want);
        POINT corner{0, 0}, now{};
        if (!g || !ClientToScreen(g, &corner)) return;
        const RECT room{corner.x + c.left, corner.y + c.top, corner.x + c.right, corner.y + c.bottom};
        if (want == had && real.where(&now) && PtInRect(&room, now)) return;
        caged_.store(want, std::memory_order_release);
        real.set(nullptr);
        real.clip(&room);
        if (want != had) real.place((room.left + room.right) / 2, (room.top + room.bottom) / 2);
    }

    /// In the thread of the window: Windows counts there who shows the cursor and who hides it.
    void Cursor(bool page) {
        if (page == pageCursor_) return;
        pageCursor_ = page;
        auto& w = input::detail::Wishes();
        std::lock_guard<std::mutex> lock(w.mu);
        if (page) {
            RECT screen{GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0};
            screen.right = screen.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
            screen.bottom = screen.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
            w.clipped = GetClipCursor(&w.clip) && !EqualRect(&w.clip, &screen);
            w.clipAsked = false;
            w.count = input::detail::Real().show(TRUE) - 1;
            added_ = 1;
            while (input::detail::Real().show(TRUE) <= 0 && added_ < 64) ++added_;
            ++added_;
            input::detail::Real().clip(nullptr);
            input::detail::Real().set(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
        } else {
            int now = 0;
            for (; added_ > 0; --added_) now = input::detail::Real().show(FALSE);
            for (int i = 0; i < 64 && now != w.count; ++i) now = input::detail::Real().show(now < w.count);  // what the game asked for meanwhile
            const bool caged = caged_.exchange(0) != 0;
            if (w.clipped) input::detail::Real().clip(&w.clip); else if (caged) input::detail::Real().clip(nullptr);
        }
    }

    /// The game went to the back: a page must not think that Alt is still down.
    void LetGo() {
        for (uint32_t vk = 1; vk < 256; ++vk) if (const uint8_t as = as_[vk].exchange(0); as != 0) PadKey(as, false, false);
        for (uint32_t vk = 1; vk < 256; ++vk) if (sent_[vk].exchange(false)) pages_.Key(WM_KEYUP, vk, 0xC0000001u | uint64_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC)) << 16, 0);
    }

    static inline Input* self_ = nullptr;
    Pages& pages_;
    std::mutex mu_;
    Hold asked_;
    HHOOK hook_ = nullptr;
    DWORD thread_ = 0;
    std::atomic<HWND> game_{nullptr};
    std::atomic<uint32_t> flags_{0}, since_{0};  // since when a page has all the keys, in the time of the messages
    std::atomic<uint64_t> cage_{0}, caged_{0};  // where the mouse should be kept, and where it is
    std::atomic<bool> released_{false};
    std::atomic<bool> sent_[256]{}, early_[256]{}, wheel_[2]{};  // early_: the ones that were down at that moment
    std::atomic<uint8_t> as_[256]{};  // the keys that are down for the page as another one, in the phone
    float restX_ = 0, restY_ = 0, restWheel_ = 0;
    bool padDown_ = false;
    bool watched_ = false, front_ = false;
    std::atomic<bool> pageCursor_{false};
    int added_ = 0;
};

}  // namespace scarlett::nui
