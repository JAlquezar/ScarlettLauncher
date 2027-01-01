// SPDX-License-Identifier: Apache-2.0
// The picture inside of a texture of the game, with Direct3D 12 for real: a window, a texture on which an invented game draws or that it
// only reads, and the same hooks that the plugin puts. What is compared are the pixels that ended in the texture.
// It needs the modern barriers. selfcheck.ps1 looks for the Direct3D that the runner uses; without it, that of Windows may not have them.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "D3D12Overlay.h"
#include "NuiGlass.h"
#include "ScreenCard.h"

#include <cstdio>
#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

#ifdef SCARLETT_SDK
extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = SCARLETT_SDK; __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }
#endif

using namespace scarlett;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

static constexpr UINT kWide = 542, kHigh = 1174;
static const std::string kCard = "255,0,0 55,55,55", kGame = "255,0,255 255,0,255";

struct Game {
    HWND window = nullptr;
    ID3D12Device10* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    IDXGISwapChain3* chain = nullptr;
    std::array<ID3D12CommandAllocator*, 2> allocators{};
    std::array<ID3D12GraphicsCommandList7*, 2> lists{};
    ID3D12DescriptorHeap* heap = nullptr;
    ID3D12Fence* fence = nullptr;
    ID3D12InfoQueue* words = nullptr;
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT64 number = 0;

    /// Empty, or why there is nothing to check.
    std::string Start(bool software, bool judge) {
        if (judge) {
            ID3D12Debug* d = nullptr;
            const HRESULT hr = D3D12GetDebugInterface(IID_PPV_ARGS(&d));
            if (FAILED(hr)) { char t[80]; std::snprintf(t, sizeof(t), "there is nobody to judge the orders, 0x%08lX", static_cast<unsigned long>(hr)); return t; }
            d->EnableDebugLayer();
            d->Release();
        }
        IDXGIFactory4* factory = nullptr;
        CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        IDXGIAdapter* warp = nullptr;
        if (software) factory->EnumWarpAdapter(IID_PPV_ARGS(&warp));
        ID3D12Device* any = nullptr;
        if (FAILED(D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&any)))) return "there is no card";
        D3D12_FEATURE_DATA_D3D12_OPTIONS12 o{};
        if (FAILED(any->QueryInterface(IID_PPV_ARGS(&device))) || FAILED(any->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &o, sizeof(o))) || !o.EnhancedBarriersSupported) return "there are no modern barriers";
        any->QueryInterface(IID_PPV_ARGS(&words));
        const D3D12_COMMAND_QUEUE_DESC q{D3D12_COMMAND_LIST_TYPE_DIRECT, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0};
        device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue));
        window = CreateWindowExW(0, L"STATIC", L"Scarlett fake game", WS_OVERLAPPEDWINDOW, 0, 0, 320, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Width = 320; d.Height = 200; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BufferCount = 3;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        IDXGISwapChain1* one = nullptr;
        if (FAILED(factory->CreateSwapChainForHwnd(queue, window, &d, nullptr, nullptr, &one))) return "there is no window to draw on";
        one->QueryInterface(IID_PPV_ARGS(&chain));
        one->Release();
        for (size_t i = 0; i < lists.size(); ++i) {
            device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocators[i]));
            device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators[i], nullptr, IID_PPV_ARGS(&lists[i]));
            lists[i]->Close();
        }
        device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
        const D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&heap));
        return {};
    }
    ID3D12Resource* Texture(UINT w, UINT h, DXGI_FORMAT f = DXGI_FORMAT_R8G8B8A8_UNORM) {
        const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC1 d{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, f, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, {}};
        ID3D12Resource* t = nullptr;
        device->CreateCommittedResource3(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, nullptr, nullptr, 0, nullptr, IID_PPV_ARGS(&t));
        return t;
    }
    static void Change(ID3D12GraphicsCommandList7* l, ID3D12Resource* t, D3D12_BARRIER_LAYOUT a, D3D12_BARRIER_LAYOUT b) {
        const auto sync = [](D3D12_BARRIER_LAYOUT x) { return x == D3D12_BARRIER_LAYOUT_RENDER_TARGET ? D3D12_BARRIER_SYNC_RENDER_TARGET : x == D3D12_BARRIER_LAYOUT_COPY_SOURCE ? D3D12_BARRIER_SYNC_COPY : D3D12_BARRIER_SYNC_PIXEL_SHADING; };
        const auto access = [](D3D12_BARRIER_LAYOUT x) { return x == D3D12_BARRIER_LAYOUT_RENDER_TARGET ? D3D12_BARRIER_ACCESS_RENDER_TARGET : x == D3D12_BARRIER_LAYOUT_COPY_SOURCE ? D3D12_BARRIER_ACCESS_COPY_SOURCE : D3D12_BARRIER_ACCESS_SHADER_RESOURCE; };
        const D3D12_TEXTURE_BARRIER x{sync(a), sync(b), access(a), access(b), a, b, t, {0xFFFFFFFFu, 0, 0, 0, 0, 0}, D3D12_TEXTURE_BARRIER_FLAG_NONE};
        D3D12_BARRIER_GROUP g{D3D12_BARRIER_TYPE_TEXTURE, 1, {}};
        g.pTextureBarriers = &x;
        l->Barrier(1, &g);
    }
    void Wait() { queue->Signal(fence, ++number); fence->SetEventOnCompletion(number, event); WaitForSingleObject(event, 5000); }

    static constexpr auto kRead = D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, kDraw = D3D12_BARRIER_LAYOUT_RENDER_TARGET;
    /// A frame. `draw`: the game paints the texture all magenta. `rest`: how it leaves it. Another list of another thread goes first.
    void Frame(ID3D12Resource* t, bool draw, D3D12_BARRIER_LAYOUT was = kRead, D3D12_BARRIER_LAYOUT rest = kRead) {
        std::thread([&] { allocators[1]->Reset(); lists[1]->Reset(allocators[1], nullptr); lists[1]->Close(); }).join();
        ID3D12GraphicsCommandList7* l = lists[0];
        allocators[0]->Reset();
        l->Reset(allocators[0], nullptr);
        if (draw) {
            const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
            device->CreateRenderTargetView(t, nullptr, rtv);
            if (was != kDraw) Change(l, t, was, kDraw);
            const float magenta[4] = {1, 0, 1, 1};
            l->ClearRenderTargetView(rtv, magenta, 0, nullptr);
            Change(l, t, kDraw, kRead);
            if (rest != kRead) Change(l, t, kRead, rest);
        }
        l->Close();
        ID3D12CommandList* all[] = {lists[1], l};
        queue->ExecuteCommandLists(2, all);
        chain->Present(0, 0);
        Wait();
    }
    /// The middle of the red bar of the card, and that of the grey one.
    std::string At(ID3D12Resource* t, D3D12_BARRIER_LAYOUT was = kRead) {
        const D3D12_RESOURCE_DESC d = t->GetDesc();
        const UINT w = UINT(d.Width), h = d.Height, pitch = (w * 4 + 255) & ~255u;
        ID3D12Resource* copy = nullptr;
        const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
        const D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, UINT64(pitch) * h, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&copy));
        ID3D12CommandAllocator* a = nullptr;
        ID3D12GraphicsCommandList7* l = nullptr;
        device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a));
        device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, IID_PPV_ARGS(&l));  // open from the start: the hooks do not see it
        Change(l, t, was, D3D12_BARRIER_LAYOUT_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION to{copy, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}}, from{t, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        to.PlacedFootprint.Footprint = {d.Format, w, h, 1, pitch};
        l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        Change(l, t, D3D12_BARRIER_LAYOUT_COPY_SOURCE, was);
        l->Close();
        ID3D12CommandList* all[] = {l};
        queue->ExecuteCommandLists(1, all);
        Wait();
        uint8_t* m = nullptr;
        copy->Map(0, nullptr, reinterpret_cast<void**>(&m));
        const UINT unit = (std::max)(1u, (std::min)(w, h) / 100), start = unit * 8, wide = (w - start * 2) / 6;
        std::string out;
        for (const UINT bar : {0u, 4u}) {
            const uint8_t* p = m + size_t(h / 2) * pitch + size_t(start + wide * bar + wide / 2) * 4;
            const bool turned = d.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
            out += (out.empty() ? "" : " ") + std::to_string(p[turned ? 2 : 0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[turned ? 0 : 2]);
        }
        copy->Unmap(0, nullptr);
        for (IUnknown* u : {static_cast<IUnknown*>(copy), static_cast<IUnknown*>(l), static_cast<IUnknown*>(a)}) u->Release();
        return out;
    }
    /// What the judge of Direct3D said since the last time.
    std::string Said() {
        std::string out;
        if (!words) return out;
        for (UINT64 i = 0; i < words->GetNumStoredMessages(); ++i) {
            SIZE_T size = 0;
            words->GetMessage(i, nullptr, &size);
            std::vector<uint8_t> room(size);
            auto* m = reinterpret_cast<D3D12_MESSAGE*>(room.data());
            if (SUCCEEDED(words->GetMessage(i, m, &size)) && m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING && m->ID != D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE) out += std::string("\n     ") + m->pDescription;
        }
        words->ClearStoredMessages();
        return out;
    }
};

/// The pages as they come: blue first. Everything red, with a green line at the top.
struct Paper final : nui::PictureSource {
    static constexpr uint32_t kW = 300, kH = 400;
    std::vector<uint8_t> room = std::vector<uint8_t>(nui::PictureBytes(kW, kH) + 64, uint8_t(0));
    nui::PictureHead* head = reinterpret_cast<nui::PictureHead*>((reinterpret_cast<uintptr_t>(room.data()) + 63) & ~uintptr_t(63));
    nui::PictureWriter writer;
    nui::PictureReader reader;
    Paper() { nui::FormatPicture(head, kW, kH); writer.Attach(head); reader.Attach(head); Fill(0xFFFF8000u); }
    void Fill(uint32_t c) { const std::vector<uint32_t> all(size_t(kW) * kH, c); writer.Publish(reinterpret_cast<const uint8_t*>(all.data()), size_t(kW) * 4); }
    bool Borrow(const std::function<void(const nui::PictureReader&, uint32_t)>& use) override { reader.Take(); use(reader, 1); return true; }
};

/// The screen of the phone of the game: a texture of its own on which it draws in each frame, whose colours go as they are.
static void Phone(Game& game, const std::string& where) {
    screen::GameScreen& s = screen::GameScreen::The();
    ID3D12Resource *glass = game.Texture(512, 1024, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB), *tall = game.Texture(576, 1024), *wide = game.Texture(1024, 512);
    s.Show(512, 1024, true, true);
    for (int i = 0; i < 3; ++i) game.Frame(tall, true);
    game.Frame(wide, true);
    Check(!s.There() && s.Tall() == std::pair<uint32_t, uint32_t>(576, 1024), where + "phone: another one with its shape is known, and is not touched: " + s.State());
    for (int i = 0; i < 4; ++i) game.Frame(glass, true);
    Check(s.There() && !s.Found() && game.At(glass) == kGame && s.TakeLooked().empty(), where + "phone: its screen is found, and without a page nothing changes in it");
    Paper paper;
    nui::GlassPainter painter;
    const nui::Cut cut{100, 40, 280, 360};
    painter.Step(paper, cut, -1, -1);
    for (int i = 0; i < 3; ++i) game.Frame(glass, true);
    Check(game.At(glass) == "255,128,0 255,128,0", where + "phone: the page is in it, with the colours as they are: " + game.At(glass));
    for (int i = 0; i < 24; ++i) game.Frame(glass, true);
    const std::string looked = s.TakeLooked();
    Check(looked.find("from 0,0 to 512,1024 of 512x1024, colour 255,0,255") != std::string::npos && s.TakeLooked().empty() && s.Part() == screen::Box{0, 0, 512, 1024}, where + "phone: what the game had drawn is read once: " + looked);
    bool steady = true;
    for (int i = 0; i < 40; ++i) { paper.Fill(i % 2 != 0 ? 0xFF102030u : 0xFFFF8000u); painter.Step(paper, cut, -1, -1); game.Frame(glass, true); steady = steady && (i == 0 || game.At(glass) == (i % 2 == 0 ? "16,32,48 16,32,48" : "255,128,0 255,128,0")); }
    Check(steady, where + "phone: a new picture in each of forty frames, and each one is seen in the next one");
    painter.Step(paper, {}, -1, -1);
    game.Frame(glass, true);
    Check(game.At(glass) == kGame && s.There(), where + "phone: the page ends, and the game has its screen back in the next frame: " + game.At(glass));
    painter.Step(paper, cut, -1, -1);
    for (int i = 0; i < 2; ++i) game.Frame(glass, true);
    Check(game.At(glass) == "16,32,48 16,32,48", where + "phone: and another one opens");
    s.Hide();
    painter.Step(paper, {}, -1, -1);
    game.Frame(glass, true);
    Check(game.At(glass) == kGame, where + "phone: it is put away");
}

/// The screens of the objects: each one has a texture of its own, and the same page can be on two objects.
static void Boards(Game& game, const std::string& where) {
    screen::GameScreen &phone = screen::GameScreen::The(), &one = screen::GameScreen::Board(0), &two = screen::GameScreen::Board(1);
    ID3D12Resource *glass = game.Texture(kWide, kHigh), *first = game.Texture(1022, 574), *again = game.Texture(1022, 574), *second = game.Texture(1018, 574), *none = game.Texture(1014, 574);
    const auto plain = [](uint32_t c, uint32_t w, uint32_t h) { return std::vector<uint32_t>(size_t(w) * h, c); };
    Check(phone.Show(kWide, kHigh) && one.Show(1022, 574, true, false, true) && two.Show(1018, 574, true, false, true), where + "boards: two objects and the phone at once");
    phone.Paint(screen::TestCard(kWide, kHigh, L"1"));
    one.Paint(plain(0xFF0000FFu, 1022, 574));
    two.Paint(plain(0xFF00FF00u, 1018, 574));
    const auto round = [&](bool draws) { for (ID3D12Resource* t : {glass, first, again, second, none}) game.Frame(t, draws); };
    for (int i = 0; i < 4; ++i) round(true);
    Check(game.At(first) == "255,0,0 255,0,0" && game.At(again) == "255,0,0 255,0,0" && game.At(second) == "0,255,0 0,255,0", where + "boards: each one has its page, and one page is on two objects: " + game.At(first) + " | " + game.At(again) + " | " + game.At(second));
    Check(game.At(glass) == kCard && game.At(none) == kGame, where + "boards: the phone has its own, and a fifth texture is left alone");
    bool steady = true;
    for (int i = 0; i < 30; ++i) {
        const uint32_t c = i % 2 != 0 ? 0xFF0000FFu : 0xFFFF0000u;
        one.Paint(plain(c, 1022, 574));
        round(true);
        round(true);
        steady = steady && game.At(first) == (i % 2 != 0 ? "255,0,0 255,0,0" : "0,0,255 0,0,255") && game.At(second) == "0,255,0 0,255,0";
    }
    Check(steady, where + "boards: thirty new pictures in one, and the other stays as it was");
    // What a new picture costs to who shows the frames.
    double most = 0, all = 0;
    for (int i = 0; i < 20; ++i) {
        one.Paint(plain(0xFF000000u | uint32_t(i * 12), 1022, 574));
        LARGE_INTEGER a, b, f;
        QueryPerformanceFrequency(&f);
        for (int k = 0; k < 6; ++k) {
            QueryPerformanceCounter(&a);
            one.Frame(game.device, game.queue, [](ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* l) { q->ExecuteCommandLists(n, l); });
            QueryPerformanceCounter(&b);
            const double ms = double(b.QuadPart - a.QuadPart) * 1000.0 / double(f.QuadPart);
            most = (std::max)(most, ms);
            all += ms;
        }
    }
    std::printf("  a new picture of 1022x574: %.2f ms, and the slowest %.2f ms\n", all / 20, most);
    one.Paint(plain(0xFF0000FFu, 1022, 574));
    round(true);
    round(true);
    // The game gave it back, or the object is far: it does not draw on it, and nothing is written there.
    const uint32_t copies = one.Copies();
    one.Paint(plain(0xFFFFFFFFu, 1022, 574));
    for (int i = 0; i < 20; ++i) round(false);
    Check(one.Copies() == copies && game.At(first) == "255,0,0 255,0,0", where + "boards: nothing is written in one on which the game does not draw");
    one.Hide();
    two.Hide();
    for (int i = 0; i < 80; ++i) round(true);
    Check(game.At(first) == kGame && game.At(second) == kGame && game.At(glass) == kCard, where + "boards: they end and the phone goes on");
    first->AddRef();
    Check(first->Release() == 1, where + "boards: nothing of the game is kept");
    phone.Hide();
    for (int i = 0; i < 80; ++i) round(true);
    const bool clean = game.At(glass) == kGame;
    one.Show(1022, 574, true, false, true);
    one.Paint(plain(0xFF0000FFu, 1022, 574));
    for (int i = 0; i < 4; ++i) round(true);
    Check(clean && game.At(first) == "255,0,0 255,0,0", where + "boards: and an object has its page without the phone: " + game.At(first));
    one.Hide();
    for (int i = 0; i < 80; ++i) round(true);
}

int main(int count, char** given) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string way = count > 1 ? given[1] : "card";
    Game game;
    if (const std::string why = game.Start(way == "software", way == "judge"); !why.empty()) { std::printf("nothing to check (%s): %s\n", way.c_str(), why.c_str()); return 0; }
    static d3d12::D3D12OverlayHost host;
    screen::GameScreen& s = screen::GameScreen::The();
    const std::string where = way + ": ";
    const auto paint = [&](const wchar_t* line) { s.Paint(screen::TestCard(kWide, kHigh, line)); };
    ID3D12Resource *phone = game.Texture(kWide, kHigh), *other = game.Texture(256, 256);
    void** closed = *reinterpret_cast<void***>(game.lists[0]);
    void* const before = closed[10];
    game.Frame(phone, true);
    Check(game.At(phone) == kGame, where + "without anything of ours, what the game drew: " + game.At(phone));
    Check(host.Install(), where + host.LastStatus());
    for (int i = 0; i < 3; ++i) game.Frame(phone, true);
    Check(game.At(phone) == kGame && closed[10] == before, where + "with the hooks of the frames and without a screen, nothing changes in the lists");
    Check(!s.Show(10, 5000) && s.Show(kWide, kHigh), where + "a screen with measures that can be");
    for (int i = 0; i < 3; ++i) game.Frame(other, true);
    paint(L"1");
    for (int i = 0; i < 4; ++i) game.Frame(other, true);
    Check(!s.Found() && game.At(other) == kGame && s.State().find("256x256") != std::string::npos, where + "another texture is left alone, and its size is told: " + s.State());
    for (int i = 0; i < 2; ++i) game.Frame(phone, true);
    Check(game.At(phone) == kCard && s.Found(), where + "the game draws in every frame and the card is seen: " + game.At(phone));
    game.Frame(phone, true, Game::kRead, Game::kDraw);
    game.Frame(phone, true, Game::kDraw, Game::kDraw);
    Check(game.At(phone, Game::kDraw) == kCard, where + "also if the game leaves it ready to draw");
    // From here the game only reads: the picture of magenta tells whether the next one arrives.
    game.Frame(phone, true, Game::kDraw, Game::kRead);
    s.Paint(std::vector<uint32_t>(size_t(kWide) * kHigh, 0xFFFF00FFu));
    for (int i = 0; i < 40; ++i) game.Frame(phone, false);
    const std::string plain = game.At(phone);
    paint(L"2");
    for (int i = 0; i < 40; ++i) game.Frame(phone, false);
    Check(plain == kGame && game.At(phone) == kCard, where + "the game only reads it, and new pictures arrive: " + plain + " and " + game.At(phone) + " | " + s.State());
    bool steady = true;
    for (int i = 0; i < 60; ++i) { paint(std::to_wstring(i).c_str()); game.Frame(phone, i % 3 != 0); steady = steady && game.At(phone) == kCard; }
    Check(steady, where + "sixty pictures in sixty frames, with and without drawing");
    game.Frame(phone, true);
    s.Hide();
    phone->AddRef();
    const ULONG left = phone->Release();
    Check(left == 1, where + "when it is off nothing of the game is kept: " + std::to_string(left));
    game.Frame(phone, true);
    Check(game.At(phone) == kGame, where + "and the game has its texture again");
    ID3D12Resource *lying = game.Texture(kHigh, kWide), *blue = game.Texture(kWide, kHigh, DXGI_FORMAT_B8G8R8A8_UNORM);
    s.Show(kWide, kHigh);
    paint(L"3");
    for (int i = 0; i < 3; ++i) game.Frame(lying, true);
    Check(!s.Found() && s.State().find("other way round") != std::string::npos, where + "one that lies down is told: " + s.State());
    for (int i = 0; i < 4; ++i) game.Frame(blue, true);
    Check(game.At(blue) == kCard, where + "one that has blue first: " + game.At(blue));
    s.Hide();
    Phone(game, where);
    Boards(game, where);
    const std::string said = game.Said();
    if (way == "judge") Check(said.empty(), where + "Direct3D has no objection" + said);
    Check(game.device->GetDeviceRemovedReason() == S_OK, where + "the card is still there");
    host.Shutdown();
    game.Frame(phone, true);
    Check(game.At(phone) == kGame, where + "and without the hooks of the frames the game goes on");
    std::printf(g_failed ? "FAILED: %d\n" : "all right\n", g_failed);
    return g_failed ? 1 : 0;
}
