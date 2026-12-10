// SPDX-License-Identifier: Apache-2.0
// Clean-room transparent Win32 layered overlay for floating 3D nametags & health bars.
#pragma once

#include <windows.h>

#include "NativeI18n.h"
#include "GamepadInput.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace scarlett::ui {

enum class EventKind {
    Info,
    Join,
    Leave,
    Kill,
    Chat,
    Wanted,
    Server,
};

struct FeedEntry {
    EventKind kind = EventKind::Info;
    std::string text;
    ULONGLONG expiryMs = 0;
};

struct ScoreboardRow {
    std::string name;
    std::string detail;
    int32_t wantedLevel = 0;
    bool isSelf = false;
    bool isBot = false;
    bool dead = false;
};

enum class CharActionKind {
    PresetModel,
    CloneNearbyCitizen,
    RestoreJason,
};

struct CharActionRequest {
    CharActionKind kind = CharActionKind::PresetModel;
    uint64_t modelHash = 0;
    std::string label;
};

enum class ShopActionKind {
    BuyOrSpawnVehicle,
    BuyConsumable,
    BankDeposit,
    BankWithdraw,
    TeleportSavedPos,
};

struct ShopActionRequest {
    ShopActionKind kind = ShopActionKind::BuyOrSpawnVehicle;
    std::string itemId;
    std::string label;
    int64_t amount = 0;
};

struct InputBinds {
    int vkChat = 'T';
    int vkScoreboard = VK_F9;
    int vkCharacter = VK_F7;
    int vkShop = VK_F6;
    uint32_t padChat = scarlett::input::PadLB | scarlett::input::PadDpadUp;
    uint32_t padScoreboard = scarlett::input::PadLB | scarlett::input::PadDpadDown;
    uint32_t padCharacter = scarlett::input::PadRB | scarlett::input::PadDpadRight;
    uint32_t padShop = scarlett::input::PadRB | scarlett::input::PadDpadLeft;
    std::string keyChatLabel = "T";
    std::string keyScoreboardLabel = "F9";
    std::string keyCharacterLabel = "F7";
    std::string keyShopLabel = "F6";
};

struct NametagItem {
    std::string label;
    float normX = 0.0f;
    float normY = 0.0f;
    float distMeters = 0.0f;
    float healthPct = 1.0f;
    bool dead = false;
};

class NametagOverlay {
public:
    NametagOverlay() = default;
    ~NametagOverlay() { Stop(); }

    NametagOverlay(const NametagOverlay&) = delete;
    NametagOverlay& operator=(const NametagOverlay&) = delete;

    void Start() {
        if (running_.exchange(true)) return;
        {
            std::lock_guard<std::mutex> lock(mu_);
            startMs_ = GetTickCount64();
            loggedFirstRender_ = false;
            loggedNoHwnd_ = false;
        }
        thread_ = CreateThread(nullptr, 0, ThreadEntry, this, 0, &threadId_);
        if (!thread_) {
            running_.store(false);
        }
    }

    void Update(std::vector<NametagItem> items) {
        std::lock_guard<std::mutex> lock(mu_);
        items_ = std::move(items);
    }

    void ShowToast(const std::string& text, ULONGLONG durationMs = 4500) {
        if (text.empty()) return;
        std::lock_guard<std::mutex> lock(mu_);
        toastText_ = text;
        toastExpiryMs_ = GetTickCount64() + durationMs;
    }

    void PushEvent(EventKind kind, const std::string& text, ULONGLONG durationMs = 7500) {
        if (text.empty()) return;
        std::lock_guard<std::mutex> lock(mu_);
        FeedEntry entry{kind, text, GetTickCount64() + durationMs};
        feed_.push_back(std::move(entry));
        if (feed_.size() > 6) {
            feed_.erase(feed_.begin(), feed_.begin() + (feed_.size() - 6));
        }
    }

    void UpdateScoreboard(std::vector<ScoreboardRow> rows, const std::string& serverTitle) {
        std::lock_guard<std::mutex> lock(mu_);
        scoreboardRows_ = std::move(rows);
        scoreboardTitle_ = serverTitle;
    }

    void SetGameplayReady(bool ready) {
        gameplayReady_.store(ready);
    }

    bool IsInputCaptured() const {
        return chatOpenAtomic_.load() || charMenuOpenAtomic_.load() || shopMenuOpenAtomic_.load();
    }

    void SetInputBinds(
        const std::string& keyChat,
        const std::string& keyScoreboard,
        const std::string& keyCharacter,
        const std::string& keyShop,
        const std::string& padChat,
        const std::string& padScoreboard,
        const std::string& padCharacter,
        const std::string& padShop) {
        InputBinds next{};
        next.vkChat = scarlett::input::ParseKeyBindVk(keyChat, 'T');
        next.vkScoreboard = scarlett::input::ParseKeyBindVk(keyScoreboard, VK_F9);
        next.vkCharacter = scarlett::input::ParseKeyBindVk(keyCharacter, VK_F7);
        next.vkShop = scarlett::input::ParseKeyBindVk(keyShop, VK_F6);
        next.padChat = scarlett::input::ParsePadBindMask(padChat, scarlett::input::PadLB | scarlett::input::PadDpadUp);
        next.padScoreboard = scarlett::input::ParsePadBindMask(padScoreboard, scarlett::input::PadLB | scarlett::input::PadDpadDown);
        next.padCharacter = scarlett::input::ParsePadBindMask(padCharacter, scarlett::input::PadRB | scarlett::input::PadDpadRight);
        next.padShop = scarlett::input::ParsePadBindMask(padShop, scarlett::input::PadRB | scarlett::input::PadDpadLeft);
        next.keyChatLabel = keyChat.empty() ? "T" : keyChat;
        next.keyScoreboardLabel = keyScoreboard.empty() ? "F9" : keyScoreboard;
        next.keyCharacterLabel = keyCharacter.empty() ? "F7" : keyCharacter;
        next.keyShopLabel = keyShop.empty() ? "F6" : keyShop;

        std::lock_guard<std::mutex> lock(mu_);
        binds_ = std::move(next);
    }

    void UpdateEconomyState(
        int64_t cash,
        int64_t bank,
        std::vector<std::string> ownedVehicles,
        bool hasSavedPos) {
        std::lock_guard<std::mutex> lock(mu_);
        econCash_ = cash;
        econBank_ = bank;
        ownedVehicles_ = std::move(ownedVehicles);
        hasSavedPos_ = hasSavedPos;
    }

    void DrainShopActions(std::vector<ShopActionRequest>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pendingShopActions_.empty()) return;
        out.insert(out.end(), pendingShopActions_.begin(), pendingShopActions_.end());
        pendingShopActions_.clear();
    }

    void DrainOutgoingChats(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (outgoingChats_.empty()) return;
        out.insert(out.end(), outgoingChats_.begin(), outgoingChats_.end());
        outgoingChats_.clear();
    }

    void DrainCharacterActions(std::vector<CharActionRequest>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pendingCharActions_.empty()) return;
        out.insert(out.end(), pendingCharActions_.begin(), pendingCharActions_.end());
        pendingCharActions_.clear();
    }

    void DrainLogs(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pendingLogs_.empty()) return;
        out.insert(out.end(), pendingLogs_.begin(), pendingLogs_.end());
        pendingLogs_.clear();
    }

    void Stop() {
        if (!running_.exchange(false)) return;
        if (threadId_ != 0) {
            PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
        }
        if (thread_) {
            WaitForSingleObject(thread_, 1000);
            CloseHandle(thread_);
            thread_ = nullptr;
        }
        threadId_ = 0;
    }

private:
    static constexpr const wchar_t* kWndClass = L"ScarlettNametagOverlayWnd";
    static constexpr const wchar_t* kChatWndClass = L"ScarlettChatPromptWnd";
    static constexpr UINT_PTR kTimerId = 1;
    static constexpr int kMaxW = 3840;
    static constexpr int kMaxH = 2160;

    struct GameWindowSearch {
        DWORD pid = 0;
        HWND exclude = nullptr;
        HWND best = nullptr;
        LONG bestArea = 0;
    };

    static BOOL CALLBACK EnumGameWndProc(HWND hwnd, LPARAM lp) {
        auto* s = reinterpret_cast<GameWindowSearch*>(lp);
        if (!s || hwnd == s->exclude || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
        DWORD wPid = 0;
        GetWindowThreadProcessId(hwnd, &wPid);
        if (wPid != s->pid) return TRUE;
        LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (ex & WS_EX_TOOLWINDOW) return TRUE;
        RECT rc{};
        if (!GetClientRect(hwnd, &rc)) return TRUE;
        LONG w = rc.right - rc.left;
        LONG h = rc.bottom - rc.top;
        if (w < 320 || h < 200) return TRUE;
        LONG area = w * h;
        if (area > s->bestArea) {
            s->bestArea = area;
            s->best = hwnd;
        }
        return TRUE;
    }

    static DWORD WINAPI ThreadEntry(LPVOID param) {
        static_cast<NametagOverlay*>(param)->RunLoop();
        return 0;
    }

    static uint32_t PremulBgra(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        uint32_t pr = (static_cast<uint32_t>(r) * a + 127U) / 255U;
        uint32_t pg = (static_cast<uint32_t>(g) * a + 127U) / 255U;
        uint32_t pb = (static_cast<uint32_t>(b) * a + 127U) / 255U;
        return (static_cast<uint32_t>(a) << 24) | (pr << 16) | (pg << 8) | pb;
    }

    static void BlendPixel(uint32_t& dst, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) {
        if (sa == 0) return;
        if (sa == 255) {
            dst = PremulBgra(sr, sg, sb, 255);
            return;
        }
        uint32_t inv = 255U - sa;
        uint32_t da = (dst >> 24) & 0xFFU;
        uint32_t dr = (dst >> 16) & 0xFFU;
        uint32_t dg = (dst >> 8) & 0xFFU;
        uint32_t db = dst & 0xFFU;
        uint32_t outA = sa + ((da * inv + 127U) / 255U);
        uint32_t outR = ((static_cast<uint32_t>(sr) * sa + 127U) / 255U) + ((dr * inv + 127U) / 255U);
        uint32_t outG = ((static_cast<uint32_t>(sg) * sa + 127U) / 255U) + ((dg * inv + 127U) / 255U);
        uint32_t outB = ((static_cast<uint32_t>(sb) * sa + 127U) / 255U) + ((db * inv + 127U) / 255U);
        dst = ((std::min)(outA, 255U) << 24) | ((std::min)(outR, 255U) << 16) |
              ((std::min)(outG, 255U) << 8) | (std::min)(outB, 255U);
    }

    static void FillRoundedPill(
        uint32_t* buf, int stride, int bufW, int bufH,
        int x0, int y0, int w, int h, int radius,
        uint8_t bgR, uint8_t bgG, uint8_t bgB, uint8_t bgA,
        uint8_t brR, uint8_t brG, uint8_t brB, uint8_t brA,
        bool accentStripe,
        uint8_t stripeR = 226, uint8_t stripeG = 59, uint8_t stripeB = 78) {
        for (int dy = 0; dy < h; ++dy) {
            int py = y0 + dy;
            if (py < 0 || py >= bufH) continue;
            for (int dx = 0; dx < w; ++dx) {
                int px = x0 + dx;
                if (px < 0 || px >= bufW) continue;
                int cx = (dx < radius) ? (radius - dx) : ((dx >= w - radius) ? (dx - (w - 1 - radius)) : 0);
                int cy = (dy < radius) ? (radius - dy) : ((dy >= h - radius) ? (dy - (h - 1 - radius)) : 0);
                if (cx > 0 && cy > 0 && (cx * cx + cy * cy) > (radius * radius)) continue;

                bool isBorder = (dx == 0 || dy == 0 || dx == w - 1 || dy == h - 1) ||
                                (cx > 0 && cy > 0 && (cx * cx + cy * cy) >= ((radius - 1) * (radius - 1)));
                if (accentStripe && dx >= 1 && dx <= 3 && dy >= 2 && dy < h - 2) {
                    buf[py * stride + px] = PremulBgra(stripeR, stripeG, stripeB, 240);
                } else if (isBorder) {
                    buf[py * stride + px] = PremulBgra(brR, brG, brB, brA);
                } else {
                    buf[py * stride + px] = PremulBgra(bgR, bgG, bgB, bgA);
                }
            }
        }
    }

    static void FillRect(uint32_t* buf, int stride, int bufW, int bufH, int x0, int y0, int w, int h, uint32_t pxColor) {
        int xEnd = (std::min)(bufW, x0 + w);
        int yEnd = (std::min)(bufH, y0 + h);
        for (int y = (std::max)(0, y0); y < yEnd; ++y) {
            for (int x = (std::max)(0, x0); x < xEnd; ++x) {
                buf[y * stride + x] = pxColor;
            }
        }
    }

    static std::wstring Utf8ToWide(const char* s) {
        if (!s || !*s) return L"";
        int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
        if (need <= 1) return L"";
        std::wstring w(need - 1, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), need);
        return w;
    }

    static std::string WideToUtf8(const wchar_t* ws) {
        if (!ws || !*ws) return "";
        int need = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
        if (need <= 1) return "";
        std::string s(need - 1, '\0');
        WideCharToMultiByte(CP_UTF8, 0, ws, -1, s.data(), need, nullptr, nullptr);
        return s;
    }

    bool RasterizeToScratch(const std::wstring& wText, int maxW, int& outW, int& outH) {
        if (!scratchBits_ || wText.empty()) return false;
        int capW = (std::min)(maxW, kScratchW - 4);
        RECT calc{0, 0, capW, kScratchH};
        DrawTextW(scratchDc_, wText.c_str(), static_cast<int>(wText.size()), &calc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        outW = (std::min)(static_cast<int>(calc.right), capW);
        outH = (std::min)(static_cast<int>(calc.bottom), kScratchH - 2);
        if (outW <= 0 || outH <= 0) return false;
        std::memset(scratchBits_, 0, static_cast<size_t>(kScratchW) * kScratchH * sizeof(uint32_t));
        RECT drawRc{0, 0, outW + 2, outH + 2};
        DrawTextW(scratchDc_, wText.c_str(), static_cast<int>(wText.size()), &drawRc, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        return true;
    }

    void BlitScratchText(int dstX0, int dstY0, int textW, int textH, uint8_t tr, uint8_t tg, uint8_t tb) {
        for (int sy = 0; sy < textH; ++sy) {
            int dstY = dstY0 + sy;
            if (dstY < 0 || dstY >= dibH_) continue;
            for (int sx = 0; sx < textW; ++sx) {
                int dstX = dstX0 + sx;
                if (dstX < 0 || dstX >= dibW_) continue;
                uint32_t px = scratchBits_[sy * kScratchW + sx];
                uint8_t cov = static_cast<uint8_t>((std::max)({(px >> 16) & 0xFFU, (px >> 8) & 0xFFU, px & 0xFFU}));
                if (cov > 12) {
                    BlendPixel(dibBits_[dstY * dibW_ + dstX], tr, tg, tb, cov);
                }
            }
        }
    }

    bool EnsureMainDib(int w, int h) {
        if (w <= 0 || h <= 0) return false;
        if (dib_ && w == dibW_ && h == dibH_) return true;
        if (dib_) {
            SelectObject(memDc_, oldDib_);
            DeleteObject(dib_);
            dib_ = nullptr;
            dibBits_ = nullptr;
        }
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        dib_ = CreateDIBSection(memDc_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib_ || !bits) return false;
        oldDib_ = SelectObject(memDc_, dib_);
        dibBits_ = static_cast<uint32_t*>(bits);
        dibW_ = w;
        dibH_ = h;
        return true;
    }

    void DrawSingleTag(const NametagItem& item) {
        if (!dibBits_ || !scratchBits_) return;
        char textBuf[96];
        if (item.dead) {
            std::snprintf(textBuf, sizeof(textBuf), "%s [KO]", item.label.c_str());
        } else if (item.distMeters < 10.0f) {
            std::snprintf(textBuf, sizeof(textBuf), "%s \xC2\xB7 %.1fm", item.label.c_str(), item.distMeters);
        } else {
            std::snprintf(textBuf, sizeof(textBuf), "%s \xC2\xB7 %.0fm", item.label.c_str(), item.distMeters);
        }
        std::wstring wText = Utf8ToWide(textBuf);
        if (wText.empty()) return;

        RECT calc{0, 0, kScratchW - 4, kScratchH};
        DrawTextW(scratchDc_, wText.c_str(), static_cast<int>(wText.size()), &calc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        int textW = (std::min)(static_cast<int>(calc.right), kScratchW - 4);
        int textH = (std::min)(static_cast<int>(calc.bottom), kScratchH - 2);
        if (textW <= 0) return;

        std::memset(scratchBits_, 0, static_cast<size_t>(kScratchW) * kScratchH * sizeof(uint32_t));
        RECT drawRc{0, 0, textW + 2, textH + 2};
        DrawTextW(scratchDc_, wText.c_str(), static_cast<int>(wText.size()), &drawRc, DT_SINGLELINE | DT_NOPREFIX);

        int pillW = (std::max)(74, textW + 22);
        int pillH = 30;
        int centerX = static_cast<int>(item.normX * static_cast<float>(dibW_));
        int anchorY = static_cast<int>(item.normY * static_cast<float>(dibH_));
        int x0 = (std::max)(4, (std::min)(dibW_ - pillW - 4, centerX - pillW / 2));
        int y0 = (std::max)(4, (std::min)(dibH_ - pillH - 4, anchorY - pillH - 8));

        uint8_t brR = item.dead ? 120 : 226;
        uint8_t brG = item.dead ? 124 : 59;
        uint8_t brB = item.dead ? 136 : 78;
        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, pillW, pillH, 6,
            15, 17, 23, item.dead ? 175 : 210,
            brR, brG, brB, item.dead ? 150 : 185,
            !item.dead);

        int txStart = x0 + (pillW - textW) / 2 + 2;
        int tyStart = y0 + 3;
        uint8_t tr = item.dead ? 185 : 248;
        uint8_t tg = item.dead ? 190 : 250;
        uint8_t tb = item.dead ? 200 : 252;
        for (int sy = 0; sy < textH; ++sy) {
            int dstY = tyStart + sy;
            if (dstY < 0 || dstY >= dibH_) continue;
            for (int sx = 0; sx < textW; ++sx) {
                int dstX = txStart + sx;
                if (dstX < 0 || dstX >= dibW_) continue;
                uint32_t px = scratchBits_[sy * kScratchW + sx];
                uint8_t cov = static_cast<uint8_t>((std::max)({(px >> 16) & 0xFFU, (px >> 8) & 0xFFU, px & 0xFFU}));
                if (cov > 12) {
                    BlendPixel(dibBits_[dstY * dibW_ + dstX], tr, tg, tb, cov);
                }
            }
        }

        int barW = pillW - 18;
        int barX = x0 + 10;
        int barY = y0 + pillH - 8;
        FillRect(dibBits_, dibW_, dibW_, dibH_, barX, barY, barW, 4, PremulBgra(40, 44, 54, 225));
        float pct = (std::max)(0.0f, (std::min)(1.0f, item.healthPct));
        int fillW = static_cast<int>(pct * static_cast<float>(barW));
        if (!item.dead && fillW > 0) {
            uint8_t hr = (pct > 0.5f) ? 52 : ((pct > 0.25f) ? 251 : 226);
            uint8_t hg = (pct > 0.5f) ? 211 : ((pct > 0.25f) ? 191 : 59);
            uint8_t hb = (pct > 0.5f) ? 153 : ((pct > 0.25f) ? 36 : 78);
            FillRect(dibBits_, dibW_, dibW_, dibH_, barX, barY, fillW, 4, PremulBgra(hr, hg, hb, 245));
        }

        // Small downward pointer triangle anchored under the pill
        int triCx = x0 + pillW / 2;
        int triY0 = y0 + pillH;
        uint32_t triColor = PremulBgra(brR, brG, brB, item.dead ? 150 : 210);
        for (int row = 0; row < 5; ++row) {
            int py = triY0 + row;
            if (py < 0 || py >= dibH_) break;
            int halfW = 4 - row;
            for (int dx = -halfW; dx <= halfW; ++dx) {
                int px = triCx + dx;
                if (px >= 0 && px < dibW_) {
                    dibBits_[py * dibW_ + px] = triColor;
                }
            }
        }
    }

    void DrawToastBanner(const std::string& toastText) {
        if (!dibBits_ || !scratchBits_ || toastText.empty()) return;
        std::wstring wText = Utf8ToWide(toastText.c_str());
        if (wText.empty()) return;

        RECT calc{0, 0, kScratchW - 4, kScratchH};
        DrawTextW(scratchDc_, wText.c_str(), static_cast<int>(wText.size()), &calc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        int textW = (std::min)(static_cast<int>(calc.right), kScratchW - 4);
        int textH = (std::min)(static_cast<int>(calc.bottom), kScratchH - 2);
        if (textW <= 0) return;

        std::memset(scratchBits_, 0, static_cast<size_t>(kScratchW) * kScratchH * sizeof(uint32_t));
        RECT drawRc{0, 0, textW + 2, textH + 2};
        DrawTextW(scratchDc_, wText.c_str(), static_cast<int>(wText.size()), &drawRc, DT_SINGLELINE | DT_NOPREFIX);

        int pillW = (std::min)(dibW_ - 32, (std::max)(160, textW + 28));
        int pillH = 28;
        int x0 = (dibW_ - pillW) / 2;
        int y0 = 26;
        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, pillW, pillH, 7,
            20, 14, 20, 225,
            226, 59, 78, 225,
            true);

        int txStart = x0 + (pillW - textW) / 2 + 2;
        int tyStart = y0 + (pillH - textH) / 2;
        for (int sy = 0; sy < textH; ++sy) {
            int dstY = tyStart + sy;
            if (dstY < 0 || dstY >= dibH_) continue;
            for (int sx = 0; sx < textW; ++sx) {
                int dstX = txStart + sx;
                if (dstX < 0 || dstX >= dibW_) continue;
                uint32_t px = scratchBits_[sy * kScratchW + sx];
                uint8_t cov = static_cast<uint8_t>((std::max)({(px >> 16) & 0xFFU, (px >> 8) & 0xFFU, px & 0xFFU}));
                if (cov > 12) {
                    BlendPixel(dibBits_[dstY * dibW_ + dstX], 252, 248, 250, cov);
                }
            }
        }
    }

    static void EventStripeColor(EventKind k, uint8_t& r, uint8_t& g, uint8_t& b) {
        switch (k) {
            case EventKind::Kill:   r = 226; g = 59;  b = 78;  break;
            case EventKind::Join:   r = 52;  g = 211; b = 153; break;
            case EventKind::Leave:  r = 148; g = 163; b = 184; break;
            case EventKind::Chat:   r = 56;  g = 189; b = 248; break;
            case EventKind::Wanted: r = 245; g = 158; b = 11;  break;
            case EventKind::Server: r = 245; g = 158; b = 11;  break;
            default:                r = 226; g = 232; b = 240; break;
        }
    }

    void DrawEventFeed(const std::vector<FeedEntry>& feed) {
        if (!dibBits_ || !scratchBits_ || feed.empty() || dibH_ < 200) return;
        const int cardH = 26;
        const int gap = 5;
        const int maxCardW = (std::min)(430, dibW_ - 48);
        int baseBottom = static_cast<int>(static_cast<float>(dibH_) * 0.68f) - (chatOpen_ ? 24 : 0);

        int idx = 0;
        for (auto it = feed.rbegin(); it != feed.rend() && idx < 6; ++it, ++idx) {
            std::wstring wText = Utf8ToWide(it->text.c_str());
            int textW = 0, textH = 0;
            if (!RasterizeToScratch(wText, maxCardW - 22, textW, textH)) continue;

            int cardW = (std::min)(maxCardW, (std::max)(130, textW + 22));
            int x0 = 24;
            int y0 = baseBottom - (idx + 1) * (cardH + gap);
            if (y0 < 16) break;

            uint8_t sr = 226, sg = 59, sb = 78;
            EventStripeColor(it->kind, sr, sg, sb);
            FillRoundedPill(
                dibBits_, dibW_, dibW_, dibH_,
                x0, y0, cardW, cardH, 6,
                14, 17, 24, 212,
                sr, sg, sb, 145,
                true, sr, sg, sb);

            BlitScratchText(x0 + 12, y0 + (cardH - textH) / 2, textW, textH, 244, 246, 250);
        }
    }

    void DrawScoreboard(const std::vector<ScoreboardRow>& rows, const std::string& serverTitle, const InputBinds& binds) {
        if (!dibBits_ || !scratchBits_) return;
        const int maxRows = (std::min)(static_cast<int>(rows.size()), 12);
        const int rowH = 26;
        const int hdrH = 34;
        const int footH = 22;
        const int panelW = (std::min)(460, dibW_ - 40);
        const int panelH = hdrH + (std::max)(1, maxRows) * rowH + footH + 10;
        const int x0 = (dibW_ - panelW) / 2;
        const int y0 = 66;
        if (y0 + panelH >= dibH_) return;

        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, panelW, panelH, 10,
            13, 16, 23, 232,
            226, 59, 78, 210,
            false);

        char hdrBuf[128];
        std::snprintf(
            hdrBuf, sizeof(hdrBuf),
            "SCARLETT ONLINE  \xC2\xB7  %s (%zu)",
            serverTitle.empty() ? scarlett::i18n::Tr("Lobby", "Sala") : serverTitle.c_str(),
            rows.size());
        int hw = 0, hh = 0;
        if (RasterizeToScratch(Utf8ToWide(hdrBuf), panelW - 28, hw, hh)) {
            BlitScratchText(x0 + 16, y0 + (hdrH - hh) / 2 + 2, hw, hh, 255, 139, 152);
        }
        FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 12, y0 + hdrH, panelW - 24, 1, PremulBgra(60, 70, 88, 200));

        for (int i = 0; i < maxRows; ++i) {
            const ScoreboardRow& r = rows[static_cast<size_t>(i)];
            int ry = y0 + hdrH + 6 + i * rowH;
            if (r.isSelf) {
                FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 10, ry + 1, panelW - 20, rowH - 3, PremulBgra(226, 59, 78, 42));
            }
            std::string stars;
            for (int s = 0; s < r.wantedLevel && s < 5; ++s) stars += "\xE2\x98\x85";

            char lineBuf[192];
            if (!stars.empty()) {
                std::snprintf(lineBuf, sizeof(lineBuf), "%s   %s   [%s]", r.name.c_str(), r.detail.c_str(), stars.c_str());
            } else {
                std::snprintf(lineBuf, sizeof(lineBuf), "%s   %s", r.name.c_str(), r.detail.c_str());
            }
            int rw = 0, rh = 0;
            if (RasterizeToScratch(Utf8ToWide(lineBuf), panelW - 32, rw, rh)) {
                uint8_t cr = r.dead ? 160 : (r.isSelf ? 255 : 235);
                uint8_t cg = r.dead ? 165 : (r.isSelf ? 210 : 240);
                uint8_t cb = r.dead ? 175 : (r.isSelf ? 215 : 248);
                BlitScratchText(x0 + 16, ry + (rowH - rh) / 2, rw, rh, cr, cg, cb);
            }
        }

        char hintBuf[192];
        std::snprintf(
            hintBuf, sizeof(hintBuf),
            "%s: Chat  \xC2\xB7  %s: %s  \xC2\xB7  %s: %s",
            binds.keyChatLabel.c_str(),
            binds.keyShopLabel.c_str(),
            scarlett::i18n::Tr("Shop/Garage", "Tienda/Garaje"),
            binds.keyCharacterLabel.c_str(),
            scarlett::i18n::Tr("Character", "Personaje"));
        int fw = 0, fh = 0;
        if (RasterizeToScratch(Utf8ToWide(hintBuf), panelW - 32, fw, fh)) {
            BlitScratchText(x0 + 16, y0 + panelH - footH, fw, fh, 145, 155, 175);
        }
    }

    void DrawCharacterMenu(const InputBinds& binds) {
        if (!dibBits_ || !scratchBits_ || !charMenuOpen_) return;
        const int itemCount = 6;
        const int rowH = 28;
        const int hdrH = 34;
        const int footH = 22;
        const int panelW = (std::min)(355, dibW_ - 48);
        const int panelH = hdrH + itemCount * rowH + footH + 10;
        const int x0 = dibW_ - panelW - 26;
        const int y0 = 104;
        if (x0 < 8 || y0 + panelH >= dibH_) return;

        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, panelW, panelH, 10,
            13, 16, 23, 238,
            226, 59, 78, 220,
            false);

        const char* hdr = scarlett::i18n::Tr("ONLINE CHARACTER EDITOR", "EDITOR DE PERSONAJE ONLINE");
        int hw = 0, hh = 0;
        if (RasterizeToScratch(Utf8ToWide(hdr), panelW - 28, hw, hh)) {
            BlitScratchText(x0 + 14, y0 + (hdrH - hh) / 2 + 2, hw, hh, 255, 139, 152);
        }
        FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 12, y0 + hdrH, panelW - 24, 1, PremulBgra(60, 70, 88, 200));

        const char* labels[itemCount] = {
            scarlett::i18n::Tr("Marco (Vice Citizen A)", "Marco (Ciudadano Vice A)"),
            scarlett::i18n::Tr("Elena (Vice Citizen B)", "Elena (Ciudadana Vice B)"),
            scarlett::i18n::Tr("Dante (Vice Citizen C)", "Dante (Ciudadano Vice C)"),
            scarlett::i18n::Tr("Copy Nearby Citizen Appearance", "Copiar aspecto de NPC cercano"),
            scarlett::i18n::Tr("Restore Jason (Original)", "Restaurar a Jason (Original)"),
            scarlett::i18n::Tr("Close Menu", "Cerrar men\xC3\xBA"),
        };

        for (int i = 0; i < itemCount; ++i) {
            int ry = y0 + hdrH + 5 + i * rowH;
            bool sel = (i == charMenuSel_);
            if (sel) {
                FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 10, ry + 1, panelW - 20, rowH - 3, PremulBgra(226, 59, 78, 130));
            }
            std::string rowText = (sel ? "\xE2\x96\xB6  " : "    ") + std::string(labels[i]);
            int rw = 0, rh = 0;
            if (RasterizeToScratch(Utf8ToWide(rowText.c_str()), panelW - 28, rw, rh)) {
                BlitScratchText(x0 + 14, ry + (rowH - rh) / 2, rw, rh, sel ? 255 : 225, sel ? 255 : 230, sel ? 255 : 238);
            }
        }

        const char* foot = scarlett::i18n::Tr(
            "\xE2\x86\x91\xE2\x86\x93 Select \xC2\xB7 Enter/A Apply \xC2\xB7 Esc/B Close",
            "\xE2\x86\x91\xE2\x86\x93 Mover \xC2\xB7 Enter/X Aplicar \xC2\xB7 Esc/O Cerrar");
        int fw = 0, fh = 0;
        if (RasterizeToScratch(Utf8ToWide(foot), panelW - 24, fw, fh)) {
            BlitScratchText(x0 + 14, y0 + panelH - footH, fw, fh, 150, 160, 180);
        }
        (void)binds;
    }

    void ApplyCharacterMenuSelection() {
        CharActionRequest req{};
        bool push = true;
        switch (charMenuSel_) {
            case 0:
                req = CharActionRequest{CharActionKind::PresetModel, 0x3D4B2FC9141785F8ULL, "Marco"};
                break;
            case 1:
                req = CharActionRequest{CharActionKind::PresetModel, 0xAC9A0A25B567AAB7ULL, "Elena"};
                break;
            case 2:
                req = CharActionRequest{CharActionKind::PresetModel, 0x3B629271B16A085EULL, "Dante"};
                break;
            case 3:
                req = CharActionRequest{CharActionKind::CloneNearbyCitizen, 0ULL, "NPC"};
                break;
            case 4:
                req = CharActionRequest{CharActionKind::RestoreJason, 0xFBF1DAE41545B75DULL, "Jason"};
                break;
            default:
                push = false;
                break;
        }
        if (push) {
            std::lock_guard<std::mutex> lock(mu_);
            pendingCharActions_.push_back(std::move(req));
        }
        charMenuOpen_ = false;
        charMenuOpenAtomic_.store(false);
    }

    bool IsVehicleOwnedUnlocked(const char* id, const std::vector<std::string>& owned) const {
        for (const std::string& s : owned) {
            if (_stricmp(s.c_str(), id) == 0) return true;
        }
        return false;
    }

    void DrawShopMenu(int64_t cash, int64_t bank, const std::vector<std::string>& owned, bool hasSavedPos) {
        if (!dibBits_ || !scratchBits_ || !shopMenuOpen_) return;
        const int itemCount = 12;
        const int rowH = 26;
        const int hdrH = 50;
        const int footH = 22;
        const int panelW = (std::min)(400, dibW_ - 48);
        const int panelH = hdrH + itemCount * rowH + footH + 10;
        const int x0 = dibW_ - panelW - 26;
        const int y0 = 78;
        if (x0 < 8 || y0 + panelH >= dibH_) return;

        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, panelW, panelH, 10,
            13, 16, 23, 240,
            226, 59, 78, 220,
            false);

        const char* hdr = scarlett::i18n::Tr("SCARLETT SHOP, GARAGE & BANK", "TIENDA, GARAJE Y BANCO SCARLETT");
        int hw = 0, hh = 0;
        if (RasterizeToScratch(Utf8ToWide(hdr), panelW - 28, hw, hh)) {
            BlitScratchText(x0 + 14, y0 + 8, hw, hh, 255, 139, 152);
        }

        char balBuf[128];
        std::snprintf(
            balBuf, sizeof(balBuf),
            scarlett::i18n::Tr("Cash: $%lld   \xC2\xB7   Bank: $%lld", "Efectivo: $%lld   \xC2\xB7   Banco: $%lld"),
            static_cast<long long>(cash),
            static_cast<long long>(bank));
        int bw = 0, bh = 0;
        if (RasterizeToScratch(Utf8ToWide(balBuf), panelW - 28, bw, bh)) {
            BlitScratchText(x0 + 14, y0 + 27, bw, bh, 52, 211, 153);
        }
        FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 12, y0 + hdrH, panelW - 24, 1, PremulBgra(60, 70, 88, 200));

        struct ShopRowDef { const char* id; const char* en; const char* es; long price; bool isVeh; };
        static constexpr ShopRowDef kVehRows[6] = {
            {"cheetah2", "Grotti Cheetah Classic", "Grotti Cheetah Classic", 45000, true},
            {"coquette4", "Invetero Coquette D10", "Invetero Coquette D10", 65000, true},
            {"gauntlet4", "Bravado Gauntlet Hellfire", "Bravado Gauntlet Hellfire", 38000, true},
            {"buffalo6", "Bravado Buffalo STX", "Bravado Buffalo STX", 28000, true},
            {"sanchez", "Maibatsu Sanchez", "Maibatsu Sanchez", 8000, true},
            {"buzzard", "Bottcher Buzzard (Heli)", "Bottcher Buzzard (Heli)", 150000, true},
        };

        const char* garTag = scarlett::i18n::Tr("GARAGE", "GARAJE");
        for (int i = 0; i < itemCount; ++i) {
            char labelBuf[160];
            if (i < 6) {
                bool isOwned = IsVehicleOwnedUnlocked(kVehRows[i].id, owned);
                const char* nm = scarlett::i18n::IsEs() ? kVehRows[i].es : kVehRows[i].en;
                if (isOwned) {
                    std::snprintf(labelBuf, sizeof(labelBuf), "%s  [%s]", nm, garTag);
                } else {
                    std::snprintf(labelBuf, sizeof(labelBuf), "%s  ($%ld)", nm, kVehRows[i].price);
                }
            } else if (i == 6) {
                std::snprintf(labelBuf, sizeof(labelBuf), "%s  ($500)", scarlett::i18n::Tr("Medkit + Full Armor", "Botiqu\xC3\xADn + Blindaje"));
            } else if (i == 7) {
                std::snprintf(labelBuf, sizeof(labelBuf), "%s  ($400)", scarlett::i18n::Tr("Vehicle Repair Kit", "Kit Reparar Veh\xC3\xAD" "culo"));
            } else if (i == 8) {
                std::snprintf(labelBuf, sizeof(labelBuf), "%s  ($200)", scarlett::i18n::Tr("Ammo Refill", "Recargar Munici\xC3\xB3n"));
            } else if (i == 9) {
                std::snprintf(labelBuf, sizeof(labelBuf), "%s", scarlett::i18n::Tr("Deposit $5,000 -> Bank", "Ingresar $5,000 -> Banco"));
            } else if (i == 10) {
                std::snprintf(labelBuf, sizeof(labelBuf), "%s", scarlett::i18n::Tr("Withdraw $5,000 -> Cash", "Retirar $5,000 -> Efectivo"));
            } else {
                std::snprintf(
                    labelBuf, sizeof(labelBuf), "%s",
                    hasSavedPos
                        ? scarlett::i18n::Tr("Go to Last Saved Position", "Ir a \xC3\xBAltima posici\xC3\xB3n guardada")
                        : scarlett::i18n::Tr("Close Menu", "Cerrar men\xC3\xBA"));
            }

            int ry = y0 + hdrH + 5 + i * rowH;
            bool sel = (i == shopMenuSel_);
            if (sel) {
                FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 10, ry + 1, panelW - 20, rowH - 3, PremulBgra(226, 59, 78, 130));
            }
            std::string rowText = (sel ? "\xE2\x96\xB6  " : "    ") + std::string(labelBuf);
            int rw = 0, rh = 0;
            if (RasterizeToScratch(Utf8ToWide(rowText.c_str()), panelW - 28, rw, rh)) {
                BlitScratchText(x0 + 14, ry + (rowH - rh) / 2, rw, rh, sel ? 255 : 225, sel ? 255 : 230, sel ? 255 : 238);
            }
        }

        const char* foot = scarlett::i18n::Tr(
            "\xE2\x86\x91\xE2\x86\x93 Select \xC2\xB7 Enter/A Confirm \xC2\xB7 Esc/B Close",
            "\xE2\x86\x91\xE2\x86\x93 Mover \xC2\xB7 Enter/X Confirmar \xC2\xB7 Esc/O Cerrar");
        int fw = 0, fh = 0;
        if (RasterizeToScratch(Utf8ToWide(foot), panelW - 24, fw, fh)) {
            BlitScratchText(x0 + 14, y0 + panelH - footH, fw, fh, 150, 160, 180);
        }
    }

    void ApplyShopMenuSelection(bool hasSavedPos) {
        ShopActionRequest req{};
        bool push = true;
        static constexpr const char* kIds[6] = {"cheetah2", "coquette4", "gauntlet4", "buffalo6", "sanchez", "buzzard"};
        if (shopMenuSel_ >= 0 && shopMenuSel_ < 6) {
            req = ShopActionRequest{ShopActionKind::BuyOrSpawnVehicle, kIds[shopMenuSel_], kIds[shopMenuSel_], 0};
        } else if (shopMenuSel_ == 6) {
            req = ShopActionRequest{ShopActionKind::BuyConsumable, "medkit_pack", "Medkit + Armor", 0};
        } else if (shopMenuSel_ == 7) {
            req = ShopActionRequest{ShopActionKind::BuyConsumable, "repair_kit", "Repair Kit", 0};
        } else if (shopMenuSel_ == 8) {
            req = ShopActionRequest{ShopActionKind::BuyConsumable, "ammo", "Ammo", 0};
        } else if (shopMenuSel_ == 9) {
            req = ShopActionRequest{ShopActionKind::BankDeposit, "bank_deposit", "Deposit", 5000};
        } else if (shopMenuSel_ == 10) {
            req = ShopActionRequest{ShopActionKind::BankWithdraw, "bank_withdraw", "Withdraw", 5000};
        } else if (shopMenuSel_ == 11 && hasSavedPos) {
            req = ShopActionRequest{ShopActionKind::TeleportSavedPos, "saved_pos", "SavedPos", 0};
        } else {
            push = false;
        }

        if (push) {
            std::lock_guard<std::mutex> lock(mu_);
            pendingShopActions_.push_back(std::move(req));
        }
        shopMenuOpen_ = false;
        shopMenuOpenAtomic_.store(false);
    }

    static LRESULT CALLBACK ChatContainerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<NametagOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_CTLCOLOREDIT && self) {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, RGB(244, 247, 252));
            SetBkColor(hdc, RGB(20, 23, 31));
            return reinterpret_cast<LRESULT>(self->chatBgBrush_);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK ChatEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<NametagOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && (msg == WM_KEYDOWN || msg == WM_CHAR)) {
            if (wp == VK_RETURN) {
                if (msg == WM_KEYDOWN) self->CommitChatInput(true);
                return 0;
            }
            if (wp == VK_ESCAPE) {
                if (msg == WM_KEYDOWN) self->CommitChatInput(false);
                return 0;
            }
        }
        WNDPROC orig = self ? self->origEditProc_ : nullptr;
        return orig ? CallWindowProcW(orig, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }

    void OpenChatInput(HWND gameHwnd, POINT origin, int w, int h) {
        if (!chatHwnd_ || !chatEdit_ || chatOpen_) return;
        int boxW = (std::min)(420, (std::max)(260, w - 48));
        int boxX = origin.x + 24;
        int boxY = origin.y + static_cast<int>(static_cast<float>(h) * 0.68f) + 8;
        chatOpen_ = true;
        chatOpenAtomic_.store(true);
        SetWindowTextW(chatEdit_, L"");
        SetWindowPos(chatHwnd_, HWND_TOPMOST, boxX, boxY, boxW, 30, SWP_SHOWWINDOW);
        DWORD gameTid = gameHwnd ? GetWindowThreadProcessId(gameHwnd, nullptr) : 0;
        DWORD myTid = GetCurrentThreadId();
        if (gameTid && gameTid != myTid) AttachThreadInput(gameTid, myTid, TRUE);
        SetForegroundWindow(chatHwnd_);
        SetActiveWindow(chatHwnd_);
        SetFocus(chatEdit_);
        if (gameTid && gameTid != myTid) AttachThreadInput(gameTid, myTid, FALSE);
    }

    void CommitChatInput(bool submit) {
        if (submit && chatEdit_) {
            wchar_t wbuf[256] = {};
            GetWindowTextW(chatEdit_, wbuf, 255);
            std::string utf8 = WideToUtf8(wbuf);
            size_t a = 0;
            while (a < utf8.size() && (utf8[a] == ' ' || utf8[a] == '\t')) ++a;
            size_t b = utf8.size();
            while (b > a && (utf8[b - 1] == ' ' || utf8[b - 1] == '\t' || utf8[b - 1] == '\r' || utf8[b - 1] == '\n')) --b;
            std::string trimmed = utf8.substr(a, b - a);
            if (!trimmed.empty()) {
                if (trimmed.size() > 160) trimmed.resize(160);
                std::lock_guard<std::mutex> lock(mu_);
                outgoingChats_.push_back(std::move(trimmed));
            }
        }
        CloseChatInput();
    }

    void CloseChatInput() {
        chatOpen_ = false;
        chatOpenAtomic_.store(false);
        if (chatEdit_) SetWindowTextW(chatEdit_, L"");
        if (chatHwnd_ && IsWindowVisible(chatHwnd_)) {
            ShowWindow(chatHwnd_, SW_HIDE);
        }
        if (ownerHwnd_ && IsWindow(ownerHwnd_)) {
            DWORD gameTid = GetWindowThreadProcessId(ownerHwnd_, nullptr);
            DWORD myTid = GetCurrentThreadId();
            if (gameTid && gameTid != myTid) AttachThreadInput(gameTid, myTid, TRUE);
            SetForegroundWindow(ownerHwnd_);
            SetFocus(ownerHwnd_);
            if (gameTid && gameTid != myTid) AttachThreadInput(gameTid, myTid, FALSE);
        }
    }

    void DrawChatPromptHeader() {
        if (!dibBits_ || !scratchBits_ || !chatOpen_) return;
        const char* label = scarlett::i18n::Tr("Chat  \xC2\xB7  Enter: send  \xC2\xB7  Esc: cancel", "Chat  \xC2\xB7  Enter: enviar  \xC2\xB7  Esc: cancelar");
        int tw = 0, th = 0;
        if (!RasterizeToScratch(Utf8ToWide(label), 400, tw, th)) return;
        int pillW = (std::min)(420, (std::max)(220, tw + 22));
        int pillH = 22;
        int x0 = 24;
        int y0 = static_cast<int>(static_cast<float>(dibH_) * 0.68f) - 18;
        if (y0 < 12) return;
        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, pillW, pillH, 5,
            14, 17, 24, 225,
            56, 189, 248, 170,
            true, 56, 189, 248);
        BlitScratchText(x0 + 12, y0 + (pillH - th) / 2, tw, th, 200, 235, 255);
    }

    void RenderFrame() {
        if (!hwnd_) return;
        GameWindowSearch search{GetCurrentProcessId(), hwnd_, nullptr, 0};
        EnumWindows(EnumGameWndProc, reinterpret_cast<LPARAM>(&search));

        ULONGLONG now = GetTickCount64();
        std::vector<NametagItem> snapshot;
        std::string activeToast;
        std::vector<FeedEntry> activeFeed;
        std::vector<ScoreboardRow> scoreboardSnap;
        std::string scoreboardTitle;
        InputBinds bindsSnap;
        int64_t econCashSnap = 0;
        int64_t econBankSnap = 0;
        std::vector<std::string> ownedVehSnap;
        bool hasSavedPosSnap = false;
        bool shouldLogNoHwnd = false;
        {
            std::lock_guard<std::mutex> lock(mu_);
            snapshot = items_;
            bindsSnap = binds_;
            econCashSnap = econCash_;
            econBankSnap = econBank_;
            ownedVehSnap = ownedVehicles_;
            hasSavedPosSnap = hasSavedPos_;
            if (!toastText_.empty() && now < toastExpiryMs_) {
                activeToast = toastText_;
            }
            for (auto it = feed_.begin(); it != feed_.end();) {
                if (now >= it->expiryMs) {
                    it = feed_.erase(it);
                } else {
                    activeFeed.push_back(*it);
                    ++it;
                }
            }
            scoreboardSnap = scoreboardRows_;
            scoreboardTitle = scoreboardTitle_;
            if (!search.best && !loggedNoHwnd_ && startMs_ != 0 && (now - startMs_) >= 3000) {
                loggedNoHwnd_ = true;
                shouldLogNoHwnd = true;
            }
        }
        if (shouldLogNoHwnd) {
            std::lock_guard<std::mutex> lock(mu_);
            pendingLogs_.push_back("NametagOverlay: game window handle not found after 3s");
        }

        HWND fg = GetForegroundWindow();
        DWORD fgPid = 0;
        if (fg) GetWindowThreadProcessId(fg, &fgPid);
        bool inOurProc = (fg != nullptr) && (fg == search.best || fg == chatHwnd_ || fg == chatEdit_ || fgPid == GetCurrentProcessId());
        bool gameActive = (search.best != nullptr) && inOurProc;

        if (chatOpen_ && (!gameActive || (fg != chatHwnd_ && fg != chatEdit_))) {
            CloseChatInput();
        }

        if (!search.best || !gameActive || IsIconic(search.best)) {
            if (chatOpen_) CloseChatInput();
            if (charMenuOpen_) { charMenuOpen_ = false; charMenuOpenAtomic_.store(false); }
            if (shopMenuOpen_) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
            if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
            wasBlank_ = true;
            prevChatTrig_ = false;
            prevCharTrig_ = false;
            prevShopTrig_ = false;
            prevPadMask_ = 0;
            return;
        }

        if (search.best != ownerHwnd_) {
            SetWindowLongPtrW(hwnd_, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(search.best));
            ownerHwnd_ = search.best;
        }

        RECT rc{};
        POINT origin{0, 0};
        if (!GetClientRect(search.best, &rc) || !ClientToScreen(search.best, &origin)) {
            if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
            wasBlank_ = true;
            return;
        }
        int w = (std::min)(kMaxW, static_cast<int>(rc.right - rc.left));
        int h = (std::min)(kMaxH, static_cast<int>(rc.bottom - rc.top));
        if (!EnsureMainDib(w, h)) return;

        bool ready = gameplayReady_.load();
        bool ctrlAltDown = ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) || ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
        uint32_t padMask = (ready && (fg == search.best)) ? padReader_.PollMask() : 0;

        bool keyChatDown = !ctrlAltDown && bindsSnap.vkChat > 0 && ((GetAsyncKeyState(bindsSnap.vkChat) & 0x8000) != 0);
        bool padChatDown = bindsSnap.padChat != 0 && ((padMask & bindsSnap.padChat) == bindsSnap.padChat);
        bool chatTrig = (keyChatDown || padChatDown);
        if (ready && !chatOpen_ && !charMenuOpen_ && !shopMenuOpen_ && chatTrig && !prevChatTrig_ && fg == search.best) {
            OpenChatInput(search.best, origin, w, h);
        }
        prevChatTrig_ = chatTrig;

        bool keyCharDown = !ctrlAltDown && bindsSnap.vkCharacter > 0 && ((GetAsyncKeyState(bindsSnap.vkCharacter) & 0x8000) != 0);
        bool padCharDown = bindsSnap.padCharacter != 0 && ((padMask & bindsSnap.padCharacter) == bindsSnap.padCharacter);
        bool charTrig = (keyCharDown || padCharDown);
        if (ready && !chatOpen_ && charTrig && !prevCharTrig_ && fg == search.best) {
            if (shopMenuOpen_) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
            charMenuOpen_ = !charMenuOpen_;
            charMenuOpenAtomic_.store(charMenuOpen_);
        }
        prevCharTrig_ = charTrig;

        bool keyShopDown = !ctrlAltDown && bindsSnap.vkShop > 0 && ((GetAsyncKeyState(bindsSnap.vkShop) & 0x8000) != 0);
        bool padShopDown = bindsSnap.padShop != 0 && ((padMask & bindsSnap.padShop) == bindsSnap.padShop);
        bool shopTrig = (keyShopDown || padShopDown);
        if (ready && !chatOpen_ && shopTrig && !prevShopTrig_ && fg == search.best) {
            if (charMenuOpen_) { charMenuOpen_ = false; charMenuOpenAtomic_.store(false); }
            shopMenuOpen_ = !shopMenuOpen_;
            shopMenuOpenAtomic_.store(shopMenuOpen_);
        }
        prevShopTrig_ = shopTrig;

        if ((charMenuOpen_ || shopMenuOpen_) && ready && fg == search.best) {
            bool upKey = (GetAsyncKeyState(VK_UP) & 0x8000) != 0;
            bool downKey = (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
            bool enterKey = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
            bool escKey = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            bool upTrig = upKey || ((padMask & scarlett::input::PadDpadUp) != 0 && (prevPadMask_ & scarlett::input::PadDpadUp) == 0);
            bool downTrig = downKey || ((padMask & scarlett::input::PadDpadDown) != 0 && (prevPadMask_ & scarlett::input::PadDpadDown) == 0);
            bool okTrig = enterKey || ((padMask & scarlett::input::PadA) != 0 && (prevPadMask_ & scarlett::input::PadA) == 0);
            bool cancelTrig = escKey || ((padMask & scarlett::input::PadB) != 0 && (prevPadMask_ & scarlett::input::PadB) == 0);

            if (charMenuOpen_) {
                if (upTrig && !prevMenuUp_) charMenuSel_ = (charMenuSel_ + 5) % 6;
                if (downTrig && !prevMenuDown_) charMenuSel_ = (charMenuSel_ + 1) % 6;
                if (okTrig && !prevMenuOk_) ApplyCharacterMenuSelection();
                else if (cancelTrig && !prevMenuEsc_) { charMenuOpen_ = false; charMenuOpenAtomic_.store(false); }
            } else {
                if (upTrig && !prevMenuUp_) shopMenuSel_ = (shopMenuSel_ + 11) % 12;
                if (downTrig && !prevMenuDown_) shopMenuSel_ = (shopMenuSel_ + 1) % 12;
                if (okTrig && !prevMenuOk_) ApplyShopMenuSelection(hasSavedPosSnap);
                else if (cancelTrig && !prevMenuEsc_) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
            }

            prevMenuUp_ = upTrig;
            prevMenuDown_ = downTrig;
            prevMenuOk_ = okTrig;
            prevMenuEsc_ = cancelTrig;
        } else {
            prevMenuUp_ = false;
            prevMenuDown_ = false;
            prevMenuOk_ = false;
            prevMenuEsc_ = false;
        }
        prevPadMask_ = padMask;

        bool keySbDown = !ctrlAltDown && bindsSnap.vkScoreboard > 0 && ((GetAsyncKeyState(bindsSnap.vkScoreboard) & 0x8000) != 0);
        bool padSbDown = bindsSnap.padScoreboard != 0 && ((padMask & bindsSnap.padScoreboard) == bindsSnap.padScoreboard);
        bool showScoreboard = ready && !chatOpen_ && !charMenuOpen_ && !shopMenuOpen_ && (fg == search.best) && (keySbDown || padSbDown);

        const bool nothingToShow = snapshot.empty() && activeToast.empty() && activeFeed.empty() && !showScoreboard && !chatOpen_ && !charMenuOpen_ && !shopMenuOpen_;
        if (nothingToShow) {
            if (wasBlank_) return;
            std::memset(dibBits_, 0, static_cast<size_t>(w) * h * sizeof(uint32_t));
            wasBlank_ = true;
        } else {
            wasBlank_ = false;
            std::memset(dibBits_, 0, static_cast<size_t>(w) * h * sizeof(uint32_t));
            for (const auto& item : snapshot) {
                DrawSingleTag(item);
            }
            if (!activeFeed.empty()) {
                DrawEventFeed(activeFeed);
            }
            if (chatOpen_) {
                DrawChatPromptHeader();
            }
            if (charMenuOpen_) {
                DrawCharacterMenu(bindsSnap);
            }
            if (shopMenuOpen_) {
                DrawShopMenu(econCashSnap, econBankSnap, ownedVehSnap, hasSavedPosSnap);
            }
            if (showScoreboard) {
                DrawScoreboard(scoreboardSnap, scoreboardTitle, bindsSnap);
            }
            if (!activeToast.empty()) {
                DrawToastBanner(activeToast);
            }
        }

        if (!IsWindowVisible(hwnd_)) {
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        }
        SIZE size{w, h};
        POINT srcPt{0, 0};
        POINT dstPt{origin.x, origin.y};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        HDC screenDc = GetDC(nullptr);
        BOOL ulwOk = UpdateLayeredWindow(hwnd_, screenDc, &dstPt, &size, memDc_, &srcPt, 0, &blend, ULW_ALPHA);
        DWORD ulwErr = ulwOk ? 0 : GetLastError();
        ReleaseDC(nullptr, screenDc);
        if (!nothingToShow) {
            if (GetWindow(search.best, GW_HWNDPREV) != hwnd_ ||
                origin.x != lastOriginX_ || origin.y != lastOriginY_ || w != lastW_ || h != lastH_) {
                SetWindowPos(hwnd_, HWND_TOPMOST, origin.x, origin.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                lastOriginX_ = origin.x;
                lastOriginY_ = origin.y;
                lastW_ = w;
                lastH_ = h;
            }
        }

        bool logFirst = false;
        if (!nothingToShow) {
            std::lock_guard<std::mutex> lock(mu_);
            if (!loggedFirstRender_) {
                loggedFirstRender_ = true;
                logFirst = true;
            }
        }
        if (logFirst) {
            char diag[256];
            std::snprintf(
                diag,
                sizeof(diag),
                "NametagOverlay: gameHwnd=0x%p fg=0x%p samePid=%d rect=%dx%d@(%d,%d) tags=%zu toast=%d ulwOk=%d err=%lu",
                search.best,
                fg,
                (fgPid == GetCurrentProcessId()) ? 1 : 0,
                w,
                h,
                origin.x,
                origin.y,
                snapshot.size(),
                activeToast.empty() ? 0 : 1,
                ulwOk ? 1 : 0,
                static_cast<unsigned long>(ulwErr));
            std::lock_guard<std::mutex> lock(mu_);
            pendingLogs_.push_back(diag);
        }
    }

    void RunLoop() {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = hInst;
        wc.lpszClassName = kWndClass;
        RegisterClassExW(&wc);

        hwnd_ = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            kWndClass, L"ScarlettNametags", WS_POPUP,
            0, 0, 1, 1, nullptr, nullptr, hInst, nullptr);

        WNDCLASSEXW cwc{};
        cwc.cbSize = sizeof(cwc);
        cwc.lpfnWndProc = ChatContainerProc;
        cwc.hInstance = hInst;
        cwc.lpszClassName = kChatWndClass;
        chatBgBrush_ = CreateSolidBrush(RGB(20, 23, 31));
        cwc.hbrBackground = chatBgBrush_;
        RegisterClassExW(&cwc);

        chatHwnd_ = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            kChatWndClass, L"ScarlettChat", WS_POPUP | WS_BORDER,
            0, 0, 420, 30, nullptr, nullptr, hInst, nullptr);
        if (chatHwnd_) {
            SetWindowLongPtrW(chatHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            chatEdit_ = CreateWindowExW(
                0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                8, 5, 402, 20, chatHwnd_, nullptr, hInst, nullptr);
            if (chatEdit_) {
                SetWindowLongPtrW(chatEdit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
                origEditProc_ = reinterpret_cast<WNDPROC>(
                    SetWindowLongPtrW(chatEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ChatEditProc)));
                SendMessageW(chatEdit_, EM_SETLIMITTEXT, 160, 0);
            }
        }

        HDC screenDc = GetDC(nullptr);
        memDc_ = CreateCompatibleDC(screenDc);
        scratchDc_ = CreateCompatibleDC(screenDc);
        ReleaseDC(nullptr, screenDc);

        BITMAPINFO sbmi{};
        sbmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        sbmi.bmiHeader.biWidth = kScratchW;
        sbmi.bmiHeader.biHeight = -kScratchH;
        sbmi.bmiHeader.biPlanes = 1;
        sbmi.bmiHeader.biBitCount = 32;
        sbmi.bmiHeader.biCompression = BI_RGB;
        void* sBits = nullptr;
        scratchDib_ = CreateDIBSection(scratchDc_, &sbmi, DIB_RGB_COLORS, &sBits, nullptr, 0);
        scratchBits_ = static_cast<uint32_t*>(sBits);
        if (scratchDib_) oldScratchDib_ = SelectObject(scratchDc_, scratchDib_);

        font_ = CreateFontW(
            -15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        if (font_) {
            oldFont_ = SelectObject(scratchDc_, font_);
            if (chatEdit_) SendMessageW(chatEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
        }
        SetBkColor(scratchDc_, RGB(0, 0, 0));
        SetTextColor(scratchDc_, RGB(255, 255, 255));

        if (hwnd_) SetTimer(hwnd_, kTimerId, 33, nullptr);

        MSG msg{};
        while (running_.load() && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_TIMER && msg.hwnd == hwnd_) {
                RenderFrame();
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (chatEdit_ && origEditProc_) {
            SetWindowLongPtrW(chatEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origEditProc_));
            origEditProc_ = nullptr;
        }
        if (chatHwnd_) {
            DestroyWindow(chatHwnd_);
            chatHwnd_ = nullptr;
            chatEdit_ = nullptr;
        }
        if (chatBgBrush_) {
            DeleteObject(chatBgBrush_);
            chatBgBrush_ = nullptr;
        }
        UnregisterClassW(kChatWndClass, hInst);

        if (hwnd_) {
            KillTimer(hwnd_, kTimerId);
            if (ownerHwnd_) {
                SetWindowLongPtrW(hwnd_, GWLP_HWNDPARENT, 0);
                ownerHwnd_ = nullptr;
            }
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        if (font_) { SelectObject(scratchDc_, oldFont_); DeleteObject(font_); font_ = nullptr; }
        if (scratchDib_) { SelectObject(scratchDc_, oldScratchDib_); DeleteObject(scratchDib_); scratchDib_ = nullptr; }
        if (dib_) { SelectObject(memDc_, oldDib_); DeleteObject(dib_); dib_ = nullptr; }
        if (scratchDc_) { DeleteDC(scratchDc_); scratchDc_ = nullptr; }
        if (memDc_) { DeleteDC(memDc_); memDc_ = nullptr; }
        chatOpenAtomic_.store(false);
        charMenuOpenAtomic_.store(false);
        shopMenuOpenAtomic_.store(false);
        padReader_.Shutdown();
        UnregisterClassW(kWndClass, hInst);
    }

    static constexpr int kScratchW = 540;
    static constexpr int kScratchH = 32;

    std::mutex mu_;
    std::vector<NametagItem> items_;
    std::string toastText_;
    ULONGLONG toastExpiryMs_ = 0;
    std::vector<FeedEntry> feed_;
    std::vector<ScoreboardRow> scoreboardRows_;
    std::string scoreboardTitle_;
    std::vector<std::string> outgoingChats_;
    std::vector<CharActionRequest> pendingCharActions_;
    std::vector<ShopActionRequest> pendingShopActions_;
    InputBinds binds_;
    int64_t econCash_ = 5000;
    int64_t econBank_ = 15000;
    std::vector<std::string> ownedVehicles_;
    bool hasSavedPos_ = false;
    std::atomic<bool> gameplayReady_{false};
    std::atomic<bool> chatOpenAtomic_{false};
    std::atomic<bool> charMenuOpenAtomic_{false};
    std::atomic<bool> shopMenuOpenAtomic_{false};
    scarlett::input::GamepadReader padReader_;
    ULONGLONG startMs_ = 0;
    bool loggedFirstRender_ = false;
    bool loggedNoHwnd_ = false;
    std::vector<std::string> pendingLogs_;
    std::atomic<bool> running_{false};
    HANDLE thread_ = nullptr;
    DWORD threadId_ = 0;

    HWND hwnd_ = nullptr;
    HWND ownerHwnd_ = nullptr;
    HWND chatHwnd_ = nullptr;
    HWND chatEdit_ = nullptr;
    HBRUSH chatBgBrush_ = nullptr;
    WNDPROC origEditProc_ = nullptr;
    bool chatOpen_ = false;
    bool charMenuOpen_ = false;
    bool shopMenuOpen_ = false;
    int charMenuSel_ = 0;
    int shopMenuSel_ = 0;
    bool prevChatTrig_ = false;
    bool prevCharTrig_ = false;
    bool prevShopTrig_ = false;
    bool prevMenuUp_ = false;
    bool prevMenuDown_ = false;
    bool prevMenuOk_ = false;
    bool prevMenuEsc_ = false;
    uint32_t prevPadMask_ = 0;
    bool wasBlank_ = true;
    int lastOriginX_ = 0;
    int lastOriginY_ = 0;
    int lastW_ = 0;
    int lastH_ = 0;
    HDC memDc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HGDIOBJ oldDib_ = nullptr;
    uint32_t* dibBits_ = nullptr;
    int dibW_ = 0;
    int dibH_ = 0;

    HDC scratchDc_ = nullptr;
    HBITMAP scratchDib_ = nullptr;
    HGDIOBJ oldScratchDib_ = nullptr;
    uint32_t* scratchBits_ = nullptr;
    HFONT font_ = nullptr;
    HGDIOBJ oldFont_ = nullptr;
};

}  // namespace scarlett::ui
