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

/// A file of up to that size. Whoever calls checks its digest, so it goes nowhere else: no redirections.
inline bool HttpDownload(const std::string& fullUrl, uint64_t maxBytes, std::vector<uint8_t>& out) {
    out.clear();
    const std::wstring url(fullUrl.begin(), fullUrl.end());  // an address has no other letters
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[1024] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) return false;
    const std::shared_ptr<HttpLine> line = LineTo(host, uc.nPort);
    if (!line) return false;
    HttpHandle request;
    request.h = WinHttpOpenRequest(line->connection.h, L"GET", path, nullptr, nullptr, nullptr, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!request.h) return false;
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpSendRequest(request.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr) ||
        !WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr) || status != 200) return false;
    for (;;) {
        DWORD there = 0, read = 0;
        if (!WinHttpQueryDataAvailable(request.h, &there)) return false;
        if (there == 0) return true;
        if (out.size() + there > maxBytes) return false;
        const size_t at = out.size();
        out.resize(at + there);
        if (!WinHttpReadData(request.h, out.data() + at, there, &read)) return false;
        out.resize(at + read);
    }
}

}  // namespace scarlett::transport
