/*
** CrabeLoader
** File description:
** Tests HookRegistry address reservations and collision handling without Windows or MinHook.
** Ensures reserved core Lua targets block plugins while allowing CrabeLoader:LuaCore to install.
** Exercises overlap checks, idempotent re-reservation, conflict reporting, and removal safety.
**
** Authors: @LucasLhomme
*/

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#include "infrastructure/fake_hook_backend.hpp"
#include "infrastructure/hook_registry.hpp"

namespace {

void require(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "[FAIL] " << message << std::endl;
        std::exit(1);
    }
}

void dummyDetourA() {}
void dummyDetourB() {}

void testCoreLuaReservations()
{
    using namespace crabe::infrastructure;

    FakeHookBackend backend;
    backend.setDefaultStolenBytes(6);
    HookRegistry registry(backend);

    constexpr std::uintptr_t kLoadfile = 0x0130EBF0;
    constexpr std::uintptr_t kLoadbuffer = 0x0130EDE0;
    constexpr std::uintptr_t kPcall = 0x0130DF60;

    require(registry.reserveAddress(kLuaCoreOwner, "LuaCall::luaL_loadfile", kLoadfile),
            "reserving luaL_loadfile succeeds");
    require(registry.reserveAddress(kLuaCoreOwner, "LuaCall::luaL_loadbuffer", kLoadbuffer),
            "reserving luaL_loadbuffer succeeds");
    require(registry.reserveAddress(kLuaCoreOwner, "LuaCall::lua_pcall", kPcall),
            "reserving lua_pcall succeeds");
    require(registry.reservations().size() == 3, "three core Lua reservations recorded");

    // Re-reserving by the same owner is idempotent.
    require(registry.reserveAddress(kLuaCoreOwner, "LuaCall::lua_pcall", kPcall),
            "re-reserving by same owner succeeds");
    require(registry.reservations().size() == 3, "idempotent reservation does not duplicate entries");

    // Re-reserving by another owner is refused.
    require(!registry.reserveAddress("plugin:other.asi", "other::pcall", kPcall),
            "different owner cannot steal reservation");

    // Invalid inputs are refused.
    require(!registry.reserveAddress(kLuaCoreOwner, "null", 0), "target 0 reservation refused");
    require(!registry.reserveAddress("", "empty", kPcall + 0x100), "empty owner reservation refused");

    // Plugin attempting exact reserved target is refused before patching.
    void* orig = nullptr;
    auto blocked = registry.install("plugin:bad.asi", "bad.asi:pcall", kPcall,
                                    reinterpret_cast<void*>(&dummyDetourA), &orig);
    require(!blocked.has_value() && blocked.error() == HookError::AddressReserved,
            "plugin hook on reserved lua_pcall returns AddressReserved");
    require(!backend.isPatched(kPcall), "backend was not patched for refused plugin");
    require(!registry.collisions().empty(), "collision was recorded for reserved refusal");

    // Plugin attempting overlapping range (inside stolen bytes) is also refused.
    auto overlap = registry.install("plugin:bad.asi", "bad.asi:pcall_mid", kPcall + 3,
                                    reinterpret_cast<void*>(&dummyDetourA), &orig);
    require(!overlap.has_value() && overlap.error() == HookError::AddressReserved,
            "overlapping plugin hook on reserved range returns AddressReserved");
    require(!backend.isPatched(kPcall + 3), "backend was not patched for overlapping plugin");

    // Even generic kCoreOwner cannot hijack an address reserved for kLuaCoreOwner.
    auto wrongCore = registry.install(kCoreOwner, "other::pcall", kPcall,
                                      reinterpret_cast<void*>(&dummyDetourA), &orig);
    require(!wrongCore.has_value() && wrongCore.error() == HookError::AddressReserved,
            "generic core owner cannot hook address reserved for CrabeLoader:LuaCore");

    // Reserving owner (CrabeLoader:LuaCore) IS allowed to install on its reserved targets.
    auto okLoadfile = registry.install(kLuaCoreOwner, "LuaCall::luaL_loadfile", kLoadfile,
                                       reinterpret_cast<void*>(&dummyDetourB), &orig);
    auto okLoadbuffer = registry.install(kLuaCoreOwner, "LuaCall::luaL_loadbuffer", kLoadbuffer,
                                         reinterpret_cast<void*>(&dummyDetourB), &orig);
    auto okPcall = registry.install(kLuaCoreOwner, "LuaCall::lua_pcall", kPcall,
                                    reinterpret_cast<void*>(&dummyDetourB), &orig);
    require(okLoadfile.has_value() && okLoadbuffer.has_value() && okPcall.has_value(),
            "CrabeLoader:LuaCore can install all three reserved hooks");
    require(backend.isPatched(kLoadfile) && backend.isPatched(kLoadbuffer) && backend.isPatched(kPcall),
            "backend patched all three core Lua hooks");

    // Removing hooks does not erase reservations.
    require(registry.removeAllOwnedBy(kLuaCoreOwner) == 3, "removed all three core Lua hooks");
    require(registry.findReservation(kPcall).has_value(), "reservation persists after hook removal");
    auto afterRemove = registry.install("plugin:late.asi", "late.asi:pcall", kPcall,
                                        reinterpret_cast<void*>(&dummyDetourA), &orig);
    require(!afterRemove.has_value() && afterRemove.error() == HookError::AddressReserved,
            "reservation still blocks plugins after hook removal");
}

void testReservationWithExistingExternalHook()
{
    using namespace crabe::infrastructure;

    FakeHookBackend backend;
    HookRegistry registry(backend);

    constexpr std::uintptr_t kTarget = 0x02001000;
    void* orig = nullptr;
    auto ext = registry.install("plugin:early.asi", "early.asi:pcall", kTarget,
                                reinterpret_cast<void*>(&dummyDetourA), &orig);
    require(ext.has_value(), "external hook installed first");

    // Reserving reports conflict (returns false) while still recording the reservation.
    require(!registry.reserveAddress(kLuaCoreOwner, "LuaCall::lua_pcall", kTarget),
            "reserveAddress returns false when external hook already covers target");
    require(registry.findReservation(kTarget).has_value(),
            "reservation is still recorded after conflict");

    // LuaCall trying to install now fails with AlreadyHookedBy and findCovering names the blocker.
    auto coreAttempt = registry.install(kLuaCoreOwner, "LuaCall::lua_pcall", kTarget,
                                        reinterpret_cast<void*>(&dummyDetourB), &orig);
    require(!coreAttempt.has_value() && coreAttempt.error() == HookError::AlreadyHookedBy,
            "owner attempting to hook over early blocker receives AlreadyHookedBy");
    const auto blocker = registry.findCovering(kTarget);
    require(blocker.has_value() && blocker->owner == "plugin:early.asi",
            "findCovering reports the blocking owner");
}

} // namespace

int main()
{
    testCoreLuaReservations();
    testReservationWithExistingExternalHook();
    std::cout << "[PASS] test_hook_registry" << std::endl;
    return 0;
}
