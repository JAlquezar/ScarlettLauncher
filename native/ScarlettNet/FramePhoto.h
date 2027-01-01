// SPDX-License-Identifier: Apache-2.0
// A photo of the game for the resources: one frame as the game made it, without the pages nor what this plugin draws, in a JPEG.
//
// Threads: Ask and Take, that of the scripts. Frame, the one that shows the frames, that only gives an order to the card and looks whether it
// is done. What takes long (making it smaller, its colours and the file) is done in a thread of its own, that ends with each photo.
#pragma once

#include "NuiDraw.h"
#include "PhotoDesk.h"

#include <objidl.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace scarlett::photo {

inline constexpr uint64_t kMostFrames = 600;  // after which a card that does not answer is not waited for

/// A frame as the card left it in the memory.
struct Negative { const uint8_t* data = nullptr; uint32_t width = 0, height = 0, pitch = 0; DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; nui::FrameSpace space = nui::FrameSpace::Sdr; };

inline uint32_t SizeOf(DXGI_FORMAT f) {
    switch (f) {
        case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_R10G10B10A2_UNORM: return 4;
        case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
        default: return 0;
    }
}
inline float Half(uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? 0.0f : std::ldexp(float(m + 1024), e - 25);
    return (h & 0x8000) != 0 ? -v : v;
}

/// Blue, green and red of each point, not wider than `most`. A screen with more range than a common one is brought to what a common one shows:
/// white is the same 200 nits as in NuiDraw.h, and what shines more than that is pressed together instead of cut.
inline std::vector<uint8_t> Develop(const Negative& n, uint32_t most, uint32_t& width, uint32_t& height) {
    width = (std::min)(n.width, most);
    height = (std::max)(1u, uint32_t(uint64_t(n.height) * width / n.width));
    const bool blueFirst = n.format == DXGI_FORMAT_B8G8R8A8_UNORM || n.format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, ten = n.format == DXGI_FORMAT_R10G10B10A2_UNORM, big = n.format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    const nui::FrameSpace space = big ? nui::FrameSpace::Linear : n.space;
    const auto coded = [](float v) { v = (std::max)(0.0f, v); v = v > 0.8f ? 0.8f + 0.2f * (1 - std::exp((0.8f - v) / 0.2f)) : v; return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; };
    const auto nits = [](float v) { const float p = std::pow((std::max)(0.0f, v), 1 / 78.84375f); return 10000.0f * std::pow((std::max)(p - 0.8359375f, 0.0f) / (18.8515625f - 18.6875f * p), 1 / 0.1593017578125f) / 200.0f; };
    std::vector<uint8_t> out(size_t(width) * height * 3);
    std::vector<float> sums(size_t(width) * 3);
    std::vector<uint32_t> counts(width);
    for (uint32_t y = 0; y < height; ++y) {
        std::fill(sums.begin(), sums.end(), 0.0f);
        std::fill(counts.begin(), counts.end(), 0u);
        const uint32_t from = uint32_t(uint64_t(y) * n.height / height), to = (std::max)(from + 1, uint32_t(uint64_t(y + 1) * n.height / height));
        for (uint32_t j = from; j < to; ++j) {
            const uint8_t* p = n.data + size_t(j) * n.pitch;
            uint32_t x = 0, left = 0;  // each point of the frame goes to one of the photo
            for (uint32_t i = 0; i < n.width; ++i, p += big ? 8 : 4) {
                float* const s = &sums[size_t(x) * 3];
                if (big) { uint16_t h[3]; std::memcpy(h, p, 6); for (int k = 0; k < 3; ++k) s[k] += Half(h[k]); }
                else if (ten) { uint32_t v; std::memcpy(&v, p, 4); for (int k = 0; k < 3; ++k) s[k] += float(v >> (10 * k) & 1023) / 1023.0f; }
                else for (int k = 0; k < 3; ++k) s[k] += float(p[blueFirst ? 2 - k : k]) / 255.0f;
                ++counts[x];
                left += width;
                if (left >= n.width) { left -= n.width; if (x + 1 < width) ++x; }
            }
        }
        for (uint32_t x = 0; x < width; ++x) {
            float c[3];
            for (int k = 0; k < 3; ++k) c[k] = sums[size_t(x) * 3 + k] / float((std::max)(1u, counts[x]));
            if (space == nui::FrameSpace::Linear) for (float& v : c) v = coded(v / 2.5f);
            if (space == nui::FrameSpace::Pq) {
                const float r = nits(c[0]), g = nits(c[1]), b = nits(c[2]);
                c[0] = coded(1.6605f * r - 0.5876f * g - 0.0728f * b);
                c[1] = coded(-0.1246f * r + 1.1329f * g - 0.0083f * b);
                c[2] = coded(-0.0182f * r - 0.1006f * g + 1.1187f * b);
            }
            uint8_t* const o = &out[(size_t(y) * width + x) * 3];
            for (int k = 0; k < 3; ++k) o[2 - k] = uint8_t(std::clamp(c[k], 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }
    return out;
}

/// With what Windows has for it. Empty when it cannot.
inline std::vector<uint8_t> Jpeg(std::vector<uint8_t>& points, uint32_t width, uint32_t height, float quality) {
    std::vector<uint8_t> file;
    const HRESULT began = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    IStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* how = nullptr;
    WICPixelFormatGUID kind = GUID_WICPixelFormat24bppBGR;
    PROPBAG2 name{};
    wchar_t text[] = L"ImageQuality";
    name.pstrName = text;
    VARIANT value{};
    value.vt = VT_R4;
    value.fltVal = quality;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, &how)) &&
        SUCCEEDED(how->Write(1, &name, &value)) && SUCCEEDED(frame->Initialize(how)) && SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&kind)) &&
        IsEqualGUID(kind, GUID_WICPixelFormat24bppBGR) && SUCCEEDED(frame->WritePixels(height, width * 3, UINT(points.size()), points.data())) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit())) {
        STATSTG about{};
        HGLOBAL memory = nullptr;
        if (SUCCEEDED(stream->Stat(&about, STATFLAG_NONAME)) && SUCCEEDED(GetHGlobalFromStream(stream, &memory)))
            if (const auto* const p = static_cast<const uint8_t*>(GlobalLock(memory))) { file.assign(p, p + about.cbSize.QuadPart); GlobalUnlock(memory); }
    }
    for (IUnknown* const one : {static_cast<IUnknown*>(how), static_cast<IUnknown*>(frame), static_cast<IUnknown*>(encoder), static_cast<IUnknown*>(stream), static_cast<IUnknown*>(factory)}) if (one) one->Release();
    if (SUCCEEDED(began)) CoUninitialize();
    return file;
}

/// One for the process.
class FramePhoto final : public Camera {
public:
    using Execute = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
    static FramePhoto& The() { static FramePhoto& one = *new FramePhoto(); return one; }

    // ---- the thread of the scripts

    uint64_t Ask(uint32_t wide, float quality) override {
        std::lock_guard<std::mutex> lock(mu_);
        if (state_ != State::Idle) return 0;
        wide_ = std::clamp(wide, kLeastWide, kMostWide);
        quality_ = std::clamp(quality, 0.1f, 1.0f);
        state_ = State::Asked;
        on_.store(true, std::memory_order_release);
        frames_ = 0;
        return ++number_;
    }
    bool Take(Photo& out) override {
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (state_ != State::Done) return false;
            out = std::move(photo_);
            photo_ = {};
            state_ = State::Idle;
        }
        if (worker_.joinable()) worker_.join();
        return true;
    }
    /// Nobody takes the frames: the plugin is not inside of them.
    void GiveUp(const char* why) override { std::lock_guard<std::mutex> lock(mu_); if (state_ == State::Asked) Fail(why); }

    // ---- the thread that shows the frames

    bool On() const { return on_.load(std::memory_order_acquire); }
    /// Before anything of ours is drawn on it.
    void Frame(ID3D12Device* device, ID3D12CommandQueue* queue, IDXGISwapChain3* chain, Execute execute, nui::FrameSpace space) {
        std::lock_guard<std::mutex> lock(mu_);
        if (state_ == State::Asked) {
            const char* const why = Copy(device, queue, chain, execute, space);
            if (why) { Drop(); Fail(why); } else state_ = State::Copying;
            return;
        }
        if (state_ != State::Copying) return;
        if (fence_->GetCompletedValue() < 1) { if (++frames_ > kMostFrames) Fail("the graphics card did not finish it"); return; }  // what it may still be writing on is left there
        void* memory = nullptr;
        if (FAILED(room_->Map(0, nullptr, &memory))) { Drop(); Fail("its memory cannot be read"); return; }
        negative_.data = static_cast<const uint8_t*>(memory);
        ID3D12Resource* const room = std::exchange(room_, nullptr);
        Drop();
        state_ = State::Working;
        worker_ = std::thread([this, room, n = negative_, wide = wide_, quality = quality_] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            Photo p;
            std::vector<uint8_t> points = Develop(n, wide, p.width, p.height);
            const D3D12_RANGE none{0, 0};
            room->Unmap(0, &none);
            room->Release();
            const std::vector<uint8_t> file = Jpeg(points, p.width, p.height, quality);
            p.jpeg.assign(file.begin(), file.end());
            if (file.empty()) p.why = "Windows could not make the file";
            std::lock_guard<std::mutex> lock2(mu_);
            p.number = number_;
            photo_ = std::move(p);
            state_ = State::Done;
            on_.store(false, std::memory_order_release);
        });
    }
    /// The game changes its buffers, or closes: the card must not be reading them.
    void Settle() {
        std::lock_guard<std::mutex> lock(mu_);
        for (int i = 0; state_ == State::Copying && fence_->GetCompletedValue() < 1 && i < 1000; ++i) Sleep(1);
    }

private:
    enum class State : uint8_t { Idle, Asked, Copying, Working, Done };
    FramePhoto() = default;

    /// With the lock.
    void Fail(const char* why) {
        photo_ = {};
        photo_.number = number_;
        photo_.why = why;
        state_ = State::Done;
        on_.store(false, std::memory_order_release);
    }
    template <typename T> static void Let(T*& p) { if (p) { p->Release(); p = nullptr; } }
    void Drop() { Let(list_); Let(allocator_); Let(fence_); Let(room_); }

    const char* Copy(ID3D12Device* device, ID3D12CommandQueue* queue, IDXGISwapChain3* chain, Execute execute, nui::FrameSpace space) {
        ID3D12Resource* back = nullptr;
        if (FAILED(chain->GetBuffer(chain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&back)))) return "the frame is not there";
        const D3D12_RESOURCE_DESC d = back->GetDesc();
        const uint32_t size = SizeOf(d.Format);
        const char* why = nullptr;
        if (size == 0 || d.SampleDesc.Count != 1 || d.Width == 0 || d.Width > 16384) why = "the frame has colours that are not known here";
        else {
            negative_ = {nullptr, uint32_t(d.Width), d.Height, (uint32_t(d.Width) * size + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~uint32_t(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1), d.Format, space};
            const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
            const D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, UINT64(negative_.pitch) * d.Height, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
            if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&room_))) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_))) ||
                FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_))) || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_, nullptr, IID_PPV_ARGS(&list_)))) why = "there is no memory for it";
        }
        if (!why) {
            D3D12_RESOURCE_BARRIER turn{};
            turn.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            turn.Transition = {back, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE};
            list_->ResourceBarrier(1, &turn);
            D3D12_TEXTURE_COPY_LOCATION to{room_, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}}, from{back, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
            to.PlacedFootprint.Footprint = {d.Format, uint32_t(d.Width), d.Height, 1, negative_.pitch};
            list_->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            std::swap(turn.Transition.StateBefore, turn.Transition.StateAfter);
            list_->ResourceBarrier(1, &turn);
            if (FAILED(list_->Close())) why = "the order was not right";
            else { ID3D12CommandList* one[] = {list_}; execute(queue, 1, one); queue->Signal(fence_, 1); }
        }
        back->Release();
        return why;
    }

    std::atomic<bool> on_{false};
    std::mutex mu_;  // all of this
    State state_ = State::Idle;
    uint64_t number_ = 0, frames_ = 0;
    uint32_t wide_ = 0;
    float quality_ = 0.8f;
    Negative negative_;
    Photo photo_;
    ID3D12Resource* room_ = nullptr;
    ID3D12Fence* fence_ = nullptr;
    ID3D12CommandAllocator* allocator_ = nullptr;
    ID3D12GraphicsCommandList* list_ = nullptr;
    std::thread worker_;  // only the thread of the scripts waits for it
};

}  // namespace scarlett::photo
