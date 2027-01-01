// SPDX-License-Identifier: Apache-2.0
// scarlett_script.dll, version 2: one Lua machine for each resource. With an older library nothing is loaded
// and the rest of the plugin goes on as always.
#pragma once

#include "MsgPack.h"
#include "ScarlettScriptAbi.h"

#include <windows.h>

namespace scarlett::script {

using mp::Bytes;

struct Engine {
    FnScarlettResourceCreate create = nullptr;
    FnScarlettResourceDestroy destroy = nullptr;
    FnScarlettResourceLoad load = nullptr;
    FnScarlettResourceTick tick = nullptr;
    FnScarlettResourceEnter enter = nullptr;
    FnScarlettResourceHold hold = nullptr;
    FnScarlettResourceStats stats = nullptr;

    bool Ready() const { return dll_ != nullptr; }

    bool Load(const std::wstring& directory, std::string& why) {
        if (dll_) return true;
        HMODULE dll = LoadLibraryW((directory + L"\\scarlett_script.dll").c_str());
        if (!dll) { why = "scarlett_script.dll is missing"; return false; }
        const auto abi = Get<FnScarlettResourceAbi>(dll, "scarlett_resource_abi");
        create = Get<FnScarlettResourceCreate>(dll, "scarlett_resource_create");
        destroy = Get<FnScarlettResourceDestroy>(dll, "scarlett_resource_destroy");
        load = Get<FnScarlettResourceLoad>(dll, "scarlett_resource_load");
        tick = Get<FnScarlettResourceTick>(dll, "scarlett_resource_tick");
        enter = Get<FnScarlettResourceEnter>(dll, "scarlett_resource_enter");
        hold = Get<FnScarlettResourceHold>(dll, "scarlett_resource_hold");
        stats = Get<FnScarlettResourceStats>(dll, "scarlett_resource_stats");
        if (!abi || abi() != SCARLETT_RESOURCE_ABI_VERSION || !create || !destroy || !load || !tick || !enter || !hold || !stats) {
            why = "scarlett_script.dll is from another version";
            FreeLibrary(dll);
            return false;
        }
        dll_ = dll;
        return true;
    }

private:
    template <class F> static F Get(HMODULE dll, const char* name) {
        return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
    }
    HMODULE dll_ = nullptr;
};

/// sliceMs is what a script may work without a pause. 0 is the usual: 100, or 500 for a resource of FiveM.
struct MachineLimits { uint64_t memory = 64ull << 20; uint32_t sliceMs = 0, loadMs = 1000, threads = 256; };

class Machine {
public:
    Machine(const Engine& e, const std::string& name, uint32_t instance, const MachineLimits& limits, ScarlettHostFn host, void* user, std::string& why) : e_(e) {
        ScarlettResourceSetup s{};
        s.struct_size = sizeof(s);
        s.is_server = 0;
        s.max_memory_bytes = limits.memory;
        s.slice_ms = limits.sliceMs ? limits.sliceMs : 100;
        s.load_ms = limits.loadMs;
        s.max_threads = limits.threads;
        s.instance = instance;
        s.host = host;
        s.user_data = user;
        char err[512]{};
        vm_ = e_.create(name.c_str(), &s, err, sizeof(err));
        if (!vm_) why = err;
    }
    ~Machine() { if (vm_) e_.destroy(vm_); }
    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    bool Alive() const { return vm_ != nullptr; }

    bool Load(const std::string& file, const Bytes& code, uint64_t now, std::string& why) {
        char err[2048]{};
        const int32_t rc = e_.load(vm_, file.c_str(), reinterpret_cast<const char*>(code.data()), uint32_t(code.size()), now, err, sizeof(err));
        why = err;
        return rc == 0;
    }
    uint64_t Tick(uint64_t now, uint32_t budgetUs) {
        uint64_t next = UINT64_MAX;
        e_.tick(vm_, now, budgetUs, &next);
        return next;
    }
    bool Enter(ScarlettResourceEntry entry, const Bytes& args, uint64_t now, Bytes& out, std::string& why) {
        out.assign(1, 0x90);
        char err[2048]{};
        const int32_t rc = e_.enter(vm_, uint32_t(entry), args.data(), uint32_t(args.size()), now,
            [](void* ctx, const uint8_t* p, uint32_t n) { static_cast<Bytes*>(ctx)->assign(p, p + n); }, &out, err, sizeof(err));
        why = err;
        return rc == 0;
    }
    void Hold(uint32_t function, int32_t delta) { e_.hold(vm_, function, delta); }
    ScarlettResourceStats Stats() const { ScarlettResourceStats s{}; e_.stats(vm_, &s); return s; }

private:
    const Engine& e_;
    void* vm_ = nullptr;
};

}  // namespace scarlett::script
