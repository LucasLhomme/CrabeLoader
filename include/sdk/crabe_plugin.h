/*
** CrabeLoader
** File description:
** The plugin API a native .asi plugin can use: copy this one C header into the plugin's sources.
** Export CrabePluginInit and CrabeLoader calls it once, right after loading the plugin.
** Plain C with fixed-size types, so any 32-bit compiler can use it; nothing to link against.
**
** Authors: @LucasLhomme, @lightningcal
*/

#ifndef CRABE_PLUGIN_H_
#define CRABE_PLUGIN_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CRABE_PLUGIN_API_VERSION 3

enum {
    CRABE_LOG_DEBUG = 0,
    CRABE_LOG_INFO = 1,
    CRABE_LOG_WARNING = 2,
    CRABE_LOG_ERROR = 3
};

typedef struct CrabePluginApi CrabePluginApi;

/* Runs on the render thread inside IDXGISwapChain::Present, before CrabeLoader draws its overlay.
   `swapChain` is the game's IDXGISwapChain*, `flags` the DXGI_PRESENT_* flags the game passed,
   `user` the pointer given to onPresent. */
typedef void(__cdecl* CrabePresentFn)(void* swapChain, uint32_t flags, void* user);

/* Runs inside IDXGISwapChain::ResizeBuffers, before the buffers are released: drop every reference to them.
   `swapChain` is the game's IDXGISwapChain*, `user` the pointer given to onBeforeResize. */
typedef void(__cdecl* CrabeResizeFn)(void* swapChain, void* user);

/* Version 3. Callback executed inside guardedCall under CrabeLoader's SEH guard. */
typedef void(__cdecl* CrabeGuardedFn)(void* user);

/* Version 3. Hardware exception details filled by guardedCall when a fault is trapped. */
typedef struct CrabeFaultInfo {
    uint32_t code;
    const void* address;
} CrabeFaultInfo;

/* Version 3. Per-frame callback driven on the game script thread (falling back to Present when idle). */
typedef void(__cdecl* CrabeFrameFn)(double dt, void* user);

/* Version 3. Lifecycle event callback; `payload` may be NULL or UTF-8 text (e.g. world name). */
typedef void(__cdecl* CrabeEventFn)(const char* eventName, const char* payload, void* user);

/* Version 3. Shared value change callback; `value` is NULL when the key was erased or taken. */
typedef void(__cdecl* CrabeValueChangedFn)(const char* key, const char* value, void* user);

/* Version 3. Result callback for runLuaEx; `ok` is 1 on success and 0 on compile/runtime error. */
typedef void(__cdecl* CrabeLuaResultFn)(int ok, const char* result, void* user);

/* Version 3. Lua C function registered into a global table by registerLuaNative. */
typedef int(__cdecl* CrabeLuaCFunction)(void* luaState);

/* Version 3. Environment metadata filled by getEnvInfo; caller sets `size = sizeof(CrabeEnvInfo)`. */
typedef struct CrabeEnvInfo {
    uint32_t size;
    uint32_t exeTimeDateStamp;
    uint32_t exeSizeOfImage;
    uint32_t exeCheckSum;
    const char* gameRoot;
    const char* profileId;
    const char* profileName;
} CrabeEnvInfo;

/* Prefix sizes for checking whether a table handed to a plugin provides v1, v2, or v3 fields. */
#define CRABE_PLUGIN_API_V1_SIZE (10u * (uint32_t)sizeof(void*))
#define CRABE_PLUGIN_API_V2_SIZE (12u * (uint32_t)sizeof(void*))

/* Every function takes the table it came from first, so CrabeLoader knows which plugin is calling.
   Strings are UTF-8 and copied before the call returns. Every function may be called from any thread. */
struct CrabePluginApi {
    /* sizeof(CrabePluginApi) as CrabeLoader built it; a later version only appends fields. */
    uint32_t size;
    /* CRABE_PLUGIN_API_VERSION of the running CrabeLoader. */
    uint32_t version;
    /* The running CrabeLoader version, e.g. "1.1.0". */
    const char* loaderVersion;
    /* The plugin's file name, e.g. "my_plugin.asi". */
    const char* pluginName;

    /* Writes one line to loader.log, prefixed with the plugin's name. */
    void(__cdecl* log)(const CrabePluginApi* self, int level, const char* message);

    /* Detours `target` to `detour` through CrabeLoader's hook registry, which refuses a target another owner
       already hooks and names the plugin in crash reports. Writes the trampoline to *original first.
       Returns 1 on success, 0 on refusal (the reason is in loader.log). */
    int(__cdecl* installHook)(const CrabePluginApi* self, void* target, void* detour, void** original,
                              const char* name);

    /* Removes every hook this plugin installed, newest first. Returns how many were removed. */
    int(__cdecl* removeHooks)(const CrabePluginApi* self);

    /* Queues a Lua chunk for the game's Lua state; it runs on the next loader tick, on the script thread,
       with the Crabe and Game APIs available. An error is logged with the plugin's name.
       Returns 1 once queued, 0 for an empty chunk. */
    int(__cdecl* runLua)(const CrabePluginApi* self, const char* code);

    /* Sets a value shared with Lua mods (Crabe.Plugins.get / Crabe.Plugins.set) and every plugin.
       A NULL value erases the key. Prefix keys with the plugin's name to avoid clashes. Returns 1, or 0 for no key. */
    int(__cdecl* setValue)(const CrabePluginApi* self, const char* key, const char* value);

    /* Copies a shared value into `buffer` (always NUL-terminated, cut short if it does not fit).
       Returns the value's full length in bytes, or -1 when the key is not set. */
    int(__cdecl* getValue)(const CrabePluginApi* self, const char* key, char* buffer, uint32_t bufferSize);

    /* Version 2. Sets the plugin's Present callback, replacing its previous one; NULL removes it.
       If this callback raises an exception, it is logged and not called again; the resize callback still runs.
       Returns 1, or 0 for a table CrabeLoader did not hand out. */
    int(__cdecl* onPresent)(const CrabePluginApi* self, CrabePresentFn callback, void* user);

    /* Version 2. Sets the plugin's ResizeBuffers callback, replacing its previous one; NULL removes it.
       If this callback raises an exception, it is logged and neither render callback is called again.
       Returns 1, or 0 for a table CrabeLoader did not hand out. */
    int(__cdecl* onBeforeResize)(const CrabePluginApi* self, CrabeResizeFn callback, void* user);

    /* Version 3. Runs `fn(user)` under CrabeLoader's SEH guard without unwinding C++ across the C boundary.
       Returns 1 if `fn` completed cleanly, 0 if it faulted (filling *outFault when non-NULL) or invalid args. */
    int(__cdecl* guardedCall)(const CrabePluginApi* self, CrabeGuardedFn fn, void* user,
                              const char* label, CrabeFaultInfo* outFault);

    /* Version 3. Appends a UTF-8 diagnostic breadcrumb to the crash reporter ring buffer.
       Returns 1 on success, 0 for an invalid table or NULL message. */
    int(__cdecl* breadcrumb)(const CrabePluginApi* self, const char* message);

    /* Version 3. Sets the plugin's per-frame callback, replacing its previous one; NULL removes it.
       Runs on the game script thread from Loader::runTicks, falling back to Present when no main-loop tick
       is active. If it raises an exception, it is logged once and disabled. Returns 1, or 0 for an invalid table. */
    int(__cdecl* onFrame)(const CrabePluginApi* self, CrabeFrameFn callback, void* user);

    /* Version 3. Subscribes to a lifecycle event (e.g. "lua_ready", "world_loaded", "world_unloading", or "*"
       for every event). Passing callback == NULL removes this plugin's subscription for eventName.
       Returns 1 on success, 0 for invalid args. */
    int(__cdecl* onEvent)(const CrabePluginApi* self, const char* eventName, CrabeEventFn callback, void* user);

    /* Version 3. Atomically reads and erases a shared value under the same lock as getValue/setValue.
       Copies into `buffer` (NUL-terminated, truncated if short) and returns the full length, or -1 if unset. */
    int(__cdecl* takeValue)(const CrabePluginApi* self, const char* key, char* buffer, uint32_t bufferSize);

    /* Version 3. Subscribes to changes for shared keys starting with `keyPrefix` ("" or NULL matches all).
       Passing callback == NULL removes this plugin's watcher for `keyPrefix`. Callbacks run outside the lock.
       Returns 1 on success, 0 for an invalid table. */
    int(__cdecl* onValueChanged)(const CrabePluginApi* self, const char* keyPrefix,
                                 CrabeValueChangedFn callback, void* user);

    /* Version 3. Queues a Lua chunk like runLua and delivers its captured result or error string to `onResult`
       on the script thread (if non-NULL). Returns 1 once queued, 0 for invalid args or blank chunk. */
    int(__cdecl* runLuaEx)(const CrabePluginApi* self, const char* code, CrabeLuaResultFn onResult, void* user);

    /* Version 3. Registers a Lua C function as `tableName.fieldName` using LuaCall::registerNativeFunction.
       If the game Lua state is not ready yet, the registration is queued until Lua initialization completes.
       Returns 1 if registered or queued, 0 on failure. */
    int(__cdecl* registerLuaNative)(const CrabePluginApi* self, const char* tableName, const char* fieldName,
                                    CrabeLuaCFunction fn);

    /* Version 3. Fills `outInfo` with the game root path, active profile id/name, and executable PE identity.
       Caller must initialize `outInfo->size = sizeof(CrabeEnvInfo)`. Returns 1 on success, 0 on failure. */
    int(__cdecl* getEnvInfo)(const CrabePluginApi* self, CrabeEnvInfo* outInfo);

    /* Version 3. Reads a scalar value from Crabe/crabe.toml by dotted key (e.g. "display.windowMode").
       Copies into `buffer` (NUL-terminated, truncated if short) and returns the full length, or -1 if unset. */
    int(__cdecl* getConfigValue)(const CrabePluginApi* self, const char* key, char* buffer, uint32_t bufferSize);
};

/* The function a plugin exports to receive the table; the table stays valid until the game exits.
   It runs on the game's main thread before the game's own code, so keep it short. */
typedef void(__cdecl* CrabePluginInitFn)(const CrabePluginApi* api);

/* Optional v3 export called in reverse plugin load order under SEH from Loader::uninitialize(). */
typedef void(__cdecl* CrabePluginShutdownFn)(const CrabePluginApi* api);

#define CRABE_PLUGIN_INIT_SYMBOL "CrabePluginInit"
#define CRABE_PLUGIN_SHUTDOWN_SYMBOL "CrabePluginShutdown"

#ifdef __cplusplus
}
#endif

#endif /* !CRABE_PLUGIN_H_ */
