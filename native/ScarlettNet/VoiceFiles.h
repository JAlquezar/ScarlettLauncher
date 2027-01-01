// SPDX-License-Identifier: Apache-2.0
// What the voice asks Windows for: the small files where it remembers things, and which microphones there are.
#pragma once

#include <windows.h>
#include <mmdeviceapi.h>
#include <objbase.h>
#include <propidl.h>

#include <string>
#include <utility>
#include <vector>

namespace scarlett::voice::detail {

inline std::wstring WideOf(const std::string& s) {
    std::wstring w(s.empty() ? 0 : size_t((std::max)(0, MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0))), L'\0');
    if (!w.empty()) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
inline std::string Utf8Of(const wchar_t* w) {
    const int n = w ? WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr) : 0;
    std::string s(n > 1 ? size_t(n) - 1 : 0, '\0');
    if (!s.empty()) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

inline bool ReadSmallFile(const std::wstring& path, std::string& text) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    DWORD got = 0;
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart <= 512 * 1024;
    if (ok) {
        text.assign(size_t(size.QuadPart), '\0');
        ok = ReadFile(h, text.data(), DWORD(text.size()), &got, nullptr) && got > 0;
        text.resize(got);
    }
    CloseHandle(h);
    return ok;
}

/// Whole or not at all: if the game closes in the middle, the one of before stays.
inline bool WriteSmallFile(const std::wstring& path, const std::string& text) {
    const std::wstring part = path + L".tmp";
    const HANDLE h = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = WriteFile(h, text.data(), DWORD(text.size()), &put, nullptr) && put == text.size();
    CloseHandle(h);
    return ok && MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

/// Identifier and name of each one that is plugged in.
inline std::vector<std::pair<std::string, std::string>> ListMicrophones() {
    std::vector<std::pair<std::string, std::string>> all;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* windows = nullptr;
    IMMDeviceCollection* found = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows))) &&
        SUCCEEDED(windows->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &found))) {
        UINT count = 0;
        found->GetCount(&count);
        for (UINT i = 0; i < count && i < 32; ++i) {
            IMMDevice* one = nullptr;
            if (FAILED(found->Item(i, &one))) continue;
            LPWSTR id = nullptr;
            IPropertyStore* facts = nullptr;
            PROPVARIANT name;
            PropVariantInit(&name);
            // PKEY_Device_FriendlyName, written here because its header only declares it.
            const PROPERTYKEY key = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
            if (SUCCEEDED(one->GetId(&id)) && SUCCEEDED(one->OpenPropertyStore(STGM_READ, &facts)) && SUCCEEDED(facts->GetValue(key, &name)) && name.vt == VT_LPWSTR)
                all.emplace_back(Utf8Of(id), Utf8Of(name.pwszVal));
            PropVariantClear(&name);
            if (facts) facts->Release();
            if (id) CoTaskMemFree(id);
            one->Release();
        }
    }
    if (found) found->Release();
    if (windows) windows->Release();
    if (SUCCEEDED(com)) CoUninitialize();
    return all;
}

}  // namespace scarlett::voice::detail
