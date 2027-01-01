// SPDX-License-Identifier: Apache-2.0
// The pages of the resources in the real game: their process, the way into the frame, the window for when there is no way,
// and the keyboard and the mouse. One thread of its own does everything that could take time.
#pragma once

#include "D3D12Overlay.h"
#include "GamePanel.h"
#include "NuiBoards.h"
#include "NuiGlass.h"
#include "NuiInput.h"
#include "NuiLink.h"
#include "NuiLoading.h"
#include "NuiPad.h"
#include "NuiWindow.h"
#include "Trial.h"

#include <set>

namespace scarlett::nui {

class Desk final : public script::PageLink, public panel::Screen, private Pages::Listener {
public:
    static constexpr const wchar_t* kProgram = L"ScarlettNui.exe";
    static constexpr const wchar_t* kTrial = L"scarlett_frame.trial";
    static constexpr const wchar_t* kTimes = L"scarlett_loading.txt";
    static constexpr int kTrials = 2;             // falls with the frame before staying in the window
    static constexpr uint64_t kBlindMs = 300000;  // without seeing a single frame of the game: there is no way in
    static constexpr uint64_t kLingerMs = 400;    // a page takes this long, with time to spare, to hide after it was told
    static constexpr int kOwnLayer = Loading::kLayer - 1;
    static constexpr uint64_t kEmptyMs = 5000;    // with the control and nothing of it on the screen: the player thinks that the game is stuck
    static constexpr uint64_t kProvenMs = 15000;  // drawing for this long without a fall: the way in is good

    /// What it needs from the rest of the plugin.
    struct Plugin {
        std::string version;
        std::function<void(const std::string&)> log;
        std::function<bool()> busy;       // the chat, or a menu of ours, has the keys
        std::function<PadState()> pad;
        std::function<bool()> front;      // whether the game is in front of the other programs; without it, Windows says it
        std::function<bool()> world;      // whether the player can already see the world
        std::function<bool()> runs;       // whether the game already runs its scripts
        script::PackageStore::Fetch fetch;
        bool window = false;              // never inside the frame
        std::wstring keys;                // where the runner says what each key is for its gamepad
    };

    explicit Desk(d3d12::D3D12OverlayHost& frame) : frame_(frame), input_(pages_), loading_(pages_) {}
    ~Desk() override { if (thread_.joinable()) thread_.detach(); }  // when the process ends, its threads are already gone

    void Start(const std::wstring& directory, Plugin plugin) {
        if (thread_.joinable()) return;
        directory_ = directory;
        plugin_ = std::move(plugin);
        trial_.Open(directory + L"\\" + kTrial, plugin_.version);
        pages_.Configure(directory + L"\\" + kProgram, directory + L"\\script_cache", directory + L"\\nui_data");
        boards_.Configure({directory + L"\\" + kProgram, directory + L"\\script_cache", directory + L"\\nui_boards",
            [this](int level, const std::string& who, const std::string& text) { OnPageLog(level, who, (who.empty() ? "objects: " : "on an object: ") + text); },
            [this](PageCall& call) { std::lock_guard<std::mutex> lock(callsMu_); if (calls_.size() >= 1024) return false; calls_.push_back(std::move(call)); return true; }});
        loading_.Open(directory + L"\\script_cache", plugin_.fetch, directory + L"\\" + kTimes);
        keysFile_.Open(plugin_.keys);
        wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        thread_ = std::thread([this] { Work(); });
    }
    void Stop() {
        stop_ = true;
        if (wake_) SetEvent(wake_);
        if (thread_.joinable()) thread_.join();
        boards_.Stop();
        loading_.Stop();
        frame_.SetPages(nullptr);
        if (wake_) { CloseHandle(wake_); wake_ = nullptr; }
    }

    /// The process ends in order, without its threads: that is not a fall. Nothing else may be touched here.
    void OnExit() { if (way_ == Way::Trying) trial_.Good(); }

    bool Any() const { return input_.Any(); }
    DWORD ProcessId() const { return pages_.Pid(); }

    // ---- The thread of the network.

    /// Another session, or none with "": nothing of the previous one is seen any more, although the game runs no scripts yet.
    /// The address is the one that answered, in numbers, and the port is the one of its web: its pages may ask there wherever it is.
    void NewSession(const std::string& server, const std::string& address = "", int port = 0, bool away = false) {
        session_ = !server.empty();
        loading_.Session(server);
        pages_.Session(server);
        pages_.Server(address, port, away);
        boards_.Session(server);
        boards_.Server(address, port, away);
    }
    /// The player decides whether the pages see their network. By default, no.
    void Guard(bool closed) { pages_.Guard(closed); boards_.Guard(closed); }
    /// Not the ones of the objects: those are as big as the object.
    void Letters(int hundredths) { pages_.Letters(hundredths); }
    void OnLoadScreen(const Bytes& part) { if (loading_.Hear(part) && wake_) SetEvent(wake_); }

    /// The loading screen is over everything: our own menus and names are not drawn over it.
    bool Covers() const { return loading_.Covers(); }

    // ---- For the scripts, in the thread of the game.

    void OpenPage(const std::string& resource, const std::string& page, std::shared_ptr<const script::Package> package) override {
        if (_stricmp(resource.c_str(), panel::kName) == 0) { Log("the name '" + resource + "' is of the plugin: that resource goes on without its page"); return; }
        PageFiles f;
        f.resource = resource;
        f.page = page;
        f.package = std::move(package);
        { std::lock_guard<std::mutex> lock(mu_); empty_.erase(resource); }
        pages_.Open(std::move(f));
        if (wake_) SetEvent(wake_);
    }
    void ClosePage(const std::string& resource) override { if (_stricmp(resource.c_str(), panel::kName) != 0) pages_.Close(resource); }
    void SayToPage(const std::string& resource, const std::string& json) override { if (_stricmp(resource.c_str(), panel::kName) != 0) pages_.Say(resource, json); }
    void AnswerPage(int64_t number, int status, const std::string& headers, const std::string& body) override {
        if (number >= Boards::kFirstCall) boards_.Answer(number, status, headers, body); else pages_.Answer(number, status, headers, body);
    }
    void PageLayer(const std::string& resource, int layer) override { if (_stricmp(resource.c_str(), panel::kName) != 0) pages_.Layer(resource, (std::min)(layer, kOwnLayer - 1)); }
    void PageSession(const std::string& server) override { pages_.Session(server); boards_.Session(server); loading_.ScriptsKnow(); }
    std::pair<int, int> OpenBoard(int slot, const std::string& resource, const std::string& page, std::shared_ptr<const script::Package> package, int wide, int high) override {
        const BoardSize size = boards_.Open(slot, resource, page, std::move(package), wide, high);
        return {size.wide, size.high};
    }
    void CloseBoard(int slot) override { boards_.Close(slot); }
    void SayToBoard(int slot, const std::string& json) override { boards_.Say(slot, json); }
    void TouchBoard(int slot, uint32_t message, uint32_t buttons, uint32_t data, double x, double y) override { boards_.Mouse(slot, message, buttons, data, x, y); }
    void ShowBoard(int slot, bool shown) override { boards_.Show(slot, shown); }
    BoardNow Board(int slot) override { screen::GameScreen& s = screen::GameScreen::Board(slot); return {boards_.Loaded(slot), s.Copies(), s.State()}; }
    void LoadingState(bool on, int started, int total) override { loading_.Scripts(on, started, total); }
    bool LoadingShown() override { return loading_.Shown(); }
    bool SayToLoading(const std::string& json) override { return loading_.Say(json); }
    void EndLoading(const std::string& resource, bool unlessManual) override { loading_.End(resource, unlessManual); }
    void PagesInWindow(bool window) override { onlyWindow_ = window; }
    void PagesMayRest(bool may) override { mayRest_ = may; pages_.Rest(may); }
    bool PagesDrawn() override { return pages_.Drawn(); }
    std::string PutInPhone(const Place& place) override {
        if (!frame_.PagesInFrame()) return "the pages are not inside of the frames of the game";
        std::lock_guard<std::mutex> lock(mu_);
        const auto [w, h] = pages_.Size();
        const Cut cut = place.On(w, h);
        if (!cut.Any()) return "that place is outside of the window";
        place_ = place;
        inPhone_ = true;
        Apply();
        pages_.SetHole(cut.Wider(w, h));  // now: the page may be drawn before the next turn of the other thread
        if (wake_) SetEvent(wake_);
        return {};
    }
    void OutOfPhone() override {
        std::lock_guard<std::mutex> lock(mu_);
        if (!inPhone_) return;
        inPhone_ = false;
        outAt_ = GetTickCount64();
        if (wake_) SetEvent(wake_);
    }
    std::pair<std::string, std::string> PhoneKeyNames() override { std::lock_guard<std::mutex> lock(mu_); return {script::NameOfKey(keys_.back), script::NameOfKey(keys_.pick)}; }
    void HoldInput(const Hold& hold) override {
        std::lock_guard<std::mutex> lock(mu_);
        wanted_ = hold;
        Apply();
    }
    bool TakeReleased() override {
        std::lock_guard<std::mutex> lock(mu_);
        Collect();
        return std::exchange(released_, false);
    }
    std::vector<PageCall> TakeCalls() override { std::lock_guard<std::mutex> lock(callsMu_); return std::exchange(calls_, {}); }

    // ---- The panel of the plugin, in its thread. It has the control before any page of a server, and the loading screen before it.

    void OpenOwn(std::shared_ptr<const script::Package> package, const std::string& page, const std::string& data) override {
        PageFiles f;
        f.resource = panel::kName;
        f.page = page;
        f.layer = kOwnLayer;
        f.package = std::move(package);
        f.data = data;
        pages_.Open(std::move(f));
        {
            std::lock_guard<std::mutex> lock(mu_);
            own_ = {};
            own_.resource = panel::kName;
            own_.keyboard = own_.pointer = true;
            ownGone_ = false;
            Apply();
        }
        if (wake_) SetEvent(wake_);
    }
    void CloseOwn() override {
        pages_.Close(panel::kName);
        std::lock_guard<std::mutex> lock(mu_);
        own_ = {};
        ownGone_ = false;
        Apply();
    }
    void SayOwn(const std::string& json) override { pages_.Say(panel::kName, json); }
    void AnswerOwn(int64_t number, const std::string& json) override { pages_.Answer(number, 200, "Content-Type: application/json\r\n", json); }
    std::vector<PageCall> TakeOwnCalls() override { std::lock_guard<std::mutex> lock(callsMu_); return std::exchange(ownCalls_, {}); }
    bool TakeOwnGone() override { std::lock_guard<std::mutex> lock(mu_); return std::exchange(ownGone_, false); }

    bool KeyDown(int code) override {
        if (code == script::kWheelUp || code == script::kWheelDown) return input_.TakeWheel(code == script::kWheelUp);
        // In the phone, the keys of the phone are of the page: a resource that uses one of them does not hear it.
        const bool phone = input::detail::g_phoneHeld.load(std::memory_order_acquire);
        if (code < 256) return code > 0 && (phone || input::detail::g_stale[code].load() ? input::PlayerKeyDown(code) : (input::RawGetAsyncKeyState(code) & 0x8000) != 0);
        const uint64_t now = GetTickCount64();
        if (now != padAt_ && plugin_.pad) { padAt_ = now; pad_ = plugin_.pad(); }
        const uint32_t buttons = pad_.buttons & ~(phone ? input::detail::kPhoneButtons : 0u);
        return code == script::kPadLeftTrigger ? pad_.left : code == script::kPadRightTrigger ? pad_.right : code < script::kPadLeftTrigger && (buttons >> (code - script::kPadCode) & 1u) != 0;
    }
    bool KeysForGame() override { return InFront() && input_.KeysReachGame() && !(plugin_.busy && plugin_.busy()); }
    bool PointerAt(int& x, int& y) override { return input_.PointerAt(x, y); }
    void MovePointer(double x, double y) override { input_.MovePointer(x, y); }

    bool InFront() const {
        if (plugin_.front) return plugin_.front();
        DWORD pid = 0;
        if (const HWND h = GetForegroundWindow()) GetWindowThreadProcessId(h, &pid);
        return pid == GetCurrentProcessId();
    }

private:
    void Log(const std::string& s) { if (plugin_.log) plugin_.log("pages: " + s); }

    // ---- Who has the control. With the lock.

    /// What the player took back with the emergency key is not given again by anybody here.
    void Collect() {
        if (!input_.TakeReleased()) return;
        applied_ = {};
        pages_.SetFocus("", false, false);
        if (own_.Any()) {  // the panel was over the rest, which stays as it was
            own_ = {};
            ownGone_ = true;
            pages_.Close(panel::kName);
            return;
        }
        wanted_ = {};
        released_ = true;
        if (loading_.Covers()) { loading_.End(); Log("the player closed the loading screen"); }
    }
    /// A page that cannot be seen does not hold anything: neither while it starts, nor if its process ends.
    void Apply() {
        Collect();
        const Hold now = !pages_.Drawn() ? Hold{} : loading_.Covers() ? loading_.Holds() : own_.Any() ? own_ : InHand(wanted_);
        if (now == applied_) return;
        const bool other = now.resource != applied_.resource || now.keyboard != applied_.keyboard || now.pointer != applied_.pointer;
        applied_ = now;
        input_.Set(now);
        if (other) pages_.SetFocus(now.resource, now.keyboard, now.pointer);
    }
    /// A page that took the control and shows nothing leaves the player without keys and without knowing why. If the game hears them too, it
    /// does no harm: some look at where the player aims that way.
    void Empty(uint64_t now) {
        const bool stuck = mayRest_ && applied_.Any() && !applied_.keep && !applied_.phone && applied_ == wanted_ && empty_.count(applied_.resource) != 0;
        if (!stuck) { emptyFrom_ = 0; return; }
        if (emptyFrom_ == 0 || emptyOf_ != applied_.resource) { emptyFrom_ = now; emptyOf_ = applied_.resource; }
        if (now - emptyFrom_ < kEmptyMs) return;
        emptyFrom_ = 0;
        Log("[" + applied_.resource + "] WARNING its page had the control with nothing to be seen for 5 seconds: the player has it again");
        wanted_ = {};
        released_ = true;
    }
    /// The phone of the game does not stop the player, so a page that is in it does not either: it only has the keys of the phone, until they
    /// write in it. The mouse goes on moving the camera. While the chat or a menu of ours is open, it has nothing.
    Hold InHand(Hold h) const {
        const bool there = inPhone_ || (outAt_ != 0 && GetTickCount64() < outAt_ + kLingerMs);
        if (!there || !place_.walk || !h.keyboard || h.keep || h.over || !pages_.TellsWriting()) return h;
        if (busy_) return Hold{};
        h.pointer = false;
        h.writing = writing_ == h.resource;
        h.phone = !h.writing;
        return h;
    }

    // ---- The thread of the pages.

    void Work() {
        PageWindow window;
        uint64_t nextLook = 0;
        bool warned = false;
        while (!stop_) {
            const bool any = pages_.Count() != 0 || pages_.Pid() != 0;
            const HANDLE signs[2] = {wake_, pages_.Fresh()};
            WaitForMultipleObjects(any ? 2 : 1, signs, FALSE, any ? 16 : 250);
            if (stop_) break;
            const uint64_t now = GetTickCount64();
            if (any && !warned && GetFileAttributesW((directory_ + L"\\" + kProgram).c_str()) == INVALID_FILE_ATTRIBUTES) {
                warned = true;
                Log("ScarlettNui.exe is missing: the resources run without their pages");
            }
            HWND game = input_.Game();
            if (now >= nextLook) { game = FindGameWindow(); nextLook = now + 500; if (any || input_.Owes()) input_.Attach(game); }
            const InUnitsOf units(game);
            RECT r{};
            const bool seen = game && IsWindowVisible(game) && !IsIconic(game) && GetClientRect(game, &r) && r.right > 0 && r.bottom > 0;
            if (seen) pages_.Resize(r.right, r.bottom);
            pages_.Show(seen);
            const bool world = plugin_.world && plugin_.world(), runs = world || (plugin_.runs && plugin_.runs());
            Pass(now, runs, seen && InFront());
            loading_.Step(now, runs, world, [this](int level, const std::string& r, const std::string& text) { OnPageLog(level, r, text); });
            const bool was = pages_.Drawn(), busy = plugin_.busy && plugin_.busy();
            if (!warned) pages_.Step(now, *this);
            {
                std::lock_guard<std::mutex> lock(mu_);
                busy_ = busy;
                if (keysFile_.Look(now, keys_)) input_.Use(keys_);
                if (!pages_.Drawn()) { writing_.clear(); empty_.clear(); }
                if (was && !pages_.Drawn() && wanted_.Any()) {  // it ended with the control in its hands
                    wanted_ = {};
                    released_ = true;
                }
                if (own_.Any() && (!pages_.Has(panel::kName) || (was && !pages_.Drawn()))) {  // another server, or the process fell
                    pages_.Close(panel::kName);
                    own_ = {};
                    ownGone_ = true;
                }
                Empty(now);
                Apply();
            }
            input_.Watch(InFront());
            Phone(now);
            Pad(now);
            if (const bool out = onlyWindow_; out != out_) { out_ = out; frame_.SetPages(out || way_ == Way::Untried || way_ == Way::Window ? nullptr : &pages_); Log(out ? "the server wants them in a window" : "inside the frame again"); }
            if (any && pages_.Drawn() && !out_) Frame(now);
            if (pages_.Drawn() && seen && !frame_.PagesInFrame()) window.Draw(pages_, game); else window.Hide();
            PageWindow::Pump();
        }
        input::detail::g_knock = 0;
        window.Destroy();
        { std::lock_guard<std::mutex> lock(mu_); wanted_ = {}; Apply(); }
        input_.Detach();
        pages_.Drop();
        if (way_ == Way::Trying) trial_.Good();  // the game closes: it was not a fall
    }

    /// The title of the game waits for a button that nobody knows that has to be pressed.
    void Pass(uint64_t now, bool runs, bool front) {
        const bool waiting = session_ && plugin_.runs && !runs && !loading_.KeepsTitle();
        const int before = knock_.Pressed();
        const Knock::Press press = knock_.Step(now, waiting, front);
        int key = 0;
        if (press == Knock::Press::Mouse) key = VK_LBUTTON;
        else if (press == Knock::Press::Button) { std::lock_guard<std::mutex> lock(mu_); key = keys_.button; }
        input::detail::g_knock.store(key, std::memory_order_release);
        if (before == 0 && knock_.Pressed() != 0) { knockAt_ = now; Log("the game is in front and runs no scripts yet: its title is passed for the player"); }
        if (runs && knockAt_ != 0) { Log("the game runs its scripts " + std::to_string((now - knockAt_) / 1000) + " seconds later, with " + std::to_string(knock_.Pressed()) + " presses"); knockAt_ = 0; }
    }

    /// The part of the pages that goes to the screen of the phone of the game.
    void Phone(uint64_t now) {
        Cut cut;
        bool over = false;
        {
            std::lock_guard<std::mutex> lock(mu_);
            over = applied_.over;
            const auto [w, h] = pages_.Size();
            const Cut there = place_.On(w, h);
            const bool in = pages_.Drawn() && frame_.PagesInFrame();
            if (inPhone_ && in) cut = there;
            pages_.SetHole(in && (inPhone_ || (outAt_ != 0 && now < outAt_ + kLingerMs)) ? there.Wider(w, h) : Cut{});
        }
        input_.Cage(over ? Cut{} : cut);
        int x = -1, y = -1;
        if (cut.Any() && (!input_.Caged() || !input_.PointerAt(x, y))) x = y = -1;
        glass_.Step(pages_, cut, x, y);
    }

    /// The gamepad in the page that has the control. If the game hears it too, it is of the game.
    void Pad(uint64_t now) {
        if (!plugin_.pad) return;
        bool keys = false, pointer = false;
        if (pages_.Drawn() && InFront() && !(plugin_.busy && plugin_.busy())) input_.ForPad(keys, pointer);
        const bool on = keys || pointer;
        if (!on && !padOn_) return;
        padOn_ = on;
        for (const PadHand::Act& a : hand_.Step(now, on ? plugin_.pad() : PadState{}, keys, pointer)) {
            switch (a.what) {
                case PadHand::Do::Move: input_.PadMove(a.x, a.y); break;
                case PadHand::Do::Press: input_.PadClick(true); break;
                case PadHand::Do::LetGo: input_.PadClick(false); break;
                case PadHand::Do::Wheel: input_.PadWheel(a.y); break;
                case PadHand::Do::Key: input_.PadKey(uint32_t(a.x), true, false); break;
                case PadHand::Do::KeyAgain: input_.PadKey(uint32_t(a.x), true, true); break;
                case PadHand::Do::KeyUp: input_.PadKey(uint32_t(a.x), false, false); break;
                case PadHand::Do::TakeBack: input_.TakeBack(); break;
            }
        }
    }

    // ---- The way into the frame.

    enum class Way { Untried, Trying, Good, Window };

    /// If the game fell while the way in was being tried, the next time it knows: after two falls, only the window.
    void Frame(uint64_t now) {
        if (way_ == Way::Untried) {
            const int falls = trial_.Falls();
            if (plugin_.window || falls >= kTrials) {
                way_ = Way::Window;
                Log(falls >= kTrials ? "the game closed twice while they were drawn inside its frame: with this version they go in a window" : "in a window, as asked");
                return;
            }
            trial_.Begin();
            frame_.SetPages(&pages_);
            const bool in = frame_.IsInstalled() || frame_.Install();
            Log("into the frame: " + std::string(in ? "ready, " : "no way, so in a window: ") + frame_.LastStatus());
            way_ = in ? Way::Trying : Way::Window;
            since_ = now;
            if (!in) trial_.Good();
            return;
        }
        if (way_ != Way::Trying) return;
        if (frame_.FramesSeen() == 0 && now - since_ < kBlindMs) return;  // the game did not draw anything yet
        if (provenFrom_ == 0) provenFrom_ = now;
        if (now - provenFrom_ < kProvenMs) return;
        const bool drawn = frame_.FramesWithPages() > 60;
        way_ = drawn ? Way::Good : Way::Window;
        trial_.Good();
        Log(drawn ? "inside the frame, " + std::to_string(frame_.FramesWithPages()) + " frames so far" : "they did not get into the frame in 15 seconds (" + std::to_string(frame_.FramesSeen()) + " frames seen): they go in a window");
        provenFrom_ = 0;
    }

    // ---- What the pages say.

    void OnPageCall(PageCall& call) override {
        std::lock_guard<std::mutex> lock(callsMu_);
        if (_stricmp(call.resource.c_str(), panel::kName) == 0) { if (ownCalls_.size() < 256) ownCalls_.push_back(std::move(call)); return; }
        if (calls_.size() < 1024) calls_.push_back(std::move(call)); else pages_.Answer(call.number, 503, "", "");
    }
    void OnPageLoaded(const std::string& page) override { loading_.Loaded(page); }
    void OnPageEmpty(const std::string& page, bool empty) override {
        std::lock_guard<std::mutex> lock(mu_);
        if (empty && empty_.size() < 1024) empty_.insert(page); else empty_.erase(page);
    }
    void OnPageWriting(const std::string& page, bool on) override {
        std::lock_guard<std::mutex> lock(mu_);
        if (on) writing_ = page; else if (writing_ == page) writing_.clear();
        Apply();
    }
    void OnPageLog(int level, const std::string& resource, const std::string& text) override {
        {
            std::lock_guard<std::mutex> lock(logMu_);  // the pages of the objects have another thread
            const uint64_t second = GetTickCount64() / 1000;
            if (second != logSecond_) { logSecond_ = second; logLines_ = 0; }
            if (++logLines_ > 60) return;
        }
        Log((resource.empty() ? "" : "[" + resource + "] ") + std::string(level == 2 ? "ERROR " : level == 1 ? "WARNING " : "") + text.substr(0, 2048));
    }

    d3d12::D3D12OverlayHost& frame_;
    Pages pages_;
    Boards boards_;  // the pages of the objects, in another process and with another thread
    std::mutex logMu_;
    Input input_;
    Loading loading_;
    Plugin plugin_;
    std::wstring directory_;
    Trial trial_;
    GlassPainter glass_;  // these, only for the thread of the pages
    PadHand hand_;
    Knock knock_;
    uint64_t knockAt_ = 0;
    bool padOn_ = false;
    std::thread thread_;
    HANDLE wake_ = nullptr;
    std::atomic<bool> stop_{false}, onlyWindow_{false}, session_{false}, mayRest_{true};
    bool out_ = false;

    std::mutex mu_, callsMu_;
    Hold wanted_, applied_, own_;
    bool ownGone_ = false;
    bool released_ = false, inPhone_ = false, busy_ = false;
    std::string writing_;  // the page where the player is writing
    std::set<std::string> empty_;  // the ones of which nothing is seen
    std::string emptyOf_;
    uint64_t emptyFrom_ = 0;
    PhoneKeys keys_;
    PhoneKeysFile keysFile_;
    Place place_;
    uint64_t outAt_ = 0;
    std::vector<PageCall> calls_, ownCalls_;
    PadState pad_;
    uint64_t padAt_ = 0, logSecond_ = 0, since_ = 0, provenFrom_ = 0;
    int logLines_ = 0;
    Way way_ = Way::Untried;
};

}  // namespace scarlett::nui
