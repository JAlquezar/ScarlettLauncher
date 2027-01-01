// SPDX-License-Identifier: Apache-2.0
// Puts the picture of the pages into the frame of the game, on its own Direct3D 12 queue, just before it is shown.
// It never waits for the pages and hardly ever for the graphics card: three sets of resources take turns.
#pragma once

#include "NuiPicture.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>

#include <atomic>

namespace scarlett::nui {

/// What the numbers of the frame of the game mean.
enum class FrameSpace : uint32_t { Sdr = 0, Linear = 1, Pq = 2 };

class FrameDraw {
public:
    using Execute = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
    using Compile = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
    using Serialize = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**);

    FrameDraw() = default;
    FrameDraw(const FrameDraw&) = delete;
    FrameDraw& operator=(const FrameDraw&) = delete;

    /// True when the pages are in this frame.
    bool Draw(ID3D12Device* device, ID3D12CommandQueue* queue, IDXGISwapChain3* chain, Execute execute, Compile compile, Serialize serialize, FrameSpace space, PictureSource& source) {
        if (broken_) return false;
        if (device != device_) { Release(); device_ = device; }
        queue_ = queue;
        DXGI_SWAP_CHAIN_DESC desc{};
        if (FAILED(chain->GetDesc(&desc))) return false;
        if (!Common(serialize) || !Pipeline(desc.BufferDesc.Format, compile)) return false;
        Turn& t = turns_[next_];
        if (!Done(t, 50)) return false;  // the card is far behind: this frame goes without the pages
        bool ready = false;
        source.Borrow([&](const PictureReader& p, uint32_t generation) { ready = Measures(p, generation) && Upload(p, t, source.Hole()); });
        if (!ready) return false;  // there is no picture now: the last one must not stay
        ID3D12Resource* back = nullptr;
        if (FAILED(chain->GetBuffer(chain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&back)))) return false;
        D3D12_CPU_DESCRIPTOR_HANDLE target = targets_->GetCPUDescriptorHandleForHeapStart();
        target.ptr += SIZE_T(next_) * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        device_->CreateRenderTargetView(back, nullptr, target);
        ID3D12GraphicsCommandList* list = Begin(t);
        if (!list) { back->Release(); return false; }
        if (t.count != 0) {
            Change(list, texture_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
            for (UINT i = 0; i < t.count; ++i) {
                D3D12_TEXTURE_COPY_LOCATION to{texture_, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, from{};
                from.pResource = t.upload;
                from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                from.PlacedFootprint.Footprint = {DXGI_FORMAT_B8G8R8A8_UNORM, width_, height_, 1, Pitch()};
                const D3D12_BOX box{0, t.rows[i].from, 0, width_, t.rows[i].to, 1};
                list->CopyTextureRegion(&to, 0, t.rows[i].from, 0, &from, &box);
            }
            Change(list, texture_, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            t.count = 0;
        }
        Change(list, back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        const LONG w = LONG(desc.BufferDesc.Width), h = LONG(desc.BufferDesc.Height);
        const D3D12_VIEWPORT port{0, 0, float(w), float(h), 0, 1};
        const D3D12_RECT all{0, 0, w, h};
        const uint32_t kind = uint32_t(desc.BufferDesc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? FrameSpace::Linear : space);
        list->RSSetViewports(1, &port);
        list->RSSetScissorRects(1, &all);
        list->OMSetRenderTargets(1, &target, FALSE, nullptr);
        list->SetGraphicsRootSignature(root_);
        list->SetDescriptorHeaps(1, &views_);
        list->SetGraphicsRootDescriptorTable(0, views_->GetGPUDescriptorHandleForHeapStart());
        list->SetGraphicsRoot32BitConstant(1, kind, 0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        Change(list, back, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        const HRESULT closed = list->Close();
        back->Release();
        if (FAILED(closed)) return false;
        ID3D12CommandList* one[] = {list};
        execute(queue, 1, one);
        t.fence = ++number_;
        queue->Signal(fence_, t.fence);
        next_ = (next_ + 1) % kTurns;
        if (FAILED(device_->GetDeviceRemovedReason())) broken_ = true;
        return !broken_;
    }

    /// The game changes its buffers, or closes: nothing of them may stay in use.
    void Settle() { for (Turn& t : turns_) { Done(t, 1000); Drop(t.list); Drop(t.allocator); } }
    void Release() {
        Settle();
        for (Turn& t : turns_) { Drop(t.upload); t.memory = nullptr; t.fence = 0; t.count = 0; }
        Drop(texture_); Drop(views_); Drop(targets_); Drop(root_); Drop(state_); Drop(fence_);
        if (event_) { CloseHandle(event_); event_ = nullptr; }
        device_ = nullptr;
        queue_ = nullptr;
        width_ = height_ = 0;
        seen_ = 0;
        format_ = DXGI_FORMAT_UNKNOWN;
        number_ = 0;
    }
    bool Broken() const { return broken_; }

private:
    static constexpr UINT kTurns = 3;
    struct Rows { UINT from, to; };
    struct Turn {
        ID3D12CommandAllocator* allocator = nullptr;
        ID3D12GraphicsCommandList* list = nullptr;
        ID3D12Resource* upload = nullptr;
        uint8_t* memory = nullptr;
        uint64_t fence = 0;
        std::array<Rows, kMaxStrips> rows{};
        UINT count = 0;
    };

    template <typename T> static void Drop(T*& p) { if (p) { p->Release(); p = nullptr; } }
    UINT Pitch() const { return (width_ * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~UINT(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1); }

    bool Done(const Turn& t, DWORD ms) {
        if (!fence_ || t.fence == 0 || fence_->GetCompletedValue() >= t.fence) return true;
        ResetEvent(event_);  // one that was not waited for until the end leaves it signalled
        if (SUCCEEDED(fence_->SetEventOnCompletion(t.fence, event_))) WaitForSingleObject(event_, ms);
        return fence_->GetCompletedValue() >= t.fence;
    }
    static void Change(ID3D12GraphicsCommandList* list, ID3D12Resource* what, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {what, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        list->ResourceBarrier(1, &b);
    }

    bool Common(Serialize serialize) {
        if (fence_ && root_ && views_ && targets_) return true;
        if (!fence_ && FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))) return false;
        if (!event_) event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!root_) {
            D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
            D3D12_ROOT_PARAMETER p[2]{};
            p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            p[0].DescriptorTable = {1, &range};
            p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            p[1].Constants = {0, 0, 1};
            p[0].ShaderVisibility = p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_STATIC_SAMPLER_DESC s{};
            s.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            const D3D12_ROOT_SIGNATURE_DESC d{2, p, 1, &s, D3D12_ROOT_SIGNATURE_FLAG_NONE};
            ID3DBlob *blob = nullptr, *error = nullptr;
            const HRESULT hr = serialize(&d, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error);
            Drop(error);
            if (FAILED(hr) || !blob) return false;
            device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_));
            blob->Release();
        }
        const D3D12_DESCRIPTOR_HEAP_DESC views{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0}, targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kTurns, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        if (!views_) device_->CreateDescriptorHeap(&views, IID_PPV_ARGS(&views_));
        if (!targets_) device_->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&targets_));
        return root_ && views_ && targets_;
    }

    bool Pipeline(DXGI_FORMAT format, Compile compile) {
        if (state_ && format == format_) return true;
        if (state_) { for (Turn& t : turns_) Done(t, 1000); Drop(state_); }
        // The picture comes with its colours already multiplied by how solid they are. In a frame with more range than a
        // common screen, white is what Windows gives to a window: 200 nits.
        static const char code[] = R"(
Texture2D page : register(t0); SamplerState smooth : register(s0); cbuffer C : register(b0) { uint kind; };
struct V { float4 at : SV_POSITION; float2 uv : TEXCOORD; };
V vs(uint i : SV_VertexID) { V v; v.uv = float2((i << 1) & 2, i & 2); v.at = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1); return v; }
float3 light(float3 c) { return c <= 0.04045 ? c / 12.92 : pow((abs(c) + 0.055) / 1.055, 2.4); }
float4 ps(V v) : SV_TARGET {
  float4 c = page.Sample(smooth, v.uv);
  if (kind == 0 || c.a <= 0) return c;
  float3 l = light(saturate(c.rgb / c.a));
  if (kind == 1) return float4(l * 2.5 * c.a, c.a);
  l = mul(float3x3(0.6274, 0.3293, 0.0433, 0.0691, 0.9195, 0.0114, 0.0164, 0.0880, 0.8956), l) * 0.02;
  float3 p = pow(abs(l), 0.1593017578125);
  return float4(pow((0.8359375 + 18.8515625 * p) / (1 + 18.6875 * p), 78.84375) * c.a, c.a);
})";
        ID3DBlob *vs = nullptr, *ps = nullptr;
        compile(code, sizeof(code) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr);
        compile(code, sizeof(code) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr);
        if (vs && ps) {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
            d.pRootSignature = root_;
            d.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
            d.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
            d.BlendState.RenderTarget[0] = {TRUE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_OP_ADD, D3D12_BLEND_ZERO, D3D12_BLEND_ONE, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL};
            d.SampleMask = UINT_MAX;
            d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            d.NumRenderTargets = 1;
            d.RTVFormats[0] = format;
            d.SampleDesc.Count = 1;
            device_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&state_));
        }
        Drop(vs);
        Drop(ps);
        format_ = state_ ? format : DXGI_FORMAT_UNKNOWN;
        return state_ != nullptr;
    }

    bool Measures(const PictureReader& p, uint32_t generation) {
        if (texture_ && generation == generation_) return true;
        for (Turn& t : turns_) { Done(t, 1000); Drop(t.upload); t.memory = nullptr; t.count = 0; }
        Drop(texture_);
        seen_ = 0;
        width_ = p.Head()->width;
        height_ = p.Head()->height;
        D3D12_HEAP_PROPERTIES mine{D3D12_HEAP_TYPE_DEFAULT}, shared{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width_, height_, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
        if (FAILED(device_->CreateCommittedResource(&mine, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&texture_)))) return false;
        const D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, UINT64(Pitch()) * height_, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        for (Turn& t : turns_) {
            if (FAILED(device_->CreateCommittedResource(&shared, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&t.upload)))) { Drop(texture_); return false; }
            const D3D12_RANGE none{0, 0};
            if (FAILED(t.upload->Map(0, &none, reinterpret_cast<void**>(&t.memory)))) { Drop(texture_); return false; }
        }
        device_->CreateShaderResourceView(texture_, nullptr, views_->GetCPUDescriptorHandleForHeapStart());
        generation_ = generation;
        return true;
    }

    /// Only the strips that are new since the last frame that was drawn. With another hole, all of them.
    bool Upload(const PictureReader& p, Turn& t, Cut hole) {
        if (hole.right > int(width_) || hole.bottom > int(height_)) hole = {};  // of another size of the window
        t.count = 0;
        const uint32_t strips = StripsOf(height_), stride = p.Head()->stride;
        if (hole != hole_) { hole_ = hole; seen_ = 0; }
        for (uint32_t s = 0; s < strips; ++s) {
            if (!p.StripIsNew(s, seen_)) continue;
            const UINT from = s * kStripRows, to = (std::min)(height_, from + kStripRows);
            for (UINT y = from; y < to; ++y) std::memcpy(t.memory + size_t(y) * Pitch(), p.Pixels() + size_t(y) * stride, stride);
            for (UINT y = (std::max)(from, UINT(hole.top)); hole.Any() && y < (std::min)(to, UINT(hole.bottom)); ++y) std::memset(t.memory + size_t(y) * Pitch() + size_t(hole.left) * 4, 0, size_t(hole.Width()) * 4);
            if (t.count != 0 && t.rows[t.count - 1].to == from) t.rows[t.count - 1].to = to; else t.rows[t.count++] = {from, to};
        }
        seen_ = p.Number();
        return seen_ != 0;
    }

    ID3D12GraphicsCommandList* Begin(Turn& t) {
        if (!t.allocator && FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&t.allocator)))) return nullptr;
        t.allocator->Reset();
        if (!t.list) return SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, t.allocator, state_, IID_PPV_ARGS(&t.list))) ? t.list : nullptr;
        return SUCCEEDED(t.list->Reset(t.allocator, state_)) ? t.list : nullptr;
    }

    ID3D12Device* device_ = nullptr;
    ID3D12CommandQueue* queue_ = nullptr;
    ID3D12Fence* fence_ = nullptr;
    HANDLE event_ = nullptr;
    ID3D12RootSignature* root_ = nullptr;
    ID3D12PipelineState* state_ = nullptr;
    ID3D12DescriptorHeap *views_ = nullptr, *targets_ = nullptr;
    ID3D12Resource* texture_ = nullptr;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
    std::array<Turn, kTurns> turns_{};
    UINT next_ = 0, width_ = 0, height_ = 0;
    uint32_t seen_ = 0, generation_ = 0;
    Cut hole_;
    uint64_t number_ = 0;
    bool broken_ = false;
};

}  // namespace scarlett::nui
