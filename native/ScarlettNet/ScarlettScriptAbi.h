// Copy of the version 2 of ScarlettServer/native/ScarlettScript/scarlett_script_abi.h, with types to find its functions.
#pragma once
#include <stdint.h>

/* ---- Version 2 ----------------------------------------------------------------------------------------
   One machine per resource and one generic call to the host, with its arguments in MessagePack.
   Adding a host function does not change this interface. Version 1 stays as it was. */
#define SCARLETT_RESOURCE_ABI_VERSION 2

/* What a machine asks of its host. The first ones need a machine to understand them; the rest of the
   functions that a script sees are found by name (FIND) and called by number (INVOKE). */
enum ScarlettHostCall
{
    SCARLETT_HOST_LOG         = 1,  /* level, text */
    SCARLETT_HOST_EMIT        = 2,  /* name, packed arguments -> false when somebody cancelled it */
    SCARLETT_HOST_EMIT_NET    = 3,  /* name, target, packed arguments */
    SCARLETT_HOST_LISTEN      = 4,  /* name, on */
    SCARLETT_HOST_CALL_EXPORT = 5,  /* resource, name, packed arguments -> state, packed results | ticket */
    SCARLETT_HOST_CALL_REF    = 6,  /* instance, function, packed arguments -> same as CALL_EXPORT */
    SCARLETT_HOST_RESOLVE     = 7,  /* ticket, ok, packed results | error */
    SCARLETT_HOST_HOLD        = 8,  /* instance, function, +1 | -1 */
    SCARLETT_HOST_FIND        = 9,  /* name -> number | nil */
    SCARLETT_HOST_INVOKE      = 10, /* number, arguments... -> results... */
    SCARLETT_HOST_BAG_GET     = 11, /* bag, key -> value */
    SCARLETT_HOST_BAG_SET     = 12, /* bag, key, value, replicated */
    SCARLETT_HOST_BAG_WATCH   = 13, /* on */
    SCARLETT_HOST_COMMAND     = 14  /* name, restricted */
};

/* What the host asks of a machine. */
enum ScarlettResourceEntry
{
    SCARLETT_ENTRY_EVENT   = 1, /* name, source, from the network, packed arguments -> handlers run, -1 when not open to the network */
    SCARLETT_ENTRY_EXPORT  = 2, /* name, packed arguments, ticket -> state, packed results */
    SCARLETT_ENTRY_REF     = 3, /* function, packed arguments, ticket -> state, packed results */
    SCARLETT_ENTRY_RESOLVE = 4, /* ticket, ok, packed results | error */
    SCARLETT_ENTRY_COMMAND = 5, /* name, source, arguments, whole line */
    SCARLETT_ENTRY_BAG     = 6, /* bag, key, value, replicated */
    SCARLETT_ENTRY_PAGE    = 7, /* only on a client: name, whole path, method, headers, body, ticket -> true when somebody takes care of it */
    SCARLETT_ENTRY_KEY     = 8  /* only on a client: number of the key that was registered, down */
};

/* State of a call between resources. */
enum ScarlettCallState
{
    SCARLETT_CALL_MISSING = 0,
    SCARLETT_CALL_DONE    = 1,
    SCARLETT_CALL_WAITING = 2, /* the function is waiting for something; RESOLVE brings the result */
    SCARLETT_CALL_FAILED  = 3
};

/* Gives a result back. It can only be called while the call that received it is running. */
typedef void (*ScarlettReplyFn)(void* reply_ctx, const uint8_t* mp, uint32_t len);
/* 0 = fine, and the reply is an array of results. Anything else = error, and the reply is an array with its text. */
typedef int32_t (*ScarlettHostFn)(void* user_data, uint32_t fn, const uint8_t* args_mp, uint32_t args_len, ScarlettReplyFn reply, void* reply_ctx);

typedef struct ScarlettResourceSetup
{
    uint32_t struct_size;
    uint32_t is_server;
    uint64_t max_memory_bytes;
    uint32_t slice_ms;    /* a stretch of script that lasts longer is cut */
    uint32_t load_ms;     /* the same while a file is loaded */
    uint32_t max_threads;
    uint32_t instance;    /* number of this machine; never repeated while the host lives */
    ScarlettHostFn host;
    void* user_data;
} ScarlettResourceSetup;

typedef struct ScarlettResourceStats
{
    uint64_t memory_bytes;
    uint64_t peak_memory_bytes;
    uint64_t cpu_us;
    uint64_t ticks;
    uint32_t threads;
    uint32_t cuts;       /* stretches that lasted too long */
    uint32_t functions;  /* functions that other resources may still call */
    uint32_t errors;
} ScarlettResourceStats;

typedef uint32_t (*FnScarlettResourceAbi)(void);
typedef void* (*FnScarlettResourceCreate)(const char*, const ScarlettResourceSetup*, char*, uint32_t);
typedef void (*FnScarlettResourceDestroy)(void*);
typedef int32_t (*FnScarlettResourceLoad)(void*, const char*, const char*, uint32_t, uint64_t, char*, uint32_t);
typedef int32_t (*FnScarlettResourceTick)(void*, uint64_t, uint32_t, uint64_t*);
typedef int32_t (*FnScarlettResourceEnter)(void*, uint32_t, const uint8_t*, uint32_t, uint64_t, ScarlettReplyFn, void*, char*, uint32_t);
typedef void (*FnScarlettResourceHold)(void*, uint32_t, int32_t);
typedef int32_t (*FnScarlettResourceStats)(void*, ScarlettResourceStats*);
