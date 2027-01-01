// SPDX-License-Identifier: Apache-2.0
// The files of the resources. Apart from NetTransport.h so that interop_world.cpp downloads with the same code.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::transport {

struct HttpHandle {
    HINTERNET h = nullptr;
    HttpHandle() = default;
    HttpHandle(const HttpHandle&) = delete;
    HttpHandle& operator=(const HttpHandle&) = delete;
    ~HttpHandle() { if (h) WinHttpCloseHandle(h); }
};

/// The way to one server. Its connections stay open: a roleplay server gives a thousand files, and greeting for each one took longer than the files.
struct HttpLine {
    std::wstring host;
    INTERNET_PORT port = 0;
    HttpHandle session, connection;  // the connection closes first
};

/// The one of that server, from any thread. Only the last server is kept, and never closed at the end: that is not allowed while a DLL goes.
inline std::shared_ptr<HttpLine> LineTo(const wchar_t* host, INTERNET_PORT port) {
    static std::mutex& mu = *new std::mutex;
    static std::shared_ptr<HttpLine>& last = *new std::shared_ptr<HttpLine>;
    std::lock_guard<std::mutex> lock(mu);
    if (last && last->host == host && last->port == port) return last;
    auto line = std::make_shared<HttpLine>();
    line->host = host;
    line->port = port;
    line->session.h = WinHttpOpen(L"ScarlettNet/2.45", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    if (!line->session.h) return nullptr;
    WinHttpSetTimeouts(line->session.h, 5000, 5000, 10000, 10000);
    line->connection.h = WinHttpConnect(line->session.h, host, port, 0);
    if (!line->connection.h) return nullptr;
    return last = std::move(line);
}

enum class Brought { Whole, Cut, No };

/// Asks for what is missing in `out`, which may already have the beginning. What arrives stays there although it is cut.
inline Brought BringRest(const std::string& fullUrl, uint64_t maxBytes, std::vector<uint8_t>& out) {
    const std::wstring url(fullUrl.begin(), fullUrl.end());  // an address has no other letters
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[1024] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) return Brought::No;
    const std::shared_ptr<HttpLine> line = LineTo(host, uc.nPort);
    if (!line) return Brought::No;
    HttpHandle request;
    request.h = WinHttpOpenRequest(line->connection.h, L"GET", path, nullptr, nullptr, nullptr, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!request.h) return Brought::No;
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
    const std::wstring piece = std::to_wstring(out.size()) + L"-", range = L"Range: bytes=" + piece;
    if (!out.empty()) WinHttpAddRequestHeaders(request.h, range.c_str(), static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
    if (!WinHttpSendRequest(request.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr)) return Brought::Cut;
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr)) return Brought::Cut;
    if (status == 206) {
        wchar_t said[96] = {};
        size = sizeof(said) - sizeof(wchar_t);
        const std::wstring wanted = L"bytes " + piece;
        if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_RANGE, nullptr, said, &size, nullptr) || wcsncmp(said, wanted.c_str(), wanted.size()) != 0) return Brought::No;
    } else if (status == 200) {
        out.clear();  // a server from before gives all of it again
    } else {
        return Brought::No;
    }
    DWORD length = 0;
    size = sizeof(length);
    const bool known = WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &length, &size, nullptr) != FALSE;
    const uint64_t whole = uint64_t(out.size()) + length;
    if (known && whole > maxBytes) return Brought::No;
    for (;;) {
        DWORD there = 0, read = 0;
        if (!WinHttpQueryDataAvailable(request.h, &there)) return Brought::Cut;
        if (there == 0) return known && out.size() < whole ? Brought::Cut : Brought::Whole;
        if (out.size() + there > maxBytes) return Brought::No;
        const size_t at = out.size();
        out.resize(at + there);
        if (!WinHttpReadData(request.h, out.data() + at, there, &read)) read = 0;
        out.resize(at + read);
        if (read == 0) return Brought::Cut;
    }
}

/// A file of up to that size. After a cut it goes on from where it was, while each time brings something more.
/// Whoever calls checks its digest, so it goes nowhere else: no redirections.
inline bool HttpDownload(const std::string& fullUrl, uint64_t maxBytes, std::vector<uint8_t>& out) {
    constexpr int kAsks = 40, kInVain = 3;
    out.clear();
    for (int ask = 0, vain = 0; ask < kAsks; ++ask) {
        const size_t before = out.size();
        const Brought got = BringRest(fullUrl, maxBytes, out);
        if (got == Brought::Whole) return true;
        // With nothing in hand there is nothing to go on with: whoever calls has its own way to try again.
        if (got == Brought::No || out.empty()) return false;
        vain = out.size() > before ? 0 : vain + 1;
        if (vain >= kInVain) return false;
        Sleep(200u << vain);
    }
    return false;
}

}  // namespace scarlett::transport
