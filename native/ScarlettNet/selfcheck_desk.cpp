// SPDX-License-Identifier: Apache-2.0
// Everything about the pages together: a window with Direct3D 12 that acts as the game, in its own thread, and the real process
// of the pages. Who has the keyboard and the mouse at each moment is what matters most here. No key of this computer is touched.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

#include "NuiDesk.h"

#include <cstdio>
#include <filesystem>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "bcrypt.lib")

using namespace scarlett;
using nui::Hold;

static int g_failed = 0;
static std::mutex g_logMu;
static std::vector<std::string> g_log;
static bool Said(const std::string& what) { std::lock_guard<std::mutex> l(g_logMu); return std::any_of(g_log.begin(), g_log.end(), [&](const std::string& s) { return s.find(what) != std::string::npos; }); }
static void Check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str());
    if (ok) return;
    ++g_failed;
    std::lock_guard<std::mutex> l(g_logMu);
    for (const std::string& s : g_log) std::printf("     | %s\n", s.c_str());
}
static bool Until(const std::function<bool()>& done, int ms = 20000) {
    for (const uint64_t end = GetTickCount64() + uint64_t(ms); GetTickCount64() < end; Sleep(10)) if (done()) return true;
    return done();
}

/// The mouse of nobody: where it is, and where it is kept.
static std::mutex g_mouseMu;
static POINT g_mouse{0, 0};
static RECT g_cage{};
static bool g_caged = false, g_hidden = false;
static BOOL WINAPI FakeClip(const RECT* r) { std::lock_guard<std::mutex> l(g_mouseMu); g_caged = r != nullptr; if (r) g_cage = *r; return TRUE; }
static BOOL WINAPI FakePlace(int x, int y) { std::lock_guard<std::mutex> l(g_mouseMu); g_mouse = {x, y}; return TRUE; }
static BOOL WINAPI FakeWhere(POINT* p) { std::lock_guard<std::mutex> l(g_mouseMu); *p = g_mouse; return TRUE; }
static HCURSOR WINAPI FakeSet(HCURSOR c) { std::lock_guard<std::mutex> l(g_mouseMu); g_hidden = c == nullptr; return nullptr; }
static bool Kept(LONG x, LONG y, LONG right, LONG bottom) { std::lock_guard<std::mutex> l(g_mouseMu); return g_caged && g_hidden && g_cage.left == x && g_cage.top == y && g_cage.right == right && g_cage.bottom == bottom; }
static bool Out() { std::lock_guard<std::mutex> l(g_mouseMu); return !g_caged; }
static bool Free() { std::lock_guard<std::mutex> l(g_mouseMu); return !g_caged && !g_hidden; }

static std::atomic<bool> g_keyDown[256];
static std::atomic<bool> g_front{true};
static SHORT WINAPI FakeKeys(int vk) { return vk > 0 && vk < 256 && g_keyDown[vk] ? SHORT(-32768) : SHORT(0); }

/// The game: it counts what reaches it, and shows green frames.
struct Game {
    static constexpr UINT kSetKeys = WM_APP + 1, kCursor = WM_APP + 2;
    std::thread thread;
    std::atomic<HWND> window{nullptr};
    std::atomic<bool> stop{false}, green{false};
    std::atomic<int> keys{0}, clicks{0}, moves{0}, letters{0}, count{0};
    std::atomic<uint32_t> pixel{0};
    std::atomic<uint64_t> frames{0};

    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        auto* g = reinterpret_cast<Game*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (g) switch (m) {
            case WM_KEYDOWN: ++g->keys; return 0;
            case WM_CHAR: ++g->letters; return 0;
            case WM_LBUTTONDOWN: ++g->clicks; return 0;
            case WM_MOUSEMOVE: ++g->moves; return 0;
            case kCursor: ShowCursor(TRUE); g->count = ShowCursor(FALSE); return 0;
            case kSetKeys: { BYTE k[256]{}; if (w) k[w] = 0x80; SetKeyboardState(k); return 0; }
        }
        return DefWindowProcW(h, m, w, l);
    }

    void Start() { thread = std::thread([this] { Run(); }); Until([this] { return frames > 3; }); }
    void Stop() { stop = true; thread.join(); }
    void Press(int vk, bool shift = false) {
        PostMessageW(window, kSetKeys, shift ? VK_SHIFT : 0, 0);
        PostMessageW(window, WM_KEYDOWN, WPARAM(vk), 1 | LPARAM(MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC)) << 16);
        PostMessageW(window, WM_KEYUP, WPARAM(vk), LPARAM(0xC0000001u | MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC) << 16));
        PostMessageW(window, kSetKeys, 0, 0);
    }
    void Click(int x, int y) {
        PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
        PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        PostMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    }

    void Run() {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"FakeGame";
        RegisterClassW(&wc);
        const HWND h = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, 40, 40, 320, 200, nullptr, nullptr, wc.hInstance, nullptr);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ID3D12Device* device = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        IDXGIFactory4* factory = nullptr;
        IDXGIAdapter* warp = nullptr;
        CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        factory->EnumWarpAdapter(IID_PPV_ARGS(&warp));  // so that it is the same where there is no card
        D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
        const D3D12_COMMAND_QUEUE_DESC q{D3D12_COMMAND_LIST_TYPE_DIRECT, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0};
        device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue));
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Width = 320; d.Height = 200; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BufferCount = 2;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        IDXGISwapChain1* one = nullptr;
        IDXGISwapChain3* chain = nullptr;
        factory->CreateSwapChainForHwnd(queue, h, &d, nullptr, nullptr, &one);
        one->QueryInterface(IID_PPV_ARGS(&chain));
        ID3D12CommandAllocator* allocator = nullptr;
        ID3D12GraphicsCommandList* list = nullptr;
        ID3D12Fence* fence = nullptr;
        ID3D12DescriptorHeap* heap = nullptr;
        ID3D12Resource* copy = nullptr;
        device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
        device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr, IID_PPV_ARGS(&list));
        list->Close();
        device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
        const D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap));
        const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
        const D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, 1280 * 200, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&copy));
        window = h;
        const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        UINT64 number = 0;
        const auto change = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
            D3D12_RESOURCE_BARRIER x{};
            x.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
            list->ResourceBarrier(1, &x);
        };
        const auto run = [&] {
            list->Close();
            ID3D12CommandList* all[] = {list};
            queue->ExecuteCommandLists(1, all);
            queue->Signal(fence, ++number);
            fence->SetEventOnCompletion(number, event);
            WaitForSingleObject(event, 5000);
            allocator->Reset();
            list->Reset(allocator, nullptr);
        };
        list->Reset(allocator, nullptr);
        while (!stop) {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
            ID3D12Resource* back = nullptr;
            chain->GetBuffer(chain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&back));
            const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
            device->CreateRenderTargetView(back, nullptr, rtv);
            change(back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
            const float colour[4] = {0, 1, 0, 1};
            list->ClearRenderTargetView(rtv, colour, 0, nullptr);
            change(back, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
            run();
            chain->Present(0, 0);
            change(back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION to{copy, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}}, from{back, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
            to.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, 320, 200, 1, 1280};
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            change(back, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
            run();
            uint8_t* p = nullptr;
            copy->Map(0, nullptr, reinterpret_cast<void**>(&p));
            pixel = uint32_t(p[20 * 1280 + 80]) << 16 | uint32_t(p[20 * 1280 + 81]) << 8 | p[20 * 1280 + 82];
            copy->Unmap(0, nullptr);
            back->Release();
            ++frames;
            Sleep(5);
        }
        DestroyWindow(h);
    }
};

static const char kPage[] = R"(<!doctype html><html><body style="margin:0;background:transparent;overflow:hidden">
<div id=box style="position:absolute;left:0;top:0;width:100px;height:60px;background:#ff0000"></div>
<input id=in style="position:absolute;left:120px;top:100px;width:150px">
<script>
document.getElementById('in').focus();
addEventListener('message', e => { document.getElementById('box').style.background = e.data.colour; console.log('message ' + e.data.colour); });
addEventListener('keydown', e => console.log('key ' + e.key));
addEventListener('keyup', e => console.log('up ' + e.key));
addEventListener('mousedown', e => console.log('click ' + e.clientX + ' ' + e.clientY));
document.getElementById('in').addEventListener('input', e => console.log('typed ' + e.target.value));
fetch('https://menu/hello', { method: 'POST', body: '{}' }).then(r => r.text()).then(t => console.log('answer ' + t));
</script></body></html>)";

static std::wstring g_folder;
static void Put(const std::wstring& path, const std::string& text) { FILE* f = nullptr; if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) { std::fwrite(text.data(), 1, text.size(), f); std::fclose(f); } }

/// Where it broke, to look for it in the map that the linker writes.
static LONG WINAPI Broke(EXCEPTION_POINTERS* e) {
    HMODULE m = nullptr;
    wchar_t name[MAX_PATH]{};
    void* at = e->ExceptionRecord->ExceptionAddress;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(at), &m);
    GetModuleFileNameW(m, name, MAX_PATH);
    std::printf("BROKE 0x%08lX in %ls+0x%llX\n", e->ExceptionRecord->ExceptionCode, name, static_cast<unsigned long long>(static_cast<char*>(at) - reinterpret_cast<char*>(m)));
    void* stack[24];
    const USHORT n = CaptureStackBackTrace(0, 24, stack, nullptr);
    for (USHORT i = 0; i < n; ++i) {
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(stack[i]), &m);
        GetModuleFileNameW(m, name, MAX_PATH);
        const wchar_t* base = wcsrchr(name, L'\\');
        std::printf("      %ls+0x%llX\n", base ? base + 1 : name, static_cast<unsigned long long>(static_cast<char*>(stack[i]) - reinterpret_cast<char*>(m)));
    }
    for (const std::string& l : g_log) std::printf("     | %s\n", l.c_str());
    ExitProcess(3);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetUnhandledExceptionFilter(&Broke);
    wchar_t temp[MAX_PATH]{}, plugins[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    GetEnvironmentVariableW(L"SCARLETT_PLUGINS", plugins, MAX_PATH);
    g_folder = std::wstring(temp) + L"scarlett_desk_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(g_folder.c_str(), nullptr);
    CopyFileW((std::wstring(plugins) + L"\\ScarlettNui.exe").c_str(), (g_folder + L"\\ScarlettNui.exe").c_str(), FALSE);
    const std::string html(kPage);
    const std::string sha = script::HexOf(script::Bytes(html.begin(), html.end()));
    const std::wstring cache = g_folder + L"\\script_cache";
    CreateDirectoryW(cache.c_str(), nullptr);
    CreateDirectoryW((cache + L"\\" + std::wstring(sha.begin(), sha.begin() + 2)).c_str(), nullptr);
    Put(cache + L"\\" + std::wstring(sha.begin(), sha.begin() + 2) + L"\\" + std::wstring(sha.begin(), sha.end()), html);
    auto package = std::make_shared<script::Package>();
    package->id = "menu";
    package->files.push_back({sha, "index.html", html.size(), false});

    input::detail::g_origGetAsyncKeyState = input::detail::g_rawKeys = &FakeKeys;
    input::detail::Real().clip = &FakeClip;
    input::detail::Real().place = &FakePlace;
    input::detail::Real().where = &FakeWhere;
    input::detail::Real().set = &FakeSet;
    const std::vector<std::string> patched = input::Install();
    Check(patched.size() == 1 && patched[0].find("selfcheck_desk") != std::string::npos, "input: only the program is redirected, not Windows");
    volatile auto readKey = &GetAsyncKeyState;  // as the game does, through its import

    Game game;
    game.Start();
    static d3d12::D3D12OverlayHost frame;
    nui::Desk::Plugin plugin;
    plugin.version = "test";
    plugin.front = [] { return g_front.load(); };
    plugin.log = [](const std::string& s) { std::lock_guard<std::mutex> l(g_logMu); g_log.push_back(s); };
    const auto clear = [] { std::lock_guard<std::mutex> l(g_logMu); g_log.clear(); };
    const std::wstring trial = g_folder + L"\\" + nui::Desk::kTrial;
    const auto there = [](const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; };
    {
        nui::Desk desk(frame);
        desk.Start(g_folder, plugin);
        desk.PageSession("server-1");
        desk.OpenPage("menu", "index.html", package);
        desk.HoldInput(Hold{"menu", true, true, false});
        Check(!desk.Any(), "desk: while the page is not there, nobody takes the control");
        game.Press('A');
        Check(Until([&] { return game.keys == 1; }), "desk: and the keys reach the game");
        Check(Until([&] { return game.pixel == 0xFF0000; }, 40000), "desk: the page arrives inside the frame of the game");
        Check(Until([&] { return desk.Any(); }) && there(trial), "desk: now it has the control, and the first frames are marked as a trial");
        std::vector<nui::PageCall> calls;
        Check(Until([&] { for (auto& c : desk.TakeCalls()) calls.push_back(c); return !calls.empty(); }) && calls[0].name == "hello", "desk: the page calls its resource");
        desk.AnswerPage(calls[0].number, 200, "Content-Type: text/plain\r\n", "welcome");
        desk.SayToPage("menu", R"({"colour":"#0000ff"})");
        Check(Until([&] { return Said("answer welcome") && Said("message #0000ff") && game.pixel == 0x0000FF; }), "desk: the answer and a message, seen in the frame");

        const int keys = game.keys, letters = game.letters, clicks = game.clicks;
        game.Click(130, 110);
        game.Press('H');
        game.Press('I');
        Check(Until([&] { return Said("typed hi"); }) && Said("click 130 110"), "desk: what is typed and clicked goes to the page");
        Check(game.keys == keys && game.letters == letters && game.clicks == clicks, "desk: and nothing of it to the game");
        g_keyDown['W'] = g_keyDown[VK_LBUTTON] = true;
        Check(readKey('W') == 0 && readKey(VK_LBUTTON) == 0 && desk.KeyDown('W'), "desk: nor when the game asks Windows about the keys by itself");
        g_keyDown[VK_LBUTTON] = false;
        SendMessageW(game.window, Game::kCursor, 0, 0);
        Check(game.count < 5, "desk: the cursor is counted once");

        desk.HoldInput(Hold{"menu", true, true, true});
        game.Press('K');
        Check(Until([&] { return Said("key k"); }) && Until([&] { return game.keys == keys + 1; }) && readKey('W') == 0 && (g_keyDown['W'] = false, readKey('W') == 0) && (g_keyDown['W'] = true, readKey('W') != 0), "desk: with SetNuiFocusKeepInput both hear it");
        desk.HoldInput(Hold{"menu", true, true, false});
        Check(readKey('W') == 0, "desk: and without it, only the page again");

        // The key of emergency, with the scripts of the game stopped: nobody calls TakeReleased yet.
        game.Press(VK_ESCAPE, true);
        Check(Until([&] { return !desk.Any(); }, 1000), "emergency: Shift+Escape gives the control back, without the scripts and without the page");
        const int after = game.keys;
        Check(readKey('W') == 0 && !g_keyDown[VK_SPACE] && readKey(VK_SPACE) == 0, "emergency: a key that was already down waits until it is let go");
        g_keyDown['W'] = false;
        readKey('W');
        g_keyDown['W'] = true;
        Check(readKey('W') != 0, "emergency: and then it is of the game");
        g_keyDown['W'] = false;
        game.Press('J');
        Check(Until([&] { return game.keys == after + 1; }) && desk.TakeReleased() && !desk.TakeReleased(), "emergency: the game hears the keyboard, and the scripts know it once");
        Sleep(200);
        Check(!desk.Any() && !Said("key Escape"), "emergency: nothing takes it back by itself, and the page never saw the key");

        // The process of the pages dies with the control in its hands.
        desk.HoldInput(Hold{"menu", true, true, false});
        const bool held = desk.Any();
        const DWORD pid = desk.ProcessId();
        const HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        const uint64_t before = game.frames;
        TerminateProcess(p, 9);
        Check(held && Until([&] { return !desk.Any(); }, 2000) && Until([&] { return desk.TakeReleased(); }, 1000), "fall: if the process of the pages ends, the player has the control");
        CloseHandle(p);
        Check(Until([&] { return game.pixel == 0x00FF00; }, 3000) && game.frames > before, "fall: its picture goes away and the game goes on");
        Check(Until([&] { return game.pixel == 0xFF0000; }, 40000) && desk.ProcessId() != pid && !desk.Any(), "fall: the page comes back in another process, without the control");

        Check(Until([&] { return Said("inside the frame"); }, 25000) && !there(trial), "frame: after fifteen seconds without a fall, the trial is over");
        // Alt+Tab in the middle: Windows does not send the end of the keys to the game that goes to the back.
        clear();
        desk.HoldInput(Hold{"menu", true, true, false});
        PostMessageW(game.window, WM_SYSKEYDOWN, VK_MENU, 1 | 0x38 << 16 | 1 << 29);
        const bool alt = Until([&] { return Said("key Alt"); }, 5000);
        g_front = false;
        Check(alt && Until([&] { return Said("up Alt"); }, 5000) && desk.Any() && !desk.KeysForGame(), "alt-tab: the page does not go on with Alt down, and it is still open");
        g_front = true;
        clear();
        game.Click(130, 110);
        game.Press('J');
        Check(Until([&] { return Said("key j") && Said("click 130 110"); }, 5000), "alt-tab: when the player comes back, it goes on where it was");

        // The page in the screen of the phone of the game: the red box is there and not over the game, and the mouse does not leave it.
        const nui::Place phone{100, 40, 60, 60};  // of a window of 320 x 200: from 0,0 to 120,120
        const nui::Place out{0, 0, 60, 120};
        Check(!out.Good() && phone.Good() && phone.On(320, 200) == nui::Cut{0, 0, 120, 120} && nui::Cut{5, 5, 9, 200}.Wider(320, 200) == nui::Cut{4, 4, 10, 200} && desk.PutInPhone(phone).empty(), "phone: a page can be put in it");
        Check(Until([&] { return game.pixel == 0x00FF00; }, 2000) && Until([&] { return Kept(40, 40, 160, 160); }, 2000), "phone: it is not over the game any more, and the mouse is kept in it, without an arrow");
        int x = 0, y = 0;
        Check(desk.PointerAt(x, y) && x == 60 && y == 60, "phone: the mouse begins in the middle");
        clear();
        game.Click(30, 40);
        Check(Until([&] { return Said("click 30 40"); }, 5000), "phone: a click there is a click in the page");
        FakePlace(400, 300);
        FakeClip(nullptr);  // as Windows does when another program comes to the front
        game.Click(31, 41);
        Check(Until([&] { return Kept(40, 40, 160, 160); }, 2000), "phone: when the mouse is out of it, it is kept again");
        desk.OutOfPhone();
        Check(Until([&] { return Free(); }, 2000) && game.pixel == 0x00FF00, "phone: it ends, the mouse goes everywhere, and the page has time to hide");
        Check(Until([&] { return game.pixel == 0xFF0000; }, 3000), "phone: if it does not, it is over the game again");
        desk.PutInPhone(phone);
        Check(Until([&] { return Kept(40, 40, 160, 160); }, 2000), "phone: once more");
        game.Press(VK_ESCAPE, true);
        Check(Until([&] { return Out() && !desk.Any(); }, 2000) && desk.TakeReleased(), "phone: the key of emergency also takes the mouse out of it");
        desk.OutOfPhone();
        desk.HoldInput(Hold{"menu", true, true, false});
        desk.PagesInWindow(true);
        Check(Until([&] { const HWND over = FindWindowW(L"ScarlettPages", nullptr); return over && IsWindowVisible(over) && game.pixel == 0x00FF00; }, 5000), "frame: with /nui window they leave the frame while they are open");
        Check(Until([&] { return !frame.PagesInFrame(); }, 3000) && !desk.PutInPhone(phone).empty(), "phone: and from a window they cannot be in the phone");
        desk.PagesInWindow(false);
        Check(Until([&] { const HWND over = FindWindowW(L"ScarlettPages", nullptr); return over && !IsWindowVisible(over) && game.pixel == 0xFF0000; }, 5000), "frame: and with /nui on they come back");
        desk.ClosePage("menu");
        Check(Until([&] { return game.pixel == 0x00FF00; }, 3000), "desk: a page that closes is not seen any more");
        desk.HoldInput(Hold{"menu", true, true, false});
        desk.Stop();
        Sleep(150);
        Check(!desk.Any() && !frame.PagesInFrame(100), "desk: when it stops, the control is of the game");
    }

    // The loading screen: announced by the network, before the game runs a single script.
    clear();
    {
        std::map<std::string, script::Bytes> blobs;
        const auto offer = [&](const std::string& text) { const script::Bytes b(text.begin(), text.end()); const std::string name = script::HexOf(b); blobs[name] = b; return name; };
        const std::string load = R"(<body style="margin:0;background:#00ffff"><script>
            const say = s => fetch('https://carz/' + encodeURIComponent(s), { method: 'POST', body: '' });
            addEventListener('message', e => say(e.data.eventName + ' ' + (e.data.loadFraction || e.data.hostname || e.data.message)));
            addEventListener('keydown', e => say('key ' + e.key));</script></body>)";
        const std::string list = "scarlett-package 1\nid carz\nversion 1\nfile " + offer(load) + " " + std::to_string(load.size()) + " load.html\nmeta loadscreen load.html\n";
        const auto digest = offer(list);
        script::LoadScreen screen;
        screen.resource = "carz";
        for (size_t i = 0; i < digest.size(); i += 2) screen.digest.push_back(uint8_t(std::stoul(digest.substr(i, 2), nullptr, 16)));
        screen.facts = R"({"server":{"hostname":"Casa"},"handover":{}})";
        std::atomic<bool> world{false};
        nui::Desk::Plugin loads = plugin;
        loads.world = [&] { return world.load(); };
        loads.fetch = [&](const std::string& s, uint64_t max, script::Bytes& out) { const auto it = blobs.find(s); if (it == blobs.end() || it->second.size() > max) return false; out = it->second; return true; };
        const auto announce = [&](nui::Desk& d) { for (const script::Bytes& part : script::Split(script::EncodeLoadScreen(screen))) d.OnLoadScreen(part); };
        std::vector<std::string> told;
        nui::Desk desk(frame);
        desk.Start(g_folder, loads);
        const auto Told = [&](const std::string& what) { for (auto& c : desk.TakeCalls()) told.push_back(c.name); return std::find(told.begin(), told.end(), what) != told.end(); };
        desk.NewSession("server-1");
        announce(desk);
        Check(desk.LoadingShown() && Until([&] { return game.pixel == 0x00FFFF && desk.Covers(); }, 40000), "loading: it is seen without the scripts of the game");
        Check(Until([&] { return Told("vimpServer Casa"); }) && Until([&] { return Told("loadProgress 0.1"); }), "loading: its page knows the server and how far it is");
        const int keys = game.keys;
        game.Press('Q');
        Check(Until([&] { return Told("key q"); }) && Until([&] { return game.keys == keys + 1; }), "loading: until the world is there, the game also hears the keyboard");
        desk.PageSession("server-1");  // the scripts say later which server they are of
        desk.LoadingState(true, 0, 2);
        Check(desk.Covers() && Until([&] { return Told("onLogLine 0 / 2"); }), "loading: the resources that run are told");
        world = true;
        Sleep(200);
        const int still = game.keys, clicks = game.clicks;
        game.Press('Q');
        game.Click(130, 110);
        Sleep(200);
        Check(game.keys == still && game.clicks == clicks && desk.Any(), "loading: with the world behind it, the player does not play blind");
        desk.LoadingState(true, 2, 2);
        Check(Until([&] { return !desk.LoadingShown() && game.pixel == 0x00FF00 && !desk.Any(); }, 5000), "loading: everything is ready, and it goes away by itself");
        announce(desk);
        Sleep(300);
        Check(!desk.LoadingShown(), "loading: a connection that was cut and comes back does not cover the game");

        desk.NewSession("server-2");
        screen.manual = true;
        announce(desk);
        Check(Until([&] { return desk.Covers() && desk.Any(); }, 40000), "loading: another server");
        desk.EndLoading("", true);
        desk.EndLoading("other", false);
        Check(desk.LoadingShown(), "loading: a manual one waits for its resource");
        game.Press(VK_ESCAPE, true);
        Check(Until([&] { return !desk.LoadingShown() && !desk.Any(); }, 2000) && Until([&] { return game.pixel == 0x00FF00; }, 3000), "loading: the key of emergency closes it");
        desk.NewSession("server-3");
        announce(desk);
        Check(Until([&] { return desk.Covers(); }, 40000), "loading: and another");
        desk.NewSession("");
        Check(!desk.LoadingShown() && Until([&] { return game.pixel == 0x00FF00 && !desk.Any(); }, 3000), "loading: leaving the server closes it");
        desk.Stop();
    }

    // Two starts of the game that ended badly while the frame was on trial.
    clear();
    Put(trial, "test 2");
    {
        nui::Desk desk(frame);
        desk.Start(g_folder, plugin);
        desk.PageSession("server-1");
        desk.OpenPage("menu", "index.html", package);
        HWND over = nullptr;
        Check(Until([&] { over = FindWindowW(L"ScarlettPages", nullptr); return over && IsWindowVisible(over); }, 40000) && Said("closed twice"), "window: after two falls the pages go in a window over the game");
        RECT a{}, b{};
        GetWindowRect(over, &a);
        GetWindowRect(game.window, &b);
        const LONG_PTR style = GetWindowLongPtrW(over, GWL_EXSTYLE);
        Check(EqualRect(&a, &b) && (style & WS_EX_TRANSPARENT) && (style & WS_EX_NOACTIVATE) && !(style & WS_EX_TOPMOST) && game.pixel == 0x00FF00, "window: exactly over the game, the clicks go through it, and it does not cover other programs");
        const auto above = [&] { for (HWND h = GetWindow(over, GW_HWNDNEXT); h; h = GetWindow(h, GW_HWNDNEXT)) { if (h == game.window) return true; if (IsWindowVisible(h)) return false; } return false; };
        Check(Until(above, 2000), "window: right above the game, below whatever is in front of it");
        SetWindowPos(game.window, HWND_BOTTOM, 90, 70, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        Check(Until([&] { GetWindowRect(over, &a); GetWindowRect(game.window, &b); return EqualRect(&a, &b) && above(); }, 3000), "window: it follows the game when it moves");
        Check(AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(over), GetWindowDpiAwarenessContext(game.window)) != 0, "window: it measures as the window of the game does");
        std::vector<RECT> screens;
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT r, LPARAM to) -> BOOL { reinterpret_cast<std::vector<RECT>*>(to)->push_back(*r); return TRUE; }, reinterpret_cast<LPARAM>(&screens));
        bool every = !screens.empty();
        for (const RECT& s : screens) {
            SetWindowPos(game.window, HWND_BOTTOM, s.right - 330, s.bottom - 260, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            every = every && Until([&] { GetWindowRect(over, &a); GetWindowRect(game.window, &b); return EqualRect(&a, &b) && b.left == s.right - 330; }, 3000);
        }
        Check(every, "window: in each one of the " + std::to_string(screens.size()) + " screens of this computer");
        SetWindowPos(game.window, HWND_BOTTOM, 90, 70, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        ShowWindow(game.window, SW_HIDE);
        Check(Until([&] { return !IsWindowVisible(over); }, 3000), "window: and goes away with it");
        ShowWindow(game.window, SW_SHOWNOACTIVATE);
        SetWindowPos(game.window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Until([&] { return IsWindowVisible(over) != 0; });
        Sleep(700);
        desk.HoldInput(Hold{"menu", true, true, false});
        clear();
        game.Click(130, 110);
        game.Press('Z');
        Check(Until([&] { return Said("typed z") && Said("click 130 110"); }), "window: the keyboard and the mouse work the same");
        desk.Stop();
    }
    clear();
    Put(trial, "another 2");
    {
        nui::Desk desk(frame);
        desk.Start(g_folder, plugin);
        desk.PageSession("server-1");
        desk.OpenPage("menu", "index.html", package);
        Check(Until([&] { return game.pixel == 0xFF0000; }, 40000), "frame: another version tries it again");
        desk.OnExit();
        Check(!there(trial), "frame: closing the game in the meantime is not a fall");
        desk.Stop();
    }

    // The units of a window are its own, also for a thread that measures in another way.
    {
        const auto made = [](DPI_AWARENESS_CONTEXT c) {
            const DPI_AWARENESS_CONTEXT was = SetThreadDpiAwarenessContext(c);
            const HWND w = CreateWindowExW(WS_EX_NOACTIVATE, L"FakeGame", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            SetThreadDpiAwarenessContext(was);
            return w;
        };
        const DPI_AWARENESS_CONTEXT before = GetThreadDpiAwarenessContext();
        bool same = true;
        for (const DPI_AWARENESS_CONTEXT c : {DPI_AWARENESS_CONTEXT_UNAWARE, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2}) {
            const HWND w = made(c);
            { const nui::InUnitsOf units(w); same = same && w && AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), c); }
            same = same && AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), before);
            DestroyWindow(w);
        }
        Check(same, "scale: what is measured is in the units of the window of the game, and the thread keeps its own");
    }

    // The emergency key when the window of the game does not even look at its messages: another thread sees it.
    {
        nui::Pages none;
        nui::Input alone(none);
        alone.Attach(game.window);
        alone.Set(Hold{"menu", true, true, false});
        const bool had = alone.Any();
        g_keyDown[VK_ESCAPE] = g_keyDown[VK_SHIFT] = true;
        alone.Watch(false);
        const bool notInFront = alone.Any();
        alone.Watch(true);
        Check(had && notInFront && !alone.Any() && alone.TakeReleased(), "emergency: also from another thread, and only with the game in front");
        g_keyDown[VK_ESCAPE] = g_keyDown[VK_SHIFT] = false;
    }

    // What the game reads from Windows about the mouse and the keyboard, report by report.
    {
        const auto mouse = [](LONG x, USHORT buttons) { RAWINPUT r{}; r.header.dwType = RIM_TYPEMOUSE; r.data.mouse.lLastX = x; r.data.mouse.usButtonFlags = buttons; input::detail::CleanRaw(r); return r; };
        const auto key = [](USHORT flags) { RAWINPUT r{}; r.header.dwType = RIM_TYPEKEYBOARD; r.data.keyboard.VKey = 'W'; r.data.keyboard.Flags = flags; input::detail::CleanRaw(r); return r; };
        input::SetPageHold(true, true, true);
        const bool held = mouse(9, RI_MOUSE_LEFT_BUTTON_DOWN).data.mouse.lLastX == 0 && mouse(9, RI_MOUSE_LEFT_BUTTON_DOWN).data.mouse.usButtonFlags == 0 && mouse(0, RI_MOUSE_LEFT_BUTTON_UP).data.mouse.usButtonFlags == RI_MOUSE_LEFT_BUTTON_UP
            && key(RI_KEY_MAKE).data.keyboard.VKey == 0xFF && key(RI_KEY_BREAK).data.keyboard.VKey == 'W';
        input::SetPageHold(false, false, false);
        Check(held && mouse(9, RI_MOUSE_LEFT_BUTTON_DOWN).data.mouse.lLastX == 9 && key(RI_KEY_MAKE).data.keyboard.VKey == 'W', "input: a page keeps what is pressed, and lets the game know what is let go");
    }
    input::Uninstall();
    g_keyDown['W'] = true;
    game.Stop();
    frame.Shutdown();
    std::error_code gone;
    std::filesystem::remove_all(g_folder, gone);
    std::printf(g_failed ? "FAILED: %d\n" : "all right\n", g_failed);
    ExitProcess(UINT(g_failed ? 1 : 0));
}
