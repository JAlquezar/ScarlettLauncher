// SPDX-License-Identifier: Apache-2.0
// The pages inside the frame of a game: a window and a swap chain of Direct3D 12 for real, drawn on by the same hooks that
// the plugin puts in the game. What is compared are the pixels that reached the buffer that is shown.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "D3D12Overlay.h"
#include "OwnPicture.h"

#include <cstdio>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

using namespace scarlett;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

/// A picture with a solid red box, another one that is half blue, and nothing in the rest.
struct Paper final : nui::PictureSource {
    std::vector<uint8_t> room;
    nui::PictureHead* head = nullptr;
    nui::PictureWriter writer;
    nui::PictureReader reader;
    nui::Bytes pixels;
    uint32_t generation = 0;
    bool there = true;
    nui::Cut hole;
    nui::Cut Hole() const override { return hole; }

    void Make(uint32_t w, uint32_t h) {
        room.assign(nui::PictureBytes(w, h) + 64, 0);
        head = reinterpret_cast<nui::PictureHead*>((reinterpret_cast<uintptr_t>(room.data()) + 63) & ~uintptr_t(63));
        nui::FormatPicture(head, w, h);
        writer.Attach(head);
        reader.Attach(head);
        pixels.assign(size_t(w) * h * 4, 0);
        ++generation;
        Box(10, 10, 50, 50, 0xFFFF0000);
        Box(100, 70, 140, 110, 0x80000080);
    }
    void Box(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t c) {
        for (uint32_t y = y0; y < y1; ++y) for (uint32_t x = x0; x < x1; ++x) std::memcpy(&pixels[(size_t(y) * head->width + x) * 4], &c, 4);
        writer.Publish(pixels.data(), size_t(head->width) * 4);
    }
    bool Borrow(const std::function<void(const nui::PictureReader&, uint32_t)>& use) override {
        if (!there) return false;
        reader.Take();
        use(reader, generation);
        return true;
    }
};

struct Game {
    HWND window = nullptr;
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue *queue = nullptr, *other = nullptr;
    IDXGISwapChain3* chain = nullptr;
    ID3D12CommandAllocator* allocator = nullptr;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12Fence* fence = nullptr;
    ID3D12DescriptorHeap* heap = nullptr;
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT64 number = 0;
    UINT width = 320, height = 200;
    DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;

    bool Start(bool software, DXGI_FORMAT f) {
        format = f;
        IDXGIFactory4* factory = nullptr;
        CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        IDXGIAdapter* warp = nullptr;
        if (software) factory->EnumWarpAdapter(IID_PPV_ARGS(&warp));
        if (FAILED(D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) return false;
        const D3D12_COMMAND_QUEUE_DESC q{D3D12_COMMAND_LIST_TYPE_DIRECT, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0};
        device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue));
        device->CreateCommandQueue(&q, IID_PPV_ARGS(&other));
        window = CreateWindowExW(0, L"STATIC", L"Scarlett fake game", WS_OVERLAPPEDWINDOW, 0, 0, int(width), int(height), nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Width = width; d.Height = height; d.Format = format; d.SampleDesc.Count = 1; d.BufferCount = 3;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        IDXGISwapChain1* one = nullptr;
        const HRESULT hr = factory->CreateSwapChainForHwnd(queue, window, &d, nullptr, nullptr, &one);
        if (FAILED(hr)) return false;
        one->QueryInterface(IID_PPV_ARGS(&chain));
        one->Release();
        factory->Release();
        if (warp) warp->Release();
        device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
        device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr, IID_PPV_ARGS(&list));
        list->Close();
        device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
        const D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&heap));
        return true;
    }
    void Wait() { queue->Signal(fence, ++number); fence->SetEventOnCompletion(number, event); WaitForSingleObject(event, 5000); }
    static void Change(ID3D12GraphicsCommandList* l, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
        D3D12_RESOURCE_BARRIER x{};
        x.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b};
        l->ResourceBarrier(1, &x);
    }
    void Run() { list->Close(); ID3D12CommandList* all[] = {list}; queue->ExecuteCommandLists(1, all); Wait(); allocator->Reset(); list->Reset(allocator, nullptr); }

    /// A frame of the game: all green. Gives back what was shown.
    std::vector<uint8_t> Frame() {
        const UINT index = chain->GetCurrentBackBufferIndex();
        ID3D12Resource* back = nullptr;
        chain->GetBuffer(index, IID_PPV_ARGS(&back));
        allocator->Reset();
        list->Reset(allocator, nullptr);
        const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(back, nullptr, rtv);
        Change(list, back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        const float green[4] = {0, 1, 0, 1};
        list->ClearRenderTargetView(rtv, green, 0, nullptr);
        Change(list, back, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        Run();
        other->ExecuteCommandLists(0, nullptr);  // the last queue that did something is not the one that shows
        const HRESULT hr = chain->Present(0, 0);
        if (FAILED(hr)) std::printf("     Present 0x%08lX\n", static_cast<unsigned long>(hr));
        const UINT size = format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4, pitch = (width * size + 255) & ~255u;
        ID3D12Resource* copy = nullptr;
        const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
        const D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, UINT64(pitch) * height, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&copy));
        Change(list, back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION to{copy, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}}, from{back, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        to.PlacedFootprint.Footprint = {format, width, height, 1, pitch};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        Change(list, back, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
        Run();
        list->Close();
        std::vector<uint8_t> out(size_t(width) * height * size);
        uint8_t* mapped = nullptr;
        copy->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
        for (UINT y = 0; y < height; ++y) std::memcpy(&out[size_t(y) * width * size], mapped + size_t(y) * pitch, size_t(width) * size);
        copy->Unmap(0, nullptr);
        copy->Release();
        back->Release();
        return out;
    }
    HRESULT Resize(UINT w, UINT h) { width = w; height = h; return chain->ResizeBuffers(3, w, h, DXGI_FORMAT_UNKNOWN, 0); }
    void Stop() {
        Wait();
        for (IUnknown* u : {static_cast<IUnknown*>(heap), static_cast<IUnknown*>(fence), static_cast<IUnknown*>(list), static_cast<IUnknown*>(allocator), static_cast<IUnknown*>(chain), static_cast<IUnknown*>(queue), static_cast<IUnknown*>(other)}) u->Release();
        DestroyWindow(window);
    }
};

static std::string At(const std::vector<uint8_t>& f, UINT width, UINT x, UINT y) {
    char t[32];
    const uint8_t* p = &f[(size_t(y) * width + x) * 4];
    std::snprintf(t, sizeof(t), "%d,%d,%d", p[0], p[1], p[2]);
    return t;
}

/// What a JPEG shows, as blue, green and red.
static std::vector<uint8_t> Opened(const std::string& file, UINT& w, UINT& h) {
    std::vector<uint8_t> out;
    const HRESULT began = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(file.data())), DWORD(file.size()))) && SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h))) {
        out.resize(size_t(w) * h * 3);
        if (FAILED(frame->CopyPixels(nullptr, w * 3, UINT(out.size()), out.data()))) out.clear();
    }
    for (IUnknown* const one : {static_cast<IUnknown*>(frame), static_cast<IUnknown*>(decoder), static_cast<IUnknown*>(stream), static_cast<IUnknown*>(factory)}) if (one) one->Release();
    if (SUCCEEDED(began)) CoUninitialize();
    return out;
}
static bool Near(const std::vector<uint8_t>& p, UINT w, UINT x, UINT y, int r, int g, int b, int room = 6) {
    const uint8_t* const at = &p[(size_t(y) * w + x) * 3];
    return std::abs(at[2] - r) <= room && std::abs(at[1] - g) <= room && std::abs(at[0] - b) <= room;
}

/// The colours of a photo, without a card.
static void Colours() {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> f(64 * 4 * 2, 0);
    const auto one = [&](DXGI_FORMAT format, nui::FrameSpace space, std::initializer_list<uint8_t> point) {
        std::vector<uint8_t> n;
        for (int i = 0; i < 8; ++i) n.insert(n.end(), point);
        return photo::Develop({n.data(), 4, 2, uint32_t(point.size()) * 4, format, space}, 1920, w, h);
    };
    Check(Near(one(DXGI_FORMAT_R8G8B8A8_UNORM, nui::FrameSpace::Sdr, {200, 100, 50, 255}), 4, 3, 1, 200, 100, 50, 0) && w == 4 && h == 2, "photo: red first");
    Check(Near(one(DXGI_FORMAT_B8G8R8A8_UNORM, nui::FrameSpace::Sdr, {50, 100, 200, 255}), 4, 3, 1, 200, 100, 50, 0), "photo: blue first");
    Check(Near(one(DXGI_FORMAT_R10G10B10A2_UNORM, nui::FrameSpace::Sdr, {0xFF, 0x03, 0x00, 0xC0}), 4, 0, 0, 255, 0, 0, 0), "photo: ten bits for each colour");
    // 2.5 is the white of the pages on a screen with more range (200 nits); 0x4100 is 2.5 and 0x3100 about 0.16
    Check(Near(one(DXGI_FORMAT_R16G16B16A16_FLOAT, nui::FrameSpace::Linear, {0x00, 0x31, 0x00, 0x31, 0x00, 0x31, 0x00, 0x3C}), 4, 0, 0, 71, 71, 71, 2), "photo: a dark grey of a screen with more range");
    const auto bright = one(DXGI_FORMAT_R16G16B16A16_FLOAT, nui::FrameSpace::Linear, {0x00, 0x49, 0x00, 0x49, 0x00, 0x49, 0x00, 0x3C});
    Check(Near(bright, 4, 0, 0, 255, 255, 255, 1), "photo: what shines more than white is white");
    const auto broken = one(DXGI_FORMAT_R16G16B16A16_FLOAT, nui::FrameSpace::Linear, {0xFF, 0x7F, 0x00, 0xFC, 0x00, 0xC9, 0x00, 0x3C});
    Check(Near(broken, 4, 0, 0, 0, 0, 0, 0), "photo: what is not a number is black");
    // 200 nits is 0.5791 of that curve: 592 of 1023, in the three of them
    uint32_t pq = 3;
    for (int i = 0; i < 3; ++i) pq = pq << 10 | 592;
    Check(Near(one(DXGI_FORMAT_R10G10B10A2_UNORM, nui::FrameSpace::Pq, {uint8_t(pq & 255), uint8_t(pq >> 8 & 255), uint8_t(pq >> 16 & 255), uint8_t(pq >> 24 & 255)}), 4, 0, 0, 246, 246, 246, 10), "photo: white of a screen of HDR10");
    std::vector<uint8_t> wide(1000 * 10 * 4, 255);
    for (int y = 0; y < 10; ++y) for (int x = 0; x < 500; ++x) std::memset(&wide[(size_t(y) * 1000 + x) * 4], 0, 3);
    const auto less = photo::Develop({wide.data(), 1000, 10, 4000, DXGI_FORMAT_R8G8B8A8_UNORM, nui::FrameSpace::Sdr}, 300, w, h);
    Check(w == 300 && h == 3 && less.size() == 2700 && Near(less, w, 148, 1, 0, 0, 0, 0) && Near(less, w, 151, 2, 255, 255, 255, 0), "photo: smaller, with its shape: " + std::to_string(w) + "x" + std::to_string(h));
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const HMODULE d3d12 = LoadLibraryW(L"d3d12.dll"), dxgi = LoadLibraryW(L"dxgi.dll");
    (void)d3d12; (void)dxgi;
    Colours();
    for (const bool software : {true, false}) {
        const std::string where = software ? "in software: " : "in the card: ";
        Game game;
        if (!game.Start(software, DXGI_FORMAT_R8G8B8A8_UNORM)) { Check(!software, where + (software ? "there is no way to draw" : "no card here, nothing to check")); continue; }
        static d3d12::D3D12OverlayHost host;  // one for each process, as in the plugin
        Paper paper;
        paper.Make(game.width, game.height);
        auto f = game.Frame();
        Check(At(f, 320, 20, 20) == "0,255,0", where + "without hooks, only the game");
        const bool installed = host.Install();
        Check(installed && host.LastStatus().find("by thread") == std::string::npos, where + "hooks on a game that was already drawing: " + host.LastStatus());
        f = game.Frame();
        Check(At(f, 320, 20, 20) == "0,255,0", where + "hooks without pages change nothing");
        host.SetPages(&paper);
        f = game.Frame();
        f = game.Frame();
        Check(At(f, 320, 20, 20) == "255,0,0" && At(f, 320, 200, 150) == "0,255,0", where + "the box of the page over the game: " + At(f, 320, 20, 20) + " and " + At(f, 320, 200, 150));
        Check(At(f, 320, 120, 90) == "0,127,128", where + "what is half there lets the game through: " + At(f, 320, 120, 90));
        Check(host.PagesInFrame() && host.FramesWithPages() >= 1, where + "and it is known that they are in the frame");
        {   // a photo for a resource: the game, without the page that is on it
            photo::FramePhoto& camera = photo::FramePhoto::The();
            photo::Photo p;
            const auto wait = [&] { for (int i = 0; i < 400 && !camera.Take(p); ++i) { f = game.Frame(); Sleep(5); } return p; };
            const uint64_t number = camera.Ask(160, 0.9f);
            Check(number != 0 && camera.Ask(160, 0.9f) == 0, where + "a photo, and not two at once");
            wait();
            UINT w = 0, h = 0;
            const auto seen = Opened(p.jpeg, w, h);
            Check(p.number == number && p.why.empty() && w == 160 && h == 100 && p.width == 160 && !seen.empty() && Near(seen, w, 15, 15, 0, 255, 0) && Near(seen, w, 60, 45, 0, 255, 0), where + "the photo has the game and not the page: " + std::to_string(w) + "x" + std::to_string(h) + " " + p.why);
            Check(At(f, 320, 20, 20) == "255,0,0" && !camera.Take(p) && !camera.On(), where + "and the frame goes on as it was");
            p = {};
            camera.Ask(5000, 7.0f);
            f = game.Frame();
            const HRESULT resized = game.Resize(320, 200);  // with the card on it
            wait();
            Check(SUCCEEDED(resized) && p.why.empty() && p.width == 320 && p.height == 200, where + "one while the game changes its buffers, and never bigger than the game");
            camera.Ask(160, 0.5f);
            camera.GiveUp("nobody shows frames");
            Check(camera.Take(p) && p.why == "nobody shows frames" && p.jpeg.empty() && !camera.On(), where + "one that nobody takes");
        }
        paper.Box(10, 10, 50, 50, 0xFFFFFFFF);
        f = game.Frame();
        Check(At(f, 320, 20, 20) == "255,255,255" && At(f, 320, 120, 90) == "0,127,128", where + "a change is seen in the next frame");
        bool steady = true;
        for (int i = 0; i < 60; ++i) { paper.Box(10, 10, 50, 50, 0xFF000000u | uint32_t(i * 4) << 16); f = game.Frame(); steady = steady && At(f, 320, 20, 20) == std::to_string(i * 4) + ",0,0"; }
        Check(steady, where + "sixty changes, sixty frames");
        paper.hole = {20, 0, 120, 100};  // that part of the page is in the phone of the game
        f = game.Frame();
        Check(At(f, 320, 19, 20) == "236,0,0" && At(f, 320, 20, 20) == "0,255,0" && At(f, 320, 110, 90) == "0,255,0" && At(f, 320, 120, 90) == "0,127,128" && At(f, 320, 110, 100) == "0,127,128", where + "a hole in the page: the game is seen there, and only there");
        paper.Box(10, 10, 50, 50, 0xFF0A0000);
        f = game.Frame();
        Check(At(f, 320, 19, 20) == "10,0,0" && At(f, 320, 20, 20) == "0,255,0", where + "and also after a change");
        paper.hole = {};
        f = game.Frame();
        Check(At(f, 320, 20, 20) == "10,0,0" && At(f, 320, 110, 90) == "0,127,128", where + "without it, the whole page is back, although it did not change");
        {   // what the plugin draws by itself: under the page, and only while it is said again
            ui::OwnPicture own;
            std::vector<uint32_t> mine(320 * 200, 0);
            for (int y = 0; y < 60; ++y) for (int x = 0; x < 320; ++x) mine[size_t(y) * 320 + size_t(x)] = 0xFF0000FF;
            host.SetOwn(&own);
            own.Show(mine.data(), 320, 200);
            f = game.Frame();
            Check(At(f, 320, 20, 20) == "10,0,0" && At(f, 320, 200, 30) == "0,0,255" && At(f, 320, 200, 150) == "0,255,0", where + "what the plugin draws is in the frame, under the page: " + At(f, 320, 20, 20) + " and " + At(f, 320, 200, 30));
            mine.assign(160 * 100, 0x80008000);
            own.Show(mine.data(), 160, 100);
            f = game.Frame();
            Check(At(f, 320, 200, 150) == "0,255,0" || At(f, 320, 200, 150) == "0,254,0", where + "another size, that fills it all: " + At(f, 320, 200, 150));
            mine.assign(160 * 100, 0xFFFF00FF);
            own.Show(mine.data(), 160, 100);
            Sleep(DWORD(ui::OwnPicture::kLastsMs) + 100);
            f = game.Frame();
            Check(At(f, 320, 200, 150) == "0,255,0", where + "and if it is not said again, it does not stay");
            own.Show(mine.data(), 160, 100);
            f = game.Frame();
            const bool back = At(f, 320, 200, 150) == "255,0,255";
            own.Clear();
            f = game.Frame();
            Check(back && At(f, 320, 200, 150) == "0,255,0", where + "it is cleared in the same frame");
            own.Show(mine.data(), 160, 100);
            host.SetPages(nullptr);
            Sleep(450);
            f = game.Frame();
            Check(At(f, 320, 200, 150) == "0,255,0", where + "a frame that does not take the pages does not take it either: it goes in its window");
            host.SetPages(&paper);
            host.SetOwn(nullptr);
            f = game.Frame();
        }
        const HRESULT resized = game.Resize(400, 300);
        Check(SUCCEEDED(resized), where + "the game can change its size");
        f = game.Frame();
        Check(At(f, 400, 200, 250) == "0,255,0" && At(f, 400, 30, 40) != "0,255,0", where + "with the old picture, stretched, for a moment");
        paper.Make(400, 300);
        f = game.Frame();
        Check(At(f, 400, 20, 20) == "255,0,0" && At(f, 400, 60, 60) == "0,255,0", where + "and with the new one");
        paper.there = false;
        f = game.Frame();
        paper.there = true;
        host.SetPages(nullptr);
        f = game.Frame();
        Check(At(f, 400, 20, 20) == "0,255,0", where + "without pages, the game alone");
        host.Shutdown();
        f = game.Frame();
        Check(At(f, 400, 20, 20) == "0,255,0", where + "and without hooks");
        game.Stop();
    }
    std::printf(g_failed ? "FAILED: %d\n" : "all right\n", g_failed);
    return g_failed ? 1 : 0;
}
