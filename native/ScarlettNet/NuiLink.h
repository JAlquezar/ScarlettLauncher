// SPDX-License-Identifier: Apache-2.0
// The other end of ScarlettNui.exe: starts it, talks to it and starts it again if it falls. The game never waits for it.
#pragma once

#include "../ScarlettNui/NuiProtocol.h"
#include "NuiPicture.h"
#include "ScriptPages.h"
#include "ScriptPackage.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace scarlett::nui {

/// One life of the process.
class Process {
public:
    Process() = default;
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    ~Process() { Stop(); }

    bool Start(const std::wstring& exe, const std::wstring& arguments, std::string& why) {
        SECURITY_ATTRIBUTES open{sizeof(open), nullptr, TRUE};
        HANDLE childIn = nullptr, childOut = nullptr;
        if (!CreatePipe(&childIn, &in_, &open, 1 << 16) || !CreatePipe(&out_, &childOut, &open, 1 << 16)) { why = "no pipes"; return false; }
        SetHandleInformation(in_, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out_, HANDLE_FLAG_INHERIT, 0);
        // It inherits its two pipes and nothing else of the game.
        HANDLE pass[2] = {childIn, childOut};
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        std::vector<uint8_t> room(size);
        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = childIn;
        si.StartupInfo.hStdOutput = childOut;
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
        InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size);
        UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, sizeof(pass), nullptr, nullptr);
        std::wstring line = L"\"" + exe + L"\" " + arguments;
        PROCESS_INFORMATION pi{};
        const BOOL ok = CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si.StartupInfo, &pi);
        const DWORD error = GetLastError();
        DeleteProcThreadAttributeList(si.lpAttributeList);
        CloseHandle(childIn);
        CloseHandle(childOut);
        if (!ok) { why = "ScarlettNui.exe did not start: error " + std::to_string(error); return false; }
        // If the game ends in any way, so does it.
        job_ = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        AssignProcessToJobObject(job_, pi.hProcess);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        process_ = pi.hProcess;
        pid_ = pi.dwProcessId;
        alive_ = true;
        reader_ = std::thread([this] { Read(); });
        writer_ = std::thread([this] { Write(); });
        return true;
    }

    void Stop() {
        {
            std::lock_guard<std::mutex> lock(mu_);
            stop_ = true;
        }
        wake_.notify_all();
        if (process_) { TerminateProcess(process_, 0); }
        if (writer_.joinable()) writer_.join();
        if (reader_.joinable()) reader_.join();
        for (HANDLE* h : {&in_, &out_, &process_, &job_}) if (*h) { CloseHandle(*h); *h = nullptr; }
        alive_ = false;
    }

    bool Alive() const { return alive_.load(std::memory_order_acquire); }
    DWORD Pid() const { return pid_; }

    /// Any thread. It only leaves the message.
    void Send(ToPages kind, const mp::Writer& body) {
        std::lock_guard<std::mutex> lock(mu_);
        if (stop_ || queued_ > kMaxQueued) return;
        queue_.push_back(Frame(kind, body));
        queued_ += queue_.back().size();
        wake_.notify_one();
    }
    std::vector<std::pair<uint8_t, Bytes>> Take() { std::lock_guard<std::mutex> lock(mu_); return std::exchange(heard_, {}); }

    /// Gives it one handle of the game.
    HANDLE Give(HANDLE mine) {
        HANDLE theirs = nullptr;
        DuplicateHandle(GetCurrentProcess(), mine, process_, &theirs, 0, FALSE, DUPLICATE_SAME_ACCESS);
        return theirs;
    }

private:
    static constexpr size_t kMaxQueued = 64u << 20;

    void Read() {
        uint8_t kind = 0;
        Bytes body;
        while (ReadFrame(out_, kind, body)) {
            std::lock_guard<std::mutex> lock(mu_);
            if (heard_.size() < 4096) heard_.emplace_back(kind, std::move(body));
            body = {};
        }
        alive_.store(false, std::memory_order_release);
    }
    void Write() {
        std::unique_lock<std::mutex> lock(mu_);
        while (!stop_) {
            if (queue_.empty()) { wake_.wait(lock); continue; }
            const Bytes frame = std::move(queue_.front());
            queue_.pop_front();
            queued_ -= frame.size();
            lock.unlock();
            const bool ok = WriteAll(in_, frame.data(), frame.size());
            lock.lock();
            if (!ok) return;
        }
    }

    HANDLE in_ = nullptr, out_ = nullptr, process_ = nullptr, job_ = nullptr;
    DWORD pid_ = 0;
    std::atomic<bool> alive_{false};
    std::mutex mu_;
    std::condition_variable wake_;
    std::deque<Bytes> queue_;
    std::vector<std::pair<uint8_t, Bytes>> heard_;
    size_t queued_ = 0;
    bool stop_ = false;
    std::thread reader_, writer_;
};

/// One page: its name (the resource, or its loading screen), where it begins and the files that it may read.
struct PageFiles { std::string resource, page; int layer = 0; std::shared_ptr<const script::Package> package; std::string data; std::vector<std::string> early = {}; Cut place = {}; int wide = 0, high = 0; };

/// The pages as the game sees them. It remembers what is open, to open it again in another process.
/// One thread calls Step and Resize and does the slow work. The rest may be called from anywhere: they only leave messages.
class Pages final : public PictureSource {
public:
    static constexpr int kLives = 4;                    // starts within the time below; afterwards, no pages until the next session
    static constexpr uint64_t kLivesMs = 10 * 60000, kRestartMs = 1500, kReadyMs = 30000, kIdleMs = 60000;
    static constexpr size_t kMaxEarly = 1000;

    struct Listener {
        virtual ~Listener() = default;
        virtual void OnPageCall(PageCall& call) = 0;
        virtual void OnPageLog(int level, const std::string& resource, const std::string& text) = 0;
        virtual void OnPageLoaded(const std::string&) {}
        virtual void OnPageWriting(const std::string&, bool) {}
        /// Nothing of it is seen, or something is again.
        virtual void OnPageEmpty(const std::string&, bool) {}
    };

    ~Pages() override { Drop(); if (fresh_) CloseHandle(fresh_); }

    /// Where the program and the files are. Nothing starts until a resource has a page.
    void Configure(std::wstring exe, std::wstring cache, std::wstring store) {
        std::lock_guard<std::mutex> lock(mu_);
        exe_ = std::move(exe);
        cache_ = std::move(cache);
        store_ = std::move(store);
        if (!fresh_) fresh_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }

    // ---- Any thread.

    /// What a page keeps belongs to one server. The name is only a digest.
    void Session(const std::string& server) {
        const std::string digest = script::HexOf(Bytes(server.begin(), server.end())).substr(0, 24);
        const std::wstring profile = L"s" + std::wstring(digest.begin(), digest.end());
        std::lock_guard<std::mutex> lock(mu_);
        starts_.clear();
        failed_ = false;
        if (profile == profile_) return;  // the same server: whoever opened a page closes it
        open_.clear();
        count_ = 0;
        focus_ = {};
        profile_ = profile;
        drop_ = true;
    }
    void Open(PageFiles page) {
        std::lock_guard<std::mutex> lock(mu_);
        open_.erase(std::remove_if(open_.begin(), open_.end(), [&](const PageFiles& p) { return p.resource == page.resource; }), open_.end());
        open_.push_back(std::move(page));
        count_ = open_.size();
        if (process_ && !drop_) { SendOpen(open_.back()); SendPlace(open_.back()); }
    }
    void Close(const std::string& resource) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = std::find_if(open_.begin(), open_.end(), [&](const PageFiles& p) { return p.resource == resource; });
        if (it == open_.end()) return;
        open_.erase(it);
        count_ = open_.size();
        mp::Writer w;
        w.Array(1).Text(resource);
        Send(ToPages::Close, w);
        if (open_.empty()) idleSince_ = now_;
    }
    void CloseAll() { std::lock_guard<std::mutex> lock(mu_); open_.clear(); count_ = 0; focus_ = {}; drop_ = true; }
    size_t Count() const { std::lock_guard<std::mutex> lock(mu_); return open_.size(); }
    bool Has(const std::string& name) const { std::lock_guard<std::mutex> lock(mu_); return std::any_of(open_.begin(), open_.end(), [&](const PageFiles& p) { return p.resource == name; }); }

    /// Where the picture has a page, for the ones of the objects: the rest have all of it. The page is made smaller if it does not fit.
    void PlaceAt(const std::string& name, const Cut& place, int wide, int high) {
        std::lock_guard<std::mutex> lock(mu_);
        for (PageFiles& p : open_) if (p.resource == name) { p.place = place; p.wide = wide; p.high = high; if (process_ && !drop_) SendPlace(p); }
    }

    /// Before the page is ready its messages wait: they arrive in order and none is lost.
    void Say(const std::string& resource, const std::string& json) {
        std::lock_guard<std::mutex> lock(mu_);
        if (process_ && !drop_) { SendSay(resource, json); return; }
        for (PageFiles& p : open_) if (p.resource == resource && p.early.size() < kMaxEarly) p.early.push_back(json);  // its process starts later
    }
    void Answer(int64_t number, int status, const std::string& headers, const std::string& body) { mp::Writer w; w.Array(4).Int(number).Int(status).Text(headers).Text(body); Post(ToPages::Answer, w); }
    void Layer(const std::string& resource, int layer) {
        std::lock_guard<std::mutex> lock(mu_);
        for (PageFiles& p : open_) if (p.resource == resource) p.layer = layer;
        mp::Writer w;
        w.Array(2).Text(resource).Int(layer);
        Send(ToPages::Layer, w);
    }
    void SetFocus(const std::string& resource, bool keyboard, bool pointer) { std::lock_guard<std::mutex> lock(mu_); focus_ = {resource, keyboard, pointer}; SendFocus(); }
    void Show(bool shown) { std::lock_guard<std::mutex> lock(mu_); if (shown == shown_) return; shown_ = shown; SendShown(); }
    /// Whether a page that shows nothing may stop painting. Until the server says no.
    void Rest(bool may) { std::lock_guard<std::mutex> lock(mu_); if (may == rest_) return; rest_ = may; SendRest(); }
    /// How big the player wants the letters, in hundredths. A page reads it as --scarlett-text.
    void Letters(int hundredths) { std::lock_guard<std::mutex> lock(mu_); if (hundredths == letters_) return; letters_ = hundredths; SendLetters(); }
    void Links(bool allowed) { std::lock_guard<std::mutex> lock(mu_); if (allowed == links_) return; links_ = allowed; SendLinks(); }
    /// Whether the pages see the network of the player, and the server where the player is: its address, in numbers, and the port where it
    /// answers the web. They reach that one wherever it is.
    void Guard(bool closed) { std::lock_guard<std::mutex> lock(mu_); if (closed == guard_) return; guard_ = closed; SendNetwork(); }
    void Server(const std::string& address, int port, bool away = false) { std::lock_guard<std::mutex> lock(mu_); if (address == address_ && port == port_ && away == away_) return; address_ = address; port_ = port; away_ = away; SendNetwork(); }
    void Key(uint32_t message, uint64_t w, uint64_t l, uint32_t modifiers) { mp::Writer m; m.Array(4).Int(message).Int(int64_t(w)).Int(int64_t(l)).Int(modifiers); Post(ToPages::Key, m); }
    void Mouse(uint32_t message, uint32_t buttons, uint32_t data, int x, int y) { mp::Writer m; m.Array(5).Int(message).Int(buttons).Int(data).Int(x).Int(y); Post(ToPages::Mouse, m); }

    bool Ready() const { return ready_.load(); }
    bool Failed() const { std::lock_guard<std::mutex> lock(mu_); return failed_; }
    DWORD Pid() const { std::lock_guard<std::mutex> lock(mu_); return process_ ? process_->Pid() : 0; }
    /// The cursor of Windows that the page wants now. 0: none.
    UINT Pointer() const { return pointer_.load(); }
    /// Whether its program says when the player writes: an older one does not.
    bool TellsWriting() const { return tellsWriting_.load(); }
    /// There is something to draw.
    bool Drawn() const { return drawn_.load(std::memory_order_acquire); }
    HANDLE Fresh() const { return fresh_; }
    std::pair<int, int> Size() const { std::lock_guard<std::mutex> lock(mu_); return {width_, height_}; }

    /// Lends the picture to whoever draws it. Returns false, without calling, when there is none.
    bool Borrow(const std::function<void(const PictureReader&, uint32_t)>& use) override {
        if (count_.load() == 0) return false;  // nothing is open: an empty picture is not worth a turn of the card
        std::lock_guard<std::mutex> lock(pictureMu_);
        if (!picture_.Attached() || !Drawn()) return false;
        picture_.Take();
        if (picture_.Number() == 0) return false;
        use(picture_, generation_);
        return true;
    }

    Cut Hole() const override { return Cut::From(hole_.load(std::memory_order_acquire)); }
    void SetHole(const Cut& c) { hole_.store(c.Packed(), std::memory_order_release); }

    // ---- The thread of the pages.

    /// The size of the picture of the game, in pixels.
    void Resize(int width, int height) {
        width = (std::max)(0, (std::min)(kMaxSide, width));
        height = (std::max)(0, (std::min)(kMaxSide, height));
        std::lock_guard<std::mutex> lock(mu_);
        if (width == width_ && height == height_) return;
        width_ = width;
        height_ = height;
        if (process_ && width_ > 0 && height_ > 0) SendSize();
    }

    void Step(uint64_t now, Listener& to) {
        std::shared_ptr<Process> process;
        bool drop = false, idle = false;
        {
            std::lock_guard<std::mutex> lock(mu_);
            now_ = now;
            process = process_;
            drop = std::exchange(drop_, false);
            idle = open_.empty() && now - idleSince_ > kIdleMs;
        }
        if (process && drop) { Drop(); process = nullptr; }
        if (process) {
            const bool alive = process->Alive();
            for (auto& h : process->Take()) {
                try { mp::Reader r(h.second); r.Array(); Hear(ToGame(h.first), r, to); }
                catch (const std::exception&) { to.OnPageLog(2, "", "a message of ScarlettNui.exe did not fit"); }
            }
            if (!ready_ && alive && now - startedAt_ > kReadyMs) { to.OnPageLog(2, "", "the pages did not start in time"); Drop(); }
            else if (!alive) { to.OnPageLog(2, "", "the process of the pages ended; the game goes on"); Drop(); }
            else if (idle) Drop();  // nobody uses it: it goes, without counting as a fall
        }
        Begin(to);
    }

    void Drop() {
        std::shared_ptr<Process> p;
        { std::lock_guard<std::mutex> lock(mu_); p = std::exchange(process_, nullptr); }
        ready_ = false;
        drawn_ = false;
        pointer_ = 0;
        {
            std::lock_guard<std::mutex> lock(pictureMu_);
            picture_.Attach(nullptr);
            if (view_) { UnmapViewOfFile(view_); view_ = nullptr; }
            if (memory_) { CloseHandle(memory_); memory_ = nullptr; }
        }
        if (p) p->Stop();
    }

private:
    void Send(ToPages kind, const mp::Writer& body) { if (process_ && !drop_) process_->Send(kind, body); }  // with the lock
    void Post(ToPages kind, const mp::Writer& body) { std::lock_guard<std::mutex> lock(mu_); Send(kind, body); }

    void Begin(Listener& to) {
        std::wstring exe, arguments;
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (process_ || open_.empty() || failed_ || width_ <= 0 || height_ <= 0 || now_ < nextStart_) return;
            while (!starts_.empty() && now_ - starts_.front() > kLivesMs) starts_.pop_front();
            failed_ = starts_.size() >= size_t(kLives);
            if (!failed_) { starts_.push_back(now_); nextStart_ = now_ + kRestartMs; }
            exe = exe_;
            arguments = L"--cache \"" + cache_ + L"\" --data \"" + store_ + L"\" --profile " + (profile_.empty() ? L"none" : profile_);
        }
        if (Failed()) { to.OnPageLog(2, "", "the pages fell " + std::to_string(kLives) + " times: they stay off until the next session"); return; }
        auto p = std::make_shared<Process>();
        std::string why;
        if (!p->Start(exe, arguments, why)) { to.OnPageLog(2, "", why); return; }
        ready_ = false;
        std::lock_guard<std::mutex> lock(mu_);
        process_ = p;
        startedAt_ = idleSince_ = now_;
        SendSize();
        SendShown();
        SendLinks();
        SendNetwork();
        if (!rest_) SendRest();
        if (letters_ != 100) SendLetters();
        for (PageFiles& page : open_) {
            SendOpen(page);
            SendPlace(page);
            for (const std::string& json : std::exchange(page.early, {})) SendSay(page.resource, json);
        }
        SendFocus();
    }

    void Hear(ToGame kind, mp::Reader& r, Listener& to) {
        switch (kind) {
            case ToGame::Ready:
                if (r.Int() != kProtocol) { { std::lock_guard<std::mutex> lock(mu_); failed_ = drop_ = true; } to.OnPageLog(2, "", "ScarlettNui.exe is from another version: update the launcher"); break; }
                ready_ = true;
                to.OnPageLog(0, "", "pages ready, with WebView2 " + r.Text());
                tellsWriting_ = !r.End() && (r.Int() & kTellsWriting) != 0;
                break;
            case ToGame::Call: {
                PageCall c;
                c.number = r.Int();
                c.resource = r.Text();
                c.name = r.Text();
                c.method = r.Text();
                for (size_t n = r.Map(); n > 0; --n) { std::string name = r.Text(); c.headers.emplace_back(std::move(name), r.Text()); }
                c.body = r.Text();
                to.OnPageCall(c);
                break;
            }
            case ToGame::Log: { const int level = int(r.Int()); const std::string who = r.Text(); to.OnPageLog(level, who, r.Text()); break; }
            case ToGame::Pointer: pointer_ = UINT(r.Int()); break;
            case ToGame::Loaded: drawn_.store(true, std::memory_order_release); to.OnPageLoaded(r.Text()); break;
            case ToGame::Writing: { const std::string page = r.Text(); to.OnPageWriting(page, r.Truth()); break; }
            case ToGame::Empty: { const std::string page = r.Text(); to.OnPageEmpty(page, r.Truth()); break; }
            case ToGame::Failed: to.OnPageLog(2, "", "no pages: " + r.Text()); break;
            default: break;
        }
    }

    void SendOpen(const PageFiles& p) {
        mp::Writer w;
        w.Array(6).Text(p.resource).Text(p.page).Int(p.layer).Array(p.package->files.size());
        for (const script::PackageFile& f : p.package->files) w.Array(4).Text(f.path).Text(f.sha).Int(int64_t(f.bytes)).Bool(f.script);
        w.Text(p.data);
        const size_t hosts = (std::min)(size_t(64), size_t(p.package->MetaCount("page_host")));
        w.Array(hosts);
        for (size_t i = 0; i < hosts; ++i) w.Text(*p.package->Meta("page_host", int64_t(i)));
        Send(ToPages::Open, w);
    }
    void SendPlace(const PageFiles& p) {
        if (!p.place.Any()) return;
        mp::Writer w;
        w.Array(7).Text(p.resource).Int(p.place.left).Int(p.place.top).Int(p.place.Width()).Int(p.place.Height()).Int(p.wide).Int(p.high);
        Send(ToPages::Place, w);
    }
    void SendSay(const std::string& resource, const std::string& json) { mp::Writer w; w.Array(2).Text(resource).Text(json); Send(ToPages::Say, w); }
    void SendShown() { mp::Writer w; w.Array(1).Bool(shown_); Send(ToPages::Shown, w); }
    void SendRest() { mp::Writer w; w.Array(1).Bool(rest_); Send(ToPages::Rest, w); }
    void SendLetters() { mp::Writer w; w.Array(1).Int(letters_); Send(ToPages::Letters, w); }
    void SendLinks() { mp::Writer w; w.Array(1).Bool(links_); Send(ToPages::Links, w); }
    void SendNetwork() { mp::Writer w; w.Array(4).Bool(guard_).Text(address_).Int(port_).Bool(away_); Send(ToPages::Network, w); }
    void SendFocus() { mp::Writer w; w.Array(3).Text(focus_.resource).Bool(focus_.keyboard).Bool(focus_.pointer); Send(ToPages::Focus, w); }

    /// Each size is a new piece of memory: a picture is never read with the measures of another.
    void SendSize() {
        const uint64_t bytes = PictureBytes(uint32_t(width_), uint32_t(height_));
        const HANDLE memory = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, DWORD(bytes >> 32), DWORD(bytes), nullptr);
        void* view = memory ? MapViewOfFile(memory, FILE_MAP_ALL_ACCESS, 0, 0, 0) : nullptr;
        if (!view) { if (memory) CloseHandle(memory); return; }
        FormatPicture(view, uint32_t(width_), uint32_t(height_));
        {
            std::lock_guard<std::mutex> lock(pictureMu_);
            picture_.Attach(static_cast<PictureHead*>(view));
            ++generation_;
            if (view_) UnmapViewOfFile(view_);
            if (memory_) CloseHandle(memory_);
            view_ = view;
            memory_ = memory;
        }
        mp::Writer w;
        w.Array(4).Int(width_).Int(height_).Int(int64_t(process_->Give(memory))).Int(int64_t(process_->Give(fresh_)));
        Send(ToPages::Size, w);
    }

    struct Wants { std::string resource; bool keyboard = false, pointer = false; };
    mutable std::mutex mu_;
    std::mutex pictureMu_;
    std::wstring exe_, cache_, store_, profile_;
    std::vector<PageFiles> open_;
    std::shared_ptr<Process> process_;
    std::deque<uint64_t> starts_;
    uint64_t now_ = 0, nextStart_ = 0, startedAt_ = 0, idleSince_ = 0;
    bool failed_ = false, shown_ = true, links_ = true, rest_ = true, drop_ = false, guard_ = true;
    int letters_ = 100;
    std::string address_;  // of the server, in numbers
    int port_ = 0;
    bool away_ = false;  // see Permit in NuiNet.h
    std::atomic<bool> ready_{false}, drawn_{false}, tellsWriting_{false};
    std::atomic<size_t> count_{0};
    std::atomic<uint64_t> hole_{0};
    std::atomic<UINT> pointer_{0};
    Wants focus_;
    int width_ = 0, height_ = 0;
    HANDLE memory_ = nullptr, fresh_ = nullptr;
    void* view_ = nullptr;
    PictureReader picture_;
    uint32_t generation_ = 0;
};

}  // namespace scarlett::nui
