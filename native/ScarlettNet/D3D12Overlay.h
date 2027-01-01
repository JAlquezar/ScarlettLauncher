// SPDX-License-Identifier: Apache-2.0
// Clean-room native D3D12 swapchain overlay & bitmap HUD/UI rasterizer for ScarlettNet v2.26.0.
// Zero fixed DX12 RVAs (dynamic COM vtable discovery via temporary swapchain + runtime LoadLibraryW).
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>

#include "FramePhoto.h"
#include "GameScreen.h"
#include "NuiDraw.h"
#include "ViewportProjection.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::d3d12 {

struct ColorRgba {
    uint8_t r = 255, g = 255, b = 255, a = 255;
};

struct DrawWorldTag {
    std::string label;
    float wx = 0.0f;
    float wy = 0.0f;
    float wz = 0.0f;
    float healthFrac = 1.0f;
    float armourFrac = 0.0f;
    bool dead = false;
    bool speaking = false;
};

struct DrawOverlayLine {
    std::string text;
    ColorRgba color{240, 240, 246, 255};
};

// Lightweight CPU RGBA canvas (upscaled cleanly on GPU via bilinear quad shader).
class OverlayCanvas {
public:
    void Resize(int w, int h) {
        w = (std::max)(64, (std::min)(1920, w));
        h = (std::max)(64, (std::min)(1080, h));
        if (w != width_ || h != height_) {
            width_ = w;
            height_ = h;
            pixels_.assign(size_t(w) * size_t(h) * 4ULL, 0);
        } else {
            std::memset(pixels_.data(), 0, pixels_.size());
        }
        dirty_ = false;
    }

    int Width() const noexcept { return width_; }
    int Height() const noexcept { return height_; }
    bool IsDirty() const noexcept { return dirty_; }
    const uint8_t* Data() const noexcept { return pixels_.data(); }
    uint8_t* MutableData() noexcept { return pixels_.data(); }
    size_t ByteSize() const noexcept { return pixels_.size(); }

    void BlendPixel(int x, int y, ColorRgba c) noexcept {
        if (x < 0 || y < 0 || x >= width_ || y >= height_ || c.a == 0) return;
        dirty_ = true;
        uint8_t* dst = &pixels_[(size_t(y) * size_t(width_) + size_t(x)) * 4ULL];
        if (c.a == 255) {
            dst[0] = c.r; dst[1] = c.g; dst[2] = c.b; dst[3] = 255;
            return;
        }
        const uint32_t sa = c.a;
        const uint32_t inv = 255u - sa;
        dst[0] = static_cast<uint8_t>((uint32_t(c.r) * sa + uint32_t(dst[0]) * inv) / 255u);
        dst[1] = static_cast<uint8_t>((uint32_t(c.g) * sa + uint32_t(dst[1]) * inv) / 255u);
        dst[2] = static_cast<uint8_t>((uint32_t(c.b) * sa + uint32_t(dst[2]) * inv) / 255u);
        dst[3] = static_cast<uint8_t>((std::min)(255u, sa + (uint32_t(dst[3]) * inv) / 255u));
    }

    void FillRect(int x, int y, int w, int h, ColorRgba c) noexcept {
        int x0 = (std::max)(0, x);
        int y0 = (std::max)(0, y);
        int x1 = (std::min)(width_, x + w);
        int y1 = (std::min)(height_, y + h);
        for (int py = y0; py < y1; ++py) {
            for (int px = x0; px < x1; ++px) {
                BlendPixel(px, py, c);
            }
        }
    }

    void DrawRectBorder(int x, int y, int w, int h, ColorRgba c) noexcept {
        if (w <= 0 || h <= 0) return;
        FillRect(x, y, w, 1, c);
        FillRect(x, y + h - 1, w, 1, c);
        FillRect(x, y, 1, h, c);
        FillRect(x + w - 1, y, 1, h, c);
    }

    void DrawProgressBar(int x, int y, int w, int h, float frac, ColorRgba bg, ColorRgba fg, ColorRgba border) noexcept {
        FillRect(x, y, w, h, bg);
        frac = (std::max)(0.0f, (std::min)(1.0f, frac));
        int fillW = static_cast<int>(float(w - 2) * frac);
        if (fillW > 0 && h > 2) {
            FillRect(x + 1, y + 1, fillW, h - 2, fg);
        }
        DrawRectBorder(x, y, w, h, border);
    }

    void DrawText(int x, int y, const std::string& text, ColorRgba c, int scale = 2) noexcept {
        if (scale < 1) scale = 1;
        int cx = x;
        for (unsigned char ch : text) {
            if (ch == '\n') {
                cx = x;
                y += 8 * scale;
                continue;
            }
            const uint8_t* rows = Glyph5x7(ch);
            for (int row = 0; row < 7; ++row) {
                uint8_t bits = rows[row];
                for (int col = 0; col < 5; ++col) {
                    if ((bits & (1u << (4 - col))) != 0) {
                        if (scale == 1) BlendPixel(cx + col, y + row, c);
                        else FillRect(cx + col * scale, y + row * scale, scale, scale, c);
                    }
                }
            }
            cx += 6 * scale;
        }
    }

private:
    static const uint8_t* Glyph5x7(unsigned char c) noexcept {
        static constexpr uint8_t kBlank[7] = {0, 0, 0, 0, 0, 0, 0};
        static constexpr uint8_t kQuest[7] = {0x0E, 0x11, 0x02, 0x04, 0x04, 0x00, 0x04};
        static constexpr uint8_t kDigits[10][7] = {
            {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
            {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F}, {0x1F, 0x02, 0x04, 0x06, 0x01, 0x11, 0x0E},
            {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
            {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
            {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}
        };
        static constexpr uint8_t kUpper[26][7] = {
            {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},
            {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C},
            {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},
            {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},
            {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C},
            {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},
            {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11},
            {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},
            {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},
            {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},
            {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04},
            {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}, {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},
            {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}
        };
        static constexpr uint8_t kColon[7] = {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
        static constexpr uint8_t kDot[7]   = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
        static constexpr uint8_t kDash[7]  = {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
        static constexpr uint8_t kSlash[7] = {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
        static constexpr uint8_t kLBrk[7]  = {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
        static constexpr uint8_t kRBrk[7]  = {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
        static constexpr uint8_t kPct[7]   = {0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13};
        static constexpr uint8_t kPlus[7]  = {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
        static constexpr uint8_t kEq[7]    = {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00};

        if (c == ' ') return kBlank;
        if (c >= '0' && c <= '9') return kDigits[c - '0'];
        if (c >= 'A' && c <= 'Z') return kUpper[c - 'A'];
        if (c >= 'a' && c <= 'z') return kUpper[c - 'a'];
        switch (c) {
            case ':': return kColon;
            case '.': case ',': return kDot;
            case '-': case '_': return kDash;
            case '/': return kSlash;
            case '[': case '(': return kLBrk;
            case ']': case ')': return kRBrk;
            case '%': return kPct;
            case '+': return kPlus;
            case '=': return kEq;
            default: return kQuest;
        }
    }

    int width_ = 0;
    int height_ = 0;
    bool dirty_ = false;
    std::vector<uint8_t> pixels_;
};

class D3D12OverlayHost {
public:
    using RenderCallback = bool (*)(void* userData, OverlayCanvas& canvas, int backbufferW, int backbufferH);

    D3D12OverlayHost() { s_instance_ = this; }
    ~D3D12OverlayHost() {
        Shutdown();
        if (s_instance_ == this) s_instance_ = nullptr;
    }

    D3D12OverlayHost(const D3D12OverlayHost&) = delete;
    D3D12OverlayHost& operator=(const D3D12OverlayHost&) = delete;

    void SetViewportSource(uintptr_t gameBase, const aob::ResolvedCoreRvas& rvas) {
        std::lock_guard<std::mutex> lock(stateMu_);
        gameBase_ = gameBase;
        rvas_ = rvas;
    }

    void SetWorldTags(std::vector<DrawWorldTag> tags) {
        std::lock_guard<std::mutex> lock(stateMu_);
        worldTags_ = std::move(tags);
    }

    void SetStatusBanner(const std::string& leftBadge, const std::string& voicePill) {
        std::lock_guard<std::mutex> lock(stateMu_);
        leftBadge_ = leftBadge;
        voicePill_ = voicePill;
    }

    /// The pages of the resources go into the frame through here. Without them, the hooks do nothing else than let pass.
    void SetPagesLast(bool last) { pagesLast_.store(last); }
    void SetPages(nui::PictureSource* pages) { std::lock_guard<std::mutex> lock(gpuMu_); pages_ = pages; }
    /// What the plugin draws by itself. It goes in once the frame has proved to be able to take the pages, and under them.
    void SetOwn(nui::PictureSource* own) { std::lock_guard<std::mutex> lock(gpuMu_); own_ = own; }
    /// The names and the signs drawn inside the frame too, instead of in their window. Only for tests until it is seen in a game.
    void SetCanvas(bool on) { canvasOn_.store(on); }
    /// Whether the pages were in one of the last frames.
    bool PagesInFrame(ULONGLONG withinMs = 400) const { const ULONGLONG last = lastPagesMs_.load(); return last != 0 && GetTickCount64() - last < withinMs; }
    uint64_t FramesWithPages() const { return framesWithPages_.load(); }
    uint64_t FramesSeen() const { return framesSeen_.load(); }

    void SetCustomRenderer(RenderCallback cb, void* userData) {
        std::lock_guard<std::mutex> lock(stateMu_);
        customCb_ = cb;
        customUser_ = userData;
    }

    bool Install() {
        std::lock_guard<std::mutex> lock(hookMu_);
        if (installed_) return true;

        modDxgi_ = LoadLibraryW(L"dxgi.dll");
        modD3d12_ = LoadLibraryW(L"d3d12.dll");
        modCompiler_ = LoadLibraryW(L"d3dcompiler_47.dll");
        if (!modDxgi_ || !modD3d12_ || !modCompiler_) {
            lastStatus_ = "D3D12 overlay deferred (dxgi/d3d12/d3dcompiler unavailable)";
            return false;
        }

        using FnCreateFactory1 = HRESULT(WINAPI*)(REFIID, void**);
        using FnCreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
        using FnCompile = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);

        auto pCreateFactory = reinterpret_cast<FnCreateFactory1>(GetProcAddress(modDxgi_, "CreateDXGIFactory1"));
        auto pCreateDevice = reinterpret_cast<FnCreateDevice>(GetProcAddress(modD3d12_, "D3D12CreateDevice"));
        fnD3DCompile_ = reinterpret_cast<FnCompile>(GetProcAddress(modCompiler_, "D3DCompile"));
        if (!pCreateFactory || !pCreateDevice || !fnD3DCompile_) {
            lastStatus_ = "D3D12 overlay missing required runtime exports";
            return false;
        }

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"ScarlettD3D12DummyWnd";
        RegisterClassExW(&wc);
        HWND dummyWnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 128, 128, nullptr, nullptr, wc.hInstance, nullptr);
        if (!dummyWnd) return false;

        IDXGIFactory4* factory = nullptr;
        ID3D12Device* dev = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        IDXGISwapChain1* sc1 = nullptr;
        bool ok = false;

        if (SUCCEEDED(pCreateFactory(__uuidof(IDXGIFactory4), reinterpret_cast<void**>(&factory))) &&
            SUCCEEDED(pCreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void**>(&dev)))) {
            D3D12_COMMAND_QUEUE_DESC qd{};
            qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
            if (SUCCEEDED(dev->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), reinterpret_cast<void**>(&queue)))) {
                DXGI_SWAP_CHAIN_DESC1 sd{};
                sd.BufferCount = 2;
                sd.Width = 128;
                sd.Height = 128;
                sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                sd.SampleDesc.Count = 1;
                if (SUCCEEDED(factory->CreateSwapChainForHwnd(queue, dummyWnd, &sd, nullptr, nullptr, &sc1))) {
                    void** scVtbl = *reinterpret_cast<void***>(sc1);
                    void** cqVtbl = *reinterpret_cast<void***>(queue);
                    IDXGISwapChain3* sc3Temp = nullptr;
                    void** sc3Vtbl = nullptr;
                    if (SUCCEEDED(sc1->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void**>(&sc3Temp))) && sc3Temp) {
                        sc3Vtbl = *reinterpret_cast<void***>(sc3Temp);
                    }

                    // The game may be showing a frame right now, in another thread: everything is known before the first change.
                    origPresent_ = reinterpret_cast<decltype(origPresent_)>(scVtbl[8]);
                    origSetFullscreen_ = reinterpret_cast<decltype(origSetFullscreen_)>(scVtbl[10]);
                    origResize_ = reinterpret_cast<decltype(origResize_)>(scVtbl[13]);
                    origPresent1_ = reinterpret_cast<decltype(origPresent1_)>(scVtbl[22]);
                    origExecCmdLists_ = reinterpret_cast<decltype(origExecCmdLists_)>(cqVtbl[10]);
                    if (sc3Vtbl) {
                        origColor_ = reinterpret_cast<decltype(origColor_)>(sc3Vtbl[38]);
                        origResize1_ = reinterpret_cast<decltype(origResize1_)>(sc3Vtbl[39]);
                    }
                    queueAt_ = FindQueueIn(sc3Temp ? static_cast<void*>(sc3Temp) : static_cast<void*>(sc1), queue);
                    patchedScVtbl_ = scVtbl;
                    patchedSc3Vtbl_ = sc3Vtbl;
                    patchedCqVtbl_ = cqVtbl;
                    const bool patchedAll =
                        PatchVtableSlot(cqVtbl, 10, reinterpret_cast<void*>(&HookExecuteCommandLists), nullptr) &&
                        PatchVtableSlot(scVtbl, 10, reinterpret_cast<void*>(&HookSetFullscreenState), nullptr) &&
                        PatchVtableSlot(scVtbl, 13, reinterpret_cast<void*>(&HookResizeBuffers), nullptr) &&
                        (!sc3Vtbl || (PatchVtableSlot(sc3Vtbl, 38, reinterpret_cast<void*>(&HookSetColorSpace), nullptr) &&
                                      PatchVtableSlot(sc3Vtbl, 39, reinterpret_cast<void*>(&HookResizeBuffers1), nullptr))) &&
                        PatchVtableSlot(scVtbl, 22, reinterpret_cast<void*>(&HookPresent1), nullptr) &&
                        PatchVtableSlot(scVtbl, 8, reinterpret_cast<void*>(&HookPresent), nullptr);

                    if (patchedAll) {
                        installed_ = true;
                        ok = true;
                        armed_.store(true, std::memory_order_release);
                        lastStatus_ = "D3D12 dynamic COM vtable hooks installed (Present/Present1/SetFullscreen/Resize/Resize1/Exec)" + std::string(queueAt_ ? "" : ", queue by thread");
                    }
                    else RestoreVtables();
                    if (sc3Temp) sc3Temp->Release();
                }
            }
        }

        if (sc1) sc1->Release();
        if (queue) queue->Release();
        if (dev) dev->Release();
        if (factory) factory->Release();
        DestroyWindow(dummyWnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return ok;
    }

    void Shutdown() {
        std::lock_guard<std::mutex> lock(hookMu_);
        if (installed_) {
            armed_.store(false, std::memory_order_release);
            RestoreVtables();
            installed_ = false;
        }
        ReleaseGpuResources();
        activelyCompositing_.store(false);
    }

    bool IsInstalled() const noexcept { return installed_; }
    int CanvasWidth() const noexcept { return canvasW_.load(std::memory_order_acquire); }
    int CanvasHeight() const noexcept { return canvasH_.load(std::memory_order_acquire); }
    bool IsActivelyCompositing() const noexcept {
        if (!activelyCompositing_.load()) return false;
        ULONGLONG now = GetTickCount64();
        ULONGLONG last = lastCompositeMs_.load();
        return now >= last && (now - last) < 1200ULL;
    }
    std::string LastStatus() const {
        std::lock_guard<std::mutex> lock(stateMu_);
        return lastStatus_;
    }

private:
    using FnPresent = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
    using FnPresent1 = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
    using FnSetFullscreen = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, BOOL, IDXGIOutput*);
    using FnResize = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
    using FnResize1 = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*);
    using FnColor = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE);
    using FnExecCmdLists = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
    using FnD3DCompile = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);

    template <typename T>
    struct ComPtrGuard {
        T* ptr = nullptr;
        ~ComPtrGuard() { if (ptr) ptr->Release(); }
        ComPtrGuard(const ComPtrGuard&) = delete;
        ComPtrGuard& operator=(const ComPtrGuard&) = delete;
        explicit ComPtrGuard(T* p = nullptr) noexcept : ptr(p) {}
    };

    static inline D3D12OverlayHost* s_instance_ = nullptr;

    mutable std::mutex hookMu_;
    mutable std::mutex stateMu_;
    std::mutex gpuMu_;

    HMODULE modDxgi_ = nullptr;
    HMODULE modD3d12_ = nullptr;
    HMODULE modCompiler_ = nullptr;
    FnD3DCompile fnD3DCompile_ = nullptr;

    void** patchedScVtbl_ = nullptr;
    void** patchedSc3Vtbl_ = nullptr;
    void** patchedCqVtbl_ = nullptr;
    FnPresent origPresent_ = nullptr;
    FnPresent1 origPresent1_ = nullptr;
    FnSetFullscreen origSetFullscreen_ = nullptr;
    FnResize origResize_ = nullptr;
    FnResize1 origResize1_ = nullptr;
    FnColor origColor_ = nullptr;
    FnExecCmdLists origExecCmdLists_ = nullptr;
    bool installed_ = false;
    std::atomic<bool> activelyCompositing_{false};
    std::atomic<ULONGLONG> lastCompositeMs_{0};
    nui::PictureSource *pages_ = nullptr, *own_ = nullptr;
    std::atomic<bool> pagesLast_{false};
    nui::FrameDraw draw_, drawOwn_;
    std::atomic<bool> canvasOn_{false};
    std::atomic<ULONGLONG> lastPagesMs_{0};
    std::atomic<uint64_t> framesWithPages_{0}, framesSeen_{0};
    std::atomic<DXGI_COLOR_SPACE_TYPE> color_{DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709};
    size_t queueAt_ = 0;
    std::atomic<bool> armed_{false};
    std::string lastStatus_ = "uninitialized";

    // Captured live D3D12 device/queue & reusable overlay GPU state (zero retained SwapChain/BackBuffer refs)
    ID3D12Device* dev_ = nullptr;
    ID3D12CommandQueue* queue_ = nullptr;
    ID3D12DescriptorHeap* rtvHeap_ = nullptr;
    ID3D12DescriptorHeap* srvHeap_ = nullptr;
    ID3D12RootSignature* rootSig_ = nullptr;
    ID3D12PipelineState* pso_ = nullptr;
    DXGI_FORMAT psoFmt_ = DXGI_FORMAT_UNKNOWN;
    ID3D12CommandAllocator* cmdAlloc_ = nullptr;
    ID3D12GraphicsCommandList* cmdList_ = nullptr;
    ID3D12Fence* fence_ = nullptr;
    HANDLE fenceEvent_ = nullptr;
    uint64_t fenceVal_ = 0;
    ID3D12Resource* tex_ = nullptr;
    ID3D12Resource* uploadBuf_ = nullptr;
    int texW_ = 0;
    int texH_ = 0;
    std::atomic<int> canvasW_{0};
    std::atomic<int> canvasH_{0};
    int backW_ = 0;
    int backH_ = 0;
    DXGI_FORMAT backFmt_ = DXGI_FORMAT_R8G8B8A8_UNORM;

    OverlayCanvas canvas_;
    uintptr_t gameBase_ = 0;
    aob::ResolvedCoreRvas rvas_{};
    std::vector<DrawWorldTag> worldTags_;
    std::string leftBadge_;
    std::string voicePill_;
    RenderCallback customCb_ = nullptr;
    void* customUser_ = nullptr;

    void RestoreVtables() noexcept {
        PatchVtableSlot(patchedScVtbl_, 8, reinterpret_cast<void*>(origPresent_), nullptr);
        PatchVtableSlot(patchedScVtbl_, 10, reinterpret_cast<void*>(origSetFullscreen_), nullptr);
        PatchVtableSlot(patchedScVtbl_, 13, reinterpret_cast<void*>(origResize_), nullptr);
        PatchVtableSlot(patchedScVtbl_, 22, reinterpret_cast<void*>(origPresent1_), nullptr);
        PatchVtableSlot(patchedSc3Vtbl_, 38, reinterpret_cast<void*>(origColor_), nullptr);
        PatchVtableSlot(patchedSc3Vtbl_, 39, reinterpret_cast<void*>(origResize1_), nullptr);
        PatchVtableSlot(patchedCqVtbl_, 10, reinterpret_cast<void*>(origExecCmdLists_), nullptr);
        patchedScVtbl_ = patchedSc3Vtbl_ = patchedCqVtbl_ = nullptr;
    }

    static bool PatchVtableSlot(void** vtbl, size_t slot, void* newFn, void** outOld) noexcept {
        if (!vtbl || !newFn) return false;
        DWORD oldProt = 0;
        if (!VirtualProtect(&vtbl[slot], sizeof(void*), PAGE_READWRITE, &oldProt)) return false;
        if (outOld) *outOld = vtbl[slot];
        vtbl[slot] = newFn;
        DWORD ignored = 0;
        VirtualProtect(&vtbl[slot], sizeof(void*), oldProt, &ignored);
        return true;
    }

    static void STDMETHODCALLTYPE HookExecuteCommandLists(ID3D12CommandQueue* q, UINT num, ID3D12CommandList* const* lists) {
        if (s_instance_ && q && q != LastQueueHere() && q->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            LastQueueHere() = q;
            if (!s_instance_->queue_) s_instance_->TryCaptureQueue(q);
        }
        screen::GameScreen::The().Learn(num, lists);
        if (s_instance_ && s_instance_->origExecCmdLists_) {
            s_instance_->origExecCmdLists_(q, num, lists);
        }
    }

    static bool& InPresentFlag() noexcept {
        thread_local bool s_flag = false;
        return s_flag;
    }

    static HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* sc, UINT syncInterval, UINT flags) {
        bool& inPresent = InPresentFlag();
        if (!inPresent && s_instance_ && s_instance_->armed_.load(std::memory_order_acquire) && sc && (flags & DXGI_PRESENT_TEST) == 0) {
            inPresent = true;
            s_instance_->OnPresent(sc);
            inPresent = false;
        }
        return (s_instance_ && s_instance_->origPresent_) ? s_instance_->origPresent_(sc, syncInterval, flags) : S_OK;
    }

    static HRESULT STDMETHODCALLTYPE HookPresent1(IDXGISwapChain1* sc, UINT syncInterval, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
        bool& inPresent = InPresentFlag();
        if (!inPresent && s_instance_ && s_instance_->armed_.load(std::memory_order_acquire) && sc && (flags & DXGI_PRESENT_TEST) == 0) {
            inPresent = true;
            s_instance_->OnPresent(sc);
            inPresent = false;
        }
        return (s_instance_ && s_instance_->origPresent1_) ? s_instance_->origPresent1_(sc, syncInterval, flags, params) : S_OK;
    }

    static HRESULT STDMETHODCALLTYPE HookSetFullscreenState(IDXGISwapChain* sc, BOOL fullscreen, IDXGIOutput* target) {
        if (s_instance_) {
            s_instance_->OnResizeBuffers();
        }
        return (s_instance_ && s_instance_->origSetFullscreen_)
            ? s_instance_->origSetFullscreen_(sc, fullscreen, target)
            : S_OK;
    }

    static HRESULT STDMETHODCALLTYPE HookResizeBuffers(IDXGISwapChain* sc, UINT bufCount, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags) {
        if (s_instance_) {
            s_instance_->OnResizeBuffers();
        }
        return (s_instance_ && s_instance_->origResize_)
            ? s_instance_->origResize_(sc, bufCount, w, h, fmt, flags)
            : S_OK;
    }

    static HRESULT STDMETHODCALLTYPE HookResizeBuffers1(
        IDXGISwapChain3* sc, UINT bufCount, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags,
        const UINT* nodeMask, IUnknown* const* presentQueues) {
        if (s_instance_) {
            s_instance_->OnResizeBuffers();
        }
        return (s_instance_ && s_instance_->origResize1_)
            ? s_instance_->origResize1_(sc, bufCount, w, h, fmt, flags, nodeMask, presentQueues)
            : S_OK;
    }

    static HRESULT STDMETHODCALLTYPE HookSetColorSpace(IDXGISwapChain3* sc, DXGI_COLOR_SPACE_TYPE space) {
        if (!s_instance_ || !s_instance_->origColor_) return S_OK;
        const HRESULT hr = s_instance_->origColor_(sc, space);
        if (SUCCEEDED(hr)) s_instance_->color_.store(space);
        return hr;
    }

    static ID3D12CommandQueue*& LastQueueHere() noexcept { thread_local ID3D12CommandQueue* last = nullptr; return last; }
    static bool ReadPointer(const void* at, void*& out) noexcept {
        __try { out = *static_cast<void* const*>(at); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    /// Where a swap chain keeps the queue with which it was made. Direct3D does not say it, so it is looked for in ours.
    static size_t FindQueueIn(const void* chain, const void* queue) noexcept {
        for (size_t at = 0; at < 0x1000; at += sizeof(void*)) {
            void* p = nullptr;
            if (!ReadPointer(static_cast<const uint8_t*>(chain) + at, p)) return 0;
            if (p == queue) return at;
        }
        return 0;
    }
    /// Drawing with another queue would lose the graphics device, so what is read has to be a queue of drawing of the same device.
    static bool IsQueueOf(void* p, void** vtable, ID3D12Device* device) noexcept {
        void* first = nullptr;
        if (!p || !vtable || !ReadPointer(p, first) || first != vtable) return false;
        auto* q = static_cast<ID3D12CommandQueue*>(p);
        ID3D12Device* its = nullptr;
        if (q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT || FAILED(q->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(&its)))) return false;
        its->Release();
        return its == device;
    }
    /// The queue with which the game shows its frames. When its chain is not one of Windows, the last one that drew in this thread.
    ID3D12CommandQueue* QueueOf(IDXGISwapChain3* sc, ID3D12Device* device) {
        void *vtable = nullptr, *p = nullptr;
        if (queueAt_ != 0 && ReadPointer(sc, vtable) && (vtable == patchedScVtbl_ || vtable == patchedSc3Vtbl_)
            && ReadPointer(reinterpret_cast<const uint8_t*>(sc) + queueAt_, p) && IsQueueOf(p, patchedCqVtbl_, device)) {
            static_cast<ID3D12CommandQueue*>(p)->AddRef();
            return static_cast<ID3D12CommandQueue*>(p);
        }
        p = LastQueueHere();
        if (!IsQueueOf(p, patchedCqVtbl_, device)) return nullptr;
        static_cast<ID3D12CommandQueue*>(p)->AddRef();
        return static_cast<ID3D12CommandQueue*>(p);
    }

    /// The picture that goes in a texture of the game, not over the frame.
    void PaintScreen(IDXGISwapChain3* sc) {
        ID3D12Device* device = nullptr;
        if (FAILED(sc->GetDevice(IID_PPV_ARGS(&device))) || !device) return;
        if (ID3D12CommandQueue* queue = QueueOf(sc, device)) {
            screen::GameScreen::The().Frame(device, queue, origExecCmdLists_);
            queue->Release();
        }
        device->Release();
    }

    nui::FrameSpace Space() const { return color_.load() == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 ? nui::FrameSpace::Pq : nui::FrameSpace::Sdr; }

    void TakePhoto(IDXGISwapChain3* sc) {
        ID3D12Device* device = nullptr;
        if (FAILED(sc->GetDevice(IID_PPV_ARGS(&device))) || !device) return;
        if (ID3D12CommandQueue* queue = QueueOf(sc, device)) {
            photo::FramePhoto::The().Frame(device, queue, sc, origExecCmdLists_, Space());
            queue->Release();
        }
        device->Release();
    }

    void DrawPages(IDXGISwapChain3* sc) {
        if (!Paint(sc, draw_, *pages_)) return;
        lastPagesMs_.store(GetTickCount64());
        framesWithPages_.fetch_add(1);
    }

    bool Paint(IDXGISwapChain3* sc, nui::FrameDraw& draw, nui::PictureSource& picture) {
        ID3D12Device* device = nullptr;
        if (FAILED(sc->GetDevice(IID_PPV_ARGS(&device))) || !device) return false;
        ID3D12CommandQueue* queue = QueueOf(sc, device);
        const auto serialize = reinterpret_cast<nui::FrameDraw::Serialize>(GetProcAddress(modD3d12_, "D3D12SerializeRootSignature"));
        const bool drawn = queue && serialize && draw.Draw(device, queue, sc, origExecCmdLists_, fnD3DCompile_, serialize, Space(), picture);
        if (queue) queue->Release();
        device->Release();
        return drawn;
    }

    void TryCaptureQueue(ID3D12CommandQueue* q) {
        if (queue_ || !dev_) return;
        ID3D12Device* qDev = nullptr;
        if (SUCCEEDED(q->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(&qDev)))) {
            if (qDev == dev_) {
                queue_ = q;
            }
            qDev->Release();
        }
    }

    void WaitForGpu() {
        if (!queue_ || !fence_ || !fenceEvent_) return;
        const uint64_t sig = ++fenceVal_;
        if (SUCCEEDED(queue_->Signal(fence_, sig)) && fence_->GetCompletedValue() < sig) {
            fence_->SetEventOnCompletion(sig, fenceEvent_);
            WaitForSingleObject(fenceEvent_, 1000);
        }
    }

    void OnResizeBuffers() {
        std::lock_guard<std::mutex> lock(gpuMu_);
        draw_.Settle();
        drawOwn_.Settle();
        photo::FramePhoto::The().Settle();
        WaitForGpu();
        ReleaseSwapchainOnly();
    }

    void ReleaseSwapchainOnly() {
        if (cmdList_) { cmdList_->Release(); cmdList_ = nullptr; }
        if (cmdAlloc_) { cmdAlloc_->Release(); cmdAlloc_ = nullptr; }
        if (rtvHeap_) { rtvHeap_->Release(); rtvHeap_ = nullptr; }
        if (pso_) { pso_->Release(); pso_ = nullptr; }
        psoFmt_ = DXGI_FORMAT_UNKNOWN;
    }

    void ReleaseGpuResourcesUnlocked() {
        WaitForGpu();
        ReleaseSwapchainOnly();
        if (tex_) { tex_->Release(); tex_ = nullptr; }
        if (uploadBuf_) { uploadBuf_->Release(); uploadBuf_ = nullptr; }
        if (srvHeap_) { srvHeap_->Release(); srvHeap_ = nullptr; }
        if (rootSig_) { rootSig_->Release(); rootSig_ = nullptr; }
        if (fence_) { fence_->Release(); fence_ = nullptr; }
        if (fenceEvent_) { CloseHandle(fenceEvent_); fenceEvent_ = nullptr; }
        if (dev_) { dev_->Release(); dev_ = nullptr; }
        queue_ = nullptr;
        texW_ = 0;
        texH_ = 0;
    }

    void ReleaseGpuResources() {
        std::lock_guard<std::mutex> lock(gpuMu_);
        draw_.Release();
        drawOwn_.Release();
        ReleaseGpuResourcesUnlocked();
    }

    bool EnsureGpuInitialized(IDXGISwapChain3* sc3) {
        ID3D12Device* curDev = nullptr;
        if (FAILED(sc3->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(&curDev))) || !curDev)
            return false;

        if (dev_ != curDev) {
            ReleaseGpuResourcesUnlocked();
            dev_ = curDev; // transfer reference ownership
            return false;  // queue will be captured on next ExecuteCommandLists
        }
        curDev->Release();
        if (!queue_) return false;

        DXGI_SWAP_CHAIN_DESC desc{};
        if (FAILED(sc3->GetDesc(&desc))) return false;
        backW_ = (std::max)(1, static_cast<int>(desc.BufferDesc.Width));
        backH_ = (std::max)(1, static_cast<int>(desc.BufferDesc.Height));
        backFmt_ = desc.BufferDesc.Format;

        if (!fence_) {
            if (FAILED(dev_->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void**>(&fence_)))) return false;
            fenceEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        }

        if (!EnsureRootSignature() || !EnsurePsoForFormat(backFmt_))
            return false;

        if (!rtvHeap_) {
            D3D12_DESCRIPTOR_HEAP_DESC hd{};
            hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            hd.NumDescriptors = 1;
            if (FAILED(dev_->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void**>(&rtvHeap_)))) return false;
        }
        if (!cmdAlloc_) {
            if (FAILED(dev_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), reinterpret_cast<void**>(&cmdAlloc_)))) return false;
        }
        if (!cmdList_) {
            if (FAILED(dev_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, cmdAlloc_, nullptr, __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void**>(&cmdList_)))) return false;
            cmdList_->Close();
        }
        return EnsureCanvasTexture((std::min)(1920, backW_), (std::min)(1080, backH_));
    }

    bool EnsureRootSignature() {
        if (rootSig_) return true;
        using FnSerializeRoot = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**);
        auto fnSer = reinterpret_cast<FnSerializeRoot>(GetProcAddress(modD3d12_, "D3D12SerializeRootSignature"));
        if (!fnSer) return false;

        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 1;
        D3D12_ROOT_PARAMETER param{};
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        param.DescriptorTable.NumDescriptorRanges = 1;
        param.DescriptorTable.pDescriptorRanges = &range;

        D3D12_STATIC_SAMPLER_DESC samp{};
        samp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samp.AddressU = samp.AddressV = samp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC rsd{};
        rsd.NumParameters = 1;
        rsd.pParameters = &param;
        rsd.NumStaticSamplers = 1;
        rsd.pStaticSamplers = &samp;

        ID3DBlob* sigBlob = nullptr;
        ID3DBlob* errBlob = nullptr;
        HRESULT hr = fnSer(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sigBlob, &errBlob);
        if (errBlob) errBlob->Release();
        if (FAILED(hr) || !sigBlob) return false;
        hr = dev_->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), __uuidof(ID3D12RootSignature), reinterpret_cast<void**>(&rootSig_));
        sigBlob->Release();
        return SUCCEEDED(hr);
    }

    bool EnsurePsoForFormat(DXGI_FORMAT fmt) {
        if (pso_ && psoFmt_ == fmt) return true;
        if (pso_) { pso_->Release(); pso_ = nullptr; psoFmt_ = DXGI_FORMAT_UNKNOWN; }
        if (!rootSig_ || !fnD3DCompile_) return false;

        static const char* kHlsl = R"(
            Texture2D tex0 : register(t0);
            SamplerState smp0 : register(s0);
            struct VSOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };
            VSOut VSMain(uint id : SV_VertexID) {
                VSOut o;
                o.uv = float2((id << 1) & 2, id & 2);
                o.pos = float4(o.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
                return o;
            }
            float4 PSMain(VSOut i) : SV_TARGET {
                return tex0.Sample(smp0, i.uv);
            }
        )";

        ID3DBlob* vs = nullptr;
        ID3DBlob* ps = nullptr;
        if (FAILED(fnD3DCompile_(kHlsl, std::strlen(kHlsl), nullptr, nullptr, nullptr, "VSMain", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(fnD3DCompile_(kHlsl, std::strlen(kHlsl), nullptr, nullptr, nullptr, "PSMain", "ps_5_0", 0, 0, &ps, nullptr))) {
            if (vs) vs->Release();
            if (ps) ps->Release();
            return false;
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
        psoDesc.pRootSignature = rootSig_;
        psoDesc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        psoDesc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        psoDesc.BlendState.RenderTarget[0].BlendEnable = TRUE;
        psoDesc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
        psoDesc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        psoDesc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        psoDesc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
        psoDesc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        psoDesc.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
        psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        psoDesc.SampleMask = UINT_MAX;
        psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        psoDesc.NumRenderTargets = 1;
        psoDesc.RTVFormats[0] = fmt;
        psoDesc.SampleDesc.Count = 1;

        HRESULT hr = dev_->CreateGraphicsPipelineState(&psoDesc, __uuidof(ID3D12PipelineState), reinterpret_cast<void**>(&pso_));
        vs->Release();
        ps->Release();
        if (SUCCEEDED(hr) && pso_) {
            psoFmt_ = fmt;
            return true;
        }
        return false;
    }

    bool EnsureCanvasTexture(int w, int h) {
        if (tex_ && w == texW_ && h == texH_) return true;
        if (tex_) { tex_->Release(); tex_ = nullptr; }
        if (uploadBuf_) { uploadBuf_->Release(); uploadBuf_ = nullptr; }
        if (!srvHeap_) {
            D3D12_DESCRIPTOR_HEAP_DESC sd{};
            sd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            sd.NumDescriptors = 1;
            sd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            if (FAILED(dev_->CreateDescriptorHeap(&sd, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void**>(&srvHeap_)))) return false;
        }

        texW_ = w;
        texH_ = h;
        canvasW_.store(w, std::memory_order_release);
        canvasH_.store(h, std::memory_order_release);
        D3D12_HEAP_PROPERTIES hpDefault{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC td{};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = UINT64(w);
        td.Height = UINT(h);
        td.DepthOrArraySize = 1;
        td.MipLevels = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        if (FAILED(dev_->CreateCommittedResource(&hpDefault, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, __uuidof(ID3D12Resource), reinterpret_cast<void**>(&tex_)))) {
            return false;
        }

        const UINT64 rowPitch = ((UINT64(w) * 4ULL) + 255ULL) & ~255ULL;
        D3D12_HEAP_PROPERTIES hpUpload{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = rowPitch * UINT64(h);
        bd.Height = 1;
        bd.DepthOrArraySize = 1;
        bd.MipLevels = 1;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(dev_->CreateCommittedResource(&hpUpload, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, __uuidof(ID3D12Resource), reinterpret_cast<void**>(&uploadBuf_)))) {
            return false;
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels = 1;
        dev_->CreateShaderResourceView(tex_, &srv, srvHeap_->GetCPUDescriptorHandleForHeapStart());
        return true;
    }

    bool ComposeCanvasFrame() {
        canvas_.Resize(texW_, texH_);
        uintptr_t base = 0;
        aob::ResolvedCoreRvas rvas{};
        std::vector<DrawWorldTag> tags;
        std::string badge, voice;
        RenderCallback cb = nullptr;
        void* user = nullptr;
        {
            std::lock_guard<std::mutex> lock(stateMu_);
            base = gameBase_;
            rvas = rvas_;
            tags = worldTags_;
            badge = leftBadge_;
            voice = voicePill_;
            cb = customCb_;
            user = customUser_;
        }

        // 1. Live grcViewport world-to-screen projection directly at native frame FPS
        viewport::ViewportMatrixSnapshot snap{};
        if (base && !tags.empty() && viewport::TryReadActiveViewport(base, rvas, snap)) {
            for (const auto& t : tags) {
                float nx = 0.0f, ny = 0.0f;
                if (!viewport::ProjectWorldToScreen(snap, t.wx, t.wy, t.wz, nx, ny)) continue;
                int sx = static_cast<int>(nx * float(canvas_.Width()));
                int sy = static_cast<int>(ny * float(canvas_.Height()));
                int tw = (std::max)(74, static_cast<int>(t.label.size()) * 12 + 16);
                int bx = (std::max)(4, (std::min)(canvas_.Width() - tw - 4, sx - tw / 2));
                int by = (std::max)(4, (std::min)(canvas_.Height() - 38, sy - 34));
                canvas_.FillRect(bx, by, tw, 24, ColorRgba{15, 16, 22, 195});
                canvas_.DrawRectBorder(bx, by, tw, 24, t.speaking ? ColorRgba{46, 160, 67, 255} : ColorRgba{226, 59, 78, 220});
                canvas_.DrawText(bx + 8, by + 4, t.label, ColorRgba{245, 245, 250, 255}, 2);
                canvas_.DrawProgressBar(bx, by + 25, tw, 5, t.dead ? 0.0f : t.healthFrac,
                    ColorRgba{20, 20, 26, 200}, ColorRgba{46, 204, 113, 255}, ColorRgba{60, 64, 78, 200});
                if (!t.dead && t.armourFrac > 0.01f) {
                    canvas_.DrawProgressBar(bx, by + 31, tw, 4, t.armourFrac,
                        ColorRgba{20, 22, 30, 200}, ColorRgba{56, 189, 248, 255}, ColorRgba{60, 64, 78, 180});
                }
            }
        }

        // 2. Status / Voice pills + what the plugin draws by itself
        if (!badge.empty()) {
            int w = static_cast<int>(badge.size()) * 12 + 18;
            canvas_.FillRect(16, 16, w, 24, ColorRgba{14, 16, 22, 210});
            canvas_.DrawRectBorder(16, 16, w, 24, ColorRgba{226, 59, 78, 255});
            canvas_.DrawText(25, 21, badge, ColorRgba{250, 250, 255, 255}, 2);
        }
        if (!voice.empty()) {
            int w = static_cast<int>(voice.size()) * 12 + 18;
            int y = canvas_.Height() - 44;
            canvas_.FillRect(16, y, w, 24, ColorRgba{14, 16, 22, 210});
            canvas_.DrawRectBorder(16, y, w, 24, ColorRgba{46, 160, 67, 255});
            canvas_.DrawText(25, y + 5, voice, ColorRgba{230, 255, 235, 255}, 2);
        }
        bool customDrew = false;
        if (cb) {
            customDrew = cb(user, canvas_, backW_, backH_);
        }
        return canvas_.IsDirty() || customDrew;
    }

    void OnPresent(IDXGISwapChain* sc) {
        std::lock_guard<std::mutex> lock(gpuMu_);
        IDXGISwapChain3* rawSc3 = nullptr;
        if (FAILED(sc->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void**>(&rawSc3))) || !rawSc3)
            return;
        ComPtrGuard<IDXGISwapChain3> sc3Guard(rawSc3);
        framesSeen_.fetch_add(1);
        if (screen::GameScreen::The().On()) PaintScreen(rawSc3);
        if (photo::FramePhoto::The().On()) TakePhoto(rawSc3);  // before anything of ours is on the frame
        // The pages go under what the plugin writes, except while a script has the screen dark: they stay over that, as in FiveM.
        const bool last = pagesLast_.load();
        if (own_ && pages_ && PagesInFrame()) Paint(rawSc3, drawOwn_, *own_);
        if (pages_ && !last) DrawPages(rawSc3);
        DrawCanvas(rawSc3);
        if (pages_ && last) DrawPages(rawSc3);
    }

    void DrawCanvas(IDXGISwapChain3* rawSc3) {
        if (!canvasOn_.load()) return;

        if (!EnsureGpuInitialized(rawSc3)) return;

        activelyCompositing_.store(true);
        lastCompositeMs_.store(GetTickCount64());

        if (!ComposeCanvasFrame()) {
            return; // Nothing visible to overlay — skip backbuffer lock & GPU draw completely
        }

        const UINT idx = rawSc3->GetCurrentBackBufferIndex();
        ID3D12Resource* rawBb = nullptr;
        if (FAILED(rawSc3->GetBuffer(idx, __uuidof(ID3D12Resource), reinterpret_cast<void**>(&rawBb))) || !rawBb)
            return;
        ComPtrGuard<ID3D12Resource> bbGuard(rawBb);

        D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        dev_->CreateRenderTargetView(rawBb, nullptr, rtvHandle);

        // Upload RGBA canvas bytes into upload heap
        const UINT rowBytes = UINT(texW_) * 4U;
        const UINT rowPitch = (rowBytes + 255U) & ~255U;
        uint8_t* mapped = nullptr;
        if (FAILED(uploadBuf_->Map(0, nullptr, reinterpret_cast<void**>(&mapped))) || !mapped) return;
        const uint8_t* src = canvas_.Data();
        for (int y = 0; y < texH_; ++y) {
            std::memcpy(mapped + size_t(y) * rowPitch, src + size_t(y) * rowBytes, rowBytes);
        }
        uploadBuf_->Unmap(0, nullptr);

        WaitForGpu();
        cmdAlloc_->Reset();
        cmdList_->Reset(cmdAlloc_, pso_);

        D3D12_RESOURCE_BARRIER copyTo[2]{};
        copyTo[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copyTo[0].Transition = {tex_, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
        copyTo[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copyTo[1].Transition = {rawBb, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
        cmdList_->ResourceBarrier(2, copyTo);

        D3D12_TEXTURE_COPY_LOCATION dstLoc{tex_, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, 0};
        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource = uploadBuf_;
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        srcLoc.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, UINT(texW_), UINT(texH_), 1, rowPitch};
        cmdList_->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        D3D12_RESOURCE_BARRIER toDraw{};
        toDraw.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        toDraw.Transition = {tex_, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        cmdList_->ResourceBarrier(1, &toDraw);

        D3D12_VIEWPORT vp{0.0f, 0.0f, float(backW_), float(backH_), 0.0f, 1.0f};
        D3D12_RECT scissor{0, 0, backW_, backH_};
        cmdList_->RSSetViewports(1, &vp);
        cmdList_->RSSetScissorRects(1, &scissor);
        cmdList_->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);
        cmdList_->SetGraphicsRootSignature(rootSig_);
        cmdList_->SetDescriptorHeaps(1, &srvHeap_);
        cmdList_->SetGraphicsRootDescriptorTable(0, srvHeap_->GetGPUDescriptorHandleForHeapStart());
        cmdList_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmdList_->DrawInstanced(3, 1, 0, 0);

        D3D12_RESOURCE_BARRIER toPresent{};
        toPresent.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        toPresent.Transition = {rawBb, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT};
        cmdList_->ResourceBarrier(1, &toPresent);
        cmdList_->Close();

        ID3D12CommandList* lists[] = {cmdList_};
        origExecCmdLists_(queue_, 1, lists);
        WaitForGpu();
    }
};

}  // namespace scarlett::d3d12
