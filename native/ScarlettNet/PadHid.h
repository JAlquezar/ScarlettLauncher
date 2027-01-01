// SPDX-License-Identifier: Apache-2.0
// The gamepads of PlayStation and Switch, read from Windows without any other program. The one that runs the game reads them too, and
// gives them to it: here they are only for our menus, pages and voice. So they are opened shared and nothing is ever written to them.
// A thread of its own waits for them: one that goes away by Bluetooth does not hold a frame.
#pragma once

#include "PadReports.h"

#include <windows.h>

#include <cfgmgr32.h>
#include <hidsdi.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "hid.lib")

namespace scarlett::pads {

class PadHid {
public:
    static constexpr DWORD kSearchMs = 3000;
    static constexpr uint64_t kSilentMs = 1500;  // without a report for that long it is not there any more
    static constexpr size_t kMost = 4, kLongest = 1024;

    static PadHid& The() { static PadHid one; return one; }
    ~PadHid() { if (thread_.joinable()) thread_.detach(); }  // the game has closed, and Windows has already ended it

    void Start() {
        std::lock_guard<std::mutex> lock(run_);
        if (thread_.joinable()) return;
        stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (stop_ != nullptr) thread_ = std::thread([this] { Run(); });
    }
    void Stop() {
        std::lock_guard<std::mutex> lock(run_);
        if (!thread_.joinable()) return;
        SetEvent(stop_);
        thread_.join();
        CloseHandle(stop_);
        stop_ = nullptr;
        std::lock_guard<std::mutex> now(mu_);
        kind_ = Kind::None;
    }
    bool On() { std::lock_guard<std::mutex> lock(run_); return thread_.joinable(); }

    /// @param usedMs since somebody touched it
    bool Newest(uint64_t now, State& out, uint64_t& usedMs, Kind* kind = nullptr) {
        std::lock_guard<std::mutex> lock(mu_);
        if (kind_ == Kind::None || now > untilMs_) return false;
        out = state_;
        usedMs = now > usedMs_ ? now - usedMs_ : 0;
        if (kind != nullptr) *kind = kind_;
        return true;
    }

    void TakeLines(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        out.insert(out.end(), lines_.begin(), lines_.end());
        lines_.clear();
    }

private:
    struct Device {
        std::wstring path;
        HANDLE file = INVALID_HANDLE_VALUE, heard = nullptr;
        OVERLAPPED wait{};
        Kind kind = Kind::None;
        bool cable = false, spoke = false;
        Reach reach;
        State state;
        uint8_t report[kLongest];
        DWORD length = 0;

        Device() = default;
        Device(const Device&) = delete;
        Device& operator=(const Device&) = delete;
        ~Device() {
            if (file != INVALID_HANDLE_VALUE) {
                DWORD none = 0;
                if (CancelIoEx(file, &wait) || GetLastError() != ERROR_NOT_FOUND) GetOverlappedResult(file, &wait, &none, TRUE);  // until Windows lets go of `report`
                CloseHandle(file);
            }
            if (heard != nullptr) CloseHandle(heard);
        }
        bool Ask() {
            ResetEvent(heard);
            wait = OVERLAPPED{};
            wait.hEvent = heard;
            return ReadFile(file, report, length, nullptr, &wait) || GetLastError() == ERROR_IO_PENDING;
        }
    };

    /// Only what says in its name that it is of one of these makers is opened.
    static std::vector<std::wstring> Found() {
        std::vector<std::wstring> out;
        GUID hid;
        HidD_GetHidGuid(&hid);
        ULONG size = 0;
        if (CM_Get_Device_Interface_List_SizeW(&size, &hid, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || size < 2) return out;
        std::vector<wchar_t> names(size + 16);
        if (CM_Get_Device_Interface_ListW(&hid, nullptr, names.data(), static_cast<ULONG>(names.size()), CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return out;
        for (const wchar_t* at = names.data(); *at != 0; at += std::wcslen(at) + 1) {
            std::wstring name(at);
            for (wchar_t& c : name) c = static_cast<wchar_t>(std::towlower(c));
            if (name.find(L"054c") != std::wstring::npos || name.find(L"057e") != std::wstring::npos) out.push_back(std::move(name));
        }
        return out;
    }

    std::unique_ptr<Device> OpenOne(const std::wstring& path) {
        auto d = std::make_unique<Device>();
        d->path = path;
        d->file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (d->file == INVALID_HANDLE_VALUE) {
            // Another program hides it, or has it only for itself.
            if (GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_SHARING_VIOLATION) SayOnce(path, "a gamepad is there, but another program keeps it for itself (" + std::to_string(GetLastError()) + ")");
            return nullptr;
        }
        HIDD_ATTRIBUTES about{};
        about.Size = sizeof(about);
        if (!HidD_GetAttributes(d->file, &about)) return nullptr;
        d->kind = KindOf(about.VendorID, about.ProductID);
        PHIDP_PREPARSED_DATA parsed = nullptr;
        if (d->kind == Kind::None || !HidD_GetPreparsedData(d->file, &parsed)) return nullptr;
        HIDP_CAPS caps{};
        const bool known = HidP_GetCaps(parsed, &caps) == HIDP_STATUS_SUCCESS;
        HidD_FreePreparsedData(parsed);
        // A DualSense also has parts that are not the gamepad.
        if (!known || caps.UsagePage != 1 || (caps.Usage != 4 && caps.Usage != 5) || caps.InputReportByteLength < 10 || caps.InputReportByteLength > kLongest) return nullptr;
        d->length = caps.InputReportByteLength;
        d->cable = d->length == 64;
        d->heard = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        return d->heard != nullptr && d->Ask() ? std::move(d) : nullptr;
    }

    void Run() {
        std::vector<std::unique_ptr<Device>> open;
        ULONGLONG next = 0;
        for (;;) {
            const ULONGLONG now = GetTickCount64();
            if (now >= next) {
                for (const std::wstring& path : Found()) {
                    bool have = open.size() >= kMost;
                    for (const auto& d : open) have = have || d->path == path;
                    if (have) continue;
                    if (auto d = OpenOne(path)) open.push_back(std::move(d));
                }
                next = GetTickCount64() + kSearchMs;
            }
            HANDLE events[kMost + 1] = {stop_};
            for (size_t i = 0; i < open.size(); ++i) events[i + 1] = open[i]->heard;
            const ULONGLONG at = GetTickCount64();
            const DWORD got = WaitForMultipleObjects(static_cast<DWORD>(open.size() + 1), events, FALSE, at < next ? static_cast<DWORD>(next - at) : 0);
            if (got == WAIT_OBJECT_0 || got == WAIT_FAILED) return;
            // All of the ones that spoke, or the first one would not let the others be heard.
            for (size_t i = open.size(); i > 0; --i) {
                Device& d = *open[i - 1];
                DWORD bytes = 0;
                if (WaitForSingleObject(d.heard, 0) != WAIT_OBJECT_0) continue;
                const bool fine = GetOverlappedResult(d.file, &d.wait, &bytes, FALSE) != 0;
                if (fine && ReadReport(d.kind, d.cable, d.report, bytes, d.reach, d.state)) Hear(d);
                if (fine && d.Ask()) continue;
                Say(std::string(NameOf(d.kind)) + " is gone");
                { std::lock_guard<std::mutex> lock(mu_); if (who_ == &d) { who_ = nullptr; kind_ = Kind::None; } }
                open.erase(open.begin() + static_cast<ptrdiff_t>(i - 1));
            }
        }
    }

    /// With several, the last one that was touched.
    void Hear(Device& d) {
        if (!d.spoke) { d.spoke = true; Say(std::string(NameOf(d.kind)) + (d.cable ? " by USB" : " by Bluetooth") + ": our menus read it"); }
        const uint64_t now = GetTickCount64();
        const bool touched = d.state.Touched();
        std::lock_guard<std::mutex> lock(mu_);
        if (who_ != &d && !touched && kind_ != Kind::None && now <= untilMs_) return;
        who_ = &d;
        kind_ = d.kind;
        state_ = d.state;
        // By Bluetooth, the short reports may come only when something changes.
        untilMs_ = d.cable || (d.report[0] != 0x01 && d.report[0] != 0x3F) ? now + kSilentMs : UINT64_MAX;
        if (touched) usedMs_ = now;
    }

    void Say(const std::string& line) {
        std::lock_guard<std::mutex> lock(mu_);
        if (said_ < 40) { ++said_; lines_.push_back("[pad] " + line); }
    }
    void SayOnce(const std::wstring& path, const std::string& line) {
        if (path == refused_) return;
        refused_ = path;
        Say(line);
    }

    std::mutex run_;  // who turns it on and off
    std::thread thread_;
    HANDLE stop_ = nullptr;
    std::wstring refused_;

    std::mutex mu_;
    const Device* who_ = nullptr;  // only to compare
    Kind kind_ = Kind::None;
    State state_;
    uint64_t untilMs_ = 0, usedMs_ = 0;
    std::vector<std::string> lines_;
    int said_ = 0;
};

/// One reading of the gamepad for all that is ours, whichever it is.
class PadHub {
public:
    static PadHub& The() { static PadHub one; return one; }

    /// @param xbox  what XInput says, if there is one
    bool Read(uint64_t now, const State* xbox, State& out) {
        State hid;
        uint64_t used = 0;
        Kind kind = Kind::None;
        const bool there = PadHid::The().Newest(now, hid, used, &kind);
        if (xbox != nullptr && xbox->Touched()) xboxMs_.store(now, std::memory_order_relaxed);
        const uint64_t xboxMs = xboxMs_.load(std::memory_order_relaxed), hidMs = now - (std::min)(used, now);
        if (UseHid(xboxMs, hidMs, xbox != nullptr, there)) { out = hid; InUse().store(kind, std::memory_order_relaxed); return true; }
        if (xbox == nullptr) return false;
        out = *xbox;
        InUse().store(Kind::Xbox, std::memory_order_relaxed);
        return true;
    }

private:
    std::atomic<uint64_t> xboxMs_{0};
};

}  // namespace scarlett::pads
