// SPDX-License-Identifier: Apache-2.0
// A picture to look at a screen inside of the game for the first time. It says whether it is upside down or in a mirror (letters and
// numbers in the corners), whether something is cut off (the frame), whether the colours are right (the bars), whether it is alive (the
// line that the script writes), and how small a text can be and still be read.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace scarlett::screen {

/// One row after another, 0xAABBGGRR. Empty if Windows does not let draw.
inline std::vector<uint32_t> TestCard(uint32_t width, uint32_t height, const std::wstring& line) {
    std::vector<uint32_t> out;
    const HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return out;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(width), -LONG(height), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    uint32_t* bits = nullptr;
    const HBITMAP picture = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    if (!picture || !bits) { if (picture) DeleteObject(picture); DeleteDC(dc); return out; }
    const HGDIOBJ before = SelectObject(dc, picture);
    SetBkMode(dc, TRANSPARENT);
    const int w = int(width), h = int(height), unit = (std::max)(1, (std::min)(w, h) / 100);
    const auto box = [&](int x0, int y0, int x1, int y1, COLORREF c) {
        const RECT r{x0, y0, x1, y1};
        SetDCBrushColor(dc, c);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    };
    const auto text = [&](const std::wstring& t, int y, int pixels, COLORREF c, UINT align, int side) {
        const HFONT font = CreateFontW(-pixels, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        const HGDIOBJ old = SelectObject(dc, font);
        RECT r{side, y, w - side, y + pixels * 2};
        SetTextColor(dc, c);
        DrawTextW(dc, t.c_str(), int(t.size()), &r, align | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
        SelectObject(dc, old);
        DeleteObject(font);
    };
    const COLORREF paper = RGB(24, 30, 44), ink = RGB(242, 244, 248), red = RGB(226, 59, 78);
    box(0, 0, w, h, red);
    box(unit * 2, unit * 2, w - unit * 2, h - unit * 2, paper);
    const int corner = unit * 14, edge = unit * 6;
    text(L"1", edge, corner, ink, DT_LEFT, edge);
    text(L"2", edge, corner, ink, DT_RIGHT, edge);
    text(L"3", h - edge - corner - corner / 3, corner, ink, DT_LEFT, edge);
    text(L"4", h - edge - corner - corner / 3, corner, ink, DT_RIGHT, edge);
    text(L"SCARLETT", h * 16 / 100, unit * 15, ink, DT_CENTER, 0);
    text(line, h * 26 / 100, unit * 26, red, DT_CENTER, 0);
    const COLORREF bars[] = {RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 255), RGB(128, 128, 128), RGB(0, 0, 0)};
    const int from = unit * 8, wide = (w - from * 2) / int(std::size(bars));
    for (int i = 0; i < int(std::size(bars)); ++i) box(from + wide * i, h * 46 / 100, from + wide * (i + 1), h * 54 / 100, bars[i]);
    int y = h * 57 / 100;
    for (const int pixels : {48, 36, 28, 22, 16}) {
        text(std::to_wstring(pixels) + L" Vice City 0123", y, pixels, ink, DT_CENTER, 0);
        y += pixels * 3 / 2;
    }
    GdiFlush();
    out.resize(size_t(width) * height);
    for (size_t i = 0; i < out.size(); ++i) out[i] = 0xFF000000u | (bits[i] & 0xFF00u) | (bits[i] & 0xFFu) << 16 | (bits[i] >> 16 & 0xFFu);
    SelectObject(dc, before);
    DeleteObject(picture);
    DeleteDC(dc);
    return out;
}

}  // namespace scarlett::screen
