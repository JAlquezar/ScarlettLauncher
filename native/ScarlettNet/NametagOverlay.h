// SPDX-License-Identifier: Apache-2.0
// Clean-room transparent Win32 layered overlay for floating 3D nametags & health bars.
#pragma once

#include <windows.h>

#include "NativeI18n.h"
#include "GamepadInput.h"
#include "InputBlocker.h"
#include "OwnPicture.h"
#include "PedCatalog.h"
#include "ScriptPainter.h"
#include "StudioMenu.h"
#include "WardrobeCatalog.h"

#include <algorithm>
#include <atomic>
#include <functional>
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
    bool speaking = false;
};

struct VerifiedPedEntry {
    uint8_t catId = 0;
    uint64_t hash = 0;
    std::string displayName;
};

enum class CharActionKind {
    SelectBaseProtagonist,
    SwapPartner,
    RestoreOriginal,
    MorphModel,
    MorphNearbyCitizen,
    CopyNearbyOutfit,
    EquipWardrobeItem,
    KnockOffProp,
    ResetProps,
    SetDirt,
    SetWetness,
    CleanOutfit,
    RandomizeLook,
    RotateCharacter,
    CycleStudioCamera,
    SetStudioCamZone,
    EnterRooftopStudio,
    ConfirmCharacterStudio,
    SaveAppearance,
};

struct CharActionRequest {
    CharActionKind kind = CharActionKind::MorphModel;
    uint64_t modelHash = 0;
    uint32_t maleHash = 0;
    uint32_t femaleHash = 0;
    int intParam = 0;
    float floatParam = 0.0f;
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
    int vkChat = 'Y';
    int vkScoreboard = VK_F2;
    int vkCharacter = VK_F3;
    int vkShop = VK_F11;
    uint32_t padChat = scarlett::input::PadLB | scarlett::input::PadDpadUp;
    uint32_t padScoreboard = scarlett::input::PadLB | scarlett::input::PadDpadDown;
    uint32_t padCharacter = scarlett::input::PadRB | scarlett::input::PadDpadRight;
    uint32_t padShop = scarlett::input::PadRB | scarlett::input::PadDpadLeft;
    uint32_t padVoice = scarlett::input::PadRB | scarlett::input::PadDpadDown;
    std::string keyChatLabel = "Y";
    std::string keyScoreboardLabel = "F2";
    std::string keyCharacterLabel = "F3";
    std::string keyShopLabel = "F11";
};

struct NametagItem {
    std::string label;
    float normX = 0.0f;
    float normY = 0.0f;
    float distMeters = 0.0f;
    float healthPct = 1.0f;
    bool dead = false;
    bool shooting = false;
    int32_t armour = 0;
    bool speaking = false;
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

    /// What the scripts drew in the last frame of the game. If the game stops they do not stay painted.
    void SetShapes(std::vector<script::Shape> shapes) {
        std::lock_guard<std::mutex> lock(mu_);
        shapes_ = std::move(shapes);
        shapesUntilMs_ = GetTickCount64() + 400;
    }

    void SetExternalD3dCompositing(bool active, int canvasW, int canvasH) {
        externalD3dActive_.store(active, std::memory_order_release);
        if (active && canvasW > 0 && canvasH > 0) {
            externalD3dW_.store(canvasW, std::memory_order_release);
            externalD3dH_.store(canvasH, std::memory_order_release);
        }
        if (!active) {
            std::lock_guard<std::mutex> lock(d3dSnapMu_);
            d3dSnapHasContent_ = false;
        }
    }

    /// Its picture for the frame of the game, and who says whether that frame takes it. Before Start.
    OwnPicture& Picture() { return own_; }
    void SetInFrame(std::function<bool()> inFrame) { inFrame_ = std::move(inFrame); }

    bool CompositeOntoRgba(uint8_t* dstRgba, int dstW, int dstH) {
        if (!dstRgba || dstW <= 0 || dstH <= 0) return false;
        std::lock_guard<std::mutex> lock(d3dSnapMu_);
        if (!d3dSnapHasContent_ || d3dSnapW_ <= 0 || d3dSnapH_ <= 0 ||
            d3dSnapBgra_.size() < static_cast<size_t>(d3dSnapW_) * static_cast<size_t>(d3dSnapH_)) {
            return false;
        }
        const bool sameDims = (d3dSnapW_ == dstW && d3dSnapH_ == dstH);
        for (int y = 0; y < dstH; ++y) {
            const int sy = sameDims ? y : (y * d3dSnapH_) / dstH;
            const uint32_t* srcRow = d3dSnapBgra_.data() + static_cast<size_t>(sy) * static_cast<size_t>(d3dSnapW_);
            uint8_t* dstRow = dstRgba + static_cast<size_t>(y) * static_cast<size_t>(dstW) * 4ULL;
            for (int x = 0; x < dstW; ++x) {
                const int sx = sameDims ? x : (x * d3dSnapW_) / dstW;
                const uint32_t px = srcRow[sx];
                if (px == 0) continue;
                const uint32_t sa = (px >> 24) & 0xFFU;
                if (sa == 0) continue;
                uint32_t sr = (px >> 16) & 0xFFU;
                uint32_t sg = (px >> 8) & 0xFFU;
                uint32_t sb = px & 0xFFU;
                if (sa < 255U) {
                    const uint32_t half = sa / 2U;
                    sr = (std::min)(255U, (sr * 255U + half) / sa);
                    sg = (std::min)(255U, (sg * 255U + half) / sa);
                    sb = (std::min)(255U, (sb * 255U + half) / sa);
                }
                uint8_t* dst = dstRow + static_cast<size_t>(x) * 4ULL;
                const uint32_t da = dst[3];
                if (sa == 255U || da == 0U) {
                    dst[0] = static_cast<uint8_t>(sr);
                    dst[1] = static_cast<uint8_t>(sg);
                    dst[2] = static_cast<uint8_t>(sb);
                    dst[3] = static_cast<uint8_t>(sa);
                } else {
                    const uint32_t inv = 255U - sa;
                    const uint32_t numA = sa * 255U + da * inv;
                    const uint32_t outA = (numA + 127U) / 255U;
                    if (outA > 0U) {
                        const uint32_t numR = sr * sa * 255U + static_cast<uint32_t>(dst[0]) * da * inv;
                        const uint32_t numG = sg * sa * 255U + static_cast<uint32_t>(dst[1]) * da * inv;
                        const uint32_t numB = sb * sa * 255U + static_cast<uint32_t>(dst[2]) * da * inv;
                        const uint32_t den = outA * 255U;
                        dst[0] = static_cast<uint8_t>((std::min)(255U, (numR + den / 2U) / den));
                        dst[1] = static_cast<uint8_t>((std::min)(255U, (numG + den / 2U) / den));
                        dst[2] = static_cast<uint8_t>((std::min)(255U, (numB + den / 2U) / den));
                        dst[3] = static_cast<uint8_t>((std::min)(255U, outA));
                    }
                }
            }
        }
        return true;
    }

    /// What the player is told, for who keeps it. Once, before anything else.
    void SetListener(std::function<void(const std::string&)> listener) { listener_ = std::move(listener); }

    void ShowToast(const std::string& text, ULONGLONG durationMs = 4500) {
        if (text.empty()) return;
        if (listener_) listener_(text);
        std::lock_guard<std::mutex> lock(mu_);
        toastText_ = text;
        toastExpiryMs_ = GetTickCount64() + durationMs;
    }

    void ShowHitMarker(int32_t damage, bool isKill) {
        std::lock_guard<std::mutex> lock(mu_);
        hitMarkerDamage_ = damage;
        hitMarkerKill_ = isKill;
        hitMarkerExpiryMs_ = GetTickCount64() + (isKill ? 650ULL : 420ULL);
    }

    void ShowDamageFlash(int32_t damage, const std::string& attacker) {
        std::lock_guard<std::mutex> lock(mu_);
        dmgFlashAmount_ = damage;
        dmgFlashAttacker_ = attacker;
        dmgFlashExpiryMs_ = GetTickCount64() + 650ULL;
    }

    void PushEvent(EventKind kind, const std::string& text, ULONGLONG durationMs = 7500) {
        if (text.empty()) return;
        if (listener_) listener_(text);
        std::lock_guard<std::mutex> lock(mu_);
        FeedEntry entry{kind, text, GetTickCount64() + durationMs};
        feed_.push_back(std::move(entry));
        // Six of the chat and six of the rest, that are in another place.
        const auto same = [kind](const FeedEntry& e) { return (e.kind == EventKind::Chat) == (kind == EventKind::Chat); };
        if (std::count_if(feed_.begin(), feed_.end(), same) > 6) feed_.erase(std::find_if(feed_.begin(), feed_.end(), same));
    }

    void ClearChat() {
        std::lock_guard<std::mutex> lock(mu_);
        feed_.erase(std::remove_if(feed_.begin(), feed_.end(), [](const FeedEntry& e) { return e.kind == EventKind::Chat; }), feed_.end());
    }

    /// A page draws the chat: here the key only says that it was used.
    void ChatByPage(bool on) { chatByPage_.store(on); chatAsked_.store(false); if (on) ClearChat(); }
    bool TakeChatAsk() { return chatAsked_.exchange(false); }
    /// The page of a resource has the menu of how the player looks: the key only says that it was used.
    void LooksByPage(bool on) { looksByPage_.store(on); looksAsked_.store(0); }
    int TakeLooksAsk() { return looksAsked_.exchange(0); }
    void WriteChat(const std::string& line) {
        std::lock_guard<std::mutex> lock(mu_);
        if (outgoingChats_.size() < 32) outgoingChats_.push_back(line);
    }
    void NoticesTo(float y) { noticesTo_.store(y); }

    /// Which of these are drawn here. The others are off, or a resource draws its own.
    void SetParts(bool chat, bool list, bool shop) { chatWanted_.store(chat); listWanted_.store(list); shopWanted_.store(shop); }

    struct ChatSuggestion { std::string name, rest; };
    /// What to show under the chat while an order is written. Once, before anything else.
    void SetSuggester(std::function<std::vector<ChatSuggestion>(const std::string&)> suggester) { suggester_ = std::move(suggester); }

    void UpdateScoreboard(std::vector<ScoreboardRow> rows, const std::string& serverTitle) {
        std::lock_guard<std::mutex> lock(mu_);
        scoreboardRows_ = std::move(rows);
        scoreboardTitle_ = serverTitle;
    }

    void SetModeStatus(const std::string& gameMode, bool friendlyFire) {
        std::lock_guard<std::mutex> lock(mu_);
        gameMode_ = gameMode.empty() ? "freeroam" : gameMode;
        friendlyFire_ = friendlyFire;
    }

    void SetRevivePrompt(const std::string& promptText) {
        std::lock_guard<std::mutex> lock(mu_);
        revivePrompt_ = promptText;
    }

    /// The menu of the game goes over everything: nothing of ours is drawn on it nor listens to its keys.
    void SetGameMenuOpen(bool open) { gameMenuOpen_.store(open); }

    void SetGameplayReady(bool ready) {
        gameplayReady_.store(ready);
    }

    void SetVoiceHudState(bool enabled, bool muted, int talkChannel, const std::string& pttLabel) {
        std::lock_guard<std::mutex> lock(mu_);
        voiceEnabled_ = enabled;
        voiceMuted_ = muted;
        voiceTalkChannel_ = talkChannel;
        voicePttLabel_ = pttLabel.empty() ? "V" : pttLabel;
    }

    void OpenCharacterStudio(bool initialRequired, bool isFemale) {
        std::lock_guard<std::mutex> lock(mu_);
        studioInitialReq_ = initialRequired;
        studioOpenReq_ = true;
        charIsFemale_ = isFemale;
    }

    void CloseCharacterStudioOverlay() {
        std::lock_guard<std::mutex> lock(mu_);
        studioInitialReq_ = false;
        studioOpenReq_ = false;
    }

    void SetStudioOverlayState(bool active, bool initialRequired, bool isFemale, int camZone) {
        std::lock_guard<std::mutex> lock(mu_);
        studioOpenReq_ = active;
        studioInitialReq_ = active && initialRequired;
        charIsFemale_ = isFemale;
        studioCamZoneLabel_ = camZone;
    }

    void SetVerifiedPedCatalog(std::vector<VerifiedPedEntry> list) {
        if (list.empty()) return;
        std::lock_guard<std::mutex> lock(mu_);
        verifiedPeds_ = std::move(list);
    }

    bool IsInputCaptured() const {
        return chatOpenAtomic_.load() || charMenuOpenAtomic_.load() || shopMenuOpenAtomic_.load() || scoreboardOpenAtomic_.load();
    }

    /// The buttons to speak are down in the gamepad.
    bool PadTalks(ULONGLONG nowMs) const { const ULONGLONG at = padTalkMs_.load(); return at != 0 && nowMs < at + 120; }

    void SetInputBinds(
        const std::string& keyChat,
        const std::string& keyScoreboard,
        const std::string& keyCharacter,
        const std::string& keyShop,
        const std::string& padChat,
        const std::string& padScoreboard,
        const std::string& padCharacter,
        const std::string& padShop,
        const std::string& padVoice) {
        InputBinds next{};
        next.vkChat = scarlett::input::ParseKeyBindVk(keyChat, 'Y');
        next.vkScoreboard = scarlett::input::ParseKeyBindVk(keyScoreboard, VK_F2);
        next.vkCharacter = scarlett::input::ParseKeyBindVk(keyCharacter, VK_F3);
        next.vkShop = scarlett::input::ParseKeyBindVk(keyShop, VK_F11);
        next.padChat = scarlett::input::ParsePadBindMask(padChat, scarlett::input::PadLB | scarlett::input::PadDpadUp);
        next.padScoreboard = scarlett::input::ParsePadBindMask(padScoreboard, scarlett::input::PadLB | scarlett::input::PadDpadDown);
        next.padCharacter = scarlett::input::ParsePadBindMask(padCharacter, scarlett::input::PadRB | scarlett::input::PadDpadRight);
        next.padShop = scarlett::input::ParsePadBindMask(padShop, scarlett::input::PadRB | scarlett::input::PadDpadLeft);
        next.padVoice = scarlett::input::ParsePadBindMask(padVoice, scarlett::input::PadRB | scarlett::input::PadDpadDown);
        next.keyChatLabel = keyChat.empty() ? "Y" : keyChat;
        next.keyScoreboardLabel = keyScoreboard.empty() ? "F2" : keyScoreboard;
        next.keyCharacterLabel = keyCharacter.empty() ? "F3" : keyCharacter;
        next.keyShopLabel = keyShop.empty() ? "F11" : keyShop;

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

    /// Measured on a screen of 1080 rows. The menus have rows and columns of their own, and stay as they were.
    int S(int n) const { return static_cast<int>(static_cast<float>(n) * scale_ + 0.5f); }
    /// While it lives, what is written has the size of the window.
    struct Large {
        explicit Large(NametagOverlay& o) : o_(o) {
            const float want = (std::max)(1.0f, (std::min)(2.0f, static_cast<float>(o.dibH_) / 1080.0f));
            if (want < 1.01f || !o.scratchDc_) return;
            if (!o.fontLarge_ || want != o.largeScale_) {
                if (o.fontLarge_) DeleteObject(o.fontLarge_);
                o.fontLarge_ = Font(static_cast<int>(15.0f * want + 0.5f));
                o.largeScale_ = want;
            }
            if (!o.fontLarge_) return;
            before_ = SelectObject(o.scratchDc_, o.fontLarge_);
            o.scale_ = want;
        }
        ~Large() { if (before_) { SelectObject(o_.scratchDc_, before_); o_.scale_ = 1.0f; } }
        Large(const Large&) = delete;
        Large& operator=(const Large&) = delete;
        NametagOverlay& o_;
        HGDIOBJ before_ = nullptr;
    };
    static HFONT Font(int pixels) {
        return CreateFontW(-pixels, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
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
        char textBuf[128];
        const char* micPfx = item.speaking ? "[MIC] " : "";
        if (item.dead) {
            std::snprintf(textBuf, sizeof(textBuf), "%s [KO]", item.label.c_str());
        } else if (item.shooting) {
            std::snprintf(textBuf, sizeof(textBuf), "%s%s [!] \xC2\xB7 %.0fm", micPfx, item.label.c_str(), item.distMeters);
        } else if (item.distMeters < 10.0f) {
            std::snprintf(textBuf, sizeof(textBuf), "%s%s \xC2\xB7 %.1fm", micPfx, item.label.c_str(), item.distMeters);
        } else {
            std::snprintf(textBuf, sizeof(textBuf), "%s%s \xC2\xB7 %.0fm", micPfx, item.label.c_str(), item.distMeters);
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

        int pillW = (std::max)(S(74), textW + S(22));
        bool hasArmourBar = (!item.dead && item.armour > 0);
        int pillH = S(hasArmourBar ? 35 : 30);
        int centerX = static_cast<int>(item.normX * static_cast<float>(dibW_));
        int anchorY = static_cast<int>(item.normY * static_cast<float>(dibH_));
        int x0 = (std::max)(4, (std::min)(dibW_ - pillW - 4, centerX - pillW / 2));
        int y0 = (std::max)(4, (std::min)(dibH_ - pillH - 4, anchorY - pillH - S(8)));

        uint8_t brR = item.dead ? 120 : (item.speaking ? 63 : (item.shooting ? 255 : 226));
        uint8_t brG = item.dead ? 124 : (item.speaking ? 191 : (item.shooting ? 176 : 59));
        uint8_t brB = item.dead ? 136 : (item.speaking ? 127 : (item.shooting ? 48 : 78));
        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, pillW, pillH, S(6),
            15, 17, 23, item.dead ? 175 : 210,
            brR, brG, brB, item.dead ? 150 : 185,
            !item.dead);

        int txStart = x0 + (pillW - textW) / 2 + 2;
        int tyStart = y0 + S(3);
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

        int barW = pillW - S(18);
        int barX = x0 + S(10);
        int barY = y0 + pillH - S(hasArmourBar ? 13 : 8);
        FillRect(dibBits_, dibW_, dibW_, dibH_, barX, barY, barW, S(4), PremulBgra(40, 44, 54, 225));
        float pct = (std::max)(0.0f, (std::min)(1.0f, item.healthPct));
        int fillW = static_cast<int>(pct * static_cast<float>(barW));
        if (!item.dead && fillW > 0) {
            uint8_t hr = (pct > 0.5f) ? 52 : ((pct > 0.25f) ? 251 : 226);
            uint8_t hg = (pct > 0.5f) ? 211 : ((pct > 0.25f) ? 191 : 59);
            uint8_t hb = (pct > 0.5f) ? 153 : ((pct > 0.25f) ? 36 : 78);
            FillRect(dibBits_, dibW_, dibW_, dibH_, barX, barY, fillW, S(4), PremulBgra(hr, hg, hb, 245));
        }
        if (hasArmourBar) {
            int aBarY = barY + S(5);
            FillRect(dibBits_, dibW_, dibW_, dibH_, barX, aBarY, barW, S(3), PremulBgra(35, 42, 56, 220));
            float aPct = (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(item.armour) / 100.0f));
            int aW = static_cast<int>(aPct * static_cast<float>(barW));
            if (aW > 0) {
                FillRect(dibBits_, dibW_, dibW_, dibH_, barX, aBarY, aW, S(3), PremulBgra(56, 189, 248, 245));
            }
        }

        // Small downward pointer triangle anchored under the pill
        int triCx = x0 + pillW / 2;
        int triY0 = y0 + pillH;
        uint32_t triColor = PremulBgra(brR, brG, brB, item.dead ? 150 : 210);
        for (int row = 0; row < S(5); ++row) {
            int py = triY0 + row;
            if (py < 0 || py >= dibH_) break;
            int halfW = S(5) - 1 - row;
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

        int pillW = (std::min)(dibW_ - 32, (std::max)(S(160), textW + S(28)));
        int pillH = S(28);
        int x0 = (dibW_ - pillW) / 2;
        int y0 = S(26);
        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, pillW, pillH, S(7),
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
        const int cardH = S(26);
        const int gap = S(5);
        const int maxCardW = (std::min)(S(430), dibW_ - S(48));
        int baseBottom = static_cast<int>(static_cast<float>(dibH_) * 0.68f) - (chatOpen_ ? S(24) : 0);
        // What happens in the server is on the right side, under the notices of the resources, and does not take the place of who speaks.
        const int newsTop = static_cast<int>(static_cast<float>(dibH_) * (std::max)(0.16f, noticesTo_.load()));

        int spoken = 0, news = 0;
        for (auto it = feed.rbegin(); it != feed.rend(); ++it) {
            const bool chat = it->kind == EventKind::Chat;
            if (chat && chatByPage_.load()) continue;  // the page took it while this one was on its way
            std::wstring wText = Utf8ToWide(it->text.c_str());
            int textW = 0, textH = 0;
            if (!RasterizeToScratch(wText, maxCardW - S(22), textW, textH)) continue;

            int cardW = (std::min)(maxCardW, (std::max)(S(130), textW + S(22)));
            int x0 = chat ? S(24) : dibW_ - S(24) - cardW;
            int y0 = chat ? baseBottom - ++spoken * (cardH + gap) : newsTop + news++ * (cardH + gap);
            if (y0 < 16 || y0 + cardH > dibH_) continue;

            uint8_t sr = 226, sg = 59, sb = 78;
            EventStripeColor(it->kind, sr, sg, sb);
            FillRoundedPill(
                dibBits_, dibW_, dibW_, dibH_,
                x0, y0, cardW, cardH, S(6),
                14, 17, 24, 212,
                sr, sg, sb, 145,
                true, sr, sg, sb);

            BlitScratchText(x0 + S(12), y0 + (cardH - textH) / 2, textW, textH, 244, 246, 250);
        }
    }

    void DrawRevivePrompt(const std::string& prompt) {
        if (!dibBits_ || !scratchBits_ || prompt.empty()) return;
        int tw = 0, th = 0;
        if (!RasterizeToScratch(Utf8ToWide(prompt.c_str()), dibW_ - 64, tw, th)) return;
        int pillW = (std::min)(dibW_ - 32, (std::max)(S(180), tw + S(28)));
        int pillH = S(30);
        int x0 = (dibW_ - pillW) / 2;
        int y0 = dibH_ - pillH - S(42);
        if (y0 < 16) return;
        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, pillW, pillH, S(7),
            12, 24, 20, 232,
            63, 191, 127, 220,
            true, 63, 191, 127);
        BlitScratchText(x0 + (pillW - tw) / 2 + 2, y0 + (pillH - th) / 2, tw, th, 230, 255, 242);
    }

    void DrawScoreboard(const std::vector<ScoreboardRow>& rows, const std::string& serverTitle, const std::string& gameMode, bool friendlyFire, const InputBinds& binds) {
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

        std::string upperMode = gameMode.empty() ? "FREEROAM" : gameMode;
        for (char& ch : upperMode) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        bool pvp = friendlyFire || upperMode == "DEATHMATCH";
        char hdrBuf[160];
        std::snprintf(
            hdrBuf, sizeof(hdrBuf),
            "%s (%zu)  \xC2\xB7  %s (%s)",
            serverTitle.empty() ? scarlett::i18n::Tr("SCARLETT ONLINE", "SCARLETT ONLINE") : serverTitle.c_str(),
            rows.size(),
            upperMode.c_str(),
            pvp ? "PvP ON" : "FF OFF");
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
            for (int s = 0; s < r.wantedLevel && s < 6; ++s) stars += "\xE2\x98\x85";

            char lineBuf[224];
            const char* micTag = r.speaking ? " [MIC]" : "";
            if (!stars.empty()) {
                std::snprintf(lineBuf, sizeof(lineBuf), "%s   %s%s   [%s]", r.name.c_str(), r.detail.c_str(), micTag, stars.c_str());
            } else {
                std::snprintf(lineBuf, sizeof(lineBuf), "%s   %s%s", r.name.c_str(), r.detail.c_str(), micTag);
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

    int GetCharTabItemCount(int tab) const {
        if (tab == 0) return 11;
        if (tab == 1) return 10;  // 9 Face & Hair categories + Confirm CTA
        if (tab == 2) return 10;  // 9 Clothing categories + Confirm CTA
        return 14;                // 7 Accessories categories + 6 FX/Props + Confirm CTA
    }

    std::vector<VerifiedPedEntry> SnapshotCategoryPeds(int catFilter) {
        std::vector<VerifiedPedEntry> allCopy;
        {
            std::lock_guard<std::mutex> lock(mu_);
            allCopy = verifiedPeds_;
        }
        if (allCopy.empty()) {
            allCopy = {
                {0, 0x3B629271B16A085EULL, "Dante (Story)"},
                {0, 0xAC9A0A25B567AAB7ULL, "Elena (Story)"},
                {0, 0x3D4B2FC9141785F8ULL, "Marcus (Story)"},
            };
        }
        if (catFilter <= 0) return allCopy;
        uint8_t wantCat = static_cast<uint8_t>(catFilter - 1);
        std::vector<VerifiedPedEntry> filtered;
        for (const auto& e : allCopy) {
            if (e.catId == wantCat) filtered.push_back(e);
        }
        return filtered.empty() ? allCopy : filtered;
    }

    uint8_t GetCategoryIdForRow(int tab, int row) const {
        if (tab == 1 && row >= 0 && row < 9) return static_cast<uint8_t>(row);          // 0..8
        if (tab == 2 && row >= 0 && row < 9) return static_cast<uint8_t>(9 + row);      // 9..17
        if (tab == 3 && row >= 0 && row < 7) return static_cast<uint8_t>(18 + row);     // 18..24
        return 0xFF;
    }

    /// A button as it is written on the gamepad that is in use. Without one, as on the one of Xbox.
    static std::string Pad(uint32_t button) { return scarlett::pads::NameOf(scarlett::pads::InUse().load(), button); }

    void DrawCharacterMenu(const InputBinds& binds) {
        if (!dibBits_ || !scratchBits_ || !charMenuOpen_) return;
        const int itemCount = GetCharTabItemCount(charTab_);
        const int rowH = 25;
        const int hdrH = 74;
        const int footH = 40;
        const int panelW = (std::min)(468, dibW_ - 48);
        const int panelH = hdrH + itemCount * rowH + footH + 10;
        const int x0 = 24;
        const int y0 = 34;
        if (x0 + panelW >= dibW_ || y0 + panelH >= dibH_) return;

        FillRoundedPill(
            dibBits_, dibW_, dibW_, dibH_,
            x0, y0, panelW, panelH, 10,
            13, 16, 23, 242,
            226, 59, 78, 225,
            true, 226, 59, 78);

        const char* hdr = studioModeOverlay_
            ? scarlett::i18n::Tr("SCARLETT CHARACTER STUDIO", "ESTUDIO DE PERSONAJE SCARLETT")
            : scarlett::i18n::Tr("SCARLETT CHARACTER & WARDROBE", "EDITOR DE PERSONAJE Y VESTUARIO");
        int hw = 0, hh = 0;
        if (RasterizeToScratch(Utf8ToWide(hdr), panelW - 140, hw, hh)) {
            BlitScratchText(x0 + 16, y0 + 8, hw, hh, 255, 139, 152);
        }

        const char* camNamesEn[4] = {"Cam: Full Body", "Cam: Face", "Cam: Upper", "Cam: Lower"};
        const char* camNamesEs[4] = {"C\xC3\xA1m: Completo", "C\xC3\xA1m: Rostro", "C\xC3\xA1m: Torso", "C\xC3\xA1m: Piernas"};
        int cz = (std::max)(0, (std::min)(3, studioCamZoneLabel_));
        char badgeBuf[80];
        std::snprintf(
            badgeBuf, sizeof(badgeBuf), "%s  \xC2\xB7  %s",
            charIsFemale_ ? "Lucia (F)" : "Jason (M)",
            scarlett::i18n::Tr(camNamesEn[cz], camNamesEs[cz]));
        int bw = 0, bh = 0;
        if (RasterizeToScratch(Utf8ToWide(badgeBuf), panelW - 32, bw, bh)) {
            BlitScratchText(x0 + 16, y0 + 27, bw, bh, 150, 215, 185);
        }

        const char* tabNames[4] = {
            scarlett::i18n::Tr("1. Identity", "1. Identidad"),
            scarlett::i18n::Tr("2. Face/Hair", "2. Cara/Pelo"),
            scarlett::i18n::Tr("3. Clothing", "3. Ropa"),
            scarlett::i18n::Tr("4. Gear/FX", "4. Acc./FX"),
        };
        int tabW = (panelW - 28) / 4;
        for (int t = 0; t < 4; ++t) {
            int tx = x0 + 14 + t * tabW;
            int ty = y0 + 47;
            bool act = (t == charTab_);
            if (act) {
                FillRect(dibBits_, dibW_, dibW_, dibH_, tx, ty, tabW - 4, 21, PremulBgra(226, 59, 78, 175));
            } else {
                FillRect(dibBits_, dibW_, dibW_, dibH_, tx, ty, tabW - 4, 21, PremulBgra(28, 34, 48, 190));
            }
            int tw = 0, th = 0;
            if (RasterizeToScratch(Utf8ToWide(tabNames[t]), tabW - 8, tw, th)) {
                BlitScratchText(tx + (tabW - 4 - tw) / 2, ty + (21 - th) / 2, tw, th,
                    act ? 255 : 175, act ? 255 : 185, act ? 255 : 200);
            }
        }
        FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 12, y0 + hdrH, panelW - 24, 1, PremulBgra(60, 70, 88, 200));

        const char* ctaLabel = studioModeOverlay_
            ? scarlett::i18n::Tr("\xE2\x9C\x93 CONFIRM & ENTER VICE CITY", "\xE2\x9C\x93 CONFIRMAR Y ENTRAR A VICE CITY")
            : scarlett::i18n::Tr("\xE2\x9C\x93 SAVE APPEARANCE TO SERVER", "\xE2\x9C\x93 GUARDAR APARIENCIA EN SERVIDOR");

        std::vector<VerifiedPedEntry> catPeds = SnapshotCategoryPeds(pedCategoryIdx_);
        int pedTotal = static_cast<int>(catPeds.size());
        int pedIdx = (pedTotal > 0) ? ((pedModelIdx_ % pedTotal + pedTotal) % pedTotal) : 0;
        const char* catNameStr = (pedCategoryIdx_ == 0)
            ? scarlett::i18n::Tr("All Verified Models", "Todos Verificados")
            : scarlett::i18n::Tr(scarlett::peds::kPedCategoryNamesEn[pedCategoryIdx_ - 1], scarlett::peds::kPedCategoryNamesEs[pedCategoryIdx_ - 1]);
        char catRowBuf[160];
        std::snprintf(catRowBuf, sizeof(catRowBuf), "%s: \xE2\x97\x84 %d/9 \xE2\x96\xBA %s (%d)",
            scarlett::i18n::Tr("Category", "Categor\xC3\xAD" "a"),
            pedCategoryIdx_ + 1, catNameStr, pedTotal);
        char pedRowBuf[180];
        if (pedTotal > 0) {
            std::snprintf(pedRowBuf, sizeof(pedRowBuf), "%s: \xE2\x97\x84 %d/%d \xE2\x96\xBA %s",
                scarlett::i18n::Tr("Model [Enter]", "Modelo [Enter]"),
                pedIdx + 1, pedTotal, catPeds[static_cast<size_t>(pedIdx)].displayName.c_str());
        } else {
            std::snprintf(pedRowBuf, sizeof(pedRowBuf), "%s: --", scarlett::i18n::Tr("Model", "Modelo"));
        }

        const char* tab0[11] = {
            scarlett::i18n::Tr("Base: Jason Duval (Male)", "Base: Jason Duval (Hombre)"),
            scarlett::i18n::Tr("Base: Lucia Caminos (Female)", "Base: Lucia Caminos (Mujer)"),
            scarlett::i18n::Tr("Swap Protagonist (Jason <-> Lucia)", "Cambiar Protagonista (Jason <-> Lucia)"),
            scarlett::i18n::Tr("Restore Original Protagonist", "Restaurar Protagonista Original"),
            catRowBuf,
            pedRowBuf,
            scarlett::i18n::Tr("Random Character from Category", "Personaje Aleatorio de Categor\xC3\xAD" "a"),
            scarlett::i18n::Tr("Copy Nearby NPC (Model + Look)", "Copiar NPC cercano (Modelo + Ropa)"),
            studioModeOverlay_
                ? scarlett::i18n::Tr("Studio Mode Active (Rooftop)", "Modo Estudio Activo (Azotea)")
                : scarlett::i18n::Tr("Enter Rooftop Creator Studio", "Ir al Estudio en Azotea"),
            scarlett::i18n::Tr("Randomize Full Outfit [R]", "Look Aleatorio Completo [R]"),
            ctaLabel,
        };
        const char* tab3Fx[6] = {
            scarlett::i18n::Tr("Clean & Refresh Look", "Limpiar y Refrescar Aspecto"),
            scarlett::i18n::Tr("Dirt Level: 25%", "Suciedad: 25%"),
            scarlett::i18n::Tr("Dirt Level: 60%", "Suciedad: 60%"),
            scarlett::i18n::Tr("Wetness: 50% (Rain)", "Mojado: 50% (Lluvia)"),
            scarlett::i18n::Tr("Take Off Hat", "Quitar Gorra / Casco"),
            scarlett::i18n::Tr("Take Off Glasses", "Quitar Gafas"),
        };

        uint8_t genderMask = charIsFemale_ ? 2 : 1;
        for (int i = 0; i < itemCount; ++i) {
            bool isCtaRow = (i == itemCount - 1);
            int ry = y0 + hdrH + 5 + i * rowH;
            bool sel = (i == charMenuSel_);
            if (isCtaRow) {
                FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 10, ry + 1, panelW - 20, rowH - 3,
                    sel ? PremulBgra(52, 211, 153, 185) : PremulBgra(52, 211, 153, 60));
            } else if (sel) {
                FillRect(dibBits_, dibW_, dibW_, dibH_, x0 + 10, ry + 1, panelW - 20, rowH - 3, PremulBgra(226, 59, 78, 138));
            }

            std::string rowText;
            uint8_t catId = GetCategoryIdForRow(charTab_, i);
            if (isCtaRow) {
                rowText = (sel ? "\xE2\x96\xB6  " : "   ") + std::string(ctaLabel);
            } else if (catId != 0xFF) {
                const auto* cat = scarlett::wardrobe::FindCategory(catId);
                const char* catNm = cat ? scarlett::i18n::Tr(cat->nameEn, cat->nameEs) : "Item";
                int total = scarlett::wardrobe::CountItemsInCategory(catId, genderMask);
                int idx = (total > 0) ? (catSelections_[catId] % total) : 0;
                if (idx < 0) idx = 0;
                const auto* entry = scarlett::wardrobe::GetItemInCategory(catId, genderMask, idx);
                char rowBuf[192];
                if (total > 0 && entry) {
                    std::snprintf(rowBuf, sizeof(rowBuf), "%s%s: \xE2\x97\x84 %d/%d \xE2\x96\xBA %s",
                        sel ? "\xE2\x96\xB6 " : "  ", catNm, idx + 1, total, entry->name);
                } else {
                    std::snprintf(rowBuf, sizeof(rowBuf), "%s%s: --", sel ? "\xE2\x96\xB6 " : "  ", catNm);
                }
                rowText = rowBuf;
            } else if (charTab_ == 0) {
                rowText = (sel ? "\xE2\x96\xB6  " : "   ") + std::string(tab0[i]);
            } else {
                int fxIdx = i - 7;
                const char* lbl = (fxIdx >= 0 && fxIdx < 6) ? tab3Fx[fxIdx] : "";
                rowText = (sel ? "\xE2\x96\xB6  " : "   ") + std::string(lbl);
            }

            int rw = 0, rh = 0;
            if (RasterizeToScratch(Utf8ToWide(rowText.c_str()), panelW - 28, rw, rh)) {
                uint8_t cr = isCtaRow ? (sel ? 14 : 185) : (sel ? 255 : 225);
                uint8_t cg = isCtaRow ? (sel ? 28 : 250) : (sel ? 255 : 230);
                uint8_t cb = isCtaRow ? (sel ? 20 : 215) : (sel ? 255 : 238);
                BlitScratchText(x0 + 14, ry + (rowH - rh) / 2, rw, rh, cr, cg, cb);
            }
        }

        const std::string foot1 = "Tab/" + Pad(scarlett::pads::kL1) + "-" + Pad(scarlett::pads::kR1) + scarlett::i18n::Tr(
            ": Section  \xC2\xB7  \xE2\x86\x90\xE2\x86\x92: Change  \xC2\xB7  PgUp/PgDn: \xC2\xB1" "10",
            ": Pesta\xC3\xB1" "a  \xC2\xB7  \xE2\x86\x90\xE2\x86\x92: Cambiar  \xC2\xB7  ReP\xC3\xA1g/AvP\xC3\xA1g: \xC2\xB1" "10");
        const char* foot2 = scarlett::i18n::Tr(
            "Q/E: Rotate  \xC2\xB7  C: Camera  \xC2\xB7  R: Random  \xC2\xB7  Enter/%s: Apply",
            "Q/E: Rotar  \xC2\xB7  C: C\xC3\xA1mara  \xC2\xB7  R: Aleatorio  \xC2\xB7  Enter/%s: Aplicar");
        char foot2Text[160];
        std::snprintf(foot2Text, sizeof(foot2Text), foot2, Pad(scarlett::pads::kA).c_str());
        int fw1 = 0, fh1 = 0, fw2 = 0, fh2 = 0;
        if (RasterizeToScratch(Utf8ToWide(foot1.c_str()), panelW - 24, fw1, fh1)) {
            BlitScratchText(x0 + 14, y0 + panelH - footH + 2, fw1, fh1, 155, 165, 185);
        }
        if (RasterizeToScratch(Utf8ToWide(foot2Text), panelW - 24, fw2, fh2)) {
            BlitScratchText(x0 + 14, y0 + panelH - footH + 19, fw2, fh2, 130, 195, 165);
        }
        (void)binds;
    }

    void EmitWardrobeSlotItem(uint8_t catId, int delta) {
        uint8_t genderMask = charIsFemale_ ? 2 : 1;
        int total = scarlett::wardrobe::CountItemsInCategory(catId, genderMask);
        if (total <= 0) return;
        int nextIdx = (catSelections_[catId] + delta + total) % total;
        catSelections_[catId] = nextIdx;
        const auto* entry = scarlett::wardrobe::GetItemInCategory(catId, genderMask, nextIdx);
        const auto* cat = scarlett::wardrobe::FindCategory(catId);
        if (!entry) return;

        CharActionRequest req{};
        req.kind = CharActionKind::EquipWardrobeItem;
        req.maleHash = entry->hash;
        req.femaleHash = entry->hash;
        req.intParam = static_cast<int>(catId);
        req.label = entry->name;

        std::lock_guard<std::mutex> lock(mu_);
        pendingCharActions_.push_back(std::move(req));
        if (cat && studioModeOverlay_) {
            CharActionRequest camReq{};
            camReq.kind = CharActionKind::SetStudioCamZone;
            camReq.intParam = static_cast<int>(cat->camZone);
            pendingCharActions_.push_back(std::move(camReq));
        }
    }

    void ApplyCharacterMenuSelection() {
        CharActionRequest req{};
        bool push = true;
        int cnt = GetCharTabItemCount(charTab_);
        bool isCtaRow = (charMenuSel_ == cnt - 1);

        if (isCtaRow) {
            req.kind = studioModeOverlay_ ? CharActionKind::ConfirmCharacterStudio : CharActionKind::SaveAppearance;
            req.label = "Confirm";
            std::lock_guard<std::mutex> lock(mu_);
            pendingCharActions_.push_back(std::move(req));
            if (!studioModeOverlay_) {
                charMenuOpen_ = false;
                charMenuOpenAtomic_.store(false);
            }
            return;
        }

        uint8_t catId = GetCategoryIdForRow(charTab_, charMenuSel_);
        if (catId != 0xFF) {
            EmitWardrobeSlotItem(catId, 0);
            return;
        }

        if (charTab_ == 0) {
            switch (charMenuSel_) {
                case 0: req.kind = CharActionKind::SelectBaseProtagonist; req.intParam = 0; req.label = "Jason"; charIsFemale_ = false; break;
                case 1: req.kind = CharActionKind::SelectBaseProtagonist; req.intParam = 1; req.label = "Lucia"; charIsFemale_ = true; break;
                case 2: req.kind = CharActionKind::SwapPartner; req.label = "Partner"; break;
                case 3: req.kind = CharActionKind::RestoreOriginal; req.label = "Original"; break;
                case 4: {
                    pedCategoryIdx_ = (pedCategoryIdx_ + 1) % 9;
                    pedModelIdx_ = 0;
                    push = false;
                    break;
                }
                case 5: {
                    std::vector<VerifiedPedEntry> list = SnapshotCategoryPeds(pedCategoryIdx_);
                    if (!list.empty()) {
                        int idx = (pedModelIdx_ % static_cast<int>(list.size()) + static_cast<int>(list.size())) % static_cast<int>(list.size());
                        const VerifiedPedEntry& pick = list[static_cast<size_t>(idx)];
                        req.kind = CharActionKind::MorphModel;
                        req.modelHash = pick.hash;
                        req.label = pick.displayName;
                    } else {
                        push = false;
                    }
                    break;
                }
                case 6: {
                    std::vector<VerifiedPedEntry> list = SnapshotCategoryPeds(pedCategoryIdx_);
                    if (!list.empty()) {
                        ULONGLONG seed = GetTickCount64() * 6364136223846793005ULL + 1442695040888963407ULL;
                        int idx = static_cast<int>((seed >> 32) % static_cast<uint64_t>(list.size()));
                        pedModelIdx_ = idx;
                        const VerifiedPedEntry& pick = list[static_cast<size_t>(idx)];
                        req.kind = CharActionKind::MorphModel;
                        req.modelHash = pick.hash;
                        req.label = pick.displayName;
                    } else {
                        push = false;
                    }
                    break;
                }
                case 7: req.kind = CharActionKind::MorphNearbyCitizen; req.label = "NPC"; break;
                case 8:
                    if (studioModeOverlay_) push = false;
                    else { req.kind = CharActionKind::EnterRooftopStudio; req.label = "Studio"; }
                    break;
                case 9:
                    req.kind = CharActionKind::RandomizeLook;
                    req.intParam = charIsFemale_ ? 2 : 1;
                    req.label = "Random";
                    break;
                default: push = false; break;
            }
        } else if (charTab_ == 3) {
            int fxIdx = charMenuSel_ - 7;
            switch (fxIdx) {
                case 0: req.kind = CharActionKind::CleanOutfit; req.label = "Clean"; break;
                case 1: req.kind = CharActionKind::SetDirt; req.floatParam = 0.25f; req.label = "25%"; break;
                case 2: req.kind = CharActionKind::SetDirt; req.floatParam = 0.60f; req.label = "60%"; break;
                case 3: req.kind = CharActionKind::SetWetness; req.floatParam = 0.50f; req.label = "50%"; break;
                case 4: req.kind = CharActionKind::KnockOffProp; req.intParam = 1; req.label = "No Hat"; break;
                case 5: req.kind = CharActionKind::KnockOffProp; req.intParam = 2; req.label = "No Glasses"; break;
                default: push = false; break;
            }
        } else {
            push = false;
        }

        if (push) {
            std::lock_guard<std::mutex> lock(mu_);
            pendingCharActions_.push_back(std::move(req));
        }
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
        const int x0 = 24;
        const int y0 = 64;
        if (x0 + panelW >= dibW_ || y0 + panelH >= dibH_) return;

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
                const char* nm = scarlett::i18n::Tr(kVehRows[i].en, kVehRows[i].es);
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
            "\xE2\x86\x91\xE2\x86\x93 Select \xC2\xB7 Enter/%s Confirm \xC2\xB7 Esc/%s Close",
            "\xE2\x86\x91\xE2\x86\x93 Mover \xC2\xB7 Enter/%s Confirmar \xC2\xB7 Esc/%s Cerrar");
        char footText[160];
        std::snprintf(footText, sizeof(footText), foot, Pad(scarlett::pads::kA).c_str(), Pad(scarlett::pads::kB).c_str());
        int fw = 0, fh = 0;
        if (RasterizeToScratch(Utf8ToWide(footText), panelW - 24, fw, fh)) {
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
            if (wp == VK_TAB) {
                if (msg == WM_KEYDOWN) self->CompleteChatOrder();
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

    std::string ChatText() const {
        wchar_t text[256] = {};
        if (chatEdit_) GetWindowTextW(chatEdit_, text, 255);
        return WideToUtf8(text);
    }

    /// Tab writes the first of the orders that are shown.
    void CompleteChatOrder() {
        const std::string text = ChatText();
        if (!suggester_ || text.empty() || text[0] != '/' || text.find(' ') != std::string::npos) return;
        const auto found = suggester_(text);
        if (found.empty()) return;
        const std::wstring whole = Utf8ToWide((found[0].name + " ").c_str());
        SetWindowTextW(chatEdit_, whole.c_str());
        SendMessageW(chatEdit_, EM_SETSEL, whole.size(), static_cast<LPARAM>(whole.size()));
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

    void DrawChatSuggestions(int x0, int y) {
        const std::string text = ChatText();
        if (!suggester_ || text.empty() || text[0] != '/') return;
        constexpr int kRow = 20, kWidth = 460;
        for (const ChatSuggestion& s : suggester_(text)) {
            if (y + kRow > dibH_ - 6) return;
            FillRoundedPill(dibBits_, dibW_, dibW_, dibH_, x0, y, kWidth, kRow, 4, 14, 17, 24, 215, 56, 66, 84, 160, false);
            int nw = 0, nh = 0, rw = 0, rh = 0;
            if (RasterizeToScratch(Utf8ToWide(s.name.c_str()), kWidth - 20, nw, nh)) BlitScratchText(x0 + 10, y + (kRow - nh) / 2, nw, nh, 248, 250, 252);
            const int left = kWidth - 30 - nw;
            if (!s.rest.empty() && left > 40 && RasterizeToScratch(Utf8ToWide(s.rest.c_str()), left, rw, rh)) BlitScratchText(x0 + 20 + nw, y + (kRow - rh) / 2, rw, rh, 148, 163, 184);
            y += kRow + 2;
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

        wchar_t wbuf[192] = {};
        if (chatEdit_) {
            GetWindowTextW(chatEdit_, wbuf, 180);
        }
        std::wstring inputLine = std::wstring(L"> ") + wbuf + L"_";
        int itw = 0, ith = 0;
        if (RasterizeToScratch(inputLine, 400, itw, ith)) {
            int boxW = (std::max)(pillW, (std::min)(420, itw + 26));
            int boxH = 26;
            int by = y0 + pillH + 4;
            if (by + boxH < dibH_ - 6) {
                FillRoundedPill(
                    dibBits_, dibW_, dibW_, dibH_,
                    x0, by, boxW, boxH, 5,
                    16, 19, 27, 238,
                    56, 189, 248, 210,
                    false);
                BlitScratchText(x0 + 10, by + (boxH - ith) / 2, itw, ith, 248, 250, 252);
            }
            DrawChatSuggestions(x0, by + boxH + 4);
        }
    }

    void DrawCombatFeedback(bool showHit, int32_t hitDmg, bool hitKill, bool showDmgFlash, int32_t dmgFlash, const std::string& attacker) {
        if (!dibBits_ || !scratchBits_) return;
        if (showHit) {
            int cx = dibW_ / 2;
            int cy = dibH_ / 2;
            uint32_t col = hitKill ? PremulBgra(255, 68, 88, 245) : PremulBgra(255, 255, 255, 240);
            for (int d = S(4); d <= S(10); ++d) {
                int pts[4][2] = {{cx - d, cy - d}, {cx + d, cy - d}, {cx - d, cy + d}, {cx + d, cy + d}};
                for (const auto& pt : pts) {
                    if (pt[0] >= 1 && pt[0] < dibW_ - 1 && pt[1] >= 1 && pt[1] < dibH_ - 1) {
                        dibBits_[pt[1] * dibW_ + pt[0]] = col;
                        dibBits_[pt[1] * dibW_ + pt[0] + 1] = col;
                    }
                }
            }
            if (hitDmg > 0) {
                char hBuf[48];
                std::snprintf(hBuf, sizeof(hBuf), hitKill ? "-%d KO" : "-%d", hitDmg);
                int tw = 0, th = 0;
                if (RasterizeToScratch(Utf8ToWide(hBuf), S(120), tw, th)) {
                    BlitScratchText(cx + S(14), cy - S(18), tw, th, hitKill ? 255 : 255, hitKill ? 95 : 220, hitKill ? 110 : 120);
                }
            }
        }
        if (showDmgFlash && dmgFlash > 0) {
            char dBuf[96];
            std::snprintf(dBuf, sizeof(dBuf), "-%d HP (%s)", dmgFlash, attacker.empty() ? "PvP" : attacker.c_str());
            int tw = 0, th = 0;
            if (RasterizeToScratch(Utf8ToWide(dBuf), S(240), tw, th)) {
                int pw = (std::max)(S(110), tw + S(22));
                int px = (dibW_ - pw) / 2;
                int py = dibH_ / 2 + S(34);
                if (py + S(24) < dibH_) {
                    FillRoundedPill(dibBits_, dibW_, dibW_, dibH_, px, py, pw, S(22), S(6), 48, 12, 18, 220, 226, 59, 78, 235, false);
                    BlitScratchText(px + (pw - tw) / 2, py + (S(22) - th) / 2, tw, th, 255, 190, 195);
                }
            }
        }
    }

    void RenderFrame() {
        if (!hwnd_) return;
        GameWindowSearch search{GetCurrentProcessId(), hwnd_, nullptr, 0};
        EnumWindows(EnumGameWndProc, reinterpret_cast<LPARAM>(&search));

        ULONGLONG now = GetTickCount64();
        std::vector<NametagItem> snapshot;
        std::vector<script::Shape> shapesSnap;
        std::string activeToast;
        std::vector<FeedEntry> activeFeed;
        std::vector<ScoreboardRow> scoreboardSnap;
        std::string scoreboardTitle;
        std::string modeSnap = "freeroam";
        bool ffSnap = true;
        std::string reviveSnap;
        InputBinds bindsSnap;
        int64_t econCashSnap = 0;
        int64_t econBankSnap = 0;
        std::vector<std::string> ownedVehSnap;
        bool hasSavedPosSnap = false;
        bool showHitSnap = false;
        int32_t hitDmgSnap = 0;
        bool hitKillSnap = false;
        bool showDmgSnap = false;
        int32_t dmgFlashSnap = 0;
        std::string dmgAttackerSnap;
        bool voiceEnSnap = false;
        bool voiceMutSnap = false;
        int voiceChSnap = -1;
        std::string voiceKeySnap = "V";
        bool studioReqSnap = false;
        bool studioInitSnap = false;
        bool shouldLogNoHwnd = false;
        {
            std::lock_guard<std::mutex> lock(mu_);
            snapshot = items_;
            if (now < shapesUntilMs_) shapesSnap = shapes_;
            bindsSnap = binds_;
            econCashSnap = econCash_;
            econBankSnap = econBank_;
            ownedVehSnap = ownedVehicles_;
            hasSavedPosSnap = hasSavedPos_;
            voiceEnSnap = voiceEnabled_;
            voiceMutSnap = voiceMuted_;
            voiceChSnap = voiceTalkChannel_;
            voiceKeySnap = PadTalks(GetTickCount64()) ? scarlett::input::FormatPadHint(binds_.padVoice) : voicePttLabel_;
            studioReqSnap = studioOpenReq_;
            studioInitSnap = studioInitialReq_;
            if (!toastText_.empty() && now < toastExpiryMs_) {
                activeToast = toastText_;
            }
            if (now < hitMarkerExpiryMs_) {
                showHitSnap = true;
                hitDmgSnap = hitMarkerDamage_;
                hitKillSnap = hitMarkerKill_;
            }
            if (now < dmgFlashExpiryMs_) {
                showDmgSnap = true;
                dmgFlashSnap = dmgFlashAmount_;
                dmgAttackerSnap = dmgFlashAttacker_;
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
            modeSnap = gameMode_;
            ffSnap = friendlyFire_;
            reviveSnap = revivePrompt_;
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
        if (!search.best && fg && fg != hwnd_ && fg != chatHwnd_ && fg != chatEdit_ &&
            fgPid == GetCurrentProcessId() && IsWindowVisible(fg) && !IsIconic(fg)) {
            search.best = fg;
        }
        bool gameVisible = (search.best != nullptr) && IsWindowVisible(search.best) && !IsIconic(search.best);
        bool inOurProc = (fg != nullptr) && (fg == search.best || fg == chatHwnd_ || fg == chatEdit_ || fgPid == GetCurrentProcessId());
        bool gameActive = gameVisible && inOurProc;
        bool gameFocused = gameActive && (fg == search.best || (fgPid == GetCurrentProcessId() && fg != chatHwnd_ && fg != chatEdit_));

        if (chatOpen_ && (!chatWanted_.load() || chatByPage_.load() || !gameActive || (fg != chatHwnd_ && fg != chatEdit_))) {
            CloseChatInput();
        }

        if (!gameVisible) {
            if (chatOpen_) CloseChatInput();
            if (charMenuOpen_) { charMenuOpen_ = false; charMenuOpenAtomic_.store(false); }
            if (shopMenuOpen_) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
            scoreboardOpenAtomic_.store(false);
            scarlett::input::SetCaptureActive(false);
            scarlett::input::UpdateLarpTrainerHold(false);
            if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
            wasBlank_ = true;
            lastWasTopmost_ = false;
            prevChatTrig_ = false;
            prevCharTrig_ = false;
            prevShopTrig_ = false;
            prevPadMask_ = 0;
            return;
        }

        if (!gameActive) {
            if (chatOpen_) CloseChatInput();
            if (shopMenuOpen_) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
            if (charMenuOpen_ && !studioReqSnap) { charMenuOpen_ = false; charMenuOpenAtomic_.store(false); }
            scoreboardOpenAtomic_.store(false);
            scarlett::input::SetCaptureActive(false);
            scarlett::input::UpdateLarpTrainerHold(false);
            prevChatTrig_ = false;
            prevCharTrig_ = false;
            prevShopTrig_ = false;
            prevPadMask_ = 0;
        }

        if (search.best != ownerHwnd_) {
            ownerHwnd_ = search.best;
        }

        RECT rc{};
        POINT origin{0, 0};
        if (!GetClientRect(search.best, &rc) || !ClientToScreen(search.best, &origin)) {
            if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
            wasBlank_ = true;
            return;
        }
        int winW = (std::min)(kMaxW, static_cast<int>(rc.right - rc.left));
        int winH = (std::min)(kMaxH, static_cast<int>(rc.bottom - rc.top));
        const bool inFrame = inFrame_ && inFrame_();
        const bool d3dActive = !inFrame && externalD3dActive_.load(std::memory_order_acquire);
        const int extW = externalD3dW_.load(std::memory_order_acquire);
        const int extH = externalD3dH_.load(std::memory_order_acquire);
        int w = (d3dActive && extW > 64 && extH > 64) ? (std::min)(kMaxW, extW) : winW;
        int h = (d3dActive && extW > 64 && extH > 64) ? (std::min)(kMaxH, extH) : winH;
        if (!EnsureMainDib(w, h)) return;

        bool ready = gameplayReady_.load() && !gameMenuOpen_.load();
        const StudioMenu::Do studio = studioMenu_.Step(studioReqSnap, ready, charMenuOpen_);
        if (studio.open) {
            if (shopMenuOpen_) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
            charMenuOpen_ = true;
            charMenuOpenAtomic_.store(true);
            if (studio.first) charTab_ = charMenuSel_ = 0;
        } else if (studio.close) {
            charMenuOpen_ = false;
            charMenuOpenAtomic_.store(false);
        }
        if (ready && !loggedUiReady_) {
            loggedUiReady_ = true;
            char uiBuf[256];
            std::snprintf(
                uiBuf,
                sizeof(uiBuf),
                "NametagOverlay ready: frame=%d gameHwnd=0x%p fg=0x%p samePid=%d binds=(chat=%s/0x%X sb=%s/0x%X char=%s/0x%X shop=%s/0x%X)",
                inFrame ? 1 : 0,
                search.best,
                fg,
                (fgPid == GetCurrentProcessId()) ? 1 : 0,
                bindsSnap.keyChatLabel.c_str(),
                bindsSnap.vkChat,
                bindsSnap.keyScoreboardLabel.c_str(),
                bindsSnap.vkScoreboard,
                bindsSnap.keyCharacterLabel.c_str(),
                bindsSnap.vkCharacter,
                bindsSnap.keyShopLabel.c_str(),
                bindsSnap.vkShop);
            std::lock_guard<std::mutex> lock(mu_);
            pendingLogs_.push_back(uiBuf);
        }
        if (!ready && !studioReqSnap) {
            if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
            wasBlank_ = true;
            lastWasTopmost_ = false;
            return;
        }
        studioModeOverlay_ = studioReqSnap;

        bool ctrlAltDown = ((scarlett::input::RawGetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) ||
                           ((scarlett::input::RawGetAsyncKeyState(VK_MENU) & 0x8000) != 0);
        uint32_t padMask = (ready && gameFocused && !scarlett::input::PageHasKeys()) ? padReader_.PollMask() : 0;

        const bool padTalks = gameActive && !charMenuOpen_ && !shopMenuOpen_ && bindsSnap.padVoice != 0 && (padMask & bindsSnap.padVoice) == bindsSnap.padVoice;
        padTalkMs_.store(padTalks ? GetTickCount64() : 0);
        if (gameActive) {
            bool keyChatDown = !ctrlAltDown && bindsSnap.vkChat > 0 && scarlett::input::PlayerKeyDown(bindsSnap.vkChat);
            bool padChatDown = bindsSnap.padChat != 0 && ((padMask & bindsSnap.padChat) == bindsSnap.padChat);
            bool chatTrig = (keyChatDown || padChatDown);
            if (ready && chatWanted_.load() && !studioReqSnap && !chatOpen_ && !charMenuOpen_ && !shopMenuOpen_ && chatTrig && !prevChatTrig_ && gameFocused) {
                if (chatByPage_.load()) chatAsked_.store(true); else OpenChatInput(search.best, origin, winW, winH);
            }
            prevChatTrig_ = chatTrig;

            bool keyCharDown = !ctrlAltDown && bindsSnap.vkCharacter > 0 && scarlett::input::PlayerKeyDown(bindsSnap.vkCharacter);
            bool padCharDown = bindsSnap.padCharacter != 0 && ((padMask & bindsSnap.padCharacter) == bindsSnap.padCharacter);
            bool charTrig = (keyCharDown || padCharDown);
            if (looksByPage_.load() && !studioReqSnap) {
                if (charMenuOpen_) { charMenuOpen_ = false; charMenuOpenAtomic_.store(false); }
                if (ready && !chatOpen_ && charTrig && !prevCharTrig_ && gameFocused) looksAsked_.store(keyCharDown ? bindsSnap.vkCharacter : -1);
            } else if (ready && !studioReqSnap && !chatOpen_ && charTrig && !prevCharTrig_ && gameFocused) {
                if (shopMenuOpen_) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
                charMenuOpen_ = !charMenuOpen_;
                charMenuOpenAtomic_.store(charMenuOpen_);
            }
            prevCharTrig_ = charTrig;

            bool keyShopDown = !ctrlAltDown && bindsSnap.vkShop > 0 && scarlett::input::PlayerKeyDown(bindsSnap.vkShop);
            bool padShopDown = bindsSnap.padShop != 0 && ((padMask & bindsSnap.padShop) == bindsSnap.padShop);
            bool shopTrig = (keyShopDown || padShopDown);
            if (!shopWanted_.load()) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
            else if (ready && !studioReqSnap && !chatOpen_ && shopTrig && !prevShopTrig_ && gameFocused) {
                if (charMenuOpen_) { charMenuOpen_ = false; charMenuOpenAtomic_.store(false); }
                shopMenuOpen_ = !shopMenuOpen_;
                shopMenuOpenAtomic_.store(shopMenuOpen_);
            }
            prevShopTrig_ = shopTrig;
        }

        if ((charMenuOpen_ || shopMenuOpen_) && ready && gameFocused) {
            bool upKey = (scarlett::input::RawGetAsyncKeyState(VK_UP) & 0x8000) != 0;
            bool downKey = (scarlett::input::RawGetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
            bool leftKey = (scarlett::input::RawGetAsyncKeyState(VK_LEFT) & 0x8000) != 0;
            bool rightKey = (scarlett::input::RawGetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
            bool pgUpKey = (scarlett::input::RawGetAsyncKeyState(VK_PRIOR) & 0x8000) != 0;
            bool pgDnKey = (scarlett::input::RawGetAsyncKeyState(VK_NEXT) & 0x8000) != 0;
            bool tabKey = (scarlett::input::RawGetAsyncKeyState(VK_TAB) & 0x8000) != 0;
            bool enterKey = (scarlett::input::RawGetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
            bool escKey = (scarlett::input::RawGetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            bool rotLKey = (scarlett::input::RawGetAsyncKeyState('Q') & 0x8000) != 0;
            bool rotRKey = (scarlett::input::RawGetAsyncKeyState('E') & 0x8000) != 0;
            bool camKey = (scarlett::input::RawGetAsyncKeyState('C') & 0x8000) != 0;
            bool randKey = (scarlett::input::RawGetAsyncKeyState('R') & 0x8000) != 0;

            bool upTrig = upKey || ((padMask & scarlett::input::PadDpadUp) != 0 && (prevPadMask_ & scarlett::input::PadDpadUp) == 0);
            bool downTrig = downKey || ((padMask & scarlett::input::PadDpadDown) != 0 && (prevPadMask_ & scarlett::input::PadDpadDown) == 0);
            bool leftTrig = leftKey || ((padMask & scarlett::input::PadDpadLeft) != 0 && (prevPadMask_ & scarlett::input::PadDpadLeft) == 0);
            bool rightTrig = rightKey || ((padMask & scarlett::input::PadDpadRight) != 0 && (prevPadMask_ & scarlett::input::PadDpadRight) == 0);
            bool lbTrig = (padMask & scarlett::input::PadLB) != 0 && (prevPadMask_ & scarlett::input::PadLB) == 0;
            bool rbTrig = tabKey || ((padMask & scarlett::input::PadRB) != 0 && (prevPadMask_ & scarlett::input::PadRB) == 0);
            bool okTrig = enterKey || ((padMask & scarlett::input::PadA) != 0 && (prevPadMask_ & scarlett::input::PadA) == 0);
            bool cancelTrig = escKey || ((padMask & scarlett::input::PadB) != 0 && (prevPadMask_ & scarlett::input::PadB) == 0);

            if (charMenuOpen_) {
                int cnt = GetCharTabItemCount(charTab_);
                if (charMenuSel_ >= cnt) charMenuSel_ = cnt - 1;
                if (lbTrig && !prevTabL_) { charTab_ = (charTab_ + 3) % 4; charMenuSel_ = 0; }
                if (rbTrig && !prevTabR_) { charTab_ = (charTab_ + 1) % 4; charMenuSel_ = 0; }
                if (upTrig && !prevMenuUp_) charMenuSel_ = (charMenuSel_ + cnt - 1) % cnt;
                if (downTrig && !prevMenuDown_) charMenuSel_ = (charMenuSel_ + 1) % cnt;

                int stepDelta = 0;
                if (leftTrig && !prevMenuLeft_) stepDelta = -1;
                else if (rightTrig && !prevMenuRight_) stepDelta = 1;
                else if (pgUpKey && !prevPageUp_) stepDelta = -10;
                else if (pgDnKey && !prevPageDown_) stepDelta = 10;

                if (stepDelta != 0) {
                    if (charTab_ == 0 && charMenuSel_ == 4) {
                        int dCat = (stepDelta < 0) ? -1 : 1;
                        pedCategoryIdx_ = (pedCategoryIdx_ + dCat + 9) % 9;
                        pedModelIdx_ = 0;
                    } else if (charTab_ == 0 && charMenuSel_ == 5) {
                        int total = static_cast<int>(SnapshotCategoryPeds(pedCategoryIdx_).size());
                        if (total > 0) {
                            pedModelIdx_ = ((pedModelIdx_ + stepDelta) % total + total) % total;
                        }
                    } else {
                        uint8_t cId = GetCategoryIdForRow(charTab_, charMenuSel_);
                        if (cId != 0xFF) EmitWardrobeSlotItem(cId, stepDelta);
                        else if (leftTrig || rightTrig) {
                            charTab_ = (charTab_ + (stepDelta < 0 ? 3 : 1)) % 4;
                            charMenuSel_ = 0;
                        }
                    }
                }
                if (camKey && !prevCamKey_) {
                    std::lock_guard<std::mutex> lock(mu_);
                    pendingCharActions_.push_back(CharActionRequest{CharActionKind::CycleStudioCamera, 0, 0, 0, 0, 0.0f, "Cam"});
                }
                if (randKey && !prevRandKey_) {
                    std::lock_guard<std::mutex> lock(mu_);
                    pendingCharActions_.push_back(CharActionRequest{CharActionKind::RandomizeLook, 0, 0, 0, charIsFemale_ ? 2 : 1, 0.0f, "Random"});
                }
                if (rotLKey || rotRKey) {
                    float dYaw = rotLKey ? -0.10f : 0.10f;
                    std::lock_guard<std::mutex> lock(mu_);
                    pendingCharActions_.push_back(CharActionRequest{CharActionKind::RotateCharacter, 0, 0, 0, 0, dYaw, "Rot"});
                }
                if (okTrig && !prevMenuOk_) ApplyCharacterMenuSelection();
                else if (cancelTrig && !prevMenuEsc_) {
                    if (studioInitSnap) {
                        charMenuSel_ = cnt - 1;
                    } else if (studioReqSnap) {
                        std::lock_guard<std::mutex> lock(mu_);
                        pendingCharActions_.push_back(CharActionRequest{CharActionKind::SaveAppearance, 0, 0, 0, 0, 0.0f, "Exit"});
                        studioMenu_.Left();
                        charMenuOpen_ = false;
                        charMenuOpenAtomic_.store(false);
                    } else {
                        charMenuOpen_ = false;
                        charMenuOpenAtomic_.store(false);
                    }
                }
                prevTabL_ = lbTrig;
                prevTabR_ = rbTrig;
                prevCamKey_ = camKey;
                prevRandKey_ = randKey;
                prevPageUp_ = pgUpKey;
                prevPageDown_ = pgDnKey;
            } else {
                if (upTrig && !prevMenuUp_) shopMenuSel_ = (shopMenuSel_ + 11) % 12;
                if (downTrig && !prevMenuDown_) shopMenuSel_ = (shopMenuSel_ + 1) % 12;
                if (okTrig && !prevMenuOk_) ApplyShopMenuSelection(hasSavedPosSnap);
                else if (cancelTrig && !prevMenuEsc_) { shopMenuOpen_ = false; shopMenuOpenAtomic_.store(false); }
            }

            prevMenuUp_ = upTrig;
            prevMenuDown_ = downTrig;
            prevMenuLeft_ = leftTrig;
            prevMenuRight_ = rightTrig;
            prevMenuOk_ = okTrig;
            prevMenuEsc_ = cancelTrig;
        } else {
            prevMenuUp_ = false;
            prevMenuDown_ = false;
            prevMenuLeft_ = false;
            prevMenuRight_ = false;
            prevMenuOk_ = false;
            prevMenuEsc_ = false;
            prevTabL_ = false;
            prevTabR_ = false;
            prevCamKey_ = false;
            prevRandKey_ = false;
            prevPageUp_ = false;
            prevPageDown_ = false;
        }
        prevPadMask_ = padMask;

        bool keySbDown = !ctrlAltDown && bindsSnap.vkScoreboard > 0 && scarlett::input::PlayerKeyDown(bindsSnap.vkScoreboard);
        bool padSbDown = bindsSnap.padScoreboard != 0 && ((padMask & bindsSnap.padScoreboard) == bindsSnap.padScoreboard);
        bool showScoreboard = ready && listWanted_.load() && gameFocused && !chatOpen_ && !charMenuOpen_ && !shopMenuOpen_ && (keySbDown || padSbDown);
        scoreboardOpenAtomic_.store(showScoreboard);

        auto logMenuToggle = [&](const char* name, bool nowState, bool& prevState) {
            if (nowState != prevState) {
                prevState = nowState;
                bool visNow = hwnd_ && IsWindowVisible(hwnd_);
                bool topNow = hwnd_ && ((GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
                char tgBuf[160];
                std::snprintf(tgBuf, sizeof(tgBuf),
                    "[ui] %s -> %s (frame=%d, rect=%dx%d@(%d,%d), vis=%d, top=%d)",
                    name, nowState ? "OPEN" : "CLOSED", inFrame ? 1 : 0, w, h,
                    origin.x, origin.y, visNow ? 1 : 0, topNow ? 1 : 0);
                std::lock_guard<std::mutex> lock(mu_);
                pendingLogs_.push_back(tgBuf);
            }
        };
        logMenuToggle("Character", charMenuOpen_, prevLogCharOpen_);
        logMenuToggle("Shop", shopMenuOpen_, prevLogShopOpen_);
        logMenuToggle("Chat", chatOpen_, prevLogChatOpen_);
        logMenuToggle("Scoreboard", showScoreboard, prevLogSbOpen_);

        bool anyCapture = ready && gameActive && (chatOpen_ || charMenuOpen_ || shopMenuOpen_ || showScoreboard);
        scarlett::input::SetCaptureActive(anyCapture);
        scarlett::input::UpdateLarpTrainerHold(anyCapture);

        const bool showVoicePill = ready && voiceEnSnap && (voiceMutSnap || voiceChSnap >= 0);
        const bool nothingToShow = shapesSnap.empty() && snapshot.empty() && activeToast.empty() && activeFeed.empty() && reviveSnap.empty() && !showScoreboard && !chatOpen_ && !charMenuOpen_ && !shopMenuOpen_ && !showHitSnap && !showDmgSnap && !showVoicePill;
        const auto paint = [&] {
            wasBlank_ = false;
            std::memset(dibBits_, 0, static_cast<size_t>(w) * h * sizeof(uint32_t));
            {
                const Large large(*this);
                for (const auto& item : snapshot) DrawSingleTag(item);
            }
            if (!studioReqSnap) painter_.Paint(dibBits_, dibW_, dibH_, shapesSnap);
            {
                const Large large(*this);
                if (showHitSnap || showDmgSnap) DrawCombatFeedback(showHitSnap, hitDmgSnap, hitKillSnap, showDmgSnap, dmgFlashSnap, dmgAttackerSnap);
                if (!activeFeed.empty() && !charMenuOpen_ && !shopMenuOpen_) DrawEventFeed(activeFeed);
            }
            if (chatOpen_) DrawChatPromptHeader();
            if (charMenuOpen_) DrawCharacterMenu(bindsSnap);
            if (shopMenuOpen_) DrawShopMenu(econCashSnap, econBankSnap, ownedVehSnap, hasSavedPosSnap);
            if (showScoreboard) DrawScoreboard(scoreboardSnap, scoreboardTitle, modeSnap, ffSnap, bindsSnap);
            const Large large(*this);
            if (!reviveSnap.empty() && !chatOpen_ && !charMenuOpen_ && !shopMenuOpen_) DrawRevivePrompt(reviveSnap);
            if (!activeToast.empty()) DrawToastBanner(activeToast);
            if (showVoicePill) DrawVoicePill(voiceMutSnap, voiceChSnap, voiceKeySnap);
        };
        if (!inFrame) own_.Clear();
        if (d3dActive || inFrame) {
            if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
            if (nothingToShow) {
                own_.Clear();
                std::lock_guard<std::mutex> lock(d3dSnapMu_);
                d3dSnapHasContent_ = false;
                return;
            }
            paint();
            if (inFrame) { own_.Show(dibBits_, w, h); return; }
            std::lock_guard<std::mutex> lock(d3dSnapMu_);
            d3dSnapBgra_.assign(dibBits_, dibBits_ + static_cast<size_t>(w) * static_cast<size_t>(h));
            d3dSnapW_ = w;
            d3dSnapH_ = h;
            d3dSnapHasContent_ = true;
            return;
        }
        if (nothingToShow) {
            if (wasBlank_) return;
            std::memset(dibBits_, 0, static_cast<size_t>(w) * h * sizeof(uint32_t));
            wasBlank_ = true;
        } else {
            paint();
        }

        bool rectChanged = (origin.x != lastOriginX_ || origin.y != lastOriginY_ || w != lastW_ || h != lastH_);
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
            bool isTopmostNow = (GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            if (gameActive) {
                if (!isTopmostNow || !lastWasTopmost_ || GetWindow(search.best, GW_HWNDPREV) != hwnd_ || rectChanged) {
                    SetWindowPos(hwnd_, HWND_TOPMOST, origin.x, origin.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                    lastWasTopmost_ = true;
                    lastOriginX_ = origin.x;
                    lastOriginY_ = origin.y;
                    lastW_ = w;
                    lastH_ = h;
                }
            } else {
                if (isTopmostNow || lastWasTopmost_) {
                    SetWindowPos(hwnd_, HWND_NOTOPMOST, origin.x, origin.y, w, h, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
                    lastWasTopmost_ = false;
                }
                HWND aboveGame = GetWindow(search.best, GW_HWNDPREV);
                if (aboveGame != hwnd_ || rectChanged) {
                    SetWindowPos(hwnd_, aboveGame ? aboveGame : HWND_TOP, origin.x, origin.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                    lastOriginX_ = origin.x;
                    lastOriginY_ = origin.y;
                    lastW_ = w;
                    lastH_ = h;
                }
            }
        }

        bool logFirst = false;
        bool alreadyLoggedFirst = false;
        {
            std::lock_guard<std::mutex> lock(mu_);
            alreadyLoggedFirst = loggedFirstRender_;
            if (!nothingToShow && !loggedFirstRender_) {
                loggedFirstRender_ = true;
                logFirst = true;
            }
        }
        bool logRectOrErr = (!nothingToShow && alreadyLoggedFirst && rectChanged) ||
                            (!ulwOk && (now - lastUlwErrLogMs_ >= 3000ULL));
        if (logFirst || logRectOrErr) {
            if (!ulwOk) lastUlwErrLogMs_ = now;
            bool visAfter = IsWindowVisible(hwnd_) != FALSE;
            bool topAfter = (GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            char diag[288];
            std::snprintf(
                diag,
                sizeof(diag),
                "NametagOverlay: gameHwnd=0x%p fg=0x%p samePid=%d active=%d vis=%d top=%d rect=%dx%d@(%d,%d) tags=%zu toast=%d ulwOk=%d err=%lu",
                search.best,
                fg,
                (fgPid == GetCurrentProcessId()) ? 1 : 0,
                gameActive ? 1 : 0,
                visAfter ? 1 : 0,
                topAfter ? 1 : 0,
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
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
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

        font_ = Font(15);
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
            ownerHwnd_ = nullptr;
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
        if (font_) { SelectObject(scratchDc_, oldFont_); DeleteObject(font_); font_ = nullptr; }
        if (fontLarge_) { DeleteObject(fontLarge_); fontLarge_ = nullptr; }
        if (scratchDib_) { SelectObject(scratchDc_, oldScratchDib_); DeleteObject(scratchDib_); scratchDib_ = nullptr; }
        if (dib_) { SelectObject(memDc_, oldDib_); DeleteObject(dib_); dib_ = nullptr; }
        if (scratchDc_) { DeleteDC(scratchDc_); scratchDc_ = nullptr; }
        if (memDc_) { DeleteDC(memDc_); memDc_ = nullptr; }
        chatOpenAtomic_.store(false);
        charMenuOpenAtomic_.store(false);
        shopMenuOpenAtomic_.store(false);
        scoreboardOpenAtomic_.store(false);
        scarlett::input::SetCaptureActive(false);
        scarlett::input::UpdateLarpTrainerHold(false);
        padReader_.Shutdown();
        UnregisterClassW(kWndClass, hInst);
    }

    void DrawVoicePill(bool muted, int talkCh, const std::string& pttKey) {
        if (!dibBits_ || !scratchBits_) return;
        char buf[96];
        uint8_t br = 63, bg = 191, bb = 127;
        uint8_t tr = 225, tg = 255, tb = 238;
        if (muted) {
            std::snprintf(buf, sizeof(buf), "%s", scarlett::i18n::Tr("VOICE MUTED BY SERVER", "VOZ SILENCIADA POR SERVIDOR"));
            br = 226; bg = 59; bb = 78;
            tr = 255; tg = 215; tb = 220;
        } else if (talkCh >= 1) {
            std::snprintf(buf, sizeof(buf), "%s", scarlett::i18n::Tr("MIC \xC2\xB7 RADIO", "MIC \xC2\xB7 RADIO"));
            br = 56; bg = 189; bb = 248;
            tr = 220; tg = 245; tb = 255;
        } else {
            std::snprintf(buf, sizeof(buf), "%s [%s]", scarlett::i18n::Tr("MIC \xC2\xB7 PROXIMITY", "MIC \xC2\xB7 PROXIMIDAD"), pttKey.c_str());
        }
        int tw = 0, th = 0;
        if (!RasterizeToScratch(Utf8ToWide(buf), S(260), tw, th)) return;
        int pillW = tw + S(24);
        int pillH = S(26);
        int x0 = S(22);
        int y0 = dibH_ - S(46);
        if (y0 < 10) return;
        FillRoundedPill(dibBits_, dibW_, dibW_, dibH_, x0, y0, pillW, pillH, S(7), 13, 18, 24, 215, br, bg, bb, 225, false);
        BlitScratchText(x0 + S(12), y0 + (pillH - th) / 2, tw, th, tr, tg, tb);
    }

    static constexpr int kScratchW = 1200;
    static constexpr int kScratchH = 72;

    std::mutex mu_;
    std::vector<NametagItem> items_;
    std::vector<script::Shape> shapes_;
    ULONGLONG shapesUntilMs_ = 0;
    script::ShapePainter painter_;  // only in the thread that paints
    std::string toastText_;
    ULONGLONG toastExpiryMs_ = 0;
    int32_t hitMarkerDamage_ = 0;
    bool hitMarkerKill_ = false;
    ULONGLONG hitMarkerExpiryMs_ = 0;
    int32_t dmgFlashAmount_ = 0;
    std::string dmgFlashAttacker_;
    ULONGLONG dmgFlashExpiryMs_ = 0;
    std::vector<FeedEntry> feed_;
    std::vector<ScoreboardRow> scoreboardRows_;
    std::string scoreboardTitle_;
    std::string gameMode_ = "freeroam";
    bool friendlyFire_ = true;
    std::string revivePrompt_;
    std::vector<std::string> outgoingChats_;
    std::function<void(const std::string&)> listener_;
    std::vector<CharActionRequest> pendingCharActions_;
    std::vector<ShopActionRequest> pendingShopActions_;
    InputBinds binds_;
    int64_t econCash_ = 5000;
    int64_t econBank_ = 15000;
    std::vector<std::string> ownedVehicles_;
    bool hasSavedPos_ = false;
    bool voiceEnabled_ = true;
    bool voiceMuted_ = false;
    int voiceTalkChannel_ = -1;
    std::string voicePttLabel_ = "V";
    std::atomic<ULONGLONG> padTalkMs_{0};
    std::atomic<bool> gameplayReady_{false}, gameMenuOpen_{false};
    std::atomic<bool> chatOpenAtomic_{false};
    std::atomic<bool> charMenuOpenAtomic_{false};
    std::atomic<bool> shopMenuOpenAtomic_{false};
    std::atomic<bool> scoreboardOpenAtomic_{false};
    std::atomic<bool> chatWanted_{true}, listWanted_{true}, shopWanted_{true}, chatByPage_{false}, chatAsked_{false}, looksByPage_{false};
    std::atomic<int> looksAsked_{0};  // the key of Windows, or -1 for the one of the pad
    StudioMenu studioMenu_;  // only from its own thread
    std::atomic<float> noticesTo_{0.0f};
    std::function<std::vector<ChatSuggestion>(const std::string&)> suggester_;
    scarlett::input::GamepadReader padReader_;
    ULONGLONG startMs_ = 0;
    bool loggedFirstRender_ = false;
    bool loggedNoHwnd_ = false;
    bool loggedUiReady_ = false;
    bool prevLogCharOpen_ = false;
    bool prevLogShopOpen_ = false;
    bool prevLogChatOpen_ = false;
    bool prevLogSbOpen_ = false;
    OwnPicture own_;
    std::function<bool()> inFrame_;
    std::atomic<bool> externalD3dActive_{false};
    std::atomic<int> externalD3dW_{0};
    std::atomic<int> externalD3dH_{0};
    std::mutex d3dSnapMu_;
    std::vector<uint32_t> d3dSnapBgra_;
    int d3dSnapW_ = 0;
    int d3dSnapH_ = 0;
    bool d3dSnapHasContent_ = false;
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
    int charTab_ = 0;
    int charMenuSel_ = 0;
    int shopMenuSel_ = 0;
    bool prevChatTrig_ = false;
    bool prevCharTrig_ = false;
    bool prevShopTrig_ = false;
    bool prevMenuUp_ = false;
    bool prevMenuDown_ = false;
    bool prevMenuLeft_ = false;
    bool prevMenuRight_ = false;
    bool prevMenuOk_ = false;
    bool prevMenuEsc_ = false;
    bool prevTabL_ = false;
    bool prevTabR_ = false;
    bool prevCamKey_ = false;
    bool prevRandKey_ = false;
    bool prevPageUp_ = false;
    bool prevPageDown_ = false;
    bool studioOpenReq_ = false;
    bool studioInitialReq_ = false;
    bool studioModeOverlay_ = false;
    bool charIsFemale_ = false;
    int studioCamZoneLabel_ = 0;
    int pedCategoryIdx_ = 0;
    int pedModelIdx_ = 0;
    int catSelections_[26]{};
    std::vector<VerifiedPedEntry> verifiedPeds_;
    uint32_t prevPadMask_ = 0;
    bool wasBlank_ = true;
    bool lastWasTopmost_ = false;
    int lastOriginX_ = 0;
    int lastOriginY_ = 0;
    int lastW_ = 0;
    int lastH_ = 0;
    ULONGLONG lastUlwErrLogMs_ = 0;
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
    HFONT font_ = nullptr, fontLarge_ = nullptr;
    float scale_ = 1.0f, largeScale_ = 1.0f;
    HGDIOBJ oldFont_ = nullptr;
};

}  // namespace scarlett::ui
