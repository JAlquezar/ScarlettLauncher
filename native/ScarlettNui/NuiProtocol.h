// SPDX-License-Identifier: Apache-2.0
// What the plugin and ScarlettNui.exe tell each other. Both sides include this file: there is no second copy of it.
// Messages go through two pipes that the child inherits: nobody else can open them. The picture goes through memory
// that both share, made by the plugin and handed to the child.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>

#include "../ScarlettNet/MsgPack.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::nui {

using mp::Bytes;

constexpr uint32_t kProtocol = 1;
constexpr uint32_t kMaxFrame = 32u << 20;
constexpr int kMaxSide = 7680;

/// A page is named as its resource. The loading screen of a resource is another page of the same origin, with this behind.
constexpr const char* kLoadingMark = "#loading";
/// And each page that a resource puts on an object, with a figure after the mark. Those live in another process (NuiBoards.h).
constexpr const char* kBoardMark = "#board";
inline std::string ResourceOf(const std::string& page) { return page.substr(0, page.find('#')); }

/// Each one is a MessagePack list, in the order that its line says.
enum class ToPages : uint8_t {
    Size = 1,  // width, height, handle of the shared memory, handle of the event that says "new picture"
    Open,      // page name, page, layer, [[path, sha, bytes, script]...], JSON that the page finds at its beginning or "", [hosts that it declares]
    Close,     // page name
    Say,       // page name, JSON
    Focus,     // resource or "", keyboard, pointer
    Key,       // message of Windows, wParam, lParam, modifiers
    Mouse,     // message of Windows, buttons, data, x, y
    Answer,    // number of the call, status, headers, body
    Layer,     // resource, layer
    Shown,     // whether the pages are drawn at all
    Links,     // whether a page may open the browser
    Network,   // whether the home of the player is closed to the pages, address of the server in numbers or "", port where it answers the web
    Rest,      // whether a page that shows nothing may stop painting
    Place,     // page, left and top of its place in the picture, width and height of that place, width and height that the page believes it has
    Letters,   // how big the player wants the letters of the pages, in hundredths
};

enum class ToGame : uint8_t {
    Ready = 1,  // protocol, version of WebView2, what else this program can say (since Launcher v2.12.0)
    Call,       // number, resource, name, method, headers, body
    Log,        // level, resource or "", text
    Pointer,    // the cursor of Windows that the page wants, 0 for none
    Loaded,     // resource, whether it loaded
    Failed,     // text: this process cannot draw pages and is about to end
    Writing,    // page, whether the player has the cursor of a text in it
    Empty,      // page, whether nothing of it is seen
};
/// The third part of Ready. The plugin and this program may be of different days: what one does not know, it does not use.
constexpr int64_t kTellsWriting = 1;

/// Modifiers of a key.
enum : uint32_t { kShift = 1, kCtrl = 2, kAlt = 4, kCaps = 8 };

inline bool WriteAll(HANDLE pipe, const void* data, size_t size) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    while (size > 0) {
        DWORD done = 0;
        if (!WriteFile(pipe, p, DWORD((std::min)(size, size_t(1) << 20)), &done, nullptr) || done == 0) return false;
        p += done;
        size -= done;
    }
    return true;
}
inline bool ReadAll(HANDLE pipe, void* data, size_t size) {
    uint8_t* p = static_cast<uint8_t*>(data);
    while (size > 0) {
        DWORD done = 0;
        if (!ReadFile(pipe, p, DWORD((std::min)(size, size_t(1) << 20)), &done, nullptr) || done == 0) return false;
        p += done;
        size -= done;
    }
    return true;
}

template <typename Kind>
Bytes Frame(Kind kind, const mp::Writer& body) {
    const Bytes& b = body.Data();
    Bytes out(5 + b.size());
    const uint32_t size = uint32_t(b.size());
    std::memcpy(out.data(), &size, 4);
    out[4] = uint8_t(kind);
    if (size != 0) std::memcpy(out.data() + 5, b.data(), size);
    return out;
}
inline bool ReadFrame(HANDLE pipe, uint8_t& kind, Bytes& body) {
    uint8_t head[5];
    if (!ReadAll(pipe, head, sizeof(head))) return false;
    uint32_t size = 0;
    std::memcpy(&size, head, 4);
    if (size > kMaxFrame) return false;
    kind = head[4];
    body.resize(size);
    return size == 0 || ReadAll(pipe, body.data(), size);
}

// ---------------------------------------------------------------- the picture

/// Three pictures of the same size. The writer owns one, the reader owns another, and the third changes hands in one
/// atomic step, so nobody ever waits and nobody sees half a picture. The picture is BGRA with premultiplied alpha.
/// Every strip of rows carries the number of the last picture that changed it: a reader that skipped some pictures
/// compares numbers and copies only what is new for it.
constexpr uint32_t kPictureMark = 0x31494E53;  // "SNI1"
constexpr uint32_t kStripRows = 32;
constexpr uint32_t kMaxStrips = kMaxSide / kStripRows;
constexpr uint32_t kFreshBit = 4;
constexpr size_t kPictureHead = 4096;

struct PictureHead {
    uint32_t mark, width, height, stride;
    volatile LONG spare;       // the slot that nobody owns, and whether it is new for the reader
    uint32_t pad[3];
    struct Slot { uint32_t number; uint32_t strips[kMaxStrips]; } slot[3];
};
static_assert(sizeof(PictureHead) <= kPictureHead);

inline size_t PictureBytes(uint32_t width, uint32_t height) { return kPictureHead + size_t(3) * width * height * 4; }
inline uint32_t StripsOf(uint32_t height) { return (height + kStripRows - 1) / kStripRows; }
inline uint8_t* SlotPixels(PictureHead* h, uint32_t slot) { return reinterpret_cast<uint8_t*>(h) + kPictureHead + size_t(slot) * h->stride * h->height; }

inline void FormatPicture(void* memory, uint32_t width, uint32_t height) {
    auto* h = static_cast<PictureHead*>(memory);
    std::memset(h, 0, kPictureHead);
    h->width = width;
    h->height = height;
    h->stride = width * 4;
    h->spare = 1;
    h->mark = kPictureMark;
}

class PictureWriter {
public:
    void Attach(PictureHead* h) { h_ = h; own_ = 0; number_ = 0; whole_ = true; last_.assign(h ? size_t(h->stride) * h->height : 0, 0); strips_.fill(0); }
    bool Attached() const { return h_ != nullptr; }
    /// False when it is the same picture as before.
    bool Publish(const uint8_t* pixels, size_t pitch) {
        const uint32_t strips = StripsOf(h_->height), number = number_ + 1;
        bool changed = false;
        for (uint32_t s = 0; s < strips; ++s) {
            const uint32_t from = s * kStripRows, to = (std::min)(h_->height, from + kStripRows);
            bool differs = whole_;
            for (uint32_t y = from; y < to && !differs; ++y) differs = std::memcmp(&last_[size_t(y) * h_->stride], pixels + y * pitch, h_->stride) != 0;
            if (!differs) continue;
            changed = true;
            strips_[s] = number;
            for (uint32_t y = from; y < to; ++y) std::memcpy(&last_[size_t(y) * h_->stride], pixels + y * pitch, h_->stride);
        }
        if (!changed) return false;
        whole_ = false;
        number_ = number;
        PictureHead::Slot& mine = h_->slot[own_];
        uint8_t* to = SlotPixels(h_, own_);
        for (uint32_t s = 0; s < strips; ++s) {
            if (mine.number != 0 && strips_[s] <= mine.number) continue;  // this slot already had it
            const size_t from = size_t(s) * kStripRows * h_->stride, end = size_t((std::min)(h_->height, (s + 1) * kStripRows)) * h_->stride;
            std::memcpy(to + from, &last_[from], end - from);
        }
        std::copy(strips_.begin(), strips_.begin() + strips, mine.strips);
        mine.number = number;
        own_ = uint32_t(InterlockedExchange(&h_->spare, LONG(own_ | kFreshBit))) & 3;
        return true;
    }

private:
    PictureHead* h_ = nullptr;
    uint32_t own_ = 0, number_ = 0;
    bool whole_ = true;
    Bytes last_;
    std::array<uint32_t, kMaxStrips> strips_{};
};

class PictureReader {
public:
    void Attach(PictureHead* h) { h_ = h; own_ = 2; }
    bool Attached() const { return h_ != nullptr; }
    const PictureHead* Head() const { return h_; }
    /// Takes the newest picture. False when there is nothing newer than the one that it has.
    bool Take() {
        if (!h_ || (h_->spare & kFreshBit) == 0) return false;
        own_ = uint32_t(InterlockedExchange(&h_->spare, LONG(own_))) & 3;
        return true;
    }
    uint32_t Number() const { return h_->slot[own_].number; }
    bool StripIsNew(uint32_t strip, uint32_t seen) const { return h_->slot[own_].strips[strip] > seen; }
    const uint8_t* Pixels() const { return SlotPixels(h_, own_); }

private:
    PictureHead* h_ = nullptr;
    uint32_t own_ = 2;
};

}  // namespace scarlett::nui
