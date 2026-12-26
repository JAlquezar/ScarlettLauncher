// SPDX-License-Identifier: Apache-2.0
// Paints the shapes of the scripts in the picture of the plugin: blue, green, red and how much it covers, already multiplied.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "ScriptDraw.h"

#include <map>
#include <vector>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

namespace scarlett::script {

class ShapePainter {
public:
    ShapePainter() = default;
    ShapePainter(const ShapePainter&) = delete;
    ShapePainter& operator=(const ShapePainter&) = delete;
    ~ShapePainter() {
        if (dc_) SelectObject(dc_, GetStockObject(SYSTEM_FONT));
        for (const auto& f : fonts_) DeleteObject(f.second);
        if (dib_) { SelectObject(dc_, old_); DeleteObject(dib_); }
        if (dc_) DeleteDC(dc_);
    }

    void Paint(uint32_t* to, int width, int height, const std::vector<Shape>& shapes) {
        for (const Shape& shape : shapes) {
            const Shape s = OnScreen(shape, height);
            const uint32_t cover = uint32_t((std::max)(0.0f, (std::min)(1.0f, s.alpha)) * 255.0f + 0.5f);
            if (cover == 0) continue;
            if (s.kind == Shape::Text) { Write(to, width, height, s, cover); continue; }
            const float slant = s.kind == Shape::Slanted && s.w > s.h * 0.5f ? s.h * 0.35f : 0.0f;
            const int top = Pixel(s.y), bottom = Pixel(s.y + s.h);
            for (int y = (std::max)(0, top); y < (std::min)(height, bottom); ++y) {
                const float cut = slant * float(y - top) / float((std::max)(1, bottom - top));
                const int end = (std::min)(width, Pixel(s.x + s.w - cut));
                for (int x = (std::max)(0, Pixel(s.x)); x < end; ++x) Blend(to[size_t(y) * size_t(width) + size_t(x)], s.colour, cover);
            }
        }
    }

private:
    static int Pixel(float v) { return int(std::floor(v + 0.5f)); }
    static void Blend(uint32_t& p, uint32_t colour, uint32_t cover) {
        const uint32_t rest = 255 - cover;
        const auto part = [&](int shift) { return ((colour >> shift & 0xFF) * cover + (p >> shift & 0xFF) * rest + 127) / 255 << shift; };
        p = part(0) | part(8) | part(16) | (cover + ((p >> 24) * rest + 127) / 255) << 24;
    }

    HFONT Font(int pixels) {
        const auto it = fonts_.find(pixels);
        if (it != fonts_.end()) return it->second;
        if (fonts_.size() >= 24) {  // a script that makes its letters grow little by little would fill the system
            SelectObject(dc_, GetStockObject(SYSTEM_FONT));
            for (const auto& f : fonts_) DeleteObject(f.second);
            fonts_.clear();
        }
        return fonts_[pixels] = CreateFontW(-pixels, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }

    void Write(uint32_t* to, int width, int height, const Shape& s, uint32_t cover) {
        if (!dc_ && !(dc_ = CreateCompatibleDC(nullptr))) return;
        std::wstring text(s.text.size(), L'\0');
        text.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, s.text.data(), int(s.text.size()), &text[0], int(text.size()))));
        if (text.empty()) return;
        SelectObject(dc_, Font((std::max)(4, Pixel(s.h))));
        RECT box{};
        DrawTextW(dc_, text.c_str(), int(text.size()), &box, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        const int w = (std::min)(int(box.right) + 2, width), h = (std::min)(int(box.bottom) + 2, height);
        if (w <= 2 || h <= 2 || !Room(w, h)) return;
        for (int y = 0; y < h; ++y) std::fill_n(bits_ + size_t(y) * size_t(roomW_), w, 0u);
        SetBkMode(dc_, TRANSPARENT);
        SetTextColor(dc_, RGB(255, 255, 255));
        RECT all{0, 0, w, h};
        DrawTextW(dc_, text.c_str(), int(text.size()), &all, DT_SINGLELINE | DT_NOPREFIX);
        GdiFlush();
        const int left = Pixel(s.x) - (s.align == 0 ? 0 : s.align == 1 ? (w - 2) / 2 : w - 2), top = Pixel(s.y);
        for (int y = (std::max)(0, -top); y < h && top + y < height; ++y)
            for (int x = (std::max)(0, -left); x < w && left + x < width; ++x) {
                const uint32_t ink = bits_[size_t(y) * size_t(roomW_) + size_t(x)] >> 8 & 0xFF;
                if (ink > 8) Blend(to[size_t(top + y) * size_t(width) + size_t(left + x)], s.colour, ink * cover / 255);
            }
    }
    bool Room(int w, int h) {
        if (dib_ && w <= roomW_ && h <= roomH_) return true;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = roomW_ = (std::max)(roomW_, w);
        info.bmiHeader.biHeight = -(roomH_ = (std::max)(roomH_, h));
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        const HBITMAP dib = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib) return false;
        const HGDIOBJ before = SelectObject(dc_, dib);
        if (dib_) DeleteObject(dib_); else old_ = before;
        dib_ = dib;
        bits_ = static_cast<uint32_t*>(bits);
        return true;
    }

    HDC dc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HGDIOBJ old_ = nullptr;
    uint32_t* bits_ = nullptr;
    int roomW_ = 640, roomH_ = 64;
    std::map<int, HFONT> fonts_;
};

}  // namespace scarlett::script
