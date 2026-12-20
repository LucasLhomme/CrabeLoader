#pragma once
#include <MinHook.h>
// Rendering and Lua share one process-wide MinHook runtime.
inline bool initializeHookRuntime(MH_STATUS& result) {
    result=MH_Initialize();
    return result==MH_OK || result==MH_ERROR_ALREADY_INITIALIZED;
}
