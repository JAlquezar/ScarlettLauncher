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
/// The gamepad of nobody.
static std::mutex g_padMu;
static nui::PadState g_pad;
static void Hand(uint32_t buttons, float x = 0, float y = 0, float turn = 0) { std::lock_guard<std::mutex> l(g_padMu); g_pad = {buttons, false, false, x, y, 0, turn}; }
static DWORD WINAPI FakePad(DWORD slot, void* to) {
    if (slot != 0) return ERROR_DEVICE_NOT_CONNECTED;
    std::lock_guard<std::mutex> l(g_padMu);
    auto* s = static_cast<input::detail::XInputStateLayout*>(to);
    *s = {};
    s->wButtons = WORD(g_pad.buttons);
    s->sThumbLX = SHORT(g_pad.leftX * 32767);
    return ERROR_SUCCESS;
}
static uint32_t GameHears() { input::detail::XInputStateLayout s{}; input::detail::HookedXInputGetState(0, &s); return s.wButtons | (s.sThumbLX != 0 ? 0x10000u : 0u); }
static SHORT WINAPI FakeKeys(int vk) { return vk > 0 && vk < 256 && g_keyDown[vk] ? SHORT(-32768) : SHORT(0); }

/// The game: it counts what reaches it, and shows green frames.
struct Game {
    static constexpr UINT kSetKeys = WM_APP + 1, kCursor = WM_APP + 2, kLate = WM_APP + 3;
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
            case kLate: Sleep(DWORD(w)); return 0;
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
<button id=go style="position:absolute;left:200px;top:10px;width:60px">go</button>
<script>
document.getElementById('in').focus();
addEventListener('message', e => { const i = document.getElementById('in'); if (e.data.write === true) i.focus(); else if (e.data.write === false) i.blur(); if (e.data.hide) i.style.display = 'none'; });
addEventListener('message', e => { if (e.data.colour) document.getElementById('box').style.background = e.data.colour; if (e.data.colour) console.log('message ' + e.data.colour); });
addEventListener('message', e => { if (e.data.empty !== undefined) document.body.style.visibility = e.data.empty ? 'hidden' : 'visible'; });
addEventListener('keydown', e => { console.log((e.repeat ? 'again ' : 'key ') + e.key + ' ' + e.code); if (e.key === 'ArrowDown') document.getElementById('go').focus(); });
document.getElementById('go').addEventListener('click', () => console.log('touched'));
addEventListener('wheel', e => console.log('wheel ' + Math.sign(e.deltaY)));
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

/// The window of the pages of this check. A game that is open in the same computer has its own, with the same class.
static HWND OurPages() {
    for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, L"ScarlettPages", nullptr)) != nullptr;) {
        DWORD of = 0;
        GetWindowThreadProcessId(h, &of);
        if (of == GetCurrentProcessId()) return h;
    }
    return nullptr;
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
    input::detail::g_origXInputGetState = &FakePad;
    volatile auto readKey = &GetAsyncKeyState;  // as the game does, through its import

    Game game;
    game.Start();
    static d3d12::D3D12OverlayHost frame;
    nui::Desk::Plugin plugin;
    plugin.version = "test";
    plugin.front = [] { return g_front.load(); };
    std::atomic<bool> chat{false};
    plugin.busy = [&] { return chat.load(); };
    plugin.pad = [] { std::lock_guard<std::mutex> l(g_padMu); return g_pad; };
    plugin.log = [](const std::string& s) {
        std::lock_guard<std::mutex> l(g_logMu);
        g_log.push_back(s);
        if (s.find("with WebView2") != std::string::npos) std::printf("     | %s\n", s.c_str());  // the version, that Windows changes by itself
    };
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
        // The key that opened the page is still down: Windows goes on repeating it, and it is not something that they write.
        PostMessageW(game.window, WM_KEYDOWN, 'Y', 1 | LPARAM(MapVirtualKeyW('Y', MAPVK_VK_TO_VSC)) << 16 | 1 << 30);
        game.Press('Z');
        Check(Until([&] { return Said("key z"); }) && !Said("key y") && !Said("typed hiy") && game.letters == letters, "desk: a key that was down before the page had the keyboard is not for it, nor for the game");
        // The same with its first message, when the window is late to read it.
        desk.HoldInput(Hold{});
        clear();
        PostMessageW(game.window, Game::kLate, 200, 0);
        game.Press('Q');
        Sleep(60);
        desk.HoldInput(Hold{"menu", true, true, false});
        Sleep(60);
        game.Press('X');
        Check(Until([&] { return Said("key x"); }) && !Said("key q") && !Said("typed q") && game.letters == letters, "desk: nor is the first message of that key, if it is read late");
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

        // A page that takes the control and shows nothing.
        desk.SayToPage("menu", R"({"empty":true})");
        desk.HoldInput(Hold{"menu", true, true, true});
        Sleep(9500);
        Check(desk.Any() && !Said("nothing to be seen"), "empty: one that lets the game hear the keys keeps them");
        desk.HoldInput(Hold{"menu", true, true, false});
        const uint64_t from = GetTickCount64();
        Check(desk.Any() && Until([&] { return !desk.Any(); }, 9000) && GetTickCount64() - from >= 4500 && desk.TakeReleased() && Said("[menu] WARNING its page had the control with nothing to be seen"), "empty: one that does not gives the control back after five seconds, and it is said");
        desk.PagesMayRest(false);
        desk.HoldInput(Hold{"menu", true, true, false});
        Sleep(6500);
        Check(desk.Any(), "empty: turned off, it is as before");
        desk.PagesMayRest(true);
        desk.SayToPage("menu", R"({"empty":false})");
        Sleep(6500);
        Check(desk.Any() && !desk.TakeReleased(), "empty: and one that is seen keeps it");
        desk.HoldInput(Hold{});
        Sleep(200);
        Check(!desk.Any() && !Said("key Escape"), "emergency: nothing takes it back by itself, and the page never saw the key");

        // The same page on an object: another process, and its calls do not get mixed with the ones of the screen.
        calls.clear();
        desk.TakeCalls();
        const auto measures = desk.OpenBoard(0, "menu", "index.html", package, 1280, 720);
        desk.ShowBoard(0, true);
        Check(measures == std::pair<int, int>{1022, 574} && Until([&] { return desk.Board(0).loaded && screen::GameScreen::Board(0).On(); }, 40000), "objects: a page on an object, and its texture is looked for");
        Check(Until([&] { for (auto& c : desk.TakeCalls()) calls.push_back(c); return !calls.empty(); }) && calls[0].name == "hello" && calls[0].resource == "menu" && calls[0].number >= nui::Boards::kFirstCall, "objects: it calls its resource");
        desk.AnswerPage(calls[0].number, 200, "Content-Type: text/plain\r\n", "welcome");
        desk.SayToBoard(0, R"({"colour":"#00ff00"})");
        Check(Until([&] { return Said("[menu] on an object: answer welcome") && Said("on an object: message #00ff00"); }) && game.pixel == 0x0000FF, "objects: the answer and the messages are for it, and the page of the screen stays as it was");
        desk.CloseBoard(0);
        Check(Until([&] { return !desk.Board(0).loaded && !screen::GameScreen::Board(0).On(); }) && desk.PagesDrawn(), "objects: it is closed, and the other goes on");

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

        // The gamepad does in a page what the mouse and the keyboard do.
        const auto Where = [] { POINT p; FakeWhere(&p); return p; };
        using nui::PadHand;
        clear();
        FakePlace(200, 150);  // in the page, 160 110
        Hand(PadHand::kA, 1);
        const int clicksBefore = game.clicks;
        Check(Until([&] { return Where().x > 260 && Where().y == 150; }, 5000) && Until([&] { return Said("click "); }, 3000), "pad: the left stick moves the cursor, and A touches what is there");
        Check(Until([&] { return Where().x == 40 + 319; }, 5000) && GameHears() == 0 && game.clicks == clicksBefore, "pad: it does not leave the window, and the game hears nothing of it");
        clear();
        Hand(PadHand::kDown);
        Check(Until([&] { return Said("again ArrowDown ArrowDown"); }, 5000) && Said("key ArrowDown ArrowDown"), "pad: the cross is the arrow keys, that repeat while they are down");
        Hand(0);
        Check(Until([&] { return Said("up ArrowDown"); }, 5000), "pad: and it lets go of them");
        Hand(PadHand::kA);
        Check(Until([&] { return Said("touched") && Said("key Enter Enter"); }, 5000) && !Said("click"), "pad: after the cross, A touches the button that it chose, and not what is below the cursor");
        Hand(0, 0, 0, -1);
        Check(Until([&] { return Said("wheel 1"); }, 5000), "pad: the right stick is the wheel, down when it goes down");
        Hand(PadHand::kB);
        Check(Until([&] { return Said("key Escape Escape"); }, 5000), "pad: B is Escape");
        desk.HoldInput({});
        const bool quiet = GameHears() == 0;
        Hand(PadHand::kB | PadHand::kA);
        const bool other = GameHears() == PadHand::kA;
        Hand(0);
        GameHears();
        Hand(PadHand::kB);
        Check(quiet && other && GameHears() == PadHand::kB, "pad: when the page goes, the game does not hear the button that closed it until it is pressed again");
        clear();
        desk.HoldInput(Hold{"menu", true, true, false});
        Sleep(200);
        Check(!Said("key Escape"), "pad: nor does a page hear the button that opened it");
        Hand(0);
        chat = true;
        Sleep(100);
        Hand(PadHand::kUp);
        Sleep(200);
        Check(!Said("ArrowUp"), "pad: with the chat open it does nothing");
        chat = false;
        Hand(0);
        desk.HoldInput(Hold{"menu", true, true, true});
        GameHears();  // as in every frame
        Hand(PadHand::kUp, 1);
        Sleep(200);
        Check(!Said("ArrowUp") && GameHears() == (PadHand::kUp | 0x10000u), "pad: with SetNuiFocusKeepInput it is of the game");
        Hand(0);
        desk.HoldInput(Hold{"menu", true, true, false});
        Sleep(60);
        Hand(PadHand::kMenu | PadHand::kView);
        Sleep(500);
        const bool still = desk.Any();
        Check(still && Until([&] { return !desk.Any(); }, 2000) && desk.TakeReleased(), "pad: View and Menu together for a second take the control back");
        Hand(0);
        desk.HoldInput(Hold{"menu", true, true, false});
        clear();

        // The page in the screen of the phone of the game: the red box is there and not over the game, and the mouse does not leave it.
        const nui::Place phone{100, 40, 60, 60};  // of a window of 320 x 200: from 0,0 to 120,120
        const nui::Place out{0, 0, 60, 120};
        Check(!out.Good() && phone.Good() && phone.On(320, 200) == nui::Cut{0, 0, 120, 120} && nui::Cut{5, 5, 9, 200}.Wider(320, 200) == nui::Cut{4, 4, 10, 200} && desk.PutInPhone(phone).empty(), "phone: a page can be put in it");
        Check(Until([&] { return game.pixel == 0x00FF00; }, 2000) && Until([&] { return Kept(40, 40, 160, 160); }, 2000), "phone: it is not over the game any more, and the mouse is kept in it, without an arrow");
        int x = 0, y = 0;
        Check(desk.PointerAt(x, y) && x == 60 && y == 60, "phone: the mouse begins in the middle");
        // The keys wait for the page to have the control, and the clicks do not: in a slow computer one of the first moment is lost.
        // Here it matters where it goes, so it is given the time that the keys have.
        Sleep(500);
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

        // As the phone of the game: the page has its keys, and with the others the player goes on walking.
        nui::Place walking = phone;
        walking.walk = true;
        const auto reads = [&](int vk) { const bool was = g_keyDown[vk].exchange(true); const bool yes = readKey(vk) != 0; g_keyDown[vk] = was; readKey(vk); return yes; };
        const auto noCursor = [] { return Out() && !input::detail::g_pagePointer.load(); };
        const auto now = [&](const char* what) { desk.SayToPage("menu", what); };
        now(R"({"write":false})");
        desk.PutInPhone(walking);
        desk.HoldInput(Hold{"menu", true, true, false});
        Sleep(300);
        clear();
        int heard = game.keys, clicked = game.clicks;
        game.Press('W');
        game.Press(VK_SPACE);
        game.Click(30, 40);
        Check(Until([&] { return game.keys == heard + 2 && game.clicks == clicked + 1; }, 3000) && reads('W') && reads('D') && reads(VK_LBUTTON) && desk.KeysForGame(), "walk: the player walks, jumps and looks around with a page in the phone");
        Check(noCursor() && desk.Any() && !Said("key ") && !Said("click"), "walk: the page does not hear it, and there is no cursor");
        game.Press(VK_DOWN);
        game.Press('E');
        game.Press('R');
        game.Press(VK_BACK);
        game.Press(VK_RETURN);
        Check(Until([&] { return Said("key ArrowDown ArrowDown") && Said("key ArrowRight ArrowRight") && Said("key Escape Escape") && Said("up Escape") && Said("key Enter Enter"); }, 5000), "walk: the arrows, R and Enter do in the page what they do in the phone");
        game.Press(VK_SHIFT);
        Sleep(100);
        Check(game.keys == heard + 2 && !Said("Shift") && !reads(VK_DOWN) && !reads('R') && !reads(VK_RETURN) && !reads(VK_ESCAPE) && !reads(VK_SHIFT) && !reads(VK_LSHIFT), "walk: the game does not hear those, nor Shift, that is A in its phone");
        g_keyDown['R'] = true;
        const bool deaf = !desk.KeyDown('R');
        g_keyDown['R'] = false;
        Check(deaf, "walk: nor do the resources that have something in them");
        clear();
        PostMessageW(game.window, WM_KEYDOWN, VK_RETURN, 1);
        for (int i = 0; i < 5; ++i) PostMessageW(game.window, WM_KEYDOWN, VK_RETURN, 0x40000001);
        PostMessageW(game.window, WM_KEYDOWN, VK_UP, 1);
        for (int i = 0; i < 2; ++i) PostMessageW(game.window, WM_KEYDOWN, VK_UP, 0x40000001);
        PostMessageW(game.window, WM_KEYDOWN, VK_LEFT, 0x40000001);  // it was down before the page was there
        PostMessageW(game.window, WM_KEYUP, VK_RETURN, LPARAM(0xC0000001u));
        PostMessageW(game.window, WM_KEYUP, VK_UP, LPARAM(0xC0000001u));
        Check(Until([&] { return Said("up ArrowUp"); }, 5000) && Said("again ArrowUp") && !Said("again Enter") && !Said("ArrowLeft"), "walk: an arrow that stays down goes on, and Enter chooses once");
        Sleep(1100);  // a page may only write so many lines in a second
        clear();
        Hand(PadHand::kDown, 1);
        Check(Until([&] { return Said("key ArrowDown"); }, 5000) && GameHears() == 0x10000u, "walk: with the gamepad, the cross is of the page and the stick of the game");
        Sleep(1100);
        Hand(PadHand::kB | 0x0100u);
        Check(Until([&] { return Said("key Escape"); }, 5000) && GameHears() == 0x0100u, "walk: and so are B and the rest of the buttons");
        Hand(0);
        clear();
        heard = game.keys;
        chat = true;
        Sleep(100);
        game.Press(VK_UP);
        Check(Until([&] { return game.keys == heard + 1; }, 3000) && !Said("ArrowUp") && reads(VK_UP), "walk: with the chat or a menu open, the page has nothing");
        chat = false;
        Sleep(100);
        // The chat of a page, opened while they use the phone: it has every key, and the mouse is not kept in the phone.
        clear();
        heard = game.keys;
        Hold over{"menu", true, true, false};
        over.over = true;
        desk.HoldInput(over);
        Check(Until([&] { return !desk.KeysForGame(); }, 2000) && Until([&] { return Out() && input::detail::g_pagePointer.load(); }, 2000), "walk: the chat of a page has the whole keyboard, and the mouse goes everywhere");
        Sleep(40);
        game.Press('G');
        Check(Until([&] { return Said("key g"); }, 5000) && game.keys == heard, "walk: and what they write is for it");
        desk.HoldInput(Hold{"menu", true, true, false});
        Check(Until([&] { return desk.KeysForGame() && noCursor(); }, 2000), "walk: when it closes, they walk again with the page in the phone");

        // Until the player writes in the page: then every letter is for it.
        g_keyDown['W'] = true;
        clear();
        now(R"({"write":true})");
        Check(Until([&] { return readKey('W') == 0; }, 5000) && !desk.KeysForGame(), "write: with the cursor in a text, the player stops");
        heard = game.keys;
        PostMessageW(game.window, WM_KEYDOWN, 'W', 0x40000001 | 0x11 << 16);
        PostMessageW(game.window, WM_KEYUP, 'W', LPARAM(0xC0000001u | 0x11 << 16));
        game.Press('R');
        game.Press('E');
        // Windows gives the letters after the keys went up: the last one is what has to be waited for.
        Check(Until([&] { return Said("re") && Said("up e"); }, 5000) && Said("key r KeyR") && !Said("key w") && !Said("again w") && !Said("Escape") && game.keys == heard, "write: R is a letter, and the W with which they walked is not");
        now(R"({"write":false})");
        Check(Until([&] { return desk.KeysForGame(); }, 5000) && readKey('W') == 0, "write: when they end, what was down does not move the player by itself");
        g_keyDown['W'] = false;
        readKey('W');
        Check(reads('W') && !reads('R'), "write: and they walk again");
        now(R"({"write":true})");
        const bool wrote = Until([&] { return !desk.KeysForGame(); }, 5000);
        now(R"({"hide":true})");
        Check(wrote && Until([&] { return desk.KeysForGame(); }, 5000), "write: a text that goes away with the cursor in it does not keep the player still");

        heard = game.clicks;
        desk.OutOfPhone();
        Sleep(150);
        game.Click(30, 40);
        Check(Until([&] { return game.clicks == heard + 1; }, 2000) && noCursor() && reads('W'), "walk: the phone goes away, and while the page hides nobody sees a cursor");
        Check(Until([&] { return !desk.KeysForGame(); }, 2000), "walk: a page that stays without the phone has everything, as any other");
        desk.HoldInput({});
        desk.PutInPhone(walking);
        desk.HoldInput(Hold{"menu", true, true, false});
        Sleep(100);
        game.Press(VK_ESCAPE, true);
        Check(Until([&] { return !desk.Any(); }, 2000) && desk.TakeReleased(), "walk: Shift+Escape takes the control back also here");
        desk.OutOfPhone();
        Sleep(500);
        desk.HoldInput(Hold{"menu", true, true, false});
        desk.PagesInWindow(true);
        Check(Until([&] { const HWND over = OurPages(); return over && IsWindowVisible(over) && game.pixel == 0x00FF00; }, 5000), "frame: with /nui window they leave the frame while they are open");
        Check(Until([&] { return !frame.PagesInFrame(); }, 3000) && !desk.PutInPhone(phone).empty(), "phone: and from a window they cannot be in the phone");
        desk.PagesInWindow(false);
        Check(Until([&] { const HWND over = OurPages(); return over && !IsWindowVisible(over) && game.pixel == 0xFF0000; }, 5000), "frame: and with /nui on they come back");
        desk.ClosePage("menu");
        Check(Until([&] { return game.pixel == 0x00FF00; }, 3000), "desk: a page that closes is not seen any more");
        desk.HoldInput(Hold{"menu", true, true, false});
        desk.Stop();
        Sleep(150);
        Check(!desk.Any() && !frame.PagesInFrame(100), "desk: when it stops, the control is of the game");
    }

    // The panel of the plugin, over a page of a server.
    clear();
    {
        std::wstring pages(__FILEW__);
        pages = pages.substr(0, pages.find_last_of(L"\\/") + 1) + L"panel\\";
        std::mutex m;
        std::vector<std::string> asked, ran;
        const auto Asked = [&](const std::string& what) { std::lock_guard<std::mutex> l(m); return std::any_of(asked.begin(), asked.end(), [&](const std::string& s) { return s.find(what) != std::string::npos; }); };
        nui::Desk desk(frame);
        panel::Panel own(desk);
        panel::Panel::Plugin p;
        p.directory = g_folder;
        p.version = "test";
        p.files = [&](const panel::File& f, script::Bytes& out) {
            FILE* file = nullptr;
            if (_wfopen_s(&file, (pages + std::filesystem::path(f.path).wstring()).c_str(), L"rb") != 0 || !file) return false;
            for (int c = std::fgetc(file); c != EOF; c = std::fgetc(file)) out.push_back(uint8_t(c));
            std::fclose(file);
            return true;
        };
        p.log = plugin.log;
        p.tell = [](const std::string& s) { std::lock_guard<std::mutex> l(g_logMu); g_log.push_back("told " + s); };
        p.may = [] { return g_front && !input::PageHasKeys(); };
        p.down = [](int code) { return g_keyDown[code].load(); };
        p.ask = [&](std::string s) { std::lock_guard<std::mutex> l(m); asked.push_back(std::move(s)); return true; };
        p.heard = [&] {
            std::lock_guard<std::mutex> l(m);
            static size_t answered = 0;
            std::vector<panel::Heard> out;
            for (; answered < asked.size(); ++answered)
                out.push_back({true, R"({"number":3,"list":[{"id":"a","name":"Casa","address":"10.0.0.9:30120","shown":"10.0.0.9:30120","region":"EU","about":"","tags":[],"players":3,"max":32,"password":false,"list":false,"mods":0,"version":"","up":true,"ping":20,"note":"","favorite":false,"last":0}],"looking":false,"entry":{"phase":""},"here":"","settings":{"keyMenu":"F1","language":"en"}})"});
            return out;
        };
        p.server = [] { return std::string(); };
        p.keys = [] { return std::vector<panel::ScriptKey>{}; };
        p.bind = [](const std::string&, const std::string&) {};
        p.run = [&](const std::string& s) { std::lock_guard<std::mutex> l(m); ran.push_back(s); };
        p.microphones = [] { return std::vector<panel::Microphone>{}; };
        p.choose = [](const std::string&) {};
        p.clean = [] { return true; };
        p.setClean = [](bool) { return true; };
        p.level = [] { return 0.0f; };
        const auto menuKey = [&] { g_keyDown[VK_F1] = true; Sleep(120); g_keyDown[VK_F1] = false; Sleep(120); };
        // With time between them, as a person: each one changes what the page shows.
        const auto type = [&](std::initializer_list<int> keys) { for (int k : keys) { game.Press(k); Sleep(120); } };
        desk.Start(g_folder, plugin);
        desk.PageSession("server-1");
        desk.OpenPage("menu", "index.html", package);
        Check(Until([&] { return game.pixel == 0xFF0000; }, 40000), "panel: a page of a server is there");
        own.Open(std::move(p));
        Check(Until([&] { return own.KeyName() == "F1" && Asked("\"seen\":-1"); }, 5000), "panel: it knows its key");
        Sleep(200);
        menuKey();
        Check(Until([&] { return own.Shown() && desk.Any() && game.pixel != 0xFF0000 && Asked("\"seen\":3"); }, 20000), "panel: its key opens it over that page, and it has the list");
        Sleep(400);
        int heard = game.keys;
        type({VK_DOWN, VK_DOWN, 'F'});
        Check(Until([&] { return Asked("\"do\":\"favorite\",\"address\":\"10.0.0.9:30120\""); }, 5000) && game.keys == heard, "panel: the keyboard is of it, and the game does not hear it");
        type({VK_RETURN});
        Check(Until([&] { return Asked("\"do\":\"enter\",\"address\":\"10.0.0.9:30120\""); }, 5000), "panel: Enter goes in");
        desk.HoldInput(Hold{"menu", true, true, false});
        clear();
        type({'E', 'Q'});
        Check(!Said("key e"), "panel: a page that asks for the keyboard meanwhile waits");
        type({'Q'});
        game.Press('M');
        Sleep(300);
        type({VK_RETURN});
        Check(Until([&] { std::lock_guard<std::mutex> l(m); return ran == std::vector<std::string>{"/m"}; }, 5000), "panel: the console runs an order" + (ran.empty() ? std::string() : ": " + ran[0]));
        menuKey();
        Check(Until([&] { return !own.Shown() && game.pixel == 0xFF0000; }, 5000) && desk.Any(), "panel: its key closes it, and the control is of the page that asked for it");
        game.Press('Z');
        Check(Until([&] { return Said("key z"); }, 5000), "panel: which hears the keyboard");
        desk.HoldInput({});
        own.Show("servers");
        Check(Until([&] { return own.Shown() && game.pixel != 0xFF0000; }, 20000), "panel: /menu opens it too");
        desk.HoldInput(Hold{"menu", true, true, false});
        game.Press(VK_ESCAPE, true);
        Check(Until([&] { return !own.Shown() && game.pixel == 0xFF0000; }, 5000) && desk.Any() && !desk.TakeReleased(), "panel: the key of emergency only closes what is above");
        desk.HoldInput({});
        own.Show("servers");
        Check(Until([&] { return own.Shown() && desk.Any(); }, 20000), "panel: once more");
        desk.NewSession("server-2");
        Check(Until([&] { return !own.Shown() && !desk.Any(); }, 5000), "panel: entering another server closes it");
        clear();
        desk.OpenPage("Scarlett.Panel", "index.html", package);
        Sleep(300);
        Check(Said("is of the plugin") && game.pixel == 0x00FF00, "panel: a resource cannot have its name");
        own.Show("servers");
        Check(Until([&] { return own.Shown() && desk.Any() && game.pixel != 0x00FF00; }, 40000), "panel: it also opens where there is no page of any server");
        own.Stop();
        desk.Stop();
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
        std::atomic<bool> runs{false};
        loads.runs = [&] { return runs.load(); };
        loads.fetch = [&](const std::string& s, uint64_t max, script::Bytes& out) { const auto it = blobs.find(s); if (it == blobs.end() || it->second.size() > max) return false; out = it->second; return true; };
        const auto announce = [&](nui::Desk& d) { for (const script::Bytes& part : script::Split(script::EncodeLoadScreen(screen))) d.OnLoadScreen(part); };
        std::vector<std::string> told;
        nui::Desk desk(frame);
        desk.Start(g_folder, loads);
        const auto Told = [&](const std::string& what) { for (auto& c : desk.TakeCalls()) told.push_back(c.name); return std::find(told.begin(), told.end(), what) != told.end(); };
        desk.NewSession("server-1");
        announce(desk);
        Check(desk.LoadingShown() && Until([&] { return game.pixel == 0x00FFFF && desk.Covers(); }, 40000), "loading: it is seen without the scripts of the game");
        Check(Until([&] { return Told("vimpServer Casa"); }) && Until([&] { return Told("scarlettStage undefined"); }), "loading: its page knows the server and what is happening");
        const auto Far = [&] { double most = 0; for (auto& c : desk.TakeCalls()) told.push_back(c.name); for (const std::string& s : told) if (s.rfind("loadProgress ", 0) == 0) most = (std::max)(most, std::atof(s.c_str() + 13)); return most; };
        const double soon = Far();
        Check(Until([&] { return Far() > soon + 0.01; }) && Far() < 0.5, "loading: the bar advances by itself while the game opens");
        const auto Pressed = [&](int code) { return Until([&] { return (readKey(code) & 0x8000) != 0; }, 4000); };
        g_front = true;
        Check(Pressed(VK_RETURN) && Until([&] { return (readKey(VK_RETURN) & 0x8000) == 0; }, 1000), "loading: the title of the game is passed for the player, with a short press");
        g_front = false;
        Sleep(400);
        bool alone = true;
        for (int i = 0; i < 180; ++i) { alone = alone && (readKey(VK_RETURN) & 0x8000) == 0; Sleep(10); }
        Check(alone, "loading: and not while they are in another window");
        g_front = true;
        const int keys = game.keys;
        game.Press('Q');
        Check(Until([&] { return Told("key q"); }) && Until([&] { return game.keys == keys + 1; }), "loading: until the world is there, the game also hears the keyboard");
        desk.PageSession("server-1");  // the scripts say later which server they are of
        runs = true;
        Sleep(300);
        bool quiet = true;
        for (int i = 0; i < 180; ++i) { quiet = quiet && (readKey(VK_RETURN) & 0x8000) == 0; Sleep(10); }
        Check(quiet && Said("the game runs its scripts"), "loading: the game runs its scripts, and nothing else is pressed");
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
        Check(Until([&] { over = OurPages(); return over && IsWindowVisible(over); }, 40000) && Said("closed twice"), "window: after two falls the pages go in a window over the game");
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

    // The rules of the gamepad, by themselves.
    {
        using nui::PadHand;
        using Do = PadHand::Do;
        const auto count = [](const std::vector<PadHand::Act>& acts, Do what) { int n = 0; for (const auto& a : acts) n += a.what == what; return n; };
        const auto pad = [](uint32_t b, float x = 0, float y = 0) { nui::PadState p; p.buttons = b; p.leftX = x; p.leftY = y; return p; };
        PadHand hand;
        hand.Step(1000, pad(0), true, true);
        Check(hand.Step(1016, pad(0, 0.2f, 0.1f), true, true).empty(), "pad: a stick at rest does not move anything");
        float down = 0, across = 0;
        for (uint64_t t = 1032; t <= 2032; t += 16) for (const auto& a : hand.Step(t, pad(0, 0, -1), true, true)) down += a.y;
        for (uint64_t t = 2048; t <= 3048; t += 16) for (const auto& a : hand.Step(t, pad(0, 0.5f, 0), true, true)) across += a.x;
        Check(down > 1.1f && down < 1.25f && across > 0.05f && across < 0.2f, "pad: all the way in a second, and slow when it is hardly pushed");
        const auto press = hand.Step(3064, pad(PadHand::kA), true, true);
        const auto gone = hand.Step(3080, pad(PadHand::kA), false, false);
        Check(count(press, Do::Press) == 1 && count(gone, Do::LetGo) == 1 && hand.Step(3096, pad(PadHand::kA), true, true).empty(), "pad: if the page goes with something down, it is let go, and it does not begin again by itself");
        hand.Step(3112, pad(0), true, false);
        Check(count(hand.Step(3128, pad(PadHand::kA, 1), true, false), Do::Key) == 1, "pad: a page without the pointer hears Enter");
        hand.Step(3144, pad(0), false, true);
        const auto only = hand.Step(3160, pad(PadHand::kA | PadHand::kUp | PadHand::kB), false, true);
        Check(count(only, Do::Press) == 1 && count(only, Do::Key) == 0, "pad: and one without the keyboard, only the click");
        Check(count(hand.Step(90000, pad(0, 1, 0), false, true), Do::Move) == 1 && hand.Step(200000, pad(0, 1, 0), false, true)[0].x < 0.12f, "pad: after a stop of the game the cursor does not jump");
    }

    // The keys of the phone, as the runner has them.
    {
        using nui::PhoneKeys;
        const auto of = [](const PhoneKeys& k, int vk) { return int(k.to[size_t(vk)]); };
        const PhoneKeys usual = PhoneKeys::Read("");
        Check(of(usual, VK_UP) == VK_UP && of(usual, VK_LEFT) == VK_LEFT && of(usual, 'E') == VK_RIGHT && of(usual, VK_RETURN) == VK_RETURN && of(usual, 'R') == VK_ESCAPE && of(usual, VK_BACK) == VK_ESCAPE
              && of(usual, VK_ESCAPE) == VK_ESCAPE && of(usual, VK_RSHIFT) == PhoneKeys::kNobody && of(usual, 'W') == 0 && of(usual, 'A') == 0 && usual.back == 'R' && usual.pick == VK_RETURN, "keys: without a file, the ones with which the runner comes");
        const PhoneKeys mine = PhoneKeys::Read("# A = Q\r\n; B = Q\r\nMoveUp = Up\r\nDpadUp = I\r\ndpaddown=K , Mouse4\r\nA = Space\r\nB = Ctrl, Tab, Nothing\r\nRB = Q\r\nDpadLeft = none\r\n= 3\r\nDpadRight");
        Check(of(mine, 'I') == VK_UP && of(mine, 'K') == VK_DOWN && of(mine, VK_UP) == 0 && of(mine, VK_LEFT) == VK_LEFT && of(mine, VK_SPACE) == VK_RETURN && of(mine, VK_RETURN) == 0 && of(mine, VK_TAB) == VK_ESCAPE
              && of(mine, VK_LCONTROL) == PhoneKeys::kNobody && of(mine, 'Q') == 0 && of(mine, 'R') == 0 && mine.back == VK_TAB && mine.pick == VK_SPACE, "keys: the ones that the player changed, and what is not understood is left");
        const PhoneKeys odd = PhoneKeys::Read("A = Shift\nB = Alt");
        Check(of(odd, VK_RETURN) == VK_RETURN && of(odd, VK_SHIFT) == PhoneKeys::kNobody && odd.pick == VK_RETURN && odd.back == VK_ESCAPE, "keys: there is always one to choose and one to go back");
        nui::PhoneKeysFile file;
        PhoneKeys k;
        file.Open(g_folder + L"\\bindings.ini");
        const bool first = file.Look(1000, k) && k == usual && !file.Look(9000, k);
        Put(g_folder + L"\\bindings.ini", "B = Backspace\n");
        Check(first && !file.Look(9100, k) && file.Look(12000, k) && k.back == VK_BACK && of(k, 'R') == 0 && !file.Look(20000, k), "keys: the file is read again when it changes");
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
