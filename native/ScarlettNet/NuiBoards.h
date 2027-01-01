// SPDX-License-Identifier: Apache-2.0
// The pages that the resources put on the objects of the world. They live in a second ScarlettNui.exe, that only starts when one is on
// an object: what happens to them does not touch the ones of the screen. All are in one picture, each in its place, and from there each
// one is copied to the texture of its object (GameScreen.h). One thread of its own; the game never waits for it.
#pragma once

#include "NuiGlass.h"
#include "NuiLink.h"

#include <array>

namespace scarlett::nui {

/// The measures of one of these pages in the picture, and of the texture that the game makes for its objects.
struct BoardSize {
    static constexpr int kCellWide = 1024, kCellHigh = 768, kAcross = 2, kDown = 2, kCount = kAcross * kDown, kLeast = 16, kMost = 4096;
    static_assert(kCount == screen::GameScreen::kBoards && kCount == script::kBoardPlaces);

    Cut place;              // in the picture
    double scale = 1;       // from the pixels of the page to those of the picture
    int wide = 0, high = 0;  // of the texture. No other of the game measures that, nor any other of these: it is how it is known

    static BoardSize Of(int slot, int pageWide, int pageHigh) {
        BoardSize s;
        pageWide = (std::max)(kLeast, (std::min)(kMost, pageWide));
        pageHigh = (std::max)(kLeast, (std::min)(kMost, pageHigh));
        s.scale = (std::min)({1.0, double(kCellWide) / pageWide, double(kCellHigh) / pageHigh});
        const int left = slot % kAcross * kCellWide, top = slot / kAcross * kCellHigh;
        s.place = {left, top, left + (std::max)(1, int(pageWide * s.scale + 1e-6)), top + (std::max)(1, int(pageHigh * s.scale + 1e-6))};
        // The game does not make them wider than 1024 in some computers, and the rest of its own measure a round number.
        const double fits = (std::min)(1022.0 / pageWide, 766.0 / pageHigh);
        const auto round = [](double v) { return (std::max)(8, int(v / 16 + 0.5)) * 16; };
        s.wide = (std::min)(1024, round(pageWide * fits)) - 2 - 4 * slot;
        s.high = (std::min)(768, round(pageHigh * fits)) - 2;
        return s;
    }
};

class Boards final : private Pages::Listener {
public:
    static constexpr int kCount = BoardSize::kCount;
    static constexpr int64_t kFirstCall = int64_t(1) << 40;  // the calls of these pages are told apart from the others by their number
    static constexpr uint64_t kEachMs = 33;                  // no more pictures than these on an object: each one costs the game a copy

    struct Plugin {
        std::wstring exe, cache, store;
        std::function<void(int, const std::string&, const std::string&)> log;  // level, resource, what
        std::function<bool(PageCall&)> call;                                   // false: nobody can take it
    };

    ~Boards() override { if (thread_.joinable()) thread_.detach(); }  // when the process ends, its threads are already gone

    void Configure(Plugin plugin) {
        plugin_ = std::move(plugin);
        pages_.Configure(plugin_.exe, plugin_.cache, plugin_.store);
        pages_.Rest(false);  // whether one is seen depends on its object, and not on what it has
        pages_.Resize(BoardSize::kAcross * BoardSize::kCellWide, BoardSize::kDown * BoardSize::kCellHigh);
        pages_.Show(false);
    }
    void Stop() {
        stop_ = true;
        if (wake_) SetEvent(wake_);
        if (thread_.joinable()) thread_.join();
        if (wake_) { CloseHandle(wake_); wake_ = nullptr; }
    }

    // ---- Any thread.

    /// Another server: nothing stays. The same one: whoever opened a page closes it.
    void Session(const std::string& server) {
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (server != server_) for (Slot& s : slots_) s = Slot{};
            server_ = server;
        }
        pages_.Session(server);
        Wake();
    }
    void Server(const std::string& address, int port, bool away = false) { pages_.Server(address, port, away); }
    void Guard(bool closed) { pages_.Guard(closed); }
    DWORD ProcessId() const { return pages_.Pid(); }

    // ---- For the scripts.

    /// @returns the measures of the texture that the object needs
    BoardSize Open(int slot, const std::string& resource, const std::string& page, std::shared_ptr<const script::Package> package, int wide, int high) {
        const BoardSize size = BoardSize::Of(slot, wide, high);
        PageFiles f;
        f.resource = NameOf(resource, slot);
        f.page = page;
        f.package = std::move(package);
        f.place = size.place;
        f.wide = (std::max)(BoardSize::kLeast, (std::min)(BoardSize::kMost, wide));
        f.high = (std::max)(BoardSize::kLeast, (std::min)(BoardSize::kMost, high));
        {
            std::lock_guard<std::mutex> lock(mu_);
            Slot& s = slots_[size_t(slot)];
            const bool shown = s.name == f.resource && s.shown;
            s = Slot{};
            s.name = f.resource;
            s.size = size;
            s.shown = shown;
        }
        pages_.Open(std::move(f));
        Start();
        Wake();
        return size;
    }
    void Close(int slot) {
        std::string name;
        { std::lock_guard<std::mutex> lock(mu_); name = std::exchange(slots_[size_t(slot)], Slot{}).name; }
        if (!name.empty()) pages_.Close(name);
        Wake();
    }
    void Say(int slot, const std::string& json) { const std::string name = Name(slot); if (!name.empty()) pages_.Say(name, json); }
    /// Whether somebody can see it. Without anybody, its picture stays as it was and the texture is not touched.
    void Show(int slot, bool shown) { { std::lock_guard<std::mutex> lock(mu_); Slot& s = slots_[size_t(slot)]; if (s.name.empty() || s.shown == shown) return; s.shown = shown; } Wake(); }
    /// One message of the mouse of Windows, in pixels of the page. There is one mouse for all of these pages.
    void Mouse(int slot, uint32_t message, uint32_t buttons, uint32_t data, double x, double y) {
        BoardSize size;
        { std::lock_guard<std::mutex> lock(mu_); if (slots_[size_t(slot)].name.empty()) return; size = slots_[size_t(slot)].size; }
        const auto in = [&](double v, int from, int to) { return (std::max)(from, (std::min)(to - 1, from + int((std::max)(0.0, (std::min)(double(BoardSize::kMost), v)) * size.scale))); };
        pages_.Mouse(message, buttons, data, in(x, size.place.left, size.place.right), in(y, size.place.top, size.place.bottom));
    }
    void Answer(int64_t number, int status, const std::string& headers, const std::string& body) { pages_.Answer(number - kFirstCall, status, headers, body); }
    PictureSource& Picture() { return pages_; }  // for the checks
    bool Loaded(int slot) { std::lock_guard<std::mutex> lock(mu_); return slots_[size_t(slot)].loaded; }

private:
    struct Slot { std::string name; BoardSize size; bool shown = false, loaded = false; };

    static std::string NameOf(const std::string& resource, int slot) { return resource + kBoardMark + std::to_string(slot + 1); }
    std::string Name(int slot) { std::lock_guard<std::mutex> lock(mu_); return slots_[size_t(slot)].name; }
    void Wake() { if (wake_) SetEvent(wake_); }
    void Start() {
        if (thread_.joinable()) return;
        wake_ = CreateEventW(nullptr, FALSE, TRUE, nullptr);
        thread_ = std::thread([this] { Work(); });
    }

    void Work() {
        bool warned = false;
        uint64_t painted = 0;
        while (!stop_) {
            const bool any = pages_.Count() != 0 || pages_.Pid() != 0;
            // A new picture waits for its turn: while it does, only an order wakes this up.
            const uint64_t since = GetTickCount64() - painted;
            const HANDLE signs[2] = {wake_, pages_.Fresh()};
            WaitForMultipleObjects(any && since >= kEachMs ? 2 : 1, signs, FALSE, !any ? 1000 : since >= kEachMs ? 50 : DWORD(kEachMs - since));
            if (stop_) break;
            const uint64_t now = GetTickCount64();
            if (any && !warned && GetFileAttributesW(plugin_.exe.c_str()) == INVALID_FILE_ATTRIBUTES) { warned = true; plugin_.log(2, "", "ScarlettNui.exe is missing: no object has a page"); }
            std::array<Slot, kCount> slots;
            { std::lock_guard<std::mutex> lock(mu_); slots = slots_; }
            pages_.Show(std::any_of(slots.begin(), slots.end(), [](const Slot& s) { return s.shown; }));
            if (!warned) pages_.Step(now, *this);
            if (!pages_.Drawn()) { std::lock_guard<std::mutex> lock(mu_); for (Slot& s : slots_) s.loaded = false; }
            if (now - painted < kEachMs) continue;
            painted = now;
            for (int i = 0; i < kCount; ++i) Paint(i, slots[size_t(i)]);
        }
        for (int i = 0; i < kCount; ++i) Paint(i, Slot{});
        pages_.Drop();
    }

    /// The texture is looked for while the page is there and somebody is near. The measures change with the page.
    void Paint(int i, const Slot& s) {
        screen::GameScreen& screen = screen::GameScreen::Board(i);
        const bool want = s.shown && s.loaded && pages_.Drawn();
        if (screen.On() && (!want || !screen.Is(uint32_t(s.size.wide), uint32_t(s.size.high)))) {
            glass_[size_t(i)].Step(pages_, Cut{}, -1, -1);
            screen.Hide();
        }
        if (!want) return;
        if (!screen.On()) screen.Show(uint32_t(s.size.wide), uint32_t(s.size.high), false, false, true);
        glass_[size_t(i)].Step(pages_, s.size.place, -1, -1);
    }

    void OnPageCall(PageCall& call) override {
        const int64_t own = call.number;
        call.number += kFirstCall;
        if (!plugin_.call(call)) pages_.Answer(own, 503, "", "");
    }
    void OnPageLog(int level, const std::string& resource, const std::string& text) override { plugin_.log(level, ResourceOf(resource), text); }
    void OnPageLoaded(const std::string& page) override {
        std::lock_guard<std::mutex> lock(mu_);
        for (Slot& s : slots_) if (s.name == page) s.loaded = true;
    }

    Plugin plugin_;
    Pages pages_;
    std::mutex mu_;
    std::string server_;
    std::array<Slot, kCount> slots_;
    std::array<GlassPainter, kCount> glass_{GlassPainter{screen::GameScreen::Board(0)}, GlassPainter{screen::GameScreen::Board(1)}, GlassPainter{screen::GameScreen::Board(2)}, GlassPainter{screen::GameScreen::Board(3)}};
    std::thread thread_;
    HANDLE wake_ = nullptr;
    std::atomic<bool> stop_{false};
};

}  // namespace scarlett::nui
