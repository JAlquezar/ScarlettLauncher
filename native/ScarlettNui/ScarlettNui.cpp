// SPDX-License-Identifier: Apache-2.0
// Draws the pages of the resources in a process of its own, with WebView2. If it fails, the game does not notice.
// It has no window on the screen: WebView2 paints a visual that belongs to nobody, and Windows.Graphics.Capture gives
// its picture, which goes to the game through shared memory. The game is the only one that starts it and talks to it.
#include "NuiKeys.h"
#include "NuiNet.h"
#include "NuiProtocol.h"
#include "NuiRest.h"
#include "NuiScripts.h"
#include "NuiSites.h"

#include <DispatcherQueue.h>
#include <Windows.Graphics.Capture.Interop.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <wrl.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.h>

#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
namespace wf = winrt::Windows::Foundation;
namespace wgc = winrt::Windows::Graphics::Capture;
namespace wgd = winrt::Windows::Graphics::DirectX;
namespace wuc = winrt::Windows::UI::Composition;

namespace scarlett::nui {

constexpr UINT kWake = WM_APP + 1;
constexpr size_t kMaxBody = 8u << 20;
constexpr uint64_t kCallMs = 30000;
constexpr int kLogsPerSecond = 20;

struct Free { void operator()(void* p) const { CoTaskMemFree(p); } };
using Text16 = std::unique_ptr<wchar_t, Free>;
template <typename T, typename F> std::string TextOf(T* from, F get) {
    LPWSTR raw = nullptr;
    if (FAILED((from->*get)(&raw)) || !raw) return "";
    const Text16 hold(raw);
    return Utf8(raw, int(wcslen(raw)));
}

// ---------------------------------------------------------------- the picture

/// The pictures of a visual that is on no screen.
class Capture {
public:
    bool Start(const wuc::Visual& visual) {
        const D3D_DRIVER_TYPE kinds[] = {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP};
        for (D3D_DRIVER_TYPE kind : kinds)
            if (SUCCEEDED(D3D11CreateDevice(nullptr, kind, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device_, nullptr, &context_))) break;
        if (!device_) return false;
        ComPtr<IDXGIDevice> dxgi;
        if (FAILED(device_.As(&dxgi))) return false;
        winrt::com_ptr<::IInspectable> inspectable;
        if (FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), inspectable.put()))) return false;
        rtDevice_ = inspectable.as<wgd::Direct3D11::IDirect3DDevice>();
        visual_ = visual;
        return true;
    }

    void Resize(PictureHead* memory, HANDLE fresh, int width, int height) {
        Stop();
        std::lock_guard<std::mutex> lock(mu_);
        writer_.Attach(memory);
        fresh_ = fresh;
        width_ = width;
        height_ = height;
        staging_.Reset();
        D3D11_TEXTURE2D_DESC d{};
        d.Width = UINT(width);
        d.Height = UINT(height);
        d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_STAGING;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        device_->CreateTexture2D(&d, nullptr, &staging_);
        item_ = wgc::GraphicsCaptureItem::CreateFromVisual(visual_);
        pool_ = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(rtDevice_, wgd::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, {width, height});
        arrived_ = pool_.FrameArrived([this](const auto& pool, const auto&) { Take(pool); });
        session_ = pool_.CreateCaptureSession(item_);
        session_.IsCursorCaptureEnabled(false);
        session_.StartCapture();
    }

    void Stop() {
        if (pool_) pool_.FrameArrived(arrived_);
        if (session_) session_.Close();
        if (pool_) pool_.Close();
        session_ = nullptr;
        pool_ = nullptr;
        item_ = nullptr;
        std::lock_guard<std::mutex> lock(mu_);
        writer_.Attach(nullptr);
    }

private:
    void Take(const wgc::Direct3D11CaptureFramePool& pool) try {
        const auto frame = pool.TryGetNextFrame();
        if (!frame) return;
        std::lock_guard<std::mutex> lock(mu_);
        if (!writer_.Attached() || !staging_) return;
        const auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(access->GetInterface(IID_PPV_ARGS(&texture)))) return;
        D3D11_TEXTURE2D_DESC d{};
        texture->GetDesc(&d);
        if (int(d.Width) < width_ || int(d.Height) < height_) return;
        const D3D11_BOX box{0, 0, 0, UINT(width_), UINT(height_), 1};
        context_->CopySubresourceRegion(staging_.Get(), 0, 0, 0, 0, texture.Get(), 0, &box);
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &map))) return;
        const bool fresh = writer_.Publish(static_cast<const uint8_t*>(map.pData), map.RowPitch);
        context_->Unmap(staging_.Get(), 0);
        if (fresh && fresh_) SetEvent(fresh_);
    } catch (const winrt::hresult_error&) {}  // the pool was closed meanwhile

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<ID3D11Texture2D> staging_;
    wgd::Direct3D11::IDirect3DDevice rtDevice_{nullptr};
    wuc::Visual visual_{nullptr};
    wgc::GraphicsCaptureItem item_{nullptr};
    wgc::Direct3D11CaptureFramePool pool_{nullptr};
    wgc::GraphicsCaptureSession session_{nullptr};
    winrt::event_token arrived_{};
    std::mutex mu_;
    PictureWriter writer_;
    HANDLE fresh_ = nullptr;
    int width_ = 0, height_ = 0;
};

// ---------------------------------------------------------------- the pages

class App {
public:
    std::wstring cache, store, profile;
    bool tools = false;

    int Run() {
        in_ = GetStdHandle(STD_INPUT_HANDLE);
        out_ = GetStdHandle(STD_OUTPUT_HANDLE);
        thread_ = GetCurrentThreadId();
        MSG msg{};
        PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
        std::thread([this] {
            uint8_t kind = 0;
            Bytes body;
            while (ReadFrame(in_, kind, body)) {
                { std::lock_guard<std::mutex> lock(mu_); inbox_.push_back({kind, std::move(body)}); }
                body = {};
                PostThreadMessageW(thread_, kWake, 0, 0);
            }
            ExitProcess(0);  // the game is gone, and with it the reason to be here
        }).detach();
        if (!Begin()) return 1;
        SetTimer(nullptr, 0, 1000, nullptr);
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.hwnd == nullptr && msg.message == kWake) { Receive(); Connected(); continue; }
            if (msg.hwnd == nullptr && msg.message == WM_TIMER && soon_ != 0 && msg.wParam == soon_) { Play(); continue; }
            if (msg.hwnd == nullptr && msg.message == WM_TIMER) { Expire(); net_.Keep(); continue; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return 0;
    }

private:
    struct Trip { std::string host; uint16_t port = 0; bool let = false; };
    struct Pending { ComPtr<ICoreWebView2WebResourceRequestedEventArgs> args; ComPtr<ICoreWebView2Deferral> deferral; std::string allow; uint64_t since = 0; };

    void Send(ToGame kind, const mp::Writer& body) {
        const Bytes f = Frame(kind, body);
        std::lock_guard<std::mutex> lock(outMu_);
        WriteAll(out_, f.data(), f.size());
    }
    void Log(int level, const std::string& resource, const std::string& text) { mp::Writer w; w.Array(3).Int(level).Text(resource).Text(text); Send(ToGame::Log, w); }
    int Fail(const std::string& text) { mp::Writer w; w.Array(1).Text(text); Send(ToGame::Failed, w); PostQuitMessage(1); return 0; }
    static std::string Code(HRESULT hr) { char t[16]; std::snprintf(t, sizeof(t), "0x%08lX", static_cast<unsigned long>(hr)); return t; }

    bool Begin() {
        const DispatcherQueueOptions queue{sizeof(DispatcherQueueOptions), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE};
        if (FAILED(CreateDispatcherQueueController(queue, reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(winrt::put_abi(queue_))))) { Fail("this Windows cannot compose pages"); return false; }
        compositor_ = wuc::Compositor();
        root_ = compositor_.CreateContainerVisual();
        page_ = compositor_.CreateContainerVisual();
        root_.Children().InsertAtTop(page_);
        if (!capture_.Start(root_)) { Fail("there is no graphics device to draw pages with"); return false; }
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"ScarlettNui";
        RegisterClassW(&wc);
        // WebView2 wants a window that it belongs to. This one is never shown.
        window_ = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Scarlett", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);

        const bool net = net_.Start(store, [this](const std::string& host, uint16_t port, bool let) {
            { std::lock_guard<std::mutex> lock(mu_); if (trips_.size() < 1024) trips_.push_back({host, port, let}); }
            PostThreadMessageW(thread_, kWake, 0, 0);
        });
        if (!net) Log(2, "", "the pages have no internet: this PC did not give a port for it");
        auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
        // Pages may sound without a click, as in FiveM, and they keep moving although no window of theirs is on the screen.
        const std::wstring arguments = L"--autoplay-policy=no-user-gesture-required --disable-features=CalculateNativeWinOcclusion,msSmartScreenProtection --disable-background-timer-throttling --disable-renderer-backgrounding --disable-backgrounding-occluded-windows --disable-background-networking" + net_.Arguments();
        options->put_AdditionalBrowserArguments(arguments.c_str());
        ComPtr<ICoreWebView2EnvironmentOptions4> schemes;
        if (SUCCEEDED(options.As(&schemes))) {
            auto nui = Microsoft::WRL::Make<CoreWebView2CustomSchemeRegistration>(L"nui");
            const WCHAR* everybody[] = {L"*"};
            nui->SetAllowedOrigins(1, everybody);
            nui->put_TreatAsSecure(TRUE);
            nui->put_HasAuthorityComponent(TRUE);
            ICoreWebView2CustomSchemeRegistration* list[] = {nui.Get()};
            schemes->SetCustomSchemeRegistrations(1, list);
        }
        const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, store.c_str(), options.Get(),
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([this](HRESULT rc, ICoreWebView2Environment* env) { return OnEnvironment(rc, env); }).Get());
        if (FAILED(hr)) { Fail(hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? "WebView2 is not installed in this Windows" : "WebView2 did not start: " + Code(hr)); return false; }
        return true;
    }

    HRESULT OnEnvironment(HRESULT rc, ICoreWebView2Environment* env) {
        if (FAILED(rc) || !env) return Fail("WebView2 did not start: " + Code(rc));
        env_ = env;
        ComPtr<ICoreWebView2Environment10> env10;
        ComPtr<ICoreWebView2ControllerOptions> options;
        if (FAILED(env_.As(&env10)) || FAILED(env10->CreateCoreWebView2ControllerOptions(&options))) return Fail("WebView2 is too old: update Microsoft Edge");
        if (!profile.empty()) options->put_ProfileName(profile.c_str());  // what a page keeps in one server is not seen in another
        const HRESULT hr = env10->CreateCoreWebView2CompositionControllerWithOptions(window_, options.Get(),
            Callback<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler>([this](HRESULT r, ICoreWebView2CompositionController* c) { return OnController(r, c); }).Get());
        return FAILED(hr) ? Fail("WebView2 did not start: " + Code(hr)) : S_OK;
    }

    HRESULT OnController(HRESULT rc, ICoreWebView2CompositionController* c) {
        if (FAILED(rc) || !c) return Fail("WebView2 did not start: " + Code(rc));
        composition_ = c;
        if (FAILED(composition_.As(&controller_)) || FAILED(controller_->get_CoreWebView2(&view_)) || FAILED(view_.As(&view22_))) return Fail("WebView2 is too old: update Microsoft Edge");
        composition_->put_RootVisualTarget(static_cast<::IUnknown*>(winrt::get_abi(page_)));
        ComPtr<ICoreWebView2Controller3> scale;
        if (SUCCEEDED(controller_.As(&scale))) {
            // A pixel of the page is a pixel of the game, whatever the scale of Windows: resources are written for that.
            scale->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS);
            scale->put_ShouldDetectMonitorScaleChanges(FALSE);
            scale->put_RasterizationScale(1.0);
        }
        ComPtr<ICoreWebView2Controller2> background;
        if (SUCCEEDED(controller_.As(&background))) background->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{0, 0, 0, 0});
        Settings();
        Events();
        controller_->put_IsVisible(FALSE);
        view_->CallDevToolsProtocolMethod(L"Emulation.setFocusEmulationEnabled", L"{\"enabled\":true}", nullptr);
        view_->AddScriptToExecuteOnDocumentCreated(Wide(std::string(kPageScript) + kRestScript).c_str(), Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>([this](HRESULT, LPCWSTR) {
            view_->Navigate(Wide(kRootUrl).c_str());
            return S_OK;
        }).Get());
        return S_OK;
    }

    void Settings() {
        ComPtr<ICoreWebView2Settings> s;
        view_->get_Settings(&s);
        s->put_AreDevToolsEnabled(tools);
        s->put_AreDefaultContextMenusEnabled(FALSE);
        s->put_AreDefaultScriptDialogsEnabled(FALSE);
        s->put_AreHostObjectsAllowed(FALSE);
        s->put_IsStatusBarEnabled(FALSE);
        s->put_IsZoomControlEnabled(FALSE);
        s->put_IsBuiltInErrorPageEnabled(FALSE);
        ComPtr<ICoreWebView2Settings3> s3;
        if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
        ComPtr<ICoreWebView2Settings4> s4;
        if (SUCCEEDED(s.As(&s4))) { s4->put_IsGeneralAutofillEnabled(FALSE); s4->put_IsPasswordAutosaveEnabled(FALSE); }
        ComPtr<ICoreWebView2Settings6> s6;
        if (SUCCEEDED(s.As(&s6))) s6->put_IsSwipeNavigationEnabled(FALSE);
        ComPtr<ICoreWebView2Settings8> s8;
        if (SUCCEEDED(s.As(&s8))) s8->put_IsReputationCheckingRequired(FALSE);
    }

    void Events() {
        EventRegistrationToken t{};
        view22_->AddWebResourceRequestedFilterWithRequestSourceKinds(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL, COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL);
        view_->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* a) { return OnRequest(a); }).Get(), &t);
        view_->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) {
            if (TextOf(a, &ICoreWebView2NavigationStartingEventArgs::get_Uri) != kRootUrl) a->put_Cancel(TRUE);
            return S_OK;
        }).Get(), &t);
        // Only the frames of the resources arrive here: what a page puts inside itself belongs to the page.
        view22_->add_FrameCreated(Callback<ICoreWebView2FrameCreatedEventHandler>([this](ICoreWebView2*, ICoreWebView2FrameCreatedEventArgs* a) {
            ComPtr<ICoreWebView2Frame> frame;
            ComPtr<ICoreWebView2Frame2> frame2;
            a->get_Frame(&frame);
            const std::string name = TextOf(frame.Get(), &ICoreWebView2Frame::get_Name);
            if (name.compare(0, 9, "scarlett:") != 0 || FAILED(frame.As(&frame2))) return S_OK;
            EventRegistrationToken token{};
            frame2->add_NavigationStarting(Callback<ICoreWebView2FrameNavigationStartingEventHandler>([this, id = name.substr(9, name.find('\n') == std::string::npos ? std::string::npos : name.find('\n') - 9)](ICoreWebView2Frame*, ICoreWebView2NavigationStartingEventArgs* n) {
                const std::string url = TextOf(n, &ICoreWebView2NavigationStartingEventArgs::get_Uri);
                if (sites_.MayGo(id, url)) return S_OK;
                n->put_Cancel(TRUE);
                Log(1, ResourceOf(id), "its page tried to go to " + url.substr(0, 200) + ": a page stays in its resource");
                return S_OK;
            }).Get(), &token);
            return S_OK;
        }).Get(), &t);
        view_->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) { return a->put_Handled(TRUE); }).Get(), &t);
        view_->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* a) {
            COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
            a->get_PermissionKind(&kind);
            return a->put_State(kind == COREWEBVIEW2_PERMISSION_KIND_AUTOPLAY ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
        }).Get(), &t);
        view22_->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>([this](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* a) {
            Log(1, "", "a page wanted to download a file: that is not allowed");
            a->put_Handled(TRUE);
            return a->put_Cancel(TRUE);
        }).Get(), &t);
        ComPtr<ICoreWebView2_18> view18;
        if (SUCCEEDED(view_.As(&view18)))
            view18->add_LaunchingExternalUriScheme(Callback<ICoreWebView2LaunchingExternalUriSchemeEventHandler>([](ICoreWebView2*, ICoreWebView2LaunchingExternalUriSchemeEventArgs* a) { return a->put_Cancel(TRUE); }).Get(), &t);
        view_->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>([this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) {
            if (TextOf(a, &ICoreWebView2WebMessageReceivedEventArgs::get_Source) == kRootUrl) OnRoot(TextOf(a, &ICoreWebView2WebMessageReceivedEventArgs::get_WebMessageAsJson));
            return S_OK;
        }).Get(), &t);
        view_->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>([this](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* a) {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
            a->get_ProcessFailedKind(&kind);
            // The process of one page: its frame stays empty and the rest go on. The others are restarted by Chromium, or are the end.
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_FRAME_RENDER_PROCESS_EXITED) Log(2, "", "the process of a page ended");
            else if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED || kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) Fail("the browser process ended");
            return S_OK;
        }).Get(), &t);
        composition_->add_CursorChanged(Callback<ICoreWebView2CursorChangedEventHandler>([this](ICoreWebView2CompositionController* c, IUnknown*) {
            UINT32 id = 0;
            c->get_SystemCursorId(&id);
            mp::Writer w;
            w.Array(1).Int(id);
            Send(ToGame::Pointer, w);
            return S_OK;
        }).Get(), &t);
    }

    // ---------------------------------------------------------------- what the page that holds the others says

    void OnRoot(const std::string& json) {
        if (json.find("\"t\":\"root\"") != std::string::npos) {
            ready_ = true;
            mp::Writer w;
            LPWSTR version = nullptr;
            env_->get_BrowserVersionString(&version);
            const Text16 hold(version);
            w.Array(3).Int(kProtocol).Text(version ? Utf8(version, int(wcslen(version))) : "").Int(kTellsWriting);
            Send(ToGame::Ready, w);
            Receive();
        } else {
            const size_t at = json.find("\"id\":\"");
            if (at == std::string::npos) return;
            const std::string id = json.substr(at + 6, json.find('"', at + 6) - at - 6);
            if (json.find("\"t\":\"bad\"") != std::string::npos) { LogOf(ResourceOf(id), 2, "a message for its page is not valid JSON"); return; }
            if (json.find("\"t\":\"focus\"") != std::string::npos) { if (id == focus_) { keysWait_ = 0; Play(); } return; }
            if (json.find("\"t\":\"aim\"") != std::string::npos) { if (id == focus_) { mouseWait_ = 0; Play(); } return; }
            if (json.find("\"t\":\"clicked\"") != std::string::npos) { if (clicks_ > 0 && --clicks_ == 0) { clickWait_ = 0; Play(); } return; }
            if (json.find("\"t\":\"writing\"") != std::string::npos) {
                mp::Writer w;
                w.Array(2).Text(id).Bool(json.find("\"ok\":true") != std::string::npos);
                Send(ToGame::Writing, w);
                return;
            }
            if (json.find("\"t\":\"seen\"") != std::string::npos) {
                const bool empty = json.find("\"ok\":true") == std::string::npos;
                if (empty && mayRest_ && id != focus_ && told_.size() < 1024 && told_.insert("rests " + id).second) Log(0, ResourceOf(id), "nothing of its page is seen: it is not painted until it has something");
                mp::Writer w;
                w.Array(2).Text(id).Bool(empty);
                Send(ToGame::Empty, w);
                return;
            }
            if (json.find("\"t\":\"loaded\"") == std::string::npos) return;
            mp::Writer w;
            w.Array(2).Text(id).Bool(true);
            Send(ToGame::Loaded, w);
        }
    }

    /// Something that the player did: a key, as the browser wants it, or something of the mouse when there is no key.
    struct Did {
        std::string key;
        COREWEBVIEW2_MOUSE_EVENT_KIND what = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE;
        COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS keys = COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE;
        UINT32 extra = 0;
        POINT at{};
        bool Moves() const { return key.empty() && what == COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE; }
        bool Clicks() const {
            switch (key.empty() ? what : COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE) {
                case COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN: case COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOUBLE_CLICK:
                case COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN: case COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOUBLE_CLICK:
                case COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN: case COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOUBLE_CLICK:
                case COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOWN: case COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOUBLE_CLICK: return true;
                default: return false;
            }
        }
    };
    static constexpr uint64_t kClickMs = 150;  // a page inside another one does not say that it was clicked
    bool Waits(const Did& d) const { return d.key.empty() ? mouseWait_ != 0 : keysWait_ != 0 || clickWait_ != 0; }
    void Do(const Did& d) {
        if (d.key.empty()) {
            if (d.Clicks()) { ++clicks_; clickWait_ = GetTickCount64() + kClickMs; }
            composition_->SendMouseInput(d.what, d.keys, d.extra, d.at);
        } else view_->CallDevToolsProtocolMethod(L"Input.dispatchKeyEvent", Wide(d.key).c_str(), nullptr);
    }
    /// What the player did while the page was getting the keyboard and the pointer: before that, it would be lost. It goes in the order in which
    /// it was done, so that what is typed after a click goes where the click was: the keys are faster, and wait until the page has the click.
    void Play() {
        const uint64_t now = GetTickCount64();
        if (now >= keysWait_) keysWait_ = 0;
        if (now >= mouseWait_) mouseWait_ = 0;
        if (now >= clickWait_) clickWait_ = 0, clicks_ = 0;
        while (!early_.empty() && !Waits(early_.front())) {
            const Did next = std::move(early_.front());
            early_.pop_front();
            Do(next);
        }
        if (early_.empty() && soon_ != 0) KillTimer(nullptr, std::exchange(soon_, 0));
    }
    void Take(Did d) {
        Play();
        if (early_.empty() && !Waits(d)) { Do(d); return; }
        if (soon_ == 0) soon_ = SetTimer(nullptr, 0, 50, nullptr);
        if (d.Moves() && !early_.empty() && early_.back().Moves()) early_.back() = std::move(d);
        else early_.push_back(std::move(d));
    }

    bool Order(const std::string& json) { return SUCCEEDED(view_->PostWebMessageAsJson(Wide(json).c_str())); }

    // ---------------------------------------------------------------- what the game says

    void Receive() {
        if (!ready_) return;
        for (;;) {
            std::pair<uint8_t, Bytes> one;
            {
                std::lock_guard<std::mutex> lock(mu_);
                if (inbox_.empty()) return;
                one = std::move(inbox_.front());
                inbox_.pop_front();
            }
            try { mp::Reader r(one.second); r.Array(); Handle(ToPages(one.first), r); }
            catch (const std::exception& e) { Log(2, "", std::string("a message of the game did not fit: ") + e.what()); }
        }
    }

    void Handle(ToPages kind, mp::Reader& r) {
        switch (kind) {
            case ToPages::Size: { const int w = int(r.Int()), h = int(r.Int()); const HANDLE memory = HANDLE(r.Int()), fresh = HANDLE(r.Int()); Resize(w, h, memory, fresh); break; }
            case ToPages::Open: OnOpen(r); break;
            case ToPages::Close: {
                const std::string id = r.Text();
                sites_.Close(id);
                Permits();
                Order("{\"t\":\"close\",\"id\":" + Quoted(id) + "}");
                Visible();
                break;
            }
            case ToPages::Say: {
                const std::string id = r.Text(), json = r.Text();
                Order("{\"t\":\"say\",\"id\":" + Quoted(id) + ",\"d\":" + Quoted(json) + "}");  // as a text: what a resource writes never becomes an order
                break;
            }
            case ToPages::Focus: {
                const std::string id = r.Text();
                const bool keyboard = r.Truth(), pointer = r.Truth(), there = pointer && pointer_ && id == focus_;
                // What was done for the page that had it before is for that one.
                if (!there) { keysWait_ = mouseWait_ = clickWait_ = 0; clicks_ = 0; Play(); }
                focus_ = id;
                keyboard_ = keyboard;
                pointer_ = pointer;
                if (pointer_ && !there) mouseWait_ = GetTickCount64() + 500;
                Order("{\"t\":\"focus\",\"id\":" + Quoted(focus_) + ",\"keyboard\":" + (keyboard_ ? "true" : "false") + ",\"pointer\":" + (pointer_ ? "true" : "false") + "}");
                keysWait_ = keyboard_ ? GetTickCount64() + 500 : 0;
                if (!pointer_) composition_->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE, COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE, 0, POINT{0, 0});
                break;
            }
            case ToPages::Key: {
                const uint32_t message = uint32_t(r.Int());
                const uint64_t w = uint64_t(r.Int()), l = uint64_t(r.Int());
                const std::string event = KeyEvent(message, w, l, uint32_t(r.Int()));
                if (event.empty()) break;
                Did d;
                d.key = event;
                Take(std::move(d));
                break;
            }
            case ToPages::Mouse: {
                const auto what = COREWEBVIEW2_MOUSE_EVENT_KIND(r.Int());
                const auto keys = COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS(r.Int());
                const UINT32 extra = UINT32(r.Int());
                const POINT at{LONG(r.Int()), LONG(r.Int())};
                Take(Did{{}, what, keys, extra, at});
                break;
            }
            case ToPages::Answer: {
                const int64_t number = r.Int();
                const int status = int(r.Int());
                const std::string headers = r.Text(), body = r.Text();
                const auto it = calls_.find(number);
                if (it == calls_.end()) break;
                Pending p = std::move(it->second);
                calls_.erase(it);
                Respond(p.args.Get(), status, headers, body.data(), body.size(), p.allow);
                p.deferral->Complete();
                break;
            }
            case ToPages::Layer: { const std::string id = r.Text(); Order("{\"t\":\"layer\",\"id\":" + Quoted(id) + ",\"layer\":" + std::to_string(r.Int()) + "}"); break; }
            case ToPages::Place: {
                const std::string id = r.Text();
                double n[6];
                for (double& v : n) v = double((std::max)(int64_t(0), (std::min)(int64_t(kMaxSide), r.Int())));
                const double scale = (std::min)({1.0, n[2] / (std::max)(1.0, n[4]), n[3] / (std::max)(1.0, n[5])});
                char t[160];
                std::snprintf(t, sizeof(t), ",\"x\":%.0f,\"y\":%.0f,\"wide\":%.0f,\"high\":%.0f,\"scale\":%.6f}", n[0], n[1], n[4], n[5], scale);
                Order("{\"t\":\"place\",\"id\":" + Quoted(id) + t);
                break;
            }
            case ToPages::Shown: shown_ = r.Truth(); Visible(); break;
            case ToPages::Links: links_ = r.Truth(); break;
            case ToPages::Letters: {
                char t[48];
                std::snprintf(t, sizeof(t), "{\"t\":\"letters\",\"size\":%.2f}", double((std::max)(int64_t(50), (std::min)(int64_t(200), r.Int()))) / 100);
                Order(t);
                break;
            }
            case ToPages::Rest: mayRest_ = r.Truth(); Order(std::string("{\"t\":\"rest\",\"on\":") + (mayRest_ ? "true" : "false") + "}"); break;
            case ToPages::Network: {
                permit_.guard = r.Truth();
                permit_.server = IpOf(r.Text());
                permit_.port = uint16_t(r.Int());
                permit_.away = !r.End() && r.Truth();
                Permits();
                break;
            }
            default: break;
        }
    }

    void Resize(int w, int h, HANDLE memory, HANDLE fresh) {
        capture_.Stop();
        if (view_memory_) UnmapViewOfFile(view_memory_);
        if (memory_) CloseHandle(memory_);
        if (fresh_) CloseHandle(fresh_);
        memory_ = memory;
        fresh_ = fresh;
        view_memory_ = MapViewOfFile(memory, FILE_MAP_ALL_ACCESS, 0, 0, 0);
        auto* head = static_cast<PictureHead*>(view_memory_);
        if (!head || head->mark != kPictureMark || int(head->width) != w || int(head->height) != h || w <= 0 || h <= 0 || w > kMaxSide || h > kMaxSide) { Fail("the game and this program do not agree on the picture"); return; }
        root_.Size({float(w), float(h)});
        page_.Size({float(w), float(h)});
        controller_->put_Bounds(RECT{0, 0, w, h});
        try { capture_.Resize(head, fresh, w, h); }
        catch (const winrt::hresult_error& e) { Fail("Windows does not let this program read the pages: " + Code(e.code())); }
    }

    void OnOpen(mp::Reader& r) {
        Site s;
        s.resource = r.Text();
        s.page = r.Text();
        s.layer = int(r.Int());
        for (size_t n = r.Array(); n > 0; --n) {
            r.Array();
            script::PackageFile f;
            f.path = r.Text();
            f.sha = r.Text();
            f.bytes = uint64_t(r.Int());
            f.script = r.Truth();
            if (script::IsSha(f.sha) && script::IsPackagePath(f.path)) s.files[LowerOf(f.path)] = std::move(f);
        }
        const std::string id = s.resource, data = r.Text();
        for (size_t n = r.End() ? 0 : r.Array(); n > 0; --n) if (std::string host = HostOf(r.Text()); !host.empty()) s.hosts.push_back(std::move(host));
        const int layer = s.layer;
        std::string why;
        if (!sites_.Open(std::move(s), why)) { Log(2, ResourceOf(id), why); return; }
        const Site& site = *sites_.Of(id);
        Permits();
        Order("{\"t\":\"open\",\"id\":" + Quoted(id) + ",\"url\":" + Quoted(sites_.UrlOf(site)) + ",\"origin\":" + Quoted(site.outside.empty() ? OriginOf(site.resource) : site.outside) + ",\"layer\":" + std::to_string(layer) + ",\"data\":" + Quoted(data) + "}");
        Visible();
    }

    // ---------------------------------------------------------------- where the pages connect to

    void Permits() {
        permit_.developing.clear();
        for (const int port : sites_.LocalPorts()) permit_.developing.insert(uint16_t(port));
        net_.Allow(permit_);
    }
    /// Who asks for something of another place. It is seen here before it goes out; what a WebSocket asks for is only seen when it goes.
    void Asked(const std::string& url, const std::string& origin, const std::string& from) {
        const auto u = ParseUrl(url);
        if (!u || u->host.empty() || (u->scheme != "https" && u->scheme != "http")) return;
        const Site* who = sites_.OfOrigin(origin.empty() || origin == "null" ? from : origin);
        if (!who) return;
        if (asked_.size() < 1024) asked_.emplace(u->host, who->resource);
        Undeclared(who->resource, u->host, Declares(*who, u->host));
    }
    void Connected() {
        std::vector<Trip> trips;
        { std::lock_guard<std::mutex> lock(mu_); trips.swap(trips_); }
        for (const Trip& t : trips) {
            const auto who = asked_.find(t.host);
            const std::string resource = who == asked_.end() ? "" : who->second;
            if (t.let) { if (resource.empty()) Undeclared("", t.host, sites_.AnyDeclares(t.host)); }
            else if (told_.size() < 1024 && told_.insert("no " + t.host).second) Log(1, resource, "may not connect to " + t.host + ":" + std::to_string(t.port) + ": the pages do not see the network of the player");
        }
    }
    /// It may go there. It is written once, so that whoever reads the log knows with whom the pages talk.
    void Undeclared(const std::string& resource, const std::string& host, bool declared) {
        if (!declared && told_.size() < 1024 && told_.insert(resource + " " + host).second)
            Log(0, resource, (resource.empty() ? "a page connects to " : "its page connects to ") + host + ", which is not in the page_hosts of " + (resource.empty() ? "any" : "its") + " manifest");
    }

    void Visible() { controller_->put_IsVisible(shown_ && sites_.Count() > 0); }

    // ---------------------------------------------------------------- what the pages ask for

    static std::string HeaderOf(ICoreWebView2HttpRequestHeaders* h, const wchar_t* name) {
        BOOL has = FALSE;
        LPWSTR raw = nullptr;
        if (FAILED(h->Contains(name, &has)) || !has || FAILED(h->GetHeader(name, &raw)) || !raw) return "";
        const Text16 hold(raw);
        return Utf8(raw, int(wcslen(raw)));
    }
    static bool BodyOf(ICoreWebView2WebResourceRequest* q, std::string& out) {
        ComPtr<IStream> stream;
        if (FAILED(q->get_Content(&stream)) || !stream) return true;
        char part[16384];
        for (;;) {
            ULONG n = 0;
            const HRESULT hr = stream->Read(part, sizeof(part), &n);
            out.append(part, n);
            if (out.size() > kMaxBody) return false;
            if (hr != S_OK || n == 0) return true;
        }
    }

    void Respond(ICoreWebView2WebResourceRequestedEventArgs* a, int status, const std::string& headers, const void* data, size_t size, const std::string& allow) {
        std::string all = headers;
        if (!all.empty() && all.back() != '\n') all += "\r\n";
        if (!allow.empty()) all += "Access-Control-Allow-Origin: " + allow + "\r\nVary: Origin\r\n";
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(static_cast<const BYTE*>(data), UINT(size)));
        const wchar_t* reason = status == 200 ? L"OK" : status == 206 ? L"Partial Content" : status == 204 ? L"No Content" : status == 403 ? L"Forbidden" : status == 404 ? L"Not Found" : status == 416 ? L"Range Not Satisfiable" : L"Answer";
        ComPtr<ICoreWebView2WebResourceResponse> response;
        if (SUCCEEDED(env_->CreateWebResourceResponse(stream.Get(), status, reason, Wide(all).c_str(), &response))) a->put_Response(response.Get());
    }
    void RespondText(ICoreWebView2WebResourceRequestedEventArgs* a, int status, const std::string& text, const std::string& allow) { Respond(a, status, "Content-Type: text/plain; charset=utf-8\r\nCache-Control: no-store", text.data(), text.size(), allow); }

    HRESULT OnRequest(ICoreWebView2WebResourceRequestedEventArgs* a) {
        ComPtr<ICoreWebView2WebResourceRequest> q;
        a->get_Request(&q);
        ComPtr<ICoreWebView2HttpRequestHeaders> h;
        q->get_Headers(&h);
        const std::string url = TextOf(q.Get(), &ICoreWebView2WebResourceRequest::get_Uri), method = TextOf(q.Get(), &ICoreWebView2WebResourceRequest::get_Method);
        std::string origin = HeaderOf(h.Get(), L"Origin");
        const std::string mark = HeaderOf(h.Get(), L"X-Scarlett");
        Sites::Verdict v = sites_.Decide(method, url, origin);
        // A question to one's own origin does not say from where it comes. Only the script of the page can write this header there.
        if (origin.empty() && mark.empty() && (v.kind == Sites::Kind::Call || v.kind == Sites::Kind::Log || v.kind == Sites::Kind::Link)) { v.kind = Sites::Kind::Refused; v.why = "a call that did not come from its page"; }
        switch (v.kind) {
            case Sites::Kind::Pass: Asked(url, origin, HeaderOf(h.Get(), L"Referer")); return S_OK;
            case Sites::Kind::Root: Respond(a, 200, "Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store", kRootPage, std::strlen(kRootPage), ""); return S_OK;
            case Sites::Kind::Allowed:
                Respond(a, 204, "Access-Control-Allow-Methods: GET, HEAD, POST, PUT, PATCH, DELETE\r\nAccess-Control-Allow-Headers: *, X-Scarlett, Content-Type\r\nAccess-Control-Max-Age: 600", "", 0, v.allow);
                return S_OK;
            case Sites::Kind::Refused:
                LogOf(v.site ? v.site->resource : "", 1, "refused " + method + " " + url.substr(0, 200) + ": " + v.why);
                RespondText(a, 403, "refused", "");
                return S_OK;
            case Sites::Kind::Missing: RespondText(a, 404, "not found", v.allow); return S_OK;
            case Sites::Kind::File: File(a, *v.file, method == "HEAD", HeaderOf(h.Get(), L"Range"), v.allow); return S_OK;
            default: break;
        }
        std::string body;
        if (!BodyOf(q.Get(), body)) { RespondText(a, 413, "too big", v.allow); return S_OK; }
        if (v.kind == Sites::Kind::Log) { LogOf(v.site->resource, mark == "2" ? 2 : mark == "1" ? 1 : 0, body.substr(0, 4000)); Respond(a, 204, "", "", 0, v.allow); return S_OK; }
        if (v.kind == Sites::Kind::Link) { Link(v.site->resource, body); Respond(a, 204, "", "", 0, v.allow); return S_OK; }
        if (calls_.size() >= 512) { RespondText(a, 429, "too many calls waiting", v.allow); return S_OK; }
        Pending p;
        p.args = a;
        p.allow = v.allow;
        p.since = GetTickCount64();
        if (FAILED(a->GetDeferral(&p.deferral))) return S_OK;
        const int64_t number = ++lastCall_;
        calls_[number] = std::move(p);
        mp::Writer w;
        w.Array(6).Int(number).Text(v.site->resource).Text(v.name).Text(method);
        ComPtr<ICoreWebView2HttpHeadersCollectionIterator> it;
        std::vector<std::pair<std::string, std::string>> headers;
        BOOL more = FALSE;
        if (SUCCEEDED(h->GetIterator(&it)))
            while (SUCCEEDED(it->get_HasCurrentHeader(&more)) && more && headers.size() < 64) {
                LPWSTR name = nullptr, value = nullptr;
                if (SUCCEEDED(it->GetCurrentHeader(&name, &value))) headers.emplace_back(Utf8(name, int(wcslen(name))), Utf8(value, int(wcslen(value))));
                CoTaskMemFree(name);
                CoTaskMemFree(value);
                BOOL next = FALSE;
                if (FAILED(it->MoveNext(&next)) || !next) break;
            }
        w.Map(headers.size());
        for (const auto& kv : headers) w.Text(kv.first).Text(kv.second);
        w.Text(body);
        Send(ToGame::Call, w);
        return S_OK;
    }

    /// Nobody answered: the page must not wait for ever.
    void Expire() {
        const uint64_t now = GetTickCount64();
        Play();
        for (auto it = calls_.begin(); it != calls_.end();) {
            if (now - it->second.since < kCallMs) { ++it; continue; }
            RespondText(it->second.args.Get(), 504, "nobody answered", it->second.allow);
            it->second.deferral->Complete();
            it = calls_.erase(it);
        }
    }

    void LogOf(const std::string& resource, int level, const std::string& text) {
        const uint64_t second = GetTickCount64() / 1000;
        if (second != logSecond_) { logSecond_ = second; logs_.clear(); }
        const int n = ++logs_[resource];
        if (n > kLogsPerSecond + 1) return;
        Log(level, resource, n > kLogsPerSecond ? "its page writes too much; the rest of this second is lost" : text);
    }

    void Link(const std::string& resource, const std::string& url) {
        const uint64_t now = GetTickCount64();
        if (!links_ || LowerOf(ResourceOf(focus_)) != LowerOf(resource) || !Sites::IsLink(url) || now - lastLink_ < 2000) { LogOf(resource, 1, "a link was not opened: " + url.substr(0, 200)); return; }
        lastLink_ = now;
        Log(0, resource, "opens in the browser: " + url.substr(0, 200));
        ShellExecuteW(nullptr, L"open", Wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    void File(ICoreWebView2WebResourceRequestedEventArgs* a, const script::PackageFile& f, bool headOnly, const std::string& range, const std::string& allow) {
        const std::wstring path = cache + L"\\" + Wide(f.sha.substr(0, 2)) + L"\\" + Wide(f.sha);
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) { LogOf("", 2, f.path + " is not on this disk any more"); RespondText(a, 404, "not found", allow); return; }
        struct Closer { HANDLE h; ~Closer() { CloseHandle(h); } } closer{file};
        BY_HANDLE_FILE_INFORMATION info{};
        GetFileInformationByHandle(file, &info);
        const uint64_t size = uint64_t(info.nFileSizeHigh) << 32 | info.nFileSizeLow, written = uint64_t(info.ftLastWriteTime.dwHighDateTime) << 32 | info.ftLastWriteTime.dwLowDateTime;
        if (size != f.bytes) { RespondText(a, 404, "not found", allow); return; }
        const auto read = [&](uint64_t from, uint64_t n) {
            Bytes out(size_t(n), 0);
            LARGE_INTEGER at{};
            at.QuadPart = LONGLONG(from);
            DWORD done = 0;
            if (!SetFilePointerEx(file, at, nullptr, FILE_BEGIN) || (n != 0 && (!ReadFile(file, out.data(), DWORD(n), &done, nullptr) || done != n))) out.clear();
            return out;
        };
        const auto known = checked_.find(f.sha);
        if (known == checked_.end() || known->second != written) {  // what somebody changed on this disk is not shown
            if (script::HexOf(read(0, size)) != f.sha) { LogOf("", 2, f.path + " was altered on this disk"); RespondText(a, 404, "not found", allow); return; }
            checked_[f.sha] = written;
        }
        std::string headers = std::string("Content-Type: ") + TypeOf(f.path) + "\r\nCache-Control: no-store\r\nAccept-Ranges: bytes\r\nX-Content-Type-Options: nosniff\r\nContent-Security-Policy: frame-ancestors 'self' https://" + kRootHost;
        const auto part = ParsePart(range, size);
        if (part && !part->valid) { Respond(a, 416, headers + "\r\nContent-Range: bytes */" + std::to_string(size), "", 0, allow); return; }
        const uint64_t from = part ? part->from : 0, to = part ? part->to : size;
        const Bytes data = headOnly ? Bytes() : read(from, to - from);
        if (part) headers += "\r\nContent-Range: bytes " + std::to_string(from) + "-" + std::to_string(to - 1) + "/" + std::to_string(size);
        headers += "\r\nContent-Length: " + std::to_string(to - from);
        Respond(a, part ? 206 : 200, headers, data.data(), data.size(), allow);
    }

    HANDLE in_ = nullptr, out_ = nullptr, memory_ = nullptr, fresh_ = nullptr;
    void* view_memory_ = nullptr;
    DWORD thread_ = 0;
    HWND window_ = nullptr;
    std::mutex mu_, outMu_;
    std::deque<std::pair<uint8_t, Bytes>> inbox_;
    winrt::Windows::System::DispatcherQueueController queue_{nullptr};
    wuc::Compositor compositor_{nullptr};
    wuc::ContainerVisual root_{nullptr}, page_{nullptr};
    Capture capture_;
    ComPtr<ICoreWebView2Environment> env_;
    ComPtr<ICoreWebView2CompositionController> composition_;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2> view_;
    ComPtr<ICoreWebView2_22> view22_;
    Sites sites_;
    Proxy net_;
    Permit permit_;
    std::vector<Trip> trips_;                    // what the proxy did, until this thread looks at it
    std::map<std::string, std::string> asked_;   // a place, and the first resource that asked for something there
    std::set<std::string> told_;
    std::map<int64_t, Pending> calls_;
    std::map<std::string, uint64_t> checked_;
    std::map<std::string, int> logs_;
    std::string focus_;
    uint64_t keysWait_ = 0;           // until when the keys wait for the page to say that it has the focus
    uint64_t mouseWait_ = 0;          // the same, until the browser finds the page under the pointer
    uint64_t clickWait_ = 0;          // the keys, until the page says that it has the click
    int clicks_ = 0;                  // the ones that it has not said yet
    std::deque<Did> early_;           // what waits, in its order
    UINT_PTR soon_ = 0;               // looks at it, while there is something
    int64_t lastCall_ = 0;
    uint64_t logSecond_ = 0, lastLink_ = 0;
    bool ready_ = false, shown_ = true, links_ = true, mayRest_ = true, keyboard_ = false, pointer_ = false;
};

}  // namespace scarlett::nui

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    scarlett::nui::App app;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        const std::wstring name = argv[i];
        if (name == L"--tools") app.tools = true;
        else if (i + 1 < argc && name == L"--cache") app.cache = argv[++i];
        else if (i + 1 < argc && name == L"--data") app.store = argv[++i];
        else if (i + 1 < argc && name == L"--profile") app.profile = argv[++i];
    }
    LocalFree(argv);
    if (app.cache.empty() || app.store.empty()) return 2;  // it is part of the plugin: alone it has nothing to show
    return app.Run();
}
