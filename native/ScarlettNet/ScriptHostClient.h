#pragma once
#include "ScarlettScriptAbi.h"
#include "GameBackend.h"
#include <windows.h>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace scarlett::scripts
{
class ClientScriptHost
{
public:
    static constexpr uint64_t kMaxClientMemBytes = 16ULL * 1024ULL * 1024ULL;
    static constexpr uint32_t kMaxClientTickMs   = 8;

    ~ClientScriptHost() { Shutdown(); }

    bool TryLoadRuntime(const std::wstring& modDir)
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (dll_ != nullptr) return true;

        std::wstring dllPath = modDir + L"\\scarlett_script.dll";
        dll_ = LoadLibraryW(dllPath.c_str());
        if (!dll_) dll_ = LoadLibraryW(L"scarlett_script.dll");
        if (!dll_) return false;

        fnVersion_  = reinterpret_cast<FnScarlettScriptVersion>(GetProcAddress(dll_, "scarlett_script_version"));
        fnCreate_   = reinterpret_cast<FnScarlettVmCreate>(GetProcAddress(dll_, "scarlett_vm_create"));
        fnDestroy_  = reinterpret_cast<FnScarlettVmDestroy>(GetProcAddress(dll_, "scarlett_vm_destroy"));
        fnEval_     = reinterpret_cast<FnScarlettVmEval>(GetProcAddress(dll_, "scarlett_vm_eval"));
        fnTick_     = reinterpret_cast<FnScarlettVmTick>(GetProcAddress(dll_, "scarlett_vm_tick"));
        fnDispatch_ = reinterpret_cast<FnScarlettVmDispatchEvent>(GetProcAddress(dll_, "scarlett_vm_dispatch_event"));
        fnCallExp_  = reinterpret_cast<FnScarlettVmCallExport>(GetProcAddress(dll_, "scarlett_vm_call_export"));
        fnStats_    = reinterpret_cast<FnScarlettVmGetStats>(GetProcAddress(dll_, "scarlett_vm_get_stats"));

        if (!fnCreate_ || !fnDestroy_ || !fnEval_ || !fnTick_)
        {
            FreeLibrary(dll_);
            dll_ = nullptr;
            return false;
        }
        return true;
    }

    bool IsLoaded() const
    {
        std::lock_guard<std::mutex> lock(mu_);
        return dll_ != nullptr;
    }

    bool StartResourceScript(
        const std::string& resourceId,
        int32_t engineKind,
        const std::string& chunkName,
        const std::string& code,
        std::string& outErr)
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (!dll_ || !fnCreate_ || !fnEval_) { outErr = "scarlett_script.dll not loaded"; return false; }

        ScarlettVmLimits lim{ kMaxClientMemBytes, kMaxClientTickMs, 200000, 1 };
        ScarlettHostCallbacks cbs{};
        cbs.on_log = &OnLogCb;
        cbs.on_invoke_native = &OnInvokeNativeCb;

        void* vm = vms_[resourceId];
        if (!vm)
        {
            vm = fnCreate_(engineKind, resourceId.c_str(), &lim, &cbs, this);
            if (!vm) { outErr = "Failed to create client VM"; return false; }
            vms_[resourceId] = vm;
        }

        char errBuf[512]{};
        int32_t rc = fnEval_(vm, chunkName.c_str(), code.data(), uint32_t(code.size()), errBuf, sizeof(errBuf));
        outErr = errBuf;
        return rc == 0;
    }

    void Tick(uintptr_t gameBase, backend::IGameBackend* backend, uint64_t nowMs)
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (!dll_ || !fnTick_ || vms_.empty()) return;
        curBase_ = gameBase;
        curBackend_ = backend;
        char errBuf[256]{};
        for (auto& kv : vms_)
        {
            if (kv.second) fnTick_(kv.second, nowMs, errBuf, sizeof(errBuf));
        }
        curBase_ = 0;
        curBackend_ = nullptr;
    }

    void Shutdown()
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : vms_)
        {
            if (kv.second && fnDestroy_) fnDestroy_(kv.second);
        }
        vms_.clear();
        if (dll_) { FreeLibrary(dll_); dll_ = nullptr; }
    }

private:
    static void OnLogCb(void*, int32_t, const char*) {}

    static int32_t DecodeScalarArgs(const uint8_t* p, uint32_t len, uint64_t outArgs[16])
    {
        if (!p || len == 0 || (p[0] & 0xF0) != 0x90) return 0;
        int32_t count = p[0] & 0x0F;
        if (count > 16) count = 16;
        uint32_t pos = 1;
        for (int32_t i = 0; i < count && pos < len; ++i)
        {
            uint8_t b = p[pos++];
            if (b <= 0x7F) outArgs[i] = b;
            else if (b >= 0xE0) outArgs[i] = uint64_t(int64_t(int8_t(b)));
            else if (b == 0xC2 || b == 0xC0) outArgs[i] = 0;
            else if (b == 0xC3) outArgs[i] = 1;
            else if (b == 0xCC && pos < len) outArgs[i] = p[pos++];
            else if (b == 0xCD && pos + 2 <= len) { outArgs[i] = (uint64_t(p[pos]) << 8) | p[pos + 1]; pos += 2; }
            else if (b == 0xCE && pos + 4 <= len) { outArgs[i] = (uint64_t(p[pos]) << 24) | (uint64_t(p[pos + 1]) << 16) | (uint64_t(p[pos + 2]) << 8) | p[pos + 3]; pos += 4; }
            else if (b == 0xD0 && pos < len) outArgs[i] = uint64_t(int64_t(int8_t(p[pos++])));
            else if (b == 0xD1 && pos + 2 <= len) { outArgs[i] = uint64_t(int64_t(int16_t((p[pos] << 8) | p[pos + 1]))); pos += 2; }
            else if (b == 0xD2 && pos + 4 <= len) { outArgs[i] = uint64_t(int64_t(int32_t((uint32_t(p[pos]) << 24) | (uint32_t(p[pos + 1]) << 16) | (uint32_t(p[pos + 2]) << 8) | p[pos + 3]))); pos += 4; }
            else if ((b == 0xD3 || b == 0xCF) && pos + 8 <= len)
            {
                uint64_t v = 0; for (int k = 0; k < 8; ++k) v = (v << 8) | p[pos + k];
                outArgs[i] = v; pos += 8;
            }
            else if (b == 0xCB && pos + 8 <= len)
            {
                uint64_t v = 0; for (int k = 0; k < 8; ++k) v = (v << 8) | p[pos + k];
                double d = 0; std::memcpy(&d, &v, 8);
                float f = static_cast<float>(d); uint32_t fbits = 0; std::memcpy(&fbits, &f, 4);
                outArgs[i] = fbits; pos += 8;
            }
            else return i;
        }
        return count;
    }

    static int32_t OnInvokeNativeCb(
        void* user, uint64_t hash, const uint8_t* argsMp, uint32_t argsLen, uint8_t* outMp, uint32_t* outLen)
    {
        auto* self = static_cast<ClientScriptHost*>(user);
        if (!self || !self->curBase_ || !self->curBackend_) return -1;
        uint64_t ret[4]{};
        uint64_t nativeArgs[16]{};
        int32_t argCount = DecodeScalarArgs(argsMp, argsLen, nativeArgs);
        if (!self->curBackend_->Invoker().InvokeImmediate(self->curBase_, hash, nativeArgs, argCount, ret))
            return -2;
        if (outMp && outLen && *outLen >= 9)
        {
            outMp[0] = 0xD3;
            uint64_t v = ret[0];
            for (int i = 0; i < 8; ++i) outMp[1 + i] = uint8_t((v >> ((7 - i) * 8)) & 0xFF);
            *outLen = 9;
        }
        else if (outLen) *outLen = 0;
        return 0;
    }

    mutable std::mutex mu_;
    HMODULE dll_ = nullptr;
    FnScarlettScriptVersion fnVersion_ = nullptr;
    FnScarlettVmCreate fnCreate_ = nullptr;
    FnScarlettVmDestroy fnDestroy_ = nullptr;
    FnScarlettVmEval fnEval_ = nullptr;
    FnScarlettVmTick fnTick_ = nullptr;
    FnScarlettVmDispatchEvent fnDispatch_ = nullptr;
    FnScarlettVmCallExport fnCallExp_ = nullptr;
    FnScarlettVmGetStats fnStats_ = nullptr;
    std::unordered_map<std::string, void*> vms_;
    uintptr_t curBase_ = 0;
    backend::IGameBackend* curBackend_ = nullptr;
};
} // namespace scarlett::scripts
