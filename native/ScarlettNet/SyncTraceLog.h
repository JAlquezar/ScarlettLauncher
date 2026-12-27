// SPDX-License-Identifier: Apache-2.0
// Clean-room high-resolution UTC + monotonic trace logger for ScarlettNet sync forensics.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "LineFile.h"
#include "ServerClock.h"
#include "SessionLogs.h"

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

namespace scarlett::trace {

inline std::string FormatUtcIso(char* buf = nullptr, size_t cap = 0) {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    char localBuf[40];
    std::snprintf(
        localBuf,
        sizeof(localBuf),
        "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
        static_cast<unsigned int>(st.wYear),
        static_cast<unsigned int>(st.wMonth),
        static_cast<unsigned int>(st.wDay),
        static_cast<unsigned int>(st.wHour),
        static_cast<unsigned int>(st.wMinute),
        static_cast<unsigned int>(st.wSecond),
        static_cast<unsigned int>(st.wMilliseconds));
    if (buf != nullptr && cap > 0) {
        std::snprintf(buf, cap, "%s", localBuf);
    }
    return std::string(localBuf);
}

inline std::string FormatUtcPrefix(ULONGLONG nowMs) {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    char buf[72];
    std::snprintf(
        buf,
        sizeof(buf),
        "[%04u-%02u-%02u %02u:%02u:%02u.%03uZ +%llums] ",
        static_cast<unsigned int>(st.wYear),
        static_cast<unsigned int>(st.wMonth),
        static_cast<unsigned int>(st.wDay),
        static_cast<unsigned int>(st.wHour),
        static_cast<unsigned int>(st.wMinute),
        static_cast<unsigned int>(st.wSecond),
        static_cast<unsigned int>(st.wMilliseconds),
        static_cast<unsigned long long>(nowMs));
    return std::string(buf);
}

inline std::string EscapeJsonString(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char ch : input) {
        if (ch == '"' || ch == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(ch));
        } else if (ch == '\n') {
            out.append("\\n");
        } else if (ch == '\r') {
            out.append("\\r");
        } else if (ch == '\t') {
            out.append("\\t");
        } else if (ch >= 0x20) {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

class SyncTraceLogger {
public:
    static constexpr size_t kSessionsKept = 10;
    static constexpr ULONGLONG kMaxTraceBytes = 8ULL * 1024ULL * 1024ULL;

    void Configure(const std::wstring& modDir) {
        std::lock_guard<std::mutex> lock(mu_);
        std::wstring base = modDir.empty() ? L"." : modDir;
        file_.Close();
        tracePath_ = base + L"\\scarlett_sync_trace.jsonl";
        prevPath_ = base + L"\\scarlett_sync_trace.prev.jsonl";
        ArchiveSessionLog(base, L"scarlett_sync_trace", L".jsonl", kSessionsKept);
        configured_ = true;

        WIN32_FILE_ATTRIBUTE_DATA attr{};
        if (GetFileAttributesExW(tracePath_.c_str(), GetFileExInfoStandard, &attr)) {
            ULONGLONG size = (static_cast<ULONGLONG>(attr.nFileSizeHigh) << 32) | attr.nFileSizeLow;
            if (size > kMaxTraceBytes) {
                MoveFileExW(tracePath_.c_str(), prevPath_.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
        }
    }

    void Emit(
        const char* cat,
        const char* ev,
        const std::string& id,
        uint64_t model64,
        uint32_t netId,
        float x,
        float y,
        float z,
        const std::string& extra = "") {
        std::lock_guard<std::mutex> lock(mu_);
        if (!configured_ || tracePath_.empty()) return;

        ULONGLONG monoMs = GetTickCount64();
        std::string ts = FormatUtcIso();
        std::string safeCat = EscapeJsonString(cat ? cat : "");
        std::string safeEv = EscapeJsonString(ev ? ev : "");
        std::string safeId = EscapeJsonString(id);
        std::string safeExtra = EscapeJsonString(extra);

        char lineBuf[1024];
        int n = std::snprintf(
            lineBuf,
            sizeof(lineBuf),
            "{\"ts\":\"%s\",\"t\":%lld,\"monoMs\":%llu,\"cat\":\"%s\",\"ev\":\"%s\",\"id\":\"%s\",\"model\":\"0x%llX\",\"netId\":\"0x%08X\",\"x\":%.2f,\"y\":%.2f,\"z\":%.2f,\"extra\":\"%s\"}\n",
            ts.c_str(),
            static_cast<long long>(ServerClock::Global().NowMs()),
            static_cast<unsigned long long>(monoMs),
            safeCat.c_str(),
            safeEv.c_str(),
            safeId.c_str(),
            static_cast<unsigned long long>(model64),
            static_cast<unsigned int>(netId),
            x, y, z,
            safeExtra.c_str());
        if (n <= 0) return;

        file_.Append(tracePath_, std::string(lineBuf, static_cast<size_t>((n < static_cast<int>(sizeof(lineBuf))) ? n : (sizeof(lineBuf) - 1))));
    }

private:
    std::mutex mu_;
    LineFile file_;
    std::wstring tracePath_;
    std::wstring prevPath_;
    bool configured_ = false;
};

inline SyncTraceLogger& GlobalSyncTrace() {
    static SyncTraceLogger instance;
    return instance;
}

}  // namespace scarlett::trace
