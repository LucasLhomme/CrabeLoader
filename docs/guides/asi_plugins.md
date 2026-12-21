# Native `.asi` Plugins

CrabeLoader loads `.asi` plugins: native 32-bit DLLs with a `.asi` extension. It loads them the same way
Ultimate ASI Loader does, so most existing plugins work unchanged. Lua mods remain the way to build gameplay
features. An `.asi` plugin is for the rare job that needs native code of its own. Through the optional
[plugin API](#talking-to-crabeloader-the-plugin-api), such a plugin can log, hook, talk to Lua mods and
[draw on the game's swap chain](#drawing-on-the-games-swap-chain).

## CrabeLoader is an `.asi` too

CrabeLoader itself ships as `CrabeLoader.asi`, next to a small bootstrap `dinput8.dll`. The game imports
`dinput8.dll`, so Windows loads the bootstrap from the game folder. The bootstrap forwards DirectInput to
the system's copy and, at the game's entry point, loads `CrabeLoader.asi` and calls its exported
`CrabeLoaderBootstrap()` function. CrabeLoader then loads the other `.asi` plugins right there, before any
of the game's code runs.

If `CrabeLoader.asi` is missing or fails to start, the bootstrap writes a `Bootstrap:` warning line to
`loader.log` and the game starts without CrabeLoader. Because CrabeLoader is an ordinary `.asi`, another
ASI loader can start it instead of the bootstrap; see [Other ASI loaders](#other-asi-loaders).

## Where to put them

CrabeLoader searches four places, in this order, next to `DisneyInfinity3.exe`:

| Folder | Source shown in the log and in Lua |
| :--- | :--- |
| the game folder itself | `game folder` |
| `scripts/` | `scripts` |
| `plugins/` | `plugins` |
| `mods/<mod>/` (the mod's own folder, not its subfolders) | `mod <id>` |

Inside one folder, files load in alphabetical order, ignoring case. Subfolders are not searched, and
mod folders starting with `.` or `_` are skipped, exactly as for Lua mods. `CrabeLoader.asi` itself is
never listed or loaded as a plugin, wherever it sits.

A plugin inside a mod folder belongs to that mod. When the active profile in `crabe.toml` disables the
mod, its `.asi` files are skipped too. The VFS never serves an `.asi` file as a game asset.

## When they load

Plugins load **before any of the game's code runs**. That is at the executable's entry point, after every
DLL the game imports has started, when the bootstrap `dinput8.dll` starts `CrabeLoader.asi`. This is the
moment plugins are written for: they can patch the game before it reads its settings or opens its window.

If CrabeLoader is started later than usual (by another ASI loader, or injected into a running game, for
instance), plugins load from CrabeLoader's own thread as soon as it starts, and the log says so.

Plugins load **once per game launch**. `F4` reloads Lua mods only: native code cannot be safely taken out
of a running game, so adding or changing an `.asi` needs a restart.

## Turning plugins off

`Crabe/crabe.toml` has a `[plugins]` section:

```toml
[plugins]
asi  = true            # false = load no .asi plugin at all
skip = []              # file names never to load, e.g. ["example.asi"]
```

`skip` compares file names only, ignoring case and folder: `"Example.ASI"` skips `scripts/example.asi`.
An existing `crabe.toml` without this section loads every plugin.

## What gets refused

CrabeLoader checks every file before Windows loads it, and keeps the game running whatever a plugin does.

| Status | Meaning |
| :--- | :--- |
| `loaded` | Started normally. |
| `already_loaded` | Another loader already loaded this exact file; it is left as it is. |
| `skipped` | Turned off by `[plugins]` or by a disabled mod, or the file is another copy of CrabeLoader (only one loader may run). |
| `failed` | Not a 32-bit DLL (a 64-bit build, a program, a renamed text file), a missing dependency, or a `DllMain` that returned `FALSE`. |
| `crashed` | Its `DllMain` raised an exception. The plugin is skipped and logged, and the game starts anyway. |

Each plugin gets one line in `loader.log`, then a summary:

```text
[INFO] AsiLoader: loaded widescreen_fix.asi (scripts), at 0x6E2B0000.
[WARNING] AsiLoader: could not load overlay64.asi (plugins): not built for 32-bit Windows (a 64-bit build?); the game only loads 32-bit plugins.
[INFO] AsiLoader: 1 of 2 .asi plugin(s) loaded, 1 failed.
```

## Reading the list from Lua

`Crabe.Plugins` lets a Lua mod check whether a native plugin it relies on is present:

```lua
for _, plugin in ipairs(Crabe.Plugins.list()) do
    Crabe.write(string.format("%s [%s] %s %s", plugin.file, plugin.source, plugin.status, plugin.detail))
end

if not Crabe.Plugins.isLoaded("my_mod_native.asi") then
    Crabe.write("[MyMod] my_mod_native.asi is missing: the native half of this mod is off.")
end
```

`list()` returns one table per plugin found, in load order: `file` (relative to the game folder, forward
slashes), `source`, `status` and `detail`. `isLoaded(name)` matches the file name in any folder and any case.

## Writing a plugin

An `.asi` is an ordinary Win32 DLL with the extension changed. Build it for **x86 (Win32)**, since the game
is 32-bit. Keep `DllMain` short: it runs while Windows holds its loader lock, so start a thread for
anything long.

```cpp
#include <windows.h>

static DWORD WINAPI pluginMain(LPVOID)
{
    // Your native work here.
    return 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        CloseHandle(CreateThread(nullptr, 0, &pluginMain, nullptr, 0, nullptr));
    }
    return TRUE;
}
```

A plugin's own folder is searched first for the DLLs it depends on. A plugin in `mods/<mod>/` can
therefore ship its dependencies next to it.

## Talking to CrabeLoader: the plugin API

A plugin can also work with CrabeLoader and Lua mods. Copy the single C header
[`include/sdk/crabe_plugin.h`](../../include/sdk/crabe_plugin.h) into your sources. It is also in the
release zip, under `sdk/`. There is no library to link.

Then export `CrabePluginInit`. CrabeLoader calls it once, right after loading your plugin, on the game's main
thread, before the game's own code runs. It passes a table of functions that stays valid until the game exits:

| Function | What it does |
| :--- | :--- |
| `log(api, level, message)` | Writes a line to `loader.log`, prefixed with your plugin's file name. |
| `installHook(api, target, detour, &original, name)` | Hooks a function through CrabeLoader's hook registry. A target another owner already hooks or that CrabeLoader reserved is refused instead of silently corrupted, and crash reports name your plugin. Returns 1 or 0. |
| `removeHooks(api)` | Removes every hook your plugin installed. |
| `runLua(api, code)` | Queues a Lua chunk for the game's Lua state, with `Crabe` and `Game` available. It runs on the next loader tick, and errors are logged under your plugin's name. |
| `setValue(api, key, value)` / `getValue(api, key, buffer, size)` | Share text values with Lua mods (`Crabe.Plugins.get` / `Crabe.Plugins.set`) and with other plugins. |
| `onPresent(api, callback, user)` | *(API v2)* Calls `callback(swapChain, flags, user)` on the render thread in every `IDXGISwapChain::Present`, before CrabeLoader's overlay. `NULL` removes it. |
| `onBeforeResize(api, callback, user)` | *(API v2)* Calls `callback(swapChain, user)` in `IDXGISwapChain::ResizeBuffers`, before the buffers are released. Drop every back-buffer reference there. `NULL` removes it. |
| `guardedCall(api, fn, user, label, outFault)` | *(API v3)* Runs `fn(user)` under `CrashHandler::runGuarded` (SEH) with no C++ unwinding across the C ABI boundary. Returns `1` on clean exit, `0` on fault (filling `outFault` when non-`NULL`). |
| `breadcrumb(api, message)` | *(API v3)* Appends a UTF-8 diagnostic breadcrumb tagged with the plugin's name to the crash reporter ring buffer. |
| `onFrame(api, callback, user)` | *(API v3)* Calls `callback(dt, user)` on the game script thread from `Loader::runTicks` (falling back to `onPresent` when no main-loop tick is active). `NULL` removes it. A faulting callback is logged once and disabled. |
| `onEvent(api, eventName, callback, user)` | *(API v3)* Subscribes `callback(eventName, payload, user)` to lifecycle events (`"lua_ready"`, `"world_loaded"`, `"world_unloading"`, or `"*"` for all events). `NULL` removes the subscription. |
| `takeValue(api, key, buffer, size)` | *(API v3)* Atomically reads and erases a shared value under the same lock as `getValue`/`setValue`. Returns the full length in bytes, or `-1` when unset. |
| `onValueChanged(api, keyPrefix, callback, user)` | *(API v3)* Fires `callback(key, value, user)` (`value == NULL` on erase/take) for shared keys matching `keyPrefix` (`""` or `NULL` matches all). Invoked outside the lock. `NULL` removes the watcher. |
| `runLuaEx(api, code, onResult, user)` | *(API v3)* Queues a Lua chunk like `runLua` and delivers `(ok, result, user)` on the script thread. |
| `registerLuaNative(api, tableName, fieldName, fn)` | *(API v3)* Registers a Lua C function as `tableName.fieldName` via `LuaCall::registerNativeFunction` (queued if Lua is not ready yet). |
| `getEnvInfo(api, outInfo)` | *(API v3)* Fills `CrabeEnvInfo` (caller sets `size = sizeof(CrabeEnvInfo)`) with game root path, active profile id/name, and executable PE identity (`TimeDateStamp`, `SizeOfImage`, `CheckSum`). |
| `getConfigValue(api, key, buffer, size)` | *(API v3)* Reads a scalar value from `Crabe/crabe.toml` by dotted key (e.g. `"display.windowMode"`). Returns full length or `-1`. |

API v3 is strictly append-only and binary compatible with v1 and v2 plugins. On Win32 (x86), the prefix sizes are **v1 = 40 bytes** (`CRABE_PLUGIN_API_V1_SIZE`), **v2 = 48 bytes** (`CRABE_PLUGIN_API_V2_SIZE`), and **v3 = 88 bytes** (`sizeof(CrabePluginApi)`). Plugins built against an older header continue to load unchanged; v3-aware plugins should check `api->version >= 3` and `api->size >= sizeof(CrabePluginApi)` before calling v3 entries.

A plugin may also export the optional `CrabePluginShutdown(const CrabePluginApi* api)` function (API v3).
CrabeLoader calls it in **reverse load order** under SEH from `Loader::uninitialize()`, at most once per
plugin. Because normal `ExitProcess()` terminates secondary threads before `DLL_PROCESS_DETACH`, keep
shutdown fast and avoid blocking `join()` calls under the loader lock.

Every function takes the table first and can be called from any thread. Strings are UTF-8.

```cpp
#include <windows.h>
#include "crabe_plugin.h"

static const CrabePluginApi* g_api = nullptr;

extern "C" __declspec(dllexport) void __cdecl CrabePluginInit(const CrabePluginApi* api)
{
    if (api->version < CRABE_PLUGIN_API_VERSION)
        return;
    g_api = api;
    api->log(api, CRABE_LOG_INFO, "hello from native code");
    api->setValue(api, "my_plugin.ready", "yes");
    api->runLua(api, "Crabe.write('[my_plugin] Lua says hi')");
}
```

And from a Lua mod:

```lua
if Crabe.Plugins.get("my_plugin.ready") == "yes" then
    Crabe.Plugins.set("my_plugin.speed", 2)
end
```

A plugin without `CrabePluginInit` still loads normally: the API is optional. Keys are shared by everyone,
so prefix them with your plugin or mod name. If `CrabePluginInit` raises an exception, it is logged, and the
game keeps running.

## Drawing on the game's swap chain

CrabeLoader already hooks `Present` and `ResizeBuffers`, so a plugin that draws on the game's swap chain
uses `onPresent` and `onBeforeResize` (plugin API v2) instead of hooking them itself. Each plugin has one
callback of each kind; setting it again replaces it. Keep the callbacks cheap, because they run every frame:
do file reads and `LoadLibrary` in `CrabePluginInit`, and register the callbacks there once rather than every
frame. A `Present` callback that raises an exception is logged and not called again, but your resize callback
still runs so you can release the buffers. A resize callback that raises an exception turns both off.

This plugin logs every 600th frame and every resize. A real renderer casts `swapChain` to `IDXGISwapChain*`
and passes its own state as `user`.

```cpp
#include <windows.h>
#include <dxgi.h>
#include "crabe_plugin.h"

static const CrabePluginApi* g_api = nullptr;
static unsigned int g_frames = 0;

static void __cdecl onPresent(void* swapChain, uint32_t flags, void* user)
{
    (void)swapChain;
    (void)user;
    if (!(flags & DXGI_PRESENT_TEST) && ++g_frames % 600 == 0)
        g_api->log(g_api, CRABE_LOG_INFO, "600 more frames presented");
}

static void __cdecl onBeforeResize(void* swapChain, void* user)
{
    (void)swapChain;
    (void)user;
    g_api->log(g_api, CRABE_LOG_INFO, "the swap chain is resizing");
}

extern "C" __declspec(dllexport) void __cdecl CrabePluginInit(const CrabePluginApi* api)
{
    if (api->version < 2)
        return;
    g_api = api;
    api->onPresent(api, &onPresent, nullptr);
    api->onBeforeResize(api, &onBeforeResize, nullptr);
}
```

## Reserved core hook targets

Before `.asi` plugins start, CrabeLoader reserves the game's core Lua entry points in the hook registry
under the owner `CrabeLoader:LuaCore`:

* `lua_pcall`
* `luaL_loadbuffer`
* `luaL_loadfile`

CrabeLoader's Lua modding runtime relies on these three detours to observe script loads, apply chunk
overrides and patches, and run mod ticks. Letting a plugin hook them first would silently break Lua
modding.

If a plugin calls `api->installHook` on any reserved address (or an overlapping byte range), the registry
refuses the hook, `installHook` returns `0`, and `loader.log` records an error naming the plugin and the
reservation owner. Plugins that want to interact with Lua should use `api->runLua` instead of hooking
these core Lua functions directly.

During initialization, `LuaCall` requires both the `luaL_loadbuffer` and `lua_pcall` hooks to succeed;
if an external loader hooked either function before CrabeLoader started, initialization fails loudly and
logs the blocking owner in `loader.log`.

## PC 1.03 x86 ABI & Hooking Pitfalls

Before installing a native hook on `DisneyInfinity3.exe`, verify the target's register usage and stack cleanup (`ret N`) directly. Several PC 1.03 subsystems differ from naive assumptions:

* **`UI_*` Lua handlers are `__thiscall(self, L)` (`ret 4`), not `__cdecl(L)`:** The dispatcher (`0x741530`) passes the bound object in `ECX` before calling handlers such as `UI_LaunchLevel` (`0x781350`) and `UI_TriggerEvent` (`0x74FBC0`). Declaring a detour as `__cdecl(lua_State* L)` clobbers `ECX` and crashes inside the Lua binding layer.
* **`AgentDataInit` callbacks are `__cdecl`:** `AgentData` initialization functions accept `(void* data, const void* dnaTable)` using `__cdecl`, never `__thiscall`.
* **LIFO ScriptVM stack discipline:** Engine ScriptVM `Push*` and `Pop*` helpers operate strictly last-in, first-out. Always pop arguments in the exact reverse order and type in which they were pushed; mismatched types or ordering silently corrupt subsequent stack slots and caller arguments.
* **`SurgeHandlerInitialize` (`0x2B0C40`) takes a 0-based ordinal:** Unlike `ImpulseHandlerInitialize` (which takes a 32-bit hash), the third parameter to `SurgeHandlerInitialize` is the node's 0-based Surge port ordinal (e.g. `0`, `1`). It is truncated to a single byte and used as a table index; passing a 32-bit hash grows the internal array out of bounds and corrupts adjacent stack data.
* **`Event_Base::CloseEvent` (`0x116C7B0`, `ret 4`) vs `Terminate` (`0x116C820`, `ret 0`):** To close a screen event cleanly, call `CloseEvent(bool clearSender)` (`0x116C7B0`, `__thiscall`, `ret 4`) with `false`. Calling `Terminate()` (`0x116C820`, `ret 0`) destroys the event without notifying screen consumers, causing a crash on the next level launch. Always resolve event handles via `EventManager::FindEventFromHandle` (`0x74A710`, `__stdcall`) rather than reading `+0x04` (the handle is stored at `event + 0x2C`).

## Shutdown & Threads (`ExitProcess`)

During a normal exit (`WM_CLOSE` / `ExitProcess()`), Windows terminates all secondary threads **before** invoking `DllMain` with `DLL_PROCESS_DETACH` and `lpReserved != nullptr`, and before running CRT static destructors.

* **Never call `join()` under the loader lock:** Waiting on a thread handle inside `DLL_PROCESS_DETACH` deadlocks or fails because the OS has already stopped the thread.
* **Call `detach()` on running `std::thread` instances:** When `lpReserved != nullptr`, detach any still-joinable `std::thread` objects (or avoid blocking teardown in static destructors). Otherwise, `std::thread::~thread()` calls `std::terminate()` and the process exits with fail-fast code `0xC0000409` (`STATUS_STACK_BUFFER_OVERRUN`).
* Do not rely on optional plugin shutdown callbacks executing during a normal `ExitProcess()` sequence (when `Loader::uninitialize()` runs cleanly, `CrabePluginShutdown` is dispatched in reverse load order under SEH).

## Actor & Zone Lifetime

Never cache raw `AgentData*` or `NodeState*` pointers across frames, callbacks, or zone transitions. Objects may be destroyed and their memory reused whenever an actor despawns, a gadget deactivates, or a zone unloads.

* **Store `AgentHandle` (`uint32_t`) instead:** Treat the handle strictly as an opaque ID (values look like `0x3000xxxx`), never as a dereferenceable pointer.
* **Resolve every frame via `AgentSystem::GetData` (`0x29ECD0`, `__cdecl`):** Always check the returned pointer for `nullptr` before use.
* Clear stored handles and detach references from any independent helper object on actor deactivation and destruction.

## Other ASI loaders

CrabeLoader loads `.asi` plugins itself, so a separate ASI loader is not needed. But if you already have
one, such as Ultimate ASI Loader installed as `dinput8.dll`, you can keep it: because CrabeLoader is itself
an `.asi`, just copy `CrabeLoader.asi` next to `DisneyInfinity3.exe` (without CrabeLoader's bootstrap
`dinput8.dll`) and that loader starts it. CrabeInstaller refuses to replace a `dinput8.dll` that is not
CrabeLoader's, and its message points to this route.

When another ASI loader starts CrabeLoader:

* The `.asi` files in the game folder, `scripts/` and `plugins/` are loaded by that other loader.
  CrabeLoader lists them as `already_loaded`, does not start them twice, and still hands them the plugin
  API through `CrabePluginInit`.
* CrabeLoader itself loads only the `.asi` files inside mod folders, from its own thread, a little later
  than the bootstrap would.
* When CrabeLoader starts depends on the other loader, not on CrabeLoader.
* `loader.log` and the `Crabe/` folder are still written next to `DisneyInfinity3.exe`, even when
  `CrabeLoader.asi` is loaded from `scripts/` or `plugins/`.
