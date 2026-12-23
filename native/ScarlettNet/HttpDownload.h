// SPDX-License-Identifier: Apache-2.0
// The files of the resources. Apart from NetTransport.h so that interop_world.cpp downloads with the same code.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <cstdint>
#include <string>
#include <vector>

namespace scarlett::transport {

/// A file of up to that size. Whoever calls checks its digest, so it goes nowhere else: no redirections.
inline bool HttpDownload(const std::string& fullUrl, uint64_t maxBytes, std::vector<uint8_t>& out) {
    struct Handle {
        HINTERNET h = nullptr;
        ~Handle() { if (h) WinHttpCloseHandle(h); }
    };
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
    Handle session, connection, request;
    session.h = WinHttpOpen(L"ScarlettNet/2.31", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    if (!session.h) return false;
    WinHttpSetTimeouts(session.h, 5000, 5000, 10000, 10000);
    connection.h = WinHttpConnect(session.h, host, uc.nPort, 0);
    if (!connection.h) return false;
    request.h = WinHttpOpenRequest(connection.h, L"GET", path, nullptr, nullptr, nullptr, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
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
