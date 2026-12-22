/*
** CrabeLoader
** File description:
** A stand-in .asi plugin for test_asi_plugins: a real 32-bit DLL whose start the test can observe.
** Built three times: plain (also exercising the plugin API), refusing in DllMain, crashing in CrabePluginInit.
** Does nothing else, so loading it into the test process is harmless.
**
** Authors: @LucasLhomme, @lightningcal
*/

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "sdk/crabe_plugin.h"

namespace {

    /// A function for the probe to hand to installHook; never called.
    int __cdecl probeTarget(int value)
    {
        return value + 1;
    }

    /// The detour the probe hands to installHook; never called.
    int __cdecl probeDetour(int value)
    {
        return value + 2;
    }

    const CrabePluginApi* probeApi = nullptr;
    int presentCount = 0;
    int frameCount = 0;
    int eventCount = 0;
    int watchCount = 0;
    char lastWatchKey[64] = {};
    int lastWatchWasNull = 0;
    int luaExOk = -1;
    char luaExResult[64] = {};

    /// Counts Present calls and records the arguments of the last one in the shared values.
    void __cdecl probePresent(void* swapChain, uint32_t flags, void* user)
    {
        char text[64] = {};
        std::snprintf(text, sizeof(text), "%d %p %u %s", ++presentCount, swapChain, flags,
                      user == &presentCount ? "user" : "nouser");
        probeApi->setValue(probeApi, "probe.present", text);
    }

    /// Faults on purpose, so the test sees the loader turn this plugin's render callbacks off.
    void __cdecl probeResize(void* swapChain, void* user)
    {
        (void)swapChain;
        (void)user;
        *static_cast<volatile int*>(nullptr) = 3;
    }

    /// Clean function passed to guardedCall.
    void __cdecl probeGuardedOk(void* user)
    {
        *static_cast<int*>(user) = 42;
    }

    /// Faulting function passed to guardedCall.
    void __cdecl probeGuardedFault(void* user)
    {
        (void)user;
        *static_cast<volatile int*>(nullptr) = 7;
    }

    /// Records frame ticks.
    void __cdecl probeFrame(double dt, void* user)
    {
        (void)user;
        char text[64] = {};
        std::snprintf(text, sizeof(text), "%d %.3f", ++frameCount, dt);
        probeApi->setValue(probeApi, "probe.frame", text);
    }

    /// Records lifecycle events.
    void __cdecl probeEvent(const char* eventName, const char* payload, void* user)
    {
        (void)user;
        char text[96] = {};
        std::snprintf(text, sizeof(text), "%d %s:%s", ++eventCount,
                      eventName ? eventName : "", payload ? payload : "");
        probeApi->setValue(probeApi, "probe.event", text);
    }

    /// Watches shared value prefix and re-enters getValue to verify lock release.
    void __cdecl probeWatch(const char* key, const char* value, void* user)
    {
        (void)user;
        ++watchCount;
        std::snprintf(lastWatchKey, sizeof(lastWatchKey), "%s", key ? key : "");
        lastWatchWasNull = (value == nullptr) ? 1 : 0;
        char check[32] = {};
        probeApi->getValue(probeApi, key, check, sizeof(check));
        char summary[96] = {};
        std::snprintf(summary, sizeof(summary), "%d %s %s", watchCount, lastWatchKey,
                      lastWatchWasNull ? "<null>" : value);
        probeApi->setValue(probeApi, "probe.watch", summary);
    }

    /// Records runLuaEx callback result.
    void __cdecl probeLuaResult(int ok, const char* result, void* user)
    {
        (void)user;
        luaExOk = ok;
        std::snprintf(luaExResult, sizeof(luaExResult), "%s", result ? result : "");
        char summary[96] = {};
        std::snprintf(summary, sizeof(summary), "%d:%s", luaExOk, luaExResult);
        probeApi->setValue(probeApi, "probe.luaEx", summary);
    }

    /// Dummy Lua C function handed to registerLuaNative.
    int __cdecl probeLuaNative(void* luaState)
    {
        (void)luaState;
        return 0;
    }

} // namespace

/// Records in the process environment that the plugin started, or refuses to start in the refusing build.
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
    (void)module;
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;
#if defined(CRABE_ASI_PROBE_REFUSES)
    return FALSE;
#else
    SetEnvironmentVariableW(L"CRABE_ASI_PROBE", L"started");
    return TRUE;
#endif
}

/// Stands in for CrabeLoader.asi's bootstrap export in test_bootstrap; the crashing build faults here too.
extern "C" __declspec(dllexport) void __cdecl CrabeLoaderBootstrap()
{
#if defined(CRABE_ASI_PROBE_INIT_CRASHES)
    *static_cast<volatile int*>(nullptr) = 2;
#else
    SetEnvironmentVariableW(L"CRABE_BOOTSTRAP_CALLED", L"yes");
#endif
}

/// Calls every function of the plugin API once, leaving traces the test reads back; the crashing build faults.
extern "C" __declspec(dllexport) void __cdecl CrabePluginInit(const CrabePluginApi* api)
{
#if defined(CRABE_ASI_PROBE_INIT_CRASHES)
    (void)api;
    *static_cast<volatile int*>(nullptr) = 1;
#else
    if (!api || api->size < sizeof(CrabePluginApi) || api->version != CRABE_PLUGIN_API_VERSION)
        return;
    api->log(api, CRABE_LOG_INFO, "probe started {not a format}");
    api->setValue(api, "probe.name", api->pluginName);
    char cut[8] = {};
    const int length = api->getValue(api, "probe.name", cut, sizeof(cut));
    const bool readBack = length == static_cast<int>(std::strlen(api->pluginName)) &&
                          std::strncmp(cut, api->pluginName, sizeof(cut) - 1) == 0 && cut[sizeof(cut) - 1] == '\0';
    api->setValue(api, "probe.readBack", readBack ? "ok" : "bad");
    api->setValue(api, "probe.missing", api->getValue(api, "probe.none", cut, sizeof(cut)) == -1 ? "ok" : "bad");
    void* original = nullptr;
    api->installHook(api, reinterpret_cast<void*>(&probeTarget), reinterpret_cast<void*>(&probeDetour), &original,
                     "target");
    api->runLua(api, "Crabe.write('probe')");
    api->setValue(api, "probe.blankLua", api->runLua(api, "  \n") == 0 ? "ok" : "bad");
    api->setValue(api, "probe.loader", api->loaderVersion);
    probeApi = api;
    const int present = api->onPresent(api, &probePresent, &presentCount);
    const int resize = api->onBeforeResize(api, &probeResize, nullptr);
    api->setValue(api, "probe.renderRegistered", present == 1 && resize == 1 ? "ok" : "bad");

    /* v3 checks */
    int guardedOut = 0;
    CrabeFaultInfo fault{};
    const int okClean = api->guardedCall(api, &probeGuardedOk, &guardedOut, "clean", &fault);
    const int okFault = api->guardedCall(api, &probeGuardedFault, nullptr, "fault", &fault);
    char guardedSummary[64] = {};
    std::snprintf(guardedSummary, sizeof(guardedSummary), "%d %d %d 0x%08X",
                  okClean, guardedOut, okFault, fault.code);
    api->setValue(api, "probe.guarded", guardedSummary);

    api->breadcrumb(api, "probe-crumb");
    api->onFrame(api, &probeFrame, nullptr);
    api->onEvent(api, "world_loaded", &probeEvent, nullptr);
    api->onValueChanged(api, "watch.", &probeWatch, nullptr);
    api->setValue(api, "watch.item", "hello");
    char taken[32] = {};
    const int takeLen = api->takeValue(api, "watch.item", taken, sizeof(taken));
    const int takeAgain = api->takeValue(api, "watch.item", taken, sizeof(taken));
    char takeSummary[64] = {};
    std::snprintf(takeSummary, sizeof(takeSummary), "%d:%s:%d", takeLen, taken, takeAgain);
    api->setValue(api, "probe.take", takeSummary);

    api->runLuaEx(api, "return 'ex_ok'", &probeLuaResult, nullptr);
    const int nativeReg = api->registerLuaNative(api, "Probe", "fn", &probeLuaNative);
    api->setValue(api, "probe.nativeReg", nativeReg == 1 ? "ok" : "bad");

    CrabeEnvInfo env{};
    env.size = sizeof(env);
    if (api->getEnvInfo(api, &env) == 1) {
        char envSummary[128] = {};
        std::snprintf(envSummary, sizeof(envSummary), "%s|%s|0x%08X",
                      env.profileId ? env.profileId : "",
                      env.gameRoot ? env.gameRoot : "",
                      env.exeTimeDateStamp);
        api->setValue(api, "probe.env", envSummary);
    }

    char cfgBuf[64] = {};
    const int cfgLen = api->getConfigValue(api, "display.windowMode", cfgBuf, sizeof(cfgBuf));
    const int cfgMiss = api->getConfigValue(api, "missing.key", cfgBuf, sizeof(cfgBuf));
    char cfgSummary[96] = {};
    std::snprintf(cfgSummary, sizeof(cfgSummary), "%d:%s:%d", cfgLen, cfgLen >= 0 ? cfgBuf : "", cfgMiss);
    api->setValue(api, "probe.cfg", cfgSummary);
#endif
}

/// Optional v3 shutdown export; appends this plugin's file name to probe.shutdownOrder.
extern "C" __declspec(dllexport) void __cdecl CrabePluginShutdown(const CrabePluginApi* api)
{
#if defined(CRABE_ASI_PROBE_INIT_CRASHES)
    (void)api;
#else
    if (!api)
        return;
    char existing[256] = {};
    const int len = api->getValue(api, "probe.shutdownOrder", existing, sizeof(existing));
    char next[320] = {};
    if (len > 0)
        std::snprintf(next, sizeof(next), "%s,%s", existing, api->pluginName);
    else
        std::snprintf(next, sizeof(next), "%s", api->pluginName);
    api->setValue(api, "probe.shutdownOrder", next);
#endif
}
