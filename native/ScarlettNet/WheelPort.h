// SPDX-License-Identifier: Apache-2.0
// The steering wheels of this computer, through DirectInput 8, which comes with Windows and is what all of their makers support.
// Two doors to each one: to listen, shared with whoever wants it, and to push, only for us and only while the player drives.
// All of it happens in one thread, which also has the window that DirectInput asks for. Nobody sees it.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#define DIRECTINPUT_VERSION 0x0800
#include <cfgmgr32.h>
#include <dinput.h>
#include <hidsdi.h>
#include <objbase.h>

#include "WheelDesk.h"

#include <cwctype>
#include <memory>
#include <thread>

#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "dinput8.lib")  // only for the description of its own formats: the DLL is opened below
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

namespace scarlett::wheel {

class WindowsPort : public Port {
public:
    static constexpr DWORD kPushUs = 250000;    // what a push lasts if nobody says anything more
    static constexpr uint64_t kAgainMs = 100;   // and how often it is said again
    static constexpr size_t kMost = 8;

    /// In the thread that is going to use it.
    bool Open() {
        com_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        // By its whole path: some mods leave another one with the same name next to the game.
        wchar_t path[MAX_PATH]{};
        const UINT n = GetSystemDirectoryW(path, MAX_PATH - 16);
        if (n == 0 || n > MAX_PATH - 16) return false;
        wcscat_s(path, L"\\dinput8.dll");
        library_ = LoadLibraryW(path);
        using Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, void**, IUnknown*);
        const auto create = library_ == nullptr ? nullptr : reinterpret_cast<Create>(GetProcAddress(library_, "DirectInput8Create"));
        if (create == nullptr || FAILED(create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W, reinterpret_cast<void**>(&input_), nullptr)) || input_ == nullptr) { Say("DirectInput does not open: no steering wheel can be used"); return false; }
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"ScarlettWheel";
        RegisterClassW(&wc);
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
        return window_ != nullptr;
    }
    void Close() {
        for (auto& o : open_) Drop(*o);
        open_.clear();
        if (input_ != nullptr) { input_->Release(); input_ = nullptr; }
        if (window_ != nullptr) { DestroyWindow(window_); window_ = nullptr; }
        if (com_) CoUninitialize();
        com_ = false;
        plugged_ = 0;
    }

    bool Look(std::vector<Device>& all) override {
        if (input_ == nullptr) return false;
        // Asking DirectInput is slow. What is plugged in is not, and it only changes now and then.
        const uint64_t plugged = Plugged();
        if (plugged == plugged_) return false;
        if (plugged != tried_) { tried_ = plugged; tries_ = 0; }
        plugged_ = plugged;
        std::vector<DIDEVICEINSTANCEW> found;
        input_->EnumDevices(DI8DEVCLASS_GAMECTRL, [](const DIDEVICEINSTANCEW* d, void* to) -> BOOL {
            auto& out = *static_cast<std::vector<DIDEVICEINSTANCEW>*>(to);
            out.push_back(*d);
            return out.size() < 32 ? DIENUM_CONTINUE : DIENUM_STOP;
        }, &found, DIEDFL_ATTACHEDONLY);
        bool changed = false;
        for (size_t i = open_.size(); i > 0; --i) {
            bool still = false;
            for (const auto& d : found) still = still || IsEqualGUID(d.guidInstance, open_[i - 1]->instance);
            if (still) continue;
            Drop(*open_[i - 1]);
            open_.erase(open_.begin() + ptrdiff_t(i - 1));
            changed = true;
        }
        for (const auto& d : found) {
            bool have = open_.size() >= kMost;
            for (const auto& o : open_) have = have || IsEqualGUID(d.guidInstance, o->instance);
            if (!have && Add(d)) changed = true;
        }
        if (!changed) return false;
        all.clear();
        for (const auto& o : open_) all.push_back(o->about);
        return true;
    }

    bool Read(const std::string& id, Reading& out) override {
        One* o = Find(id);
        if (o == nullptr) return false;
        DIJOYSTATE2 s{};
        HRESULT hr = o->ear->Poll();
        if (FAILED(hr)) { o->ear->Acquire(); o->ear->Poll(); }
        hr = o->ear->GetDeviceState(sizeof(s), &s);
        if (FAILED(hr)) { plugged_ = 0; return false; }
        const LONG axes[kAxes] = {s.lX, s.lY, s.lZ, s.lRx, s.lRy, s.lRz, s.rglSlider[0], s.rglSlider[1]};
        for (int a = 0; a < kAxes; ++a) out.axis[a] = (o->axes >> a & 1) != 0 ? (std::clamp)(float(axes[a]) / 65535.0f, 0.0f, 1.0f) : 0.0f;
        for (int b = 0; b < 128; ++b) if ((s.rgbButtons[b] & 0x80) != 0) out.Press(b);
        if (const DWORD pov = s.rgdwPOV[0]; o->cross && LOWORD(pov) != 0xFFFF) {
            if (pov <= 4500 || pov >= 31500) out.Press(kCross);
            if (pov >= 13500 && pov <= 22500) out.Press(kCross + 1);
            if (pov >= 22500 && pov <= 31500) out.Press(kCross + 2);
            if (pov >= 4500 && pov <= 13500) out.Press(kCross + 3);
        }
        return true;
    }

    bool Take(const std::string& id, bool ours) override {
        One* o = Find(id);
        if (o == nullptr) return false;
        LetGo(*o);
        if (!ours) return true;
        const char* step = "opening it";
        HRESULT hr = input_->CreateDevice(o->instance, &o->arm, nullptr);
        if (SUCCEEDED(hr)) { step = "its format"; hr = o->arm->SetDataFormat(&c_dfDIJoystick2); }
        if (SUCCEEDED(hr)) { step = "having it alone"; hr = o->arm->SetCooperativeLevel(window_, DISCL_EXCLUSIVE | DISCL_BACKGROUND); }
        if (SUCCEEDED(hr)) {
            // Its own spring would pull against ours. It comes back when it is let go.
            o->spring = Get(o->arm, DIPROP_AUTOCENTER, DIPROPAUTOCENTER_ON);
            Set(o->arm, DIPROP_AUTOCENTER, DIPROPAUTOCENTER_OFF);
            Set(o->arm, DIPROP_FFGAIN, DI_FFNOMINALMAX);
            step = "taking it";
            hr = o->arm->Acquire();
        }
        if (SUCCEEDED(hr)) {
            o->arm->SendForceFeedbackCommand(DISFFC_RESET);
            o->arm->SendForceFeedbackCommand(DISFFC_SETACTUATORSON);
            step = "a constant force";
            DICONSTANTFORCE none{0};
            hr = Effect(*o, GUID_ConstantForce, &none, sizeof(none), &o->push);
            DICONDITION still{};
            still.dwPositiveSaturation = still.dwNegativeSaturation = DI_FFNOMINALMAX;
            if (SUCCEEDED(hr)) Effect(*o, GUID_Damper, &still, sizeof(still), &o->damper);  // not all of them have it
        }
        if (SUCCEEDED(hr)) { if (!o->pushed) { o->pushed = true; Say("its motor is ready" + std::string(o->damper != nullptr ? "" : ", without a damper")); } return true; }
        char line[96];
        std::snprintf(line, sizeof(line), "its motor could not be used: %s (0x%08lX)", step, static_cast<unsigned long>(hr));
        if (o->refused != hr) { o->refused = hr; Say(line); }
        LetGo(*o);
        return false;
    }

    bool Push(const std::string& id, float force, float damp) override {
        One* o = Find(id);
        if (o == nullptr || o->push == nullptr) return false;
        const uint64_t now = GetTickCount64();
        const LONG level = LONG((std::clamp)(force, -1.0f, 1.0f) * DI_FFNOMINALMAX), hard = LONG((std::clamp)(damp, 0.0f, 1.0f) * DI_FFNOMINALMAX);
        // At rest nothing has to be said, and the cable is left alone.
        if (level == 0 && hard == 0) {
            if (!o->on) return true;
            o->on = false;
            o->level = 0;
            if (o->damper != nullptr) o->damper->Stop();
            return Well(o->push->Stop());
        }
        const bool again = !o->on || now - o->saidMs >= kAgainMs;
        if (again || std::abs(level - o->level) >= 30) {
            DICONSTANTFORCE f{level};
            if (!Well(Tell(o->push, &f, sizeof(f), again))) return false;
            o->level = level;
        }
        if (again && o->damper != nullptr) {
            DICONDITION d{};
            d.lPositiveCoefficient = d.lNegativeCoefficient = hard;
            d.dwPositiveSaturation = d.dwNegativeSaturation = DI_FFNOMINALMAX;
            Tell(o->damper, &d, sizeof(d), true);
        }
        if (again) { o->saidMs = now; o->on = true; }
        return true;
    }

    bool InFront() override {
        DWORD pid = 0;
        if (const HWND h = GetForegroundWindow()) GetWindowThreadProcessId(h, &pid);
        return pid == GetCurrentProcessId();
    }
    void TakeLines(std::vector<std::string>& out) override { out.insert(out.end(), lines_.begin(), lines_.end()); lines_.clear(); }

private:
    struct One {
        Device about;
        GUID instance{};
        IDirectInputDevice8W *ear = nullptr, *arm = nullptr;
        IDirectInputEffect *push = nullptr, *damper = nullptr;
        uint32_t axes = 0;
        int sliders = 0;
        bool cross = false, on = false, pushed = false;
        DWORD spring = DIPROPAUTOCENTER_ON;
        LONG level = 0;
        HRESULT refused = S_OK;
        uint64_t saidMs = 0;
    };

    One* Find(const std::string& id) { for (auto& o : open_) if (o->about.id == id) return o.get(); return nullptr; }
    void Say(const std::string& s) { lines_.push_back(s); }
    void SayOnce(const std::string& s) { if (std::find(once_.begin(), once_.end(), s) == once_.end()) { once_.push_back(s); Say(s); } }
    static bool Well(HRESULT hr) { return SUCCEEDED(hr); }

    static DIPROPDWORD Property(DWORD value) {
        DIPROPDWORD p{};
        p.diph.dwSize = sizeof(p);
        p.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        p.diph.dwHow = DIPH_DEVICE;
        p.dwData = value;
        return p;
    }
    static void Set(IDirectInputDevice8W* d, const GUID& what, DWORD value) { const DIPROPDWORD p = Property(value); d->SetProperty(what, &p.diph); }
    static DWORD Get(IDirectInputDevice8W* d, const GUID& what, DWORD otherwise) { DIPROPDWORD p = Property(0); return SUCCEEDED(d->GetProperty(what, &p.diph)) ? p.dwData : otherwise; }

    /// A number that changes when something is plugged in or out.
    static uint64_t Plugged() {
        GUID hid;
        HidD_GetHidGuid(&hid);
        ULONG size = 0;
        uint64_t sum = 1469598103934665603ull;
        if (CM_Get_Device_Interface_List_SizeW(&size, &hid, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return sum;
        std::vector<wchar_t> names(size + 16);
        if (CM_Get_Device_Interface_ListW(&hid, nullptr, names.data(), ULONG(names.size()), CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return sum;
        for (size_t i = 0; i + 1 < names.size() && (names[i] != 0 || names[i + 1] != 0); ++i) sum = (sum ^ uint64_t(names[i])) * 1099511628211ull;
        return sum;
    }

    static std::string Name(const wchar_t* from) {
        char out[200]{};
        WideCharToMultiByte(CP_UTF8, 0, from, -1, out, sizeof(out) - 1, nullptr, nullptr);
        std::string name;
        for (const char* c = out; *c != 0; ++c) if (static_cast<unsigned char>(*c) >= 32) name += *c;
        return name.empty() ? "?" : name;
    }

    /// Wheels, and what is not a gamepad and can be their pedals. Why one of them is left alone goes to the log.
    bool Add(const DIDEVICEINSTANCEW& d) {
        const auto vendor = uint16_t(LOWORD(d.guidProduct.Data1)), product = uint16_t(HIWORD(d.guidProduct.Data1));
        const BYTE type = GET_DIDEVICE_TYPE(d.dwDevType);
        const bool known = IsWheel(vendor, product), looks = type == DI8DEVTYPE_DRIVING;
        if (pads::KindOf(vendor, product) != pads::Kind::None || (type == DI8DEVTYPE_GAMEPAD && !known)) return false;
        auto o = std::make_unique<One>();
        o->instance = d.guidInstance;
        const std::string name = Name(d.tszProductName);
        if (FAILED(input_->CreateDevice(d.guidInstance, &o->ear, nullptr)) || o->ear == nullptr) return false;
        const std::string who = name + " (" + IdOf(vendor, product) + ")";
        DIPROPGUIDANDPATH at{};
        at.diph.dwSize = sizeof(at);
        at.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        at.diph.dwHow = DIPH_DEVICE;
        if (SUCCEEDED(o->ear->GetProperty(DIPROP_GUIDANDPATH, &at.diph))) {
            std::wstring path(at.wszPath);
            for (wchar_t& c : path) c = wchar_t(std::towupper(c));
            // Windows gives this one to the games as if it were an Xbox gamepad: the game already hears it.
            if (path.find(L"IG_") != std::wstring::npos) { if (known || looks) SayOnce(who + " is left to the game: Windows gives it to it as an Xbox gamepad"); Drop(*o); return false; }
        }
        DIDEVCAPS caps{};
        caps.dwSize = sizeof(caps);
        DIPROPRANGE range{};
        range.diph.dwSize = sizeof(range);
        range.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        range.diph.dwHow = DIPH_DEVICE;
        range.lMax = 65535;
        HRESULT hr = o->ear->SetDataFormat(&c_dfDIJoystick2);
        if (SUCCEEDED(hr)) hr = o->ear->SetCooperativeLevel(window_, DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
        if (SUCCEEDED(hr)) hr = o->ear->GetCapabilities(&caps);
        if (FAILED(hr)) {
            // It may still be waking up: a few more times.
            if (known || looks) { SayOnce(who + " does not open"); if (++tries_ < 5) plugged_ = 0; }
            Drop(*o);
            return false;
        }
        o->ear->SetProperty(DIPROP_RANGE, &range.diph);
        Set(o->ear, DIPROP_DEADZONE, 0);
        Set(o->ear, DIPROP_SATURATION, 10000);
        o->ear->EnumObjects([](const DIDEVICEOBJECTINSTANCEW* x, void* to) -> BOOL {
            One& one = *static_cast<One*>(to);
            const GUID axes[] = {GUID_XAxis, GUID_YAxis, GUID_ZAxis, GUID_RxAxis, GUID_RyAxis, GUID_RzAxis};
            for (int a = 0; a < 6; ++a) if (IsEqualGUID(x->guidType, axes[a])) one.axes |= 1u << a;
            if (IsEqualGUID(x->guidType, GUID_Slider) && one.sliders < 2) one.axes |= 1u << (6 + one.sliders++);
            return DIENUM_CONTINUE;
        }, o.get(), DIDFT_AXIS);
        o->cross = caps.dwPOVs > 0;
        int copy = 1;
        while (Find(IdOf(vendor, product, copy)) != nullptr) ++copy;
        const bool motor = (caps.dwFlags & DIDC_FORCEFEEDBACK) != 0;
        o->about = {IdOf(vendor, product, copy), name, known || looks || motor, motor};
        o->ear->Acquire();
        if (!o->about.wheel) SayOnce(who + " is not a steering wheel: it can be its pedals or its handbrake");
        open_.push_back(std::move(o));
        return true;
    }

    /// A force along the steering, which is always the first axis of these devices.
    static DIEFFECT Shape(void* what, DWORD size, DWORD* axis, LONG* way) {
        DIEFFECT e{};
        e.dwSize = sizeof(e);
        e.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
        e.dwDuration = kPushUs;
        e.dwGain = DI_FFNOMINALMAX;
        e.dwTriggerButton = DIEB_NOTRIGGER;
        e.dwTriggerRepeatInterval = INFINITE;
        e.cAxes = 1;
        e.rgdwAxes = axis;
        e.rglDirection = way;
        e.cbTypeSpecificParams = size;
        e.lpvTypeSpecificParams = what;
        return e;
    }
    static HRESULT Effect(One& o, const GUID& kind, void* what, DWORD size, IDirectInputEffect** out) {
        DWORD axis = DIJOFS_X;
        LONG way = 0;
        const DIEFFECT e = Shape(what, size, &axis, &way);
        return o.arm->CreateEffect(kind, &e, out, nullptr);
    }
    static HRESULT Tell(IDirectInputEffect* effect, void* what, DWORD size, bool again) {
        DIEFFECT e{};
        e.dwSize = sizeof(e);
        e.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
        e.cbTypeSpecificParams = size;
        e.lpvTypeSpecificParams = what;
        return effect->SetParameters(&e, DIEP_TYPESPECIFICPARAMS | (again ? DIEP_START : 0));
    }

    void LetGo(One& o) {
        for (IDirectInputEffect** e : {&o.push, &o.damper}) if (*e != nullptr) { (*e)->Stop(); (*e)->Release(); *e = nullptr; }
        o.on = false;
        o.level = 0;
        if (o.arm == nullptr) return;
        o.arm->SendForceFeedbackCommand(DISFFC_STOPALL);
        o.arm->Unacquire();
        Set(o.arm, DIPROP_AUTOCENTER, o.spring);
        o.arm->Release();
        o.arm = nullptr;
    }
    void Drop(One& o) {
        LetGo(o);
        if (o.ear != nullptr) { o.ear->Unacquire(); o.ear->Release(); o.ear = nullptr; }
    }

    bool com_ = false;
    HMODULE library_ = nullptr;
    IDirectInput8W* input_ = nullptr;
    HWND window_ = nullptr;
    uint64_t plugged_ = 0, tried_ = 0;
    int tries_ = 0;
    std::vector<std::unique_ptr<One>> open_;
    std::vector<std::string> lines_, once_;
};

/// The thread, for as long as the wheel is on.
class Wheel {
public:
    static Wheel& The() { static Wheel one; return one; }
    ~Wheel() { if (thread_.joinable()) thread_.detach(); }  // the game has closed, and Windows has already ended it

    void Open(Desk::Plugin plugin) { desk_.Open(std::move(plugin)); }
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
    }
    bool On() { std::lock_guard<std::mutex> lock(run_); return thread_.joinable(); }
    Desk& TheDesk() { return desk_; }

private:
    void Run() {
        if (port_.Open()) {
            for (uint32_t wait = 0;;) {
                const DWORD got = MsgWaitForMultipleObjects(1, &stop_, FALSE, wait, QS_ALLINPUT);
                if (got == WAIT_OBJECT_0 || got == WAIT_FAILED) break;
                for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
                wait = desk_.Turn(GetTickCount64());
            }
        }
        desk_.Close();
        port_.Close();
    }

    std::mutex run_;  // who turns it on and off
    std::thread thread_;
    HANDLE stop_ = nullptr;
    WindowsPort port_;
    Desk desk_{port_};
};

}  // namespace scarlett::wheel
