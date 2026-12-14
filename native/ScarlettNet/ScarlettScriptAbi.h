#pragma once
#include <stdint.h>

#define SCARLETT_SCRIPT_ABI_VERSION 1

enum ScarlettEngineKind
{
    SCARLETT_ENGINE_CFXLUA  = 1,
    SCARLETT_ENGINE_QUICKJS = 2
};

enum ScarlettLogLevel
{
    SCARLETT_LOG_INFO  = 0,
    SCARLETT_LOG_WARN  = 1,
    SCARLETT_LOG_ERROR = 2
};

enum ScarlettEventScope
{
    SCARLETT_EVENT_LOCAL      = 0,
    SCARLETT_EVENT_NET_CLIENT = 1,
    SCARLETT_EVENT_NET_SERVER = 2
};

struct ScarlettVmLimits
{
    uint64_t max_memory_bytes;
    uint32_t max_tick_ms;
    uint32_t max_instructions_per_tick;
    int32_t  sandbox_strict;
};

struct ScarlettVmStats
{
    uint64_t memory_used_bytes;
    uint64_t peak_memory_bytes;
    uint32_t active_threads;
    uint64_t ticks_executed;
    uint32_t watchdog_trips;
    uint64_t total_cpu_us;
};

typedef void (*ScarlettOnLogFn)(void* user_data, int32_t level, const char* msg);
typedef void (*ScarlettOnEmitEventFn)(void* user_data, const char* event_name, int32_t scope, const char* target, const uint8_t* mp, uint32_t mp_len);
typedef int32_t (*ScarlettOnCallExportFn)(void* user_data, const char* resource_name, const char* fn_name, const uint8_t* args_mp, uint32_t args_len, uint8_t* out_mp, uint32_t* out_len);
typedef int32_t (*ScarlettOnStateBagGetFn)(void* user_data, const char* bag_name, const char* key, char* out_json, uint32_t out_cap);
typedef void (*ScarlettOnStateBagSetFn)(void* user_data, const char* bag_name, const char* key, const char* val_json, int32_t replicated);
typedef int32_t (*ScarlettOnKvpGetFn)(void* user_data, const char* key, char* out_val, uint32_t out_cap);
typedef void (*ScarlettOnKvpSetFn)(void* user_data, const char* key, const char* val);
typedef int32_t (*ScarlettOnAceCheckFn)(void* user_data, const char* principal, const char* ace_object);
typedef int32_t (*ScarlettOnInvokeNativeFn)(void* user_data, uint64_t hash, const uint8_t* args_mp, uint32_t args_len, uint8_t* out_mp, uint32_t* out_len);

struct ScarlettHostCallbacks
{
    ScarlettOnLogFn          on_log;
    ScarlettOnEmitEventFn    on_emit_event;
    ScarlettOnCallExportFn   on_call_export;
    ScarlettOnStateBagGetFn  on_statebag_get;
    ScarlettOnStateBagSetFn  on_statebag_set;
    ScarlettOnKvpGetFn       on_kvp_get;
    ScarlettOnKvpSetFn       on_kvp_set;
    ScarlettOnAceCheckFn     on_ace_check;
    ScarlettOnInvokeNativeFn on_invoke_native;
};

typedef const char* (*FnScarlettScriptVersion)(void);
typedef void* (*FnScarlettVmCreate)(int32_t, const char*, const ScarlettVmLimits*, const ScarlettHostCallbacks*, void*);
typedef void (*FnScarlettVmDestroy)(void*);
typedef int32_t (*FnScarlettVmEval)(void*, const char*, const char*, uint32_t, char*, uint32_t);
typedef int32_t (*FnScarlettVmTick)(void*, uint64_t, char*, uint32_t);
typedef int32_t (*FnScarlettVmDispatchEvent)(void*, const char*, const char*, const uint8_t*, uint32_t, char*, uint32_t);
typedef int32_t (*FnScarlettVmCallExport)(void*, const char*, const uint8_t*, uint32_t, uint8_t*, uint32_t*, char*, uint32_t);
typedef int32_t (*FnScarlettVmGetStats)(void*, ScarlettVmStats*);
