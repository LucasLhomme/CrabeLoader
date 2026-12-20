#include <windows.h>
#include <MinHook.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include "di2_lua_bridge.hpp"
#include "hook_runtime.hpp"
#include "spawn_undo.hpp"

namespace {
using Handle = std::uint32_t;
using Place = Handle* (__thiscall*)(void*, Handle*, Handle, Handle, int, bool);
using Resolve = void* (__cdecl*)(Handle, unsigned);
using crabe::infrastructure::LuaCall;

Place originalPlace;
Resolve resolveActor;
bool available;

struct Placement {
    Handle ghost;
    Handle placed = 0;
    unsigned matches = 0;
};
thread_local Placement* capture;

// The Lua wrapper discards the output handle from the native placement routine.
Handle* __fastcall placeHook(void* self, void*, Handle* output, Handle player,
                             Handle ghost, int slot, bool flag) {
    auto result = originalPlace(self, output, player, ghost, slot, flag);
    if (capture && capture->ghost == ghost && slot == -1 && !flag) {
        ++capture->matches;
        capture->placed = *output;
    }
    return result;
}

Handle integerArgument(void* L, int index, double minimum = 0) {
    double n = LuaCall::get().argToNumber(L, index, -1);
    if (!LuaCall::get().isNumber(L, index) || !std::isfinite(n) ||
        n < minimum || n > UINT32_MAX || n != std::floor(n)) return 0;
    return static_cast<Handle>(static_cast<std::int64_t>(n));
}

int __cdecl placeTracked(void* L) {
    auto& lua = LuaCall::get();
    double player = lua.argToNumber(L, 1, -1);
    auto ghost = integerArgument(L, 2, INT32_MIN);
    if (capture || !ghost || player < 0 || player > INT32_MAX || player != std::floor(player)) {
        lua.pushBoolean(L, false);
        lua.pushString(L, "Invalid or reentrant placement request");
        return 2;
    }

    lua.api.getfield(L, -10002, "Place_PlaceObject");
    lua.pushNumber(L, player);
    lua.pushNumber(L, static_cast<std::int32_t>(ghost));
    Placement attempt{ghost};
    capture = &attempt;
    int result = lua.api.pcall(L, 2, 0, 0);
    capture = nullptr;
    if (result) {
        std::string message = "Native place call failed";
        if (auto* error = lua.argToString(L, -1)) message = error;
        lua.pushBoolean(L, false);
        lua.pushString(L, message);
        return 2;
    }
    lua.pushBoolean(L, true);
    if (attempt.matches != 1 || !attempt.placed) return 1;
    auto actor = resolveActor(attempt.placed, 1);
    if (!actor) return 1;
    lua.pushNumber(L, static_cast<std::int32_t>(attempt.placed));
    lua.pushNumber(L, reinterpret_cast<std::uintptr_t>(actor));
    return 3;
}

int __cdecl matchesPlacement(void* L) {
    auto handle = integerArgument(L, 1, INT32_MIN);
    auto identity = integerArgument(L, 2);
    LuaCall::get().pushBoolean(L, handle && identity &&
        reinterpret_cast<std::uintptr_t>(resolveActor(handle, 1)) == identity);
    return 1;
}
}

void installDi2SpawnUndo(unsigned char* base, void (*log)(const char*, ...)) {
    constexpr unsigned char placeBytes[] = {0x8b,0x44,0x24,0x0c,0x57,0x8b,0x7c,0x24,0x08,0x6a,0x01,0x50,0xc7,0x07,0,0,0,0};
    constexpr unsigned char resolveBytes[] = {0x85,0xc9,0x74,0x11,0x8d,0x44,0x24,0x08,0x50,0x8d,0x54,0x24,0x04,0x52};
    constexpr unsigned char wrapperBytes[] = {0x8b,0xc8,0xe8,0x7d,0xf2,0x38,0x00,0x5f,0x5e,0x33,0xc0,0x5b,0xc2,0x04,0x00};
    auto* target = base + 0xADDF30;
    auto* resolver = base + 0xABE3B0;
    if (std::memcmp(target, placeBytes, sizeof(placeBytes)) ||
        std::memcmp(resolver + 7, resolveBytes, sizeof(resolveBytes)) ||
        std::memcmp(base + 0x74ECAC, wrapperBytes, sizeof(wrapperBytes))) {
        log("DI2 spawn tracking unavailable: placement profile mismatch");
        return;
    }
    MH_STATUS status;
    if (!initializeHookRuntime(status)) {
        log("DI2 spawn tracking unavailable: MinHook error %d", status);
        return;
    }
    status = MH_CreateHook(target, reinterpret_cast<void*>(&placeHook), reinterpret_cast<void**>(&originalPlace));
    if (status == MH_OK) {
        status = MH_EnableHook(target);
        if (status != MH_OK) MH_RemoveHook(target);
    }
    resolveActor = reinterpret_cast<Resolve>(resolver);
    available = status == MH_OK;
    log("DI2 spawn tracking hook status=%d (0=success)", status);
}

void registerDi2SpawnUndo(void* L) {
    if (!available) return;
    auto& lua = LuaCall::get();
    if (!lua.runSnippet(L, "Crabe.SpawnTracking={}; _DI2SpawnTracking=Crabe.SpawnTracking")) return;
    lua.registerNativeFunction(L, "_DI2SpawnTracking", "place", placeTracked);
    lua.registerNativeFunction(L, "_DI2SpawnTracking", "matches", matchesPlacement);
}
