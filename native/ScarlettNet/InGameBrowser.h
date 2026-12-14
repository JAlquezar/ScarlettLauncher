// SPDX-License-Identifier: Apache-2.0
// Clean-room In-Game Server Browser, SHA-256 Resource Loading Progress & Reconnect Manager
// allowing seamless server switching and /disconnect without restarting game_scarlett_master.exe.
#pragma once

#include "D3D12Overlay.h"
#include "NetTransport.h"

#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::browser {

enum class BrowserMode {
    Hidden = 0,
    ServerList = 1,
    LoadingResources = 2,
    ReconnectPrompt = 3,
    InSession = 4,
};

struct BrowserServerEntry {
    std::string name;
    std::string url;
    int players = 0;
    int maxPlayers = 32;
    std::string mode = "freeroam";
};

inline bool ComputeBufferSha256Hex(const uint8_t* data, size_t len, std::string& outHex) {
    outHex.clear();
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    bool ok = false;
    DWORD objLen = 0, cb = 0;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0) == 0 && objLen > 0) {
        std::vector<uint8_t> obj(objLen);
        if (BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0) == 0) {
            if (len == 0 || BCryptHashData(hash, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0) == 0) {
                uint8_t digest[32]{};
                if (BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    outHex.reserve(64);
                    for (uint8_t b : digest) {
                        outHex.push_back(kHex[(b >> 4) & 0x0F]);
                        outHex.push_back(kHex[b & 0x0F]);
                    }
                    ok = true;
                }
            }
            BCryptDestroyHash(hash);
        }
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

class InGameBrowserManager {
public:
    void SetModDir(const std::wstring& modDir) {
        std::lock_guard<std::mutex> lock(mu_);
        modDir_ = modDir;
    }

    void SetServers(std::vector<BrowserServerEntry> list) {
        std::lock_guard<std::mutex> lock(mu_);
        servers_ = std::move(list);
        if (selectedIdx_ >= int(servers_.size())) selectedIdx_ = 0;
    }

    BrowserMode Mode() const {
        std::lock_guard<std::mutex> lock(mu_);
        return mode_;
    }

    bool IsBlockingGameOverlay() const {
        std::lock_guard<std::mutex> lock(mu_);
        return mode_ == BrowserMode::ServerList ||
               mode_ == BrowserMode::LoadingResources ||
               mode_ == BrowserMode::ReconnectPrompt;
    }

    void OpenServerList() {
        std::lock_guard<std::mutex> lock(mu_);
        mode_ = BrowserMode::ServerList;
        statusMsg_ = "Select a server with UP/DOWN and press ENTER to connect";
    }

    void NotifyInSession(const std::string& serverUrl, const std::string& serverName) {
        std::lock_guard<std::mutex> lock(mu_);
        lastServerUrl_ = serverUrl;
        lastServerName_ = serverName;
        mode_ = BrowserMode::Hidden;
        statusMsg_.clear();
    }

    void TriggerDisconnectToBrowser() {
        std::lock_guard<std::mutex> lock(mu_);
        disconnectRequested_ = true;
        downloadedAssets_ = 0;
        totalAssets_ = 0;
        currentAsset_.clear();
        mode_ = BrowserMode::ServerList;
        statusMsg_ = "Disconnected cleanly. Choose a server to reconnect without restarting.";
        if (!modDir_.empty()) {
            std::wstring sess = modDir_ + L"\\scarlett_session.json";
            DeleteFileW(sess.c_str());
        }
    }

    void NotifyUnexpectedDisconnect(const std::string& reason) {
        std::lock_guard<std::mutex> lock(mu_);
        lastDisconnectReason_ = reason.empty() ? "Connection timed out" : reason;
        mode_ = BrowserMode::ReconnectPrompt;
    }

    void BeginResourceLoading(const std::string& serverName, int totalAssets) {
        std::lock_guard<std::mutex> lock(mu_);
        lastServerName_ = serverName;
        totalAssets_ = (std::max)(1, totalAssets);
        downloadedAssets_ = 0;
        currentAsset_ = "manifest";
        mode_ = BrowserMode::LoadingResources;
    }

    void UpdateResourceProgress(int done, int total, const std::string& currentFile) {
        std::lock_guard<std::mutex> lock(mu_);
        downloadedAssets_ = (std::max)(0, done);
        totalAssets_ = (std::max)(1, total);
        currentAsset_ = currentFile;
    }

    void FinishResourceLoading() {
        std::lock_guard<std::mutex> lock(mu_);
        downloadedAssets_ = totalAssets_;
        mode_ = BrowserMode::Hidden;
    }

    bool ConsumeDisconnectRequest() {
        std::lock_guard<std::mutex> lock(mu_);
        bool r = disconnectRequested_;
        disconnectRequested_ = false;
        return r;
    }

    bool ConsumeReconnectRequest(std::string& outUrl) {
        std::lock_guard<std::mutex> lock(mu_);
        if (pendingConnectUrl_.empty()) return false;
        outUrl = pendingConnectUrl_;
        pendingConnectUrl_.clear();
        return true;
    }

    void MoveSelection(int delta) {
        std::lock_guard<std::mutex> lock(mu_);
        if (servers_.empty()) return;
        int n = int(servers_.size());
        selectedIdx_ = ((selectedIdx_ + delta) % n + n) % n;
    }

    void ActivateSelection() {
        std::lock_guard<std::mutex> lock(mu_);
        if (mode_ == BrowserMode::ReconnectPrompt && !lastServerUrl_.empty()) {
            pendingConnectUrl_ = lastServerUrl_;
            mode_ = BrowserMode::LoadingResources;
            statusMsg_ = "Reconnecting to " + lastServerName_ + "...";
            return;
        }
        if (mode_ == BrowserMode::ServerList && selectedIdx_ >= 0 && selectedIdx_ < int(servers_.size())) {
            const auto& srv = servers_[size_t(selectedIdx_)];
            pendingConnectUrl_ = srv.url;
            lastServerUrl_ = srv.url;
            lastServerName_ = srv.name;
            mode_ = BrowserMode::LoadingResources;
            downloadedAssets_ = 0;
            totalAssets_ = 1;
            currentAsset_ = "joining " + srv.name;
        }
    }

    int SelectedIndex() const {
        std::lock_guard<std::mutex> lock(mu_);
        return selectedIdx_;
    }

    std::string CurrentAsset() const {
        std::lock_guard<std::mutex> lock(mu_);
        return currentAsset_;
    }

    void RenderToCanvas(scarlett::d3d12::OverlayCanvas& c) const {
        std::lock_guard<std::mutex> lock(mu_);
        if (mode_ == BrowserMode::Hidden || mode_ == BrowserMode::InSession) return;

        const int w = c.Width();
        const int h = c.Height();
        // Opaque dark obsidian backdrop
        c.FillRect(0, 0, w, h, scarlett::d3d12::ColorRgba{10, 11, 16, 244});
        c.DrawText(48, 36, "SCARLETT ONLINE BROWSER", scarlett::d3d12::ColorRgba{226, 59, 78, 255}, 3);

        if (mode_ == BrowserMode::LoadingResources) {
            int boxW = (std::min)(760, w - 96);
            int bx = (w - boxW) / 2;
            int by = h / 2 - 60;
            c.FillRect(bx, by, boxW, 130, scarlett::d3d12::ColorRgba{18, 20, 28, 255});
            c.DrawRectBorder(bx, by, boxW, 130, scarlett::d3d12::ColorRgba{226, 59, 78, 255});
            c.DrawText(bx + 20, by + 20, "CONNECTING: " + lastServerName_, scarlett::d3d12::ColorRgba{245, 245, 250, 255}, 2);
            char prog[128];
            std::snprintf(prog, sizeof(prog), "ASSETS %d / %d  (%s)", downloadedAssets_, totalAssets_, currentAsset_.c_str());
            c.DrawText(bx + 20, by + 50, prog, scarlett::d3d12::ColorRgba{168, 178, 198, 255}, 2);
            float frac = totalAssets_ > 0 ? (float(downloadedAssets_) / float(totalAssets_)) : 0.0f;
            c.DrawProgressBar(bx + 20, by + 84, boxW - 40, 20, frac,
                scarlett::d3d12::ColorRgba{12, 14, 18, 255},
                scarlett::d3d12::ColorRgba{226, 59, 78, 255},
                scarlett::d3d12::ColorRgba{70, 76, 92, 255});
            return;
        }

        if (mode_ == BrowserMode::ReconnectPrompt) {
            int boxW = (std::min)(720, w - 96);
            int bx = (w - boxW) / 2;
            int by = h / 2 - 75;
            c.FillRect(bx, by, boxW, 150, scarlett::d3d12::ColorRgba{20, 16, 22, 255});
            c.DrawRectBorder(bx, by, boxW, 150, scarlett::d3d12::ColorRgba{240, 180, 41, 255});
            c.DrawText(bx + 24, by + 22, "CONNECTION LOST", scarlett::d3d12::ColorRgba{240, 180, 41, 255}, 3);
            c.DrawText(bx + 24, by + 62, lastDisconnectReason_, scarlett::d3d12::ColorRgba{230, 234, 244, 255}, 2);
            c.DrawText(bx + 24, by + 104, "[ENTER] Reconnect   [ESC] Server List", scarlett::d3d12::ColorRgba{160, 230, 175, 255}, 2);
            return;
        }

        // ServerList view
        if (!statusMsg_.empty()) {
            c.DrawText(48, 76, statusMsg_, scarlett::d3d12::ColorRgba{175, 182, 202, 255}, 2);
        }
        int y = 118;
        int maxRows = (std::min)(int(servers_.size()), 12);
        for (int i = 0; i < maxRows; ++i) {
            const auto& s = servers_[size_t(i)];
            bool sel = (i == selectedIdx_);
            int rowW = (std::min)(880, w - 96);
            c.FillRect(48, y, rowW, 38, sel ? scarlett::d3d12::ColorRgba{52, 22, 30, 255} : scarlett::d3d12::ColorRgba{18, 20, 28, 255});
            c.DrawRectBorder(48, y, rowW, 38, sel ? scarlett::d3d12::ColorRgba{226, 59, 78, 255} : scarlett::d3d12::ColorRgba{46, 50, 66, 255});
            char rowTxt[192];
            std::snprintf(rowTxt, sizeof(rowTxt), "%s  [%d/%d]  %s", s.name.c_str(), s.players, s.maxPlayers, s.url.c_str());
            c.DrawText(64, y + 11, rowTxt, scarlett::d3d12::ColorRgba{244, 246, 252, 255}, 2);
            y += 46;
        }
        if (servers_.empty()) {
            c.DrawText(48, 128, "No saved servers yet. Launch from Scarlett Launcher or press ESC.", scarlett::d3d12::ColorRgba{160, 168, 188, 255}, 2);
        }
    }

private:
    mutable std::mutex mu_;
    std::wstring modDir_;
    BrowserMode mode_ = BrowserMode::Hidden;
    std::vector<BrowserServerEntry> servers_;
    int selectedIdx_ = 0;
    std::string lastServerUrl_;
    std::string lastServerName_;
    std::string lastDisconnectReason_;
    std::string pendingConnectUrl_;
    std::string statusMsg_;
    std::string currentAsset_;
    int downloadedAssets_ = 0;
    int totalAssets_ = 0;
    bool disconnectRequested_ = false;
};

}  // namespace scarlett::browser
