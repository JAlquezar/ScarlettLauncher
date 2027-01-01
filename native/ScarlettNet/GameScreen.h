// SPDX-License-Identifier: Apache-2.0
// A picture of ours inside of a texture of the game: the screen of a phone that a character holds.
//
// A script asks the game for a texture with a size that nothing else has and puts it on an object. From there on it belongs to the
// game. This looks at what the game tells the graphics card about its textures, knows that one by its size, and copies the picture
// into it at two moments:
//   - when the game has just finished drawing on it, inside of the same list of orders, so the game never sees it without the picture;
//   - when the game has left it alone for some frames and there is a new picture, just before a frame is shown.
// A copy needs to know in which layout the game left the texture, and only the barriers say it. That is why they are watched.
//
// The screen of the phone of the game is another case: its texture is of the game from the beginning, and it only has the picture while
// a page is in it. Before the first one, what the game had drawn is read once, for the log and to know which part is seen (ScreenLook.h).
//
// Direct3D 12 gives a list of orders a table of methods of its own while it is open, so changing the common one is not enough: Reset
// is changed in the common table, and there the barriers of each list that opens. Nothing is changed until somebody asks for a screen.
//
// There is one for the phone and one for each page that a resource puts on objects (NuiBoards.h). The textures of those belong to the
// object and the game draws on them in every frame, so they are only painted then: nothing is written in one that the game gave back.
//
// Threads: Show, Paint and Hide, that of the scripts. Frame, the one that shows the frames. The barriers, any. No method of the game's
// lists is called with the lock taken.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d12.h>

#include "ScreenLook.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::screen {

inline constexpr uint32_t kLeastSide = 64, kMostSide = 2048;

/// The game keeps most of these textures in linear light and their format does not say so: with the colours of a page as they are, the
/// screen comes out washed out. In the others, that end in SRGB, the colours go as they are.
inline uint8_t Linear(uint8_t c) {
    static const std::array<uint8_t, 256> table = [] {
        std::array<uint8_t, 256> t{};
        for (int i = 0; i < 256; ++i) {
            const double v = i / 255.0;
            t[size_t(i)] = uint8_t(std::lround((v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4)) * 255.0));
        }
        return t;
    }();
    return table[c];
}

class GameScreen {
public:
    using Execute = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
    using Pixels = std::vector<uint32_t>;  // one row after another, 0xAABBGGRR

    static constexpr int kBoards = 4;

    /// That of the phone. They are for the process and for ever: the tables of Direct3D point here.
    static GameScreen& The() { return All()[0]; }
    /// Those of the objects, from 0.
    static GameScreen& Board(int i) { return All()[size_t(1 + i)]; }

    // ---- the thread of the scripts

    /// From now on, the texture of the game with these measures is ours to paint. False if they cannot be.
    /// @param raw its colours go as they are, although its format does not say it   @param ofGame the game draws on it by itself, and it is looked at once
    /// @param ofObject it goes away with its object, and there may be several: it is only painted when the game draws on it
    bool Show(uint32_t width, uint32_t height, bool raw = false, bool ofGame = false, bool ofObject = false) {
        if (width < kLeastSide || width > kMostSide || height < kLeastSide || height > kMostSide) return false;
        Hide();
        {
            std::lock_guard<std::mutex> lock(mu_);
            width_ = width;
            height_ = height;
            raw_ = raw;
            ofGame_ = ofGame;
            ofObject_ = ofObject;
            if (look_ != Look::Done || lookWidth_ != width || lookHeight_ != height) {
                box_ = {0, 0, width, height};
                if (look_ != Look::Taken) look_ = ofGame ? Look::Wanted : Look::Off;
            }
            picture_.reset();
            number_ = 0;
            count_ = Count{};
            others_ = {};
            tall_ = {};
            severalTall_ = false;
        }
        on_.store(true, std::memory_order_release);
        return true;
    }
    /// The colours as in a page. False if it has another size, because the texture is another one now.
    bool Paint(Pixels&& pixels) {
        auto made = std::make_shared<const Pixels>(std::move(pixels));
        std::lock_guard<std::mutex> lock(mu_);
        if (!on_.load(std::memory_order_relaxed) || made->size() != size_t(width_) * height_) return false;
        picture_ = std::move(made);
        ++number_;
        return true;
    }
    /// No picture: what the game draws from now on stays. The texture is still known.
    void Clear() {
        std::lock_guard<std::mutex> lock(mu_);
        picture_.reset();
        ready_ = -1;
        for (Room& r : rooms_) r.number = 0;
    }
    /// Before the script gives the texture back to the game.
    void Hide() {
        on_.store(false, std::memory_order_release);
        ID3D12Resource* gone = nullptr;
        {
            std::lock_guard<std::mutex> lock(mu_);
            gone = std::exchange(texture_, nullptr);
            known_.store(nullptr, std::memory_order_release);
            ready_ = -1;
            for (Room& r : rooms_) r.number = 0;
        }
        if (gone) gone->Release();
    }
    bool On() const { return on_.load(std::memory_order_acquire); }
    /// The part of the texture that the player sees.
    Box Part() { std::lock_guard<std::mutex> lock(mu_); return box_; }
    std::pair<uint32_t, uint32_t> Size() { std::lock_guard<std::mutex> lock(mu_); return {width_, height_}; }
    /// The texture is there, and the game uses it.
    bool There() { std::lock_guard<std::mutex> lock(mu_); return on_.load() && texture_ != nullptr; }
    /// The only texture with the shape of a phone on which the game draws, when the one that was asked for is not there.
    std::pair<uint32_t, uint32_t> Tall() { std::lock_guard<std::mutex> lock(mu_); return texture_ || severalTall_ ? std::pair<uint32_t, uint32_t>{} : std::pair<uint32_t, uint32_t>{tall_.width, tall_.height}; }
    /// What the game had drawn, once.
    std::string TakeLooked() { std::lock_guard<std::mutex> lock(mu_); return std::exchange(looked_, {}); }
    bool Is(uint32_t width, uint32_t height) { std::lock_guard<std::mutex> lock(mu_); return on_.load() && width_ == width && height_ == height; }

    /// What is known, in one line for the log and for the report of the laboratory.
    std::string State() {
        std::lock_guard<std::mutex> lock(mu_);
        char t[320];
        std::snprintf(t, sizeof(t), "%s %ux%u, texture %s, %u so far, layout %d, copies %u in its list + %u at the frame, pictures %u, lists %u, barriers %u%s%s",
            on_.load() ? "on" : "off", width_, height_, texture_ ? "found" : "not found", count_.taken, int(layout_), count_.inList, count_.atFrame, number_, count_.lists.load(),
            count_.barriers.load(), count_.why ? ", " : "", count_.why ? count_.why : "");
        std::string out = t;
        if (!texture_ && others_[0].width != 0) {
            out += ", others:";
            for (const Other& o : others_) if (o.width != 0) out += " " + std::to_string(o.width) + "x" + std::to_string(o.height) + "/" + std::to_string(int(o.format));
        }
        return out;
    }
    bool Found() { std::lock_guard<std::mutex> lock(mu_); return texture_ != nullptr && count_.inList + count_.atFrame != 0; }
    /// How many times the picture has gone into the texture.
    uint32_t Copies() { std::lock_guard<std::mutex> lock(mu_); return count_.inList + count_.atFrame; }

    // ---- who has the queue of the game in its hands

    /// The lists that the game gives to its queue are closed, and those have the common table.
    void Learn(UINT count, ID3D12CommandList* const* lists) {
        if (learned_.load(std::memory_order_relaxed) || lists == nullptr || !AnyOn()) return;
        for (UINT i = 0; i < count; ++i) {
            if (lists[i] == nullptr || lists[i]->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) continue;
            ID3D12GraphicsCommandList7* modern = nullptr;
            if (FAILED(lists[i]->QueryInterface(IID_PPV_ARGS(&modern))) || modern == nullptr) { WhyAll("the lists of the game have no modern barriers"); return; }
            std::lock_guard<std::mutex> lock(tables_);
            if (!learned_.load(std::memory_order_relaxed)) {
                // Whoever calls this plugin from those tables must find it there for ever.
                HMODULE me = nullptr;
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&GameScreen::OnReset), &me);
                void** table = *reinterpret_cast<void***>(modern);
                reset_ = reinterpret_cast<ResetFn>(table[kReset]);
                barrier_ = reinterpret_cast<BarrierFn>(table[kBarrier]);
                learned_.store(me != nullptr && Write(&table[kReset], reinterpret_cast<void*>(&GameScreen::OnReset)), std::memory_order_release);
                if (!learned_.load()) WhyAll("the table of the lists cannot be changed");
            }
            modern->Release();
            return;
        }
    }

    /// The one of the phone, or the one of an object.
    static bool AnyOn() { for (const GameScreen& s : All()) if (s.on_.load(std::memory_order_acquire)) return true; return false; }
    /// Just before the game shows a frame, with its queue.
    void Frame(ID3D12Device* device, ID3D12CommandQueue* queue, Execute execute) { for (GameScreen& s : All()) s.OneFrame(device, queue, execute); }

private:
    friend std::array<GameScreen, 1 + kBoards>;
    static std::array<GameScreen, 1 + kBoards>& All() { static std::array<GameScreen, 1 + kBoards>& all = *new std::array<GameScreen, 1 + kBoards>(); return all; }
    static void WhyAll(const char* text) { for (GameScreen& s : All()) if (s.On()) s.Why(text); }

    void OneFrame(ID3D12Device* device, ID3D12CommandQueue* queue, Execute execute) {
        const uint64_t now = frame_.fetch_add(1, std::memory_order_acq_rel) + 1;
        DropOld(now);
        if (!on_.load(std::memory_order_acquire)) LetRoomsGo(now);
        if (!on_.load(std::memory_order_acquire) || !device || !queue || !execute) return;
        if (device_ && device != device_) { Why("the game draws with another card now"); return; }
        device_ = device;
        std::shared_ptr<const Pixels> picture;
        uint32_t number = 0, width = 0, height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        bool raw = false;
        int room = -1;
        StepLook(device, now);
        {
            std::lock_guard<std::mutex> lock(mu_);
            width = width_; height = height_; format = format_; number = number_; raw = raw_ || keeps_;
            const bool newer = picture_ && (ready_ < 0 || rooms_[size_t(ready_)].number != number_ || rooms_[size_t(ready_)].format != format_);
            for (int i = 0; newer && i < int(rooms_.size()); ++i)
                if (i != ready_ && (rooms_[size_t(i)].used == 0 || now > rooms_[size_t(i)].used + kAgain)) { room = i; picture = picture_; break; }
        }
        if (room >= 0 && Fill(size_t(room), device, *picture, width, height, format, raw, now)) {
            std::lock_guard<std::mutex> lock(mu_);
            if (on_.load() && width == width_ && height == height_) { rooms_[size_t(room)].number = number; rooms_[size_t(room)].format = format; ready_ = room; }
        }
        // A texture that the game only reads.
        ID3D12Resource *texture = nullptr, *from = nullptr;
        D3D12_BARRIER_LAYOUT layout{};
        Turn& t = turns_[turn_];
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (!on_.load() || ofObject_ || !texture_ || ready_ < 0 || now < seen_ + kQuiet || rooms_[size_t(ready_)].number == copied_ || rooms_[size_t(ready_)].format != format_) return;
            if (t.fence != 0 && fence_->GetCompletedValue() < t.fence) return;
            texture = texture_;
            layout = layout_;
            from = rooms_[size_t(ready_)].buffer;
            rooms_[size_t(ready_)].used = now;
            copied_ = rooms_[size_t(ready_)].number;
            texture->AddRef();
            from->AddRef();
        }
        ID3D12GraphicsCommandList7* list = Open(t, device);
        if (list) {
            const D3D12_TEXTURE_BARRIER left{D3D12_BARRIER_SYNC_ALL, D3D12_BARRIER_SYNC_ALL, D3D12_BARRIER_ACCESS_COMMON, D3D12_BARRIER_ACCESS_COMMON, layout, layout, texture, {0xFFFFFFFFu, 0, 0, 0, 0, 0}, D3D12_TEXTURE_BARRIER_FLAG_NONE};
            Record(list, left, from, width, height, format);
            if (SUCCEEDED(list->Close())) {
                ID3D12CommandList* one[] = {list};
                execute(queue, 1, one);
                t.fence = ++fenceNumber_;
                queue->Signal(fence_, t.fence);
                turn_ = (turn_ + 1) % turns_.size();
                std::lock_guard<std::mutex> lock(mu_);
                ++count_.atFrame;
            }
        }
        from->Release();
        texture->Release();
    }

    using ResetFn = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList7*, ID3D12CommandAllocator*, ID3D12PipelineState*);
    using BarrierFn = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList7*, UINT32, const D3D12_BARRIER_GROUP*);
    static constexpr size_t kReset = 10, kBarrier = 80;  // places in the table of ID3D12GraphicsCommandList7
    static constexpr uint64_t kLate = 16;                // frames after which the card has surely finished with a picture
    static constexpr uint64_t kAgain = 5;                // frames after which a picture can be written over: at worst a line of the next one is seen
    static constexpr uint64_t kQuiet = 8;                // frames without a barrier: the game only reads the texture

    struct Room { ID3D12Resource* buffer = nullptr; uint8_t* memory = nullptr; uint64_t used = 0; uint32_t number = 0, width = 0, height = 0; DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; };
    struct Turn { ID3D12CommandAllocator* allocator = nullptr; ID3D12GraphicsCommandList7* list = nullptr; uint64_t fence = 0; };
    struct Other { uint32_t width = 0, height = 0; DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; };
    enum class Look : uint8_t { Off, Wanted, Ready, Taken, Done };
    struct Count {
        Count() = default;
        Count& operator=(const Count& o) { inList = o.inList; atFrame = o.atFrame; taken = o.taken; why = o.why; lists.store(0); barriers.store(0); return *this; }
        uint32_t inList = 0, atFrame = 0, taken = 0;
        std::atomic<uint32_t> lists{0}, barriers{0};
        const char* why = nullptr;
    };

    GameScreen() = default;

    static bool Write(void** place, void* value) noexcept {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(place, &m, sizeof(m)) || m.State != MEM_COMMIT) return false;
        if ((m.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) != 0) { InterlockedExchangePointer(place, value); return true; }
        DWORD before = 0, ignored = 0;
        if (!VirtualProtect(place, sizeof(void*), PAGE_READWRITE, &before)) return false;
        InterlockedExchangePointer(place, value);
        VirtualProtect(place, sizeof(void*), before, &ignored);
        return true;
    }
    void Why(const char* text) { std::lock_guard<std::mutex> lock(mu_); count_.why = text; }
    static UINT Pitch(uint32_t width) { return (width * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~UINT(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1); }
    /// The two families of four bytes, or unknown.
    static DXGI_FORMAT Family(DXGI_FORMAT f) {
        switch (f) {
            case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
            case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
            default: return DXGI_FORMAT_UNKNOWN;
        }
    }

    // ---- what is in the tables of Direct3D

    static HRESULT STDMETHODCALLTYPE OnReset(ID3D12GraphicsCommandList7* list, ID3D12CommandAllocator* allocator, ID3D12PipelineState* state) {
        const HRESULT hr = reset_(list, allocator, state);
        if (SUCCEEDED(hr) && AnyOn()) {
            void** table = *reinterpret_cast<void***>(list);
            if (table[kBarrier] == reinterpret_cast<void*>(barrier_)) {
                if (Write(&table[kBarrier], reinterpret_cast<void*>(&GameScreen::OnBarrier)))
                    for (GameScreen& s : All()) if (s.On()) s.count_.lists.fetch_add(1, std::memory_order_relaxed);
            } else if (table[kBarrier] != reinterpret_cast<void*>(&GameScreen::OnBarrier)) WhyAll("another list has other barriers");
        }
        return hr;
    }
    static void STDMETHODCALLTYPE OnBarrier(ID3D12GraphicsCommandList7* list, UINT32 count, const D3D12_BARRIER_GROUP* groups) {
        barrier_(list, count, groups);
        if (Copying()) return;
        std::array<GameScreen*, 1 + kBoards> on;
        size_t n = 0;
        for (GameScreen& s : All()) if (s.on_.load(std::memory_order_acquire)) { s.count_.barriers.fetch_add(1, std::memory_order_relaxed); on[n++] = &s; }
        if (n == 0) return;
        for (UINT32 g = 0; g < count; ++g) {
            if (groups[g].Type != D3D12_BARRIER_TYPE_TEXTURE) continue;
            for (UINT32 i = 0; i < groups[g].NumBarriers; ++i) {
                Measures measures;
                for (size_t k = 0; k < n; ++k) on[k]->Seen(list, groups[g].pTextureBarriers[i], measures);
            }
        }
    }
    /// What a texture says of itself, asked once for all.
    struct Measures {
        const D3D12_RESOURCE_DESC& Of(ID3D12Resource* it) { if (!known) { d = it->GetDesc(); known = true; } return d; }
        D3D12_RESOURCE_DESC d{};
        bool known = false;
    };
    static bool& Copying() { thread_local bool now = false; return now; }

    void Seen(ID3D12GraphicsCommandList7* list, const D3D12_TEXTURE_BARRIER& b, Measures& measures) {
        ID3D12Resource* const it = b.pResource;
        if (!it || b.LayoutAfter == D3D12_BARRIER_LAYOUT_UNDEFINED) return;
        const bool drawn = b.LayoutBefore == D3D12_BARRIER_LAYOUT_RENDER_TARGET && b.LayoutAfter != D3D12_BARRIER_LAYOUT_RENDER_TARGET;
        ID3D12Resource* const known = known_.load(std::memory_order_acquire);
        if (it != known) {
            // While there is none, any barrier will do. Afterwards, only another one on which the game draws: it made it again.
            if ((known && !drawn) || !Take(it, measures.Of(it), drawn)) return;
        }
        ID3D12Resource *from = nullptr, *before = nullptr;
        uint32_t width = 0, height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (!on_.load() || texture_ != it) return;
            const uint64_t now = frame_.load(std::memory_order_acquire);
            layout_ = b.LayoutAfter;
            seen_ = now;
            if (!drawn || ready_ < 0 || rooms_[size_t(ready_)].format != format_ || list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
            Room& r = rooms_[size_t(ready_)];
            from = r.buffer;
            from->AddRef();
            r.used = now;
            copied_ = r.number;
            width = width_; height = height_; format = format_;
            ++count_.inList;
            if (look_ == Look::Ready) { look_ = Look::Taken; lookAt_ = now; before = lookRoom_; before->AddRef(); }
        }
        if (before) { Record(list, b, before, width, height, format, true); before->Release(); }
        Record(list, b, from, width, height, format);
        from->Release();
    }

    /// With the shape of the screen of a phone. With the lock.
    void SeeTall(const D3D12_RESOURCE_DESC& d) {
        const uint64_t w = d.Width, h = d.Height;
        const auto is = [&](uint64_t a, uint64_t b) { const uint64_t x = w * b, y = h * a; return (x > y ? x - y : y - x) * 64 < y; };
        if (w < 256 || h > kMostSide || Family(d.Format) == DXGI_FORMAT_UNKNOWN || d.MipLevels != 1 || (d.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) == 0 || (!is(1, 2) && !is(9, 16))) return;
        if (tall_.width != 0 && (tall_.width != w || tall_.height != h)) severalTall_ = true;
        tall_ = {uint32_t(w), d.Height, d.Format};
    }

    /// Whether it is the texture that is looked for. If it is, it is kept.
    bool Take(ID3D12Resource* it, const D3D12_RESOURCE_DESC& d, bool drawn) {
        if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D) return false;
        ID3D12Resource* before = nullptr;
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (!on_.load()) return false;
            if (d.Width != width_ || d.Height != height_) {
                if (ofGame_ && drawn && !texture_) SeeTall(d);
                if (d.Width == height_ && d.Height == width_) count_.why = "there is one with the sides the other way round";
                if (drawn && !texture_) {
                    const Other o{uint32_t(d.Width), d.Height, d.Format};
                    if (std::none_of(others_.begin(), others_.end(), [&](const Other& x) { return x.width == o.width && x.height == o.height && x.format == o.format; })) others_[otherAt_++ % others_.size()] = o;
                }
                return false;
            }
            if (ofGame_ && (d.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) == 0) return false;  // a picture that happens to have that size
            if (Family(d.Format) == DXGI_FORMAT_UNKNOWN || d.MipLevels != 1 || d.DepthOrArraySize != 1 || d.SampleDesc.Count != 1) { count_.why = "there is one of that size, but of another kind"; return false; }
            before = texture_;
            it->AddRef();
            texture_ = it;
            format_ = Family(d.Format);
            keeps_ = d.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || d.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
            copied_ = 0;
            ++count_.taken;
            known_.store(it, std::memory_order_release);
        }
        if (before) before->Release();
        return true;
    }

    /// The copy, between two barriers that leave the texture as whoever made `left` wanted it. `back`: from the texture to the memory.
    static void Record(ID3D12GraphicsCommandList7* list, const D3D12_TEXTURE_BARRIER& left, ID3D12Resource* memory, uint32_t width, uint32_t height, DXGI_FORMAT format, bool back = false) {
        Copying() = true;
        // If the game does not use it any more in these orders it says that nobody has to wait. The copy does.
        const D3D12_BARRIER_SYNC after = left.SyncAfter == D3D12_BARRIER_SYNC_NONE ? D3D12_BARRIER_SYNC_ALL : left.SyncAfter;
        const D3D12_BARRIER_ACCESS access = left.AccessAfter == D3D12_BARRIER_ACCESS_NO_ACCESS ? D3D12_BARRIER_ACCESS_COMMON : left.AccessAfter;
        const D3D12_BARRIER_ACCESS ours = back ? D3D12_BARRIER_ACCESS_COPY_SOURCE : D3D12_BARRIER_ACCESS_COPY_DEST;
        const D3D12_BARRIER_LAYOUT layout = back ? D3D12_BARRIER_LAYOUT_COPY_SOURCE : D3D12_BARRIER_LAYOUT_COPY_DEST;
        D3D12_TEXTURE_BARRIER b{after, D3D12_BARRIER_SYNC_COPY, access, ours, left.LayoutAfter, layout, left.pResource, left.Subresources, D3D12_TEXTURE_BARRIER_FLAG_NONE};
        D3D12_BARRIER_GROUP g{D3D12_BARRIER_TYPE_TEXTURE, 1, {}};
        g.pTextureBarriers = &b;
        list->Barrier(1, &g);
        D3D12_TEXTURE_COPY_LOCATION texture{left.pResource, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, rows{};
        rows.pResource = memory;
        rows.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        rows.PlacedFootprint.Footprint = {format, width, height, 1, Pitch(width)};
        list->CopyTextureRegion(back ? &rows : &texture, 0, 0, 0, back ? &texture : &rows, nullptr);
        b = {D3D12_BARRIER_SYNC_COPY, back ? after : left.SyncAfter, ours, back ? access : left.AccessAfter, layout, left.LayoutAfter, left.pResource, left.Subresources, D3D12_TEXTURE_BARRIER_FLAG_NONE};
        list->Barrier(1, &g);
        Copying() = false;
    }

    // ---- only the thread that shows the frames

    /// The room for what the game had drawn, and later what is in it.
    void StepLook(ID3D12Device* device, uint64_t now) {
        uint32_t width = 0, height = 0;
        bool make = false;
        ID3D12Resource* done = nullptr;
        {
            std::lock_guard<std::mutex> lock(mu_);
            width = width_;
            height = height_;
            make = look_ == Look::Wanted && texture_ != nullptr;
            if (look_ == Look::Taken && now > lookAt_ + kLate) { done = std::exchange(lookRoom_, nullptr); width = lookWidth_; height = lookHeight_; }
        }
        if (make) {
            const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
            const D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_BUFFER, 0, UINT64(Pitch(width)) * height, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
            ID3D12Resource* room = nullptr;
            const bool good = SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&room)));
            std::lock_guard<std::mutex> lock(mu_);
            if (lookRoom_) old_.push_back({lookRoom_, now});
            lookRoom_ = room;
            lookWidth_ = width;
            lookHeight_ = height;
            look_ = !good ? Look::Off : width == width_ && height == height_ ? Look::Ready : Look::Wanted;
        }
        if (!done) return;
        uint8_t* memory = nullptr;
        Looked l;
        if (SUCCEEDED(done->Map(0, nullptr, reinterpret_cast<void**>(&memory)))) {
            l = LookAt(memory, Pitch(width), width, height);
            const D3D12_RANGE none{0, 0};
            done->Unmap(0, &none);
        }
        done->Release();
        std::lock_guard<std::mutex> lock(mu_);
        look_ = Look::Done;
        looked_ = l.text;
        if (width == width_ && height == height_ && !l.text.empty()) box_ = l.box;
    }

    bool Fill(size_t at, ID3D12Device* device, const Pixels& picture, uint32_t width, uint32_t height, DXGI_FORMAT format, bool raw, uint64_t now) {
        Room r;
        { std::lock_guard<std::mutex> lock(mu_); r = rooms_[at]; }
        if (r.width != width || r.height != height) {
            if (r.buffer) old_.push_back({r.buffer, now});
            r = Room{};
            const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
            const D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_BUFFER, 0, UINT64(Pitch(width)) * height, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
            const D3D12_RANGE none{0, 0};
            if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&r.buffer))) ||
                FAILED(r.buffer->Map(0, &none, reinterpret_cast<void**>(&r.memory)))) {
                if (r.buffer) r.buffer->Release();
                r = Room{};
                Why("there is no memory for the picture");
            } else { r.width = width; r.height = height; }
            std::lock_guard<std::mutex> lock(mu_);
            rooms_[at] = r;
        }
        if (!r.memory) return false;
        // This memory is slow to read: each row is made in the common one, and only written there.
        row_.resize(width);
        for (uint32_t y = 0; y < height; ++y) {
            const uint32_t* line = picture.data() + size_t(y) * width;
            if (!raw) {
                for (uint32_t x = 0; x < width; ++x) row_[x] = 0xFF000000u | uint32_t(Linear(uint8_t(line[x]))) | uint32_t(Linear(uint8_t(line[x] >> 8))) << 8 | uint32_t(Linear(uint8_t(line[x] >> 16))) << 16;
                line = row_.data();
            }
            if (format == DXGI_FORMAT_B8G8R8A8_UNORM) {
                for (uint32_t x = 0; x < width; ++x) row_[x] = (line[x] & 0xFF00FF00u) | (line[x] & 0xFFu) << 16 | (line[x] >> 16 & 0xFFu);
                line = row_.data();
            }
            std::memcpy(r.memory + size_t(y) * Pitch(width), line, size_t(width) * 4);
        }
        return true;
    }
    ID3D12GraphicsCommandList7* Open(Turn& t, ID3D12Device* device) {
        if (!fence_ && FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))) return nullptr;
        if (!t.allocator && FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&t.allocator)))) return nullptr;
        t.allocator->Reset();
        if (t.list) return SUCCEEDED(t.list->Reset(t.allocator, nullptr)) ? t.list : nullptr;
        return SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, t.allocator, nullptr, IID_PPV_ARGS(&t.list))) ? t.list : nullptr;
    }
    /// Those of an object are not kept for the next one: they are many megabytes.
    void LetRoomsGo(uint64_t now) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!ofObject_ || on_.load()) return;
        for (Room& r : rooms_) { if (r.buffer) old_.push_back({r.buffer, now}); r = Room{}; }
        ofObject_ = false;
    }
    void DropOld(uint64_t now) {
        for (size_t i = old_.size(); i-- > 0;)
            if (now > old_[i].second + kLate * 4) { old_[i].first->Release(); old_.erase(old_.begin() + ptrdiff_t(i)); }
    }

    // The tables of Direct3D are the same for all.
    static inline std::atomic<bool> learned_{false};
    static inline std::mutex tables_;
    static inline ResetFn reset_ = nullptr;
    static inline BarrierFn barrier_ = nullptr;

    std::atomic<bool> on_{false};
    std::atomic<uint64_t> frame_{0};
    std::atomic<ID3D12Resource*> known_{nullptr};  // the same as texture_, to compare without the lock

    std::mutex mu_;  // all of this
    uint32_t width_ = 0, height_ = 0, number_ = 0, copied_ = 0;
    std::shared_ptr<const Pixels> picture_;
    ID3D12Resource* texture_ = nullptr;  // with a reference of ours
    DXGI_FORMAT format_ = DXGI_FORMAT_R8G8B8A8_UNORM;
    bool raw_ = false, keeps_ = false, ofGame_ = false, ofObject_ = false;  // keeps_: the format says that its colours go as they are
    D3D12_BARRIER_LAYOUT layout_ = D3D12_BARRIER_LAYOUT_COMMON;
    uint64_t seen_ = 0;
    std::array<Room, 8> rooms_{};  // a new picture in each frame, with the ones that the card still reads
    int ready_ = -1;
    Count count_;
    std::array<Other, 12> others_{};
    size_t otherAt_ = 0;
    Other tall_;
    bool severalTall_ = false;
    Look look_ = Look::Off;
    uint64_t lookAt_ = 0;
    uint32_t lookWidth_ = 0, lookHeight_ = 0;
    ID3D12Resource* lookRoom_ = nullptr;
    std::string looked_;
    Box box_;

    // Only the thread that shows the frames.
    std::vector<std::pair<ID3D12Resource*, uint64_t>> old_;
    std::vector<uint32_t> row_;
    std::array<Turn, 3> turns_{};
    size_t turn_ = 0;
    ID3D12Device* device_ = nullptr;  // to compare
    ID3D12Fence* fence_ = nullptr;
    uint64_t fenceNumber_ = 0;
};

}  // namespace scarlett::screen
