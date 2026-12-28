// SPDX-License-Identifier: Apache-2.0
// Clean-room bounded Native Invoker (<= 16 invokes/tick), prologue verifier, NativeDB loader,
// and bidirectional GUID 128-bit <-> int32 script handle mapper.
#pragma once

#include "GameBackend.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace scarlett::backend {

namespace detail {

inline uint64_t Fnv1a64Bytes(const uint8_t* data, size_t len) noexcept {
    uint64_t h = 0xCBF29CE484222325ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 0x100000001B3ULL;
    }
    return h;
}

inline bool VerifyNativeProloguePod(uintptr_t fnAddr, uint64_t expectedPrologueHash) noexcept {
    if (fnAddr < 0x10000ULL) return false;
    uint8_t bytes[8]{};
    if (!abi::SafeReadCodeBytes(fnAddr, bytes, sizeof(bytes))) {
        return false;
    }
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(fnAddr), &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    const DWORD execMask = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & execMask) == 0) return false;

    if (expectedPrologueHash != 0ULL) {
        return Fnv1a64Bytes(bytes, sizeof(bytes)) == expectedPrologueHash;
    }
    // Generic x64 handler prologue check when expected hash is unset:
    // push reg (0x50..0x57 / 0x41 0x5x), sub rsp (0x48 0x83 0xEC / 0x48 0x81 0xEC),
    // mov/lea/cmp/xor, or jump/ret stub.
    const uint8_t b0 = bytes[0];
    return (b0 >= 0x50 && b0 <= 0x57) || b0 == 0x48 || b0 == 0x41 ||
           b0 == 0x40 || b0 == 0x4C || b0 == 0xE9 || b0 == 0xC3;
}

inline bool InvokeNativeAddressPod(
    uintptr_t fnAddr,
    const uint64_t* args,
    int32_t argCount,
    uint64_t* outRet) noexcept {
    if (!fnAddr || argCount < 0 || argCount > 32) return false;
    uint64_t localArgs[32]{};
    uint64_t localRet[4]{};
    for (int32_t i = 0; i < argCount; ++i) {
        localArgs[i] = args ? args[i] : 0ULL;
    }
    abi::RageNativeCallCtx ctx{localArgs, localRet, argCount, 0};
    const uintptr_t base = calls::Base();
    if (!calls::Run(fnAddr >= base ? fnAddr - base : fnAddr, reinterpret_cast<void(__fastcall*)(void*)>(fnAddr), &ctx, localArgs, argCount, false)) return false;
    if (outRet) {
        outRet[0] = localRet[0];
        outRet[1] = localRet[1];
        outRet[2] = localRet[2];
    }
    return true;
}

}  // namespace detail

class Guid128HandleMapper {
public:
    static constexpr size_t kMaxHandles = 16384;

    int32_t ToScriptHandle(abi::NativeHandle h) {
        if (!h.IsValid()) return 0;
        const HandleKey key{h.lo, h.hi};
        std::lock_guard<std::mutex> lock(mu_);
        auto it = guidToId_.find(key);
        if (it != guidToId_.end()) {
            return it->second;
        }
        if (idToGuid_.size() >= kMaxHandles && !fifo_.empty()) {
            int32_t oldest = fifo_.front();
            fifo_.pop_front();
            auto gIt = idToGuid_.find(oldest);
            if (gIt != idToGuid_.end()) {
                guidToId_.erase(HandleKey{gIt->second.lo, gIt->second.hi});
                idToGuid_.erase(gIt);
            }
        }
        int32_t id = nextId_++;
        if (nextId_ <= 0 || nextId_ > 0x7FFFFFF0) {
            nextId_ = 1;
        }
        while (idToGuid_.find(id) != idToGuid_.end()) {
            id = nextId_++;
        }
        guidToId_.emplace(key, id);
        idToGuid_.emplace(id, h);
        fifo_.push_back(id);
        return id;
    }

    bool ToGuid(int32_t handle, abi::NativeHandle& out) const {
        out = abi::NativeHandle{};
        if (handle <= 0) return false;
        std::lock_guard<std::mutex> lock(mu_);
        auto it = idToGuid_.find(handle);
        if (it == idToGuid_.end()) return false;
        out = it->second;
        return true;
    }

    void Release(int32_t handle) {
        if (handle <= 0) return;
        std::lock_guard<std::mutex> lock(mu_);
        auto it = idToGuid_.find(handle);
        if (it == idToGuid_.end()) return;
        guidToId_.erase(HandleKey{it->second.lo, it->second.hi});
        idToGuid_.erase(it);
    }

    size_t Count() const {
        std::lock_guard<std::mutex> lock(mu_);
        return idToGuid_.size();
    }

private:
    struct HandleKey {
        uint64_t lo = 0;
        uint64_t hi = 0;
        bool operator==(const HandleKey& o) const noexcept { return lo == o.lo && hi == o.hi; }
    };
    struct HandleKeyHash {
        size_t operator()(const HandleKey& k) const noexcept {
            uint64_t x = k.lo ^ (k.hi * 0x9E3779B97F4A7C15ULL);
            x ^= (x >> 30);
            x *= 0xBF58476D1CE4E5B9ULL;
            return static_cast<size_t>(x ^ (x >> 27));
        }
    };

    mutable std::mutex mu_;
    std::unordered_map<HandleKey, int32_t, HandleKeyHash> guidToId_;
    std::unordered_map<int32_t, abi::NativeHandle> idToGuid_;
    std::deque<int32_t> fifo_;
    int32_t nextId_ = 1;
};

struct NativeDbEntry {
    uint64_t hash = 0;
    std::string name;
    uintptr_t rva = 0;
    int32_t cells = 0;
    uint64_t prologueHash = 0;
};

class BoundedNativeInvoker final : public INativeInvoker {
public:
    static constexpr size_t kMaxInvokesPerTick = 16;
    static constexpr size_t kMaxQueueDepth = 256;

    BoundedNativeInvoker() {
        SeedCoreFallbacks();
    }

    bool LoadDatabaseFromFile(const std::wstring& path) override {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER sz{};
        if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 4 * 1024 * 1024) {
            CloseHandle(h);
            return false;
        }
        std::string raw(static_cast<size_t>(sz.QuadPart), '\0');
        DWORD readBytes = 0;
        BOOL ok = ReadFile(h, raw.data(), static_cast<DWORD>(raw.size()), &readBytes, nullptr);
        CloseHandle(h);
        if (!ok || readBytes == 0) return false;
        raw.resize(readBytes);
        return LoadDatabaseFromJson(raw);
    }

    bool LoadDatabaseFromJson(const std::string& json) override {
        size_t arrKey = json.find("\"natives\"");
        if (arrKey == std::string::npos) return false;
        size_t arrStart = json.find('[', arrKey);
        if (arrStart == std::string::npos) return false;

        std::vector<NativeDbEntry> parsed;
        bool inStr = false;
        int braceDepth = 0;
        size_t objStart = std::string::npos;
        for (size_t i = arrStart + 1; i < json.size(); ++i) {
            char c = json[i];
            if (c == '"' && (i == 0 || json[i - 1] != '\\')) {
                inStr = !inStr;
                continue;
            }
            if (inStr) continue;
            if (c == ']' && braceDepth == 0) break;
            if (c == '{') {
                if (braceDepth == 0) objStart = i;
                ++braceDepth;
            } else if (c == '}') {
                --braceDepth;
                if (braceDepth == 0 && objStart != std::string::npos) {
                    std::string obj = json.substr(objStart, i - objStart + 1);
                    std::string hashStr, nameStr, rvaStr, proStr;
                    aob::detail::ExtractJsonStr(obj, "hash", hashStr);
                    aob::detail::ExtractJsonStr(obj, "name", nameStr);
                    aob::detail::ExtractJsonStr(obj, "rva", rvaStr);
                    aob::detail::ExtractJsonStr(obj, "prologueHash", proStr);
                    int32_t cells = aob::detail::ExtractJsonInt(obj, "cells", 0);

                    NativeDbEntry e{};
                    e.hash = std::strtoull(hashStr.c_str(), nullptr, 16);
                    e.name = std::move(nameStr);
                    e.rva = static_cast<uintptr_t>(std::strtoull(rvaStr.c_str(), nullptr, 16));
                    e.cells = (std::max)(0, (std::min)(16, cells));
                    e.prologueHash = proStr.empty() ? 0ULL : std::strtoull(proStr.c_str(), nullptr, 16);
                    if (e.hash != 0ULL && e.rva != 0ULL) {
                        parsed.push_back(std::move(e));
                    }
                    objStart = std::string::npos;
                }
            }
        }
        if (parsed.empty()) return false;

        std::lock_guard<std::mutex> lock(dbMu_);
        for (const auto& e : parsed) {
            entries_[e.hash] = e;
            if (!e.name.empty()) {
                byName_[e.name] = e.hash;
            }
        }
        return true;
    }

    size_t EntryCount() const override {
        std::lock_guard<std::mutex> lock(dbMu_);
        return entries_.size();
    }

    bool HasNative(uint64_t hash) const override {
        std::lock_guard<std::mutex> lock(dbMu_);
        return entries_.find(hash) != entries_.end();
    }

    uint64_t ResolveHashByName(const char* name) const override {
        if (!name || !name[0]) return 0ULL;
        std::lock_guard<std::mutex> lock(dbMu_);
        auto it = byName_.find(name);
        return (it != byName_.end()) ? it->second : 0ULL;
    }

    bool InvokeImmediate(
        uintptr_t gameBase,
        uint64_t hash,
        const uint64_t* args,
        int32_t argCount,
        uint64_t* outRet) override {
        if (!gameBase || hash == 0ULL || argCount < 0 || argCount > 16) return false;
        NativeDbEntry entry{};
        {
            std::lock_guard<std::mutex> lock(dbMu_);
            auto it = entries_.find(hash);
            if (it == entries_.end()) return false;
            entry = it->second;
        }
        const uintptr_t fnAddr = gameBase + entry.rva;
        if (!detail::VerifyNativeProloguePod(fnAddr, entry.prologueHash)) {
            return false;
        }
        return detail::InvokeNativeAddressPod(fnAddr, args, argCount, outRet);
    }

    bool EnqueueInvoke(
        const NativeInvokeRequest& req,
        std::function<void(const NativeInvokeResult&)> onComplete) override {
        if (req.hash == 0ULL || req.argCount < 0 || req.argCount > 16) return false;
        std::lock_guard<std::mutex> lock(queueMu_);
        if (queue_.size() >= kMaxQueueDepth) return false;
        queue_.push_back(QueuedItem{req, std::move(onComplete)});
        return true;
    }

    size_t DrainTick(uintptr_t gameBase) override {
        std::vector<QueuedItem> batch;
        {
            std::lock_guard<std::mutex> lock(queueMu_);
            const size_t n = (std::min)(kMaxInvokesPerTick, queue_.size());
            batch.reserve(n);
            for (size_t i = 0; i < n; ++i) {
                batch.push_back(std::move(queue_.front()));
                queue_.pop_front();
            }
        }
        size_t executed = 0;
        for (auto& item : batch) {
            NativeInvokeResult res{};
            if (!HasNative(item.req.hash)) {
                res.ok = false;
                res.errorCode = -1;  // unknown hash
            } else if (!InvokeImmediate(gameBase, item.req.hash, item.req.args, item.req.argCount, res.ret)) {
                res.ok = false;
                res.errorCode = -2;  // prologue check failed or SEH fault
            } else {
                res.ok = true;
                res.errorCode = 0;
            }
            if (item.cb) {
                item.cb(res);
            }
            ++executed;
        }
        return executed;
    }

    int32_t GuidToScriptHandle(abi::NativeHandle h) override {
        return mapper_.ToScriptHandle(h);
    }

    bool ScriptHandleToGuid(int32_t handle, abi::NativeHandle& out) const override {
        return mapper_.ToGuid(handle, out);
    }

    void ReleaseScriptHandle(int32_t handle) override {
        mapper_.Release(handle);
    }

    // Allows tests to register a verified synthetic entry on a test module/stub.
    void RegisterEntryForTest(const NativeDbEntry& entry) {
        std::lock_guard<std::mutex> lock(dbMu_);
        entries_[entry.hash] = entry;
        if (!entry.name.empty()) byName_[entry.name] = entry.hash;
    }

private:
    struct QueuedItem {
        NativeInvokeRequest req{};
        std::function<void(const NativeInvokeResult&)> cb;
    };

    void SeedCoreFallbacks() {
        auto add = [&](uint64_t h, const char* name, uintptr_t rva, int32_t cells) {
            NativeDbEntry e{h, name, rva, cells, 0ULL};
            entries_[h] = e;
            byName_[name] = h;
        };
        add(0x4005B1EA01D20001ULL, "PLAYER::PLAYER_PED_ID", abi::kNatPlayerPedId, 0);
        add(0x1CCF9BB8A9653CFAULL, "VEHICLE::IS_VEHICLE_DOOR_DAMAGED", abi::kNatIsVehicleDoorDamaged, 3);
        add(0xFD52CBFD168644A9ULL, "VEHICLE::IS_VEHICLE_DOOR_BROKEN", abi::kNatIsVehicleDoorBroken, 3);
        add(0xC1FA4ED3F186EF59ULL, "VEHICLE::IS_VEHICLE_WINDOW_INTACT", abi::kNatIsVehicleWindowIntact, 3);
        add(0x74B9AB107423A466ULL, "VEHICLE::SET_VEHICLE_ENGINE_HEALTH", abi::kNatSetVehicleEngineHealth, 3);
        add(0x67DBA2EBEC606795ULL, "VEHICLE::_GET_VEHICLE_PERMANENT_DEFORMATION", abi::kNatGetVehiclePermanentDeform, 2);
        add(0x93C629215C54A852ULL, "VEHICLE::_GET_VEHICLE_PART_GROUP_DAMAGE", abi::kNatGetVehiclePartGroupDamage, 3);
        add(0xAE3C5DD8D5A27CA5ULL, "VEHICLE::_SET_VEHICLE_PART_GROUP_DAMAGE", abi::kNatSetVehiclePartGroupDamage, 9);
        add(0xF96536DD12A0B022ULL, "STREAMING::STOP_PLAYER_SWITCH", abi::kNatStopPlayerSwitch, 0);
        add(0x9C03F8DA7678F4D7ULL, "HUD::_SET_MISSION_HUD_TRACKER_ENABLED", abi::kNatSetMissionHudTrackerEnabled, 1);
        add(0xD74E21B50513F772ULL, "MISC::SET_GAME_PAUSED", abi::kNatSetGamePaused, 1);
    }

    mutable std::mutex dbMu_;
    std::unordered_map<uint64_t, NativeDbEntry> entries_;
    std::unordered_map<std::string, uint64_t> byName_;

    std::mutex queueMu_;
    std::deque<QueuedItem> queue_;

    Guid128HandleMapper mapper_;
};

}  // namespace scarlett::backend
