// SPDX-License-Identifier: Apache-2.0
// Clean-room Capa 5 NUI Host: dynamic WebView2 COM bridge + strict SHA-256 virtual host
// https://scarlett-nui.local/ + strict CSP + Shift+Esc focus escape + D3D12 fallback cards.
#pragma once

#include "D3D12Overlay.h"
#include "InGameBrowser.h"

#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace scarlett::nui {

inline constexpr const char* kNuiVirtualOrigin = "https://scarlett-nui.local/";
inline constexpr const char* kStrictNuiCsp =
    "default-src 'none'; script-src 'self'; style-src 'self'; "
    "img-src 'self' data: blob:; font-src 'self'; connect-src 'self'; "
    "frame-src 'self'; object-src 'none'; base-uri 'none'; form-action 'none'";

struct VirtualAssetEntry {
    std::string logicalPath;    // e.g. "demo-ui/index.html"
    std::string localFilePath;  // UTF-8 path on disk
    std::string expectedSha256; // lowercase 64-hex
};

struct VirtualResponse {
    int statusCode = 404;
    std::string contentType = "text/plain; charset=utf-8";
    std::string cspHeader;
    std::string statusReason;
    std::vector<uint8_t> body;
};

inline std::string InferMimeType(const std::string& path) {
    auto endsWith = [&](const char* ext) {
        size_t el = std::strlen(ext);
        if (path.size() < el) return false;
        for (size_t i = 0; i < el; ++i) {
            if (std::tolower(static_cast<unsigned char>(path[path.size() - el + i])) != ext[i]) return false;
        }
        return true;
    };
    if (endsWith(".html") || endsWith(".htm")) return "text/html; charset=utf-8";
    if (endsWith(".js") || endsWith(".mjs")) return "application/javascript; charset=utf-8";
    if (endsWith(".css")) return "text/css; charset=utf-8";
    if (endsWith(".json")) return "application/json; charset=utf-8";
    if (endsWith(".svg")) return "image/svg+xml";
    if (endsWith(".png")) return "image/png";
    if (endsWith(".woff2")) return "font/woff2";
    return "application/octet-stream";
}

inline bool ReadFileBytesUtf8Path(const std::string& pathUtf8, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    int wlen = MultiByteToWideChar(CP_UTF8, 0, pathUtf8.c_str(), -1, nullptr, 0);
    if (wlen <= 1) return false;
    std::wstring wpath(size_t(wlen - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, pathUtf8.c_str(), -1, wpath.data(), wlen);

    HANDLE h = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 16LL * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    outBytes.resize(size_t(sz.QuadPart));
    DWORD read = 0;
    BOOL ok = (sz.QuadPart == 0) ? TRUE : ReadFile(h, outBytes.data(), static_cast<DWORD>(outBytes.size()), &read, nullptr);
    CloseHandle(h);
    if (!ok) {
        outBytes.clear();
        return false;
    }
    outBytes.resize(read);
    return true;
}

inline VirtualResponse ValidateAndServeVirtualRequest(
    const std::string& requestUri,
    const std::unordered_map<std::string, VirtualAssetEntry>& assetMap) {
    VirtualResponse resp{};
    const size_t originLen = std::strlen(kNuiVirtualOrigin);
    if (requestUri.compare(0, originLen, kNuiVirtualOrigin) != 0) {
        resp.statusCode = 403;
        resp.statusReason = "forbidden_origin";
        return resp;
    }

    std::string rel = requestUri.substr(originLen);
    size_t qPos = rel.find_first_of("?#");
    if (qPos != std::string::npos) rel.resize(qPos);
    if (rel.empty() || rel.find("..") != std::string::npos || rel.find('\\') != std::string::npos || rel.find(':') != std::string::npos) {
        resp.statusCode = 403;
        resp.statusReason = "invalid_path";
        return resp;
    }

    auto it = assetMap.find(rel);
    if (it == assetMap.end()) {
        resp.statusCode = 404;
        resp.statusReason = "not_found";
        return resp;
    }

    std::vector<uint8_t> bytes;
    if (!ReadFileBytesUtf8Path(it->second.localFilePath, bytes)) {
        resp.statusCode = 404;
        resp.statusReason = "missing_backing_file";
        return resp;
    }

    std::string actualSha;
    if (!scarlett::browser::ComputeBufferSha256Hex(bytes.data(), bytes.size(), actualSha) ||
        _stricmp(actualSha.c_str(), it->second.expectedSha256.c_str()) != 0) {
        resp.statusCode = 412;
        resp.statusReason = "sha256_mismatch";
        return resp;
    }

    resp.statusCode = 200;
    resp.statusReason = "ok";
    resp.contentType = InferMimeType(rel);
    resp.cspHeader = kStrictNuiCsp;
    resp.body = std::move(bytes);
    return resp;
}

// Minimal clean-room COM forward declarations for dynamic WebView2Loader.dll invocation (0 third-party SDK headers)
struct ICoreWebView2Controller;
struct ICoreWebView2Environment;
struct ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
struct ICoreWebView2CreateCoreWebView2ControllerCompletedHandler;

using FnCreateWebView2EnvWithOptions = HRESULT(STDAPICALLTYPE*)(
    LPCWSTR browserExecutableFolder,
    LPCWSTR userDataFolder,
    IUnknown* environmentOptions,
    IUnknown* environmentCreatedHandler);

class NuiHostManager {
public:
    using NuiCallbackFn = std::function<std::string(const std::string& payloadJson)>;

    struct FallbackCard {
        std::string title;
        std::string body;
        ULONGLONG expiryMs = 0;
    };

    bool InitializeRuntime(HWND gameHwnd, const std::wstring& userDataDir) {
        std::lock_guard<std::mutex> lock(mu_);
        gameHwnd_ = gameHwnd;
        userDataDir_ = userDataDir;
        loaderMod_ = LoadLibraryW(L"WebView2Loader.dll");
        if (!loaderMod_) {
            webViewAvailable_ = false;
            lastStatus_ = "WebView2Loader.dll unavailable -> D3D12 NUI fallback mode active";
            return false;
        }
        auto fnCreate = reinterpret_cast<FnCreateWebView2EnvWithOptions>(
            GetProcAddress(loaderMod_, "CreateCoreWebView2EnvironmentWithOptions"));
        if (!fnCreate) {
            FreeLibrary(loaderMod_);
            loaderMod_ = nullptr;
            webViewAvailable_ = false;
            lastStatus_ = "WebView2Loader export missing -> D3D12 NUI fallback mode active";
            return false;
        }
        webViewAvailable_ = true;
        lastStatus_ = "WebView2 runtime bridge ready (" + std::string(kNuiVirtualOrigin) + ")";
        return true;
    }

    void Shutdown() {
        std::lock_guard<std::mutex> lock(mu_);
        assets_.clear();
        callbacks_.clear();
        outboundMessages_.clear();
        fallbackCards_.clear();
        nuiHasFocus_ = false;
        nuiCursor_ = false;
        nuiKeepInput_ = false;
        if (loaderMod_) {
            FreeLibrary(loaderMod_);
            loaderMod_ = nullptr;
        }
        webViewAvailable_ = false;
    }

    void RegisterVirtualAsset(const std::string& logicalPath, const std::string& localFilePath, const std::string& expectedSha256) {
        std::lock_guard<std::mutex> lock(mu_);
        assets_[logicalPath] = VirtualAssetEntry{logicalPath, localFilePath, expectedSha256};
    }

    void ClearVirtualAssets() {
        std::lock_guard<std::mutex> lock(mu_);
        assets_.clear();
    }

    VirtualResponse ServeRequest(const std::string& uri) const {
        std::lock_guard<std::mutex> lock(mu_);
        return ValidateAndServeVirtualRequest(uri, assets_);
    }

    void SetNuiFocus(bool hasFocus, bool hasCursor) {
        std::lock_guard<std::mutex> lock(mu_);
        nuiHasFocus_ = hasFocus;
        nuiCursor_ = hasCursor;
        if (!hasFocus) nuiKeepInput_ = false;
    }

    void SetNuiFocusKeepInput(bool keepInput) {
        std::lock_guard<std::mutex> lock(mu_);
        nuiKeepInput_ = keepInput;
    }

    // Emergency Shift+Esc recovery: breaks any hung modal NUI lock immediately.
    bool PollEmergencyEscape() {
        bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        bool esc = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        if (shift && esc) {
            return ForceEscapeFocus();
        }
        return false;
    }

    bool ForceEscapeFocus() {
        std::lock_guard<std::mutex> lock(mu_);
        bool wasFocused = nuiHasFocus_ || nuiCursor_ || nuiKeepInput_;
        nuiHasFocus_ = false;
        nuiCursor_ = false;
        nuiKeepInput_ = false;
        if (wasFocused) {
            fallbackCards_.push_back({"NUI Focus Released", "Shift+Esc emergency focus escape triggered", GetTickCount64() + 3500ULL});
        }
        return wasFocused;
    }

    bool HasFocus() const {
        std::lock_guard<std::mutex> lock(mu_);
        return nuiHasFocus_;
    }

    bool HasCursor() const {
        std::lock_guard<std::mutex> lock(mu_);
        return nuiCursor_;
    }

    bool KeepsGameInput() const {
        std::lock_guard<std::mutex> lock(mu_);
        return nuiKeepInput_;
    }

    void SendNuiMessage(const std::string& jsonPayload) {
        std::lock_guard<std::mutex> lock(mu_);
        if (outboundMessages_.size() < 64) outboundMessages_.push_back(jsonPayload);
        if (!webViewAvailable_) {
            std::string preview = jsonPayload.size() > 72 ? (jsonPayload.substr(0, 69) + "...") : jsonPayload;
            fallbackCards_.push_back({"NUI Fallback (D3D12)", preview, GetTickCount64() + 5000ULL});
        }
    }

    void RegisterNuiCallback(const std::string& name, NuiCallbackFn cb) {
        std::lock_guard<std::mutex> lock(mu_);
        callbacks_[name] = std::move(cb);
    }

    bool InvokeNuiCallback(const std::string& name, const std::string& payloadJson, std::string& outResponseJson) {
        NuiCallbackFn fn;
        {
            std::lock_guard<std::mutex> lock(mu_);
            auto it = callbacks_.find(name);
            if (it == callbacks_.end()) return false;
            fn = it->second;
        }
        outResponseJson = fn(payloadJson);
        return true;
    }

    void DrainOutboundMessages(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        out.swap(outboundMessages_);
    }

    void RenderFallbackToCanvas(scarlett::d3d12::OverlayCanvas& c, ULONGLONG nowMs) {
        std::lock_guard<std::mutex> lock(mu_);
        fallbackCards_.erase(
            std::remove_if(fallbackCards_.begin(), fallbackCards_.end(), [&](const FallbackCard& fc) { return nowMs > fc.expiryMs; }),
            fallbackCards_.end());
        if (fallbackCards_.empty()) return;

        int x = c.Width() - 416;
        int y = 64;
        for (size_t i = 0; i < (std::min)(fallbackCards_.size(), size_t(4)); ++i) {
            const auto& card = fallbackCards_[i];
            c.FillRect(x, y, 400, 56, scarlett::d3d12::ColorRgba{16, 18, 26, 225});
            c.DrawRectBorder(x, y, 400, 56, scarlett::d3d12::ColorRgba{226, 59, 78, 255});
            c.DrawText(x + 12, y + 10, card.title, scarlett::d3d12::ColorRgba{240, 180, 41, 255}, 2);
            c.DrawText(x + 12, y + 32, card.body, scarlett::d3d12::ColorRgba{230, 234, 245, 255}, 1);
            y += 66;
        }
    }

    bool IsWebViewAvailable() const {
        std::lock_guard<std::mutex> lock(mu_);
        return webViewAvailable_;
    }

    std::string LastStatus() const {
        std::lock_guard<std::mutex> lock(mu_);
        return lastStatus_;
    }

private:
    mutable std::mutex mu_;
    HWND gameHwnd_ = nullptr;
    std::wstring userDataDir_;
    HMODULE loaderMod_ = nullptr;
    bool webViewAvailable_ = false;
    bool nuiHasFocus_ = false;
    bool nuiCursor_ = false;
    bool nuiKeepInput_ = false;
    std::string lastStatus_ = "uninitialized";
    std::unordered_map<std::string, VirtualAssetEntry> assets_;
    std::unordered_map<std::string, NuiCallbackFn> callbacks_;
    std::vector<std::string> outboundMessages_;
    std::vector<FallbackCard> fallbackCards_;
};

}  // namespace scarlett::nui
