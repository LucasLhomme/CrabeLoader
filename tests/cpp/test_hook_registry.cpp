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
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "infrastructure/hooking/fake_hook_backend.hpp"
#include "infrastructure/hooking/hook_registry.hpp"
#include "shared/logger.hpp"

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

std::size_t countFullTableWarnings()
{
    std::size_t count = 0;
    const auto history = crabe::shared::Logger::getInstance().getHistory();
    for (const auto& entry : history) {
        if (entry.level == crabe::shared::LogLevel::WARNING &&
            entry.text.find("crash-attribution table is full") != std::string::npos) {
            ++count;
        }
    }
    return count;
}

void testCrashAttributionCapacityAndOverflow()
{
    using namespace crabe::infrastructure;

    static_assert(kMaxAttributedHooks == 256,
                  "kMaxAttributedHooks must be 256");
    static_assert(HookAttribution::kTextCapacity == 128,
                  "HookAttribution::kTextCapacity must be 128");

    clearCrashAttribution();

    FakeHookBackend backend;
    backend.setDefaultStolenBytes(6);
    HookRegistry registry(backend, Attribution::PublishToCrashHandler);

    constexpr std::uintptr_t kBase = 0x03000000;
    constexpr std::uintptr_t kStride = 0x10;
    void* orig = nullptr;

    for (std::size_t i = 0; i < kMaxAttributedHooks; ++i) {
        const std::string owner = "plugin:mod_" + std::to_string(i);
        const std::string name = "hook_" + std::to_string(i);
        auto handle = registry.install(owner, name, kBase + i * kStride,
                                       reinterpret_cast<void*>(&dummyDetourA), &orig);
        require(handle.has_value(), "installing hook within attribution capacity succeeds");
    }

    // All 256 entries (> 64) must be mirrored without saturating at 64.
    std::vector<HookAttribution> table(kMaxAttributedHooks + 8);
    const std::size_t mirrored = crashAttributionTable(table.data(), table.size());
    require(mirrored == kMaxAttributedHooks,
            "crash attribution table holds all 256 hooks without saturating at 64");

    for (std::size_t i = 0; i < kMaxAttributedHooks; ++i) {
        HookAttribution found{};
        const std::uintptr_t addr = kBase + i * kStride + 2;
        require(crashAttribution(addr, found),
                "crashAttribution resolves hook inside full 256-entry mirror");
        require(found.target == kBase + i * kStride,
                "crashAttribution target matches installed hook");
        require(std::string(found.owner) == "plugin:mod_" + std::to_string(i),
                "crashAttribution owner matches installed hook");
        require(std::string(found.name) == "hook_" + std::to_string(i),
                "crashAttribution name matches installed hook");
    }

    const std::size_t warningsBefore = countFullTableWarnings();

    // Overflowing past 256 must degrade cleanly: installs still succeed, mirror stays intact,
    // overflow entries are not attributed, and the warning is logged only once.
    constexpr std::size_t kOverflowCount = 4;
    for (std::size_t j = 0; j < kOverflowCount; ++j) {
        const std::size_t i = kMaxAttributedHooks + j;
        auto handle = registry.install("plugin:overflow_" + std::to_string(j),
                                       "overflow_hook_" + std::to_string(j),
                                       kBase + i * kStride,
                                       reinterpret_cast<void*>(&dummyDetourB), &orig);
        require(handle.has_value(), "installing hook past attribution capacity still succeeds");
    }

    require(registry.size() == kMaxAttributedHooks + kOverflowCount,
            "registry tracks hooks installed past attribution capacity");

    const std::size_t mirroredAfter = crashAttributionTable(table.data(), table.size());
    require(mirroredAfter == kMaxAttributedHooks,
            "crash attribution table count stays capped at 256 after overflow");

    for (std::size_t j = 0; j < kOverflowCount; ++j) {
        HookAttribution overflowOut{};
        const std::uintptr_t overflowAddr = kBase + (kMaxAttributedHooks + j) * kStride;
        require(!crashAttribution(overflowAddr, overflowOut),
                "overflow hook is not attributed in full mirror");
    }

    for (std::size_t i = 0; i < kMaxAttributedHooks; ++i) {
        HookAttribution found{};
        require(crashAttribution(kBase + i * kStride, found),
                "existing mirrored entry remains intact after overflow");
        require(std::string(found.owner) == "plugin:mod_" + std::to_string(i),
                "existing mirrored owner remains uncorrupted after overflow");
        require(std::string(found.name) == "hook_" + std::to_string(i),
                "existing mirrored name remains uncorrupted after overflow");
    }

    const std::size_t warningsAfter = countFullTableWarnings();
    require(warningsAfter - warningsBefore == 1,
            "overflowing past 256 logs the full-table warning exactly once");

    clearCrashAttribution();
}

void testCrashAttributionLongStrings()
{
    using namespace crabe::infrastructure;

    clearCrashAttribution();

    FakeHookBackend backend;
    backend.setDefaultStolenBytes(6);
    HookRegistry registry(backend, Attribution::PublishToCrashHandler);

    constexpr std::uintptr_t kTargetExact = 0x04000000;
    constexpr std::uintptr_t kTargetLong = 0x04000020;
    constexpr std::size_t kMaxChars = HookAttribution::kTextCapacity - 1;
    static_assert(kMaxChars == 127, "max null-terminated attribution text length must be 127");

    const std::string exactOwner(kMaxChars, 'O');
    const std::string exactName(kMaxChars, 'N');
    void* orig = nullptr;

    auto exactHandle = registry.install(exactOwner, exactName, kTargetExact,
                                        reinterpret_cast<void*>(&dummyDetourA), &orig);
    require(exactHandle.has_value(), "installing hook with 127-char owner and name succeeds");

    HookAttribution exactOut{};
    require(crashAttribution(kTargetExact, exactOut),
            "crashAttribution resolves hook with 127-char strings");
    require(std::strlen(exactOut.owner) == kMaxChars && exactOwner == exactOut.owner,
            "127-char owner is preserved without truncation at 63 chars");
    require(std::strlen(exactOut.name) == kMaxChars && exactName == exactOut.name,
            "127-char name is preserved without truncation at 63 chars");

    const std::string overOwner = std::string(kMaxChars, 'A') + "TRAILING_OWNER_CHARS";
    const std::string overName = std::string(kMaxChars, 'B') + "TRAILING_NAME_CHARS";
    auto overHandle = registry.install(overOwner, overName, kTargetLong,
                                       reinterpret_cast<void*>(&dummyDetourB), &orig);
    require(overHandle.has_value(), "installing hook with >127-char strings succeeds");

    HookAttribution overOut{};
    require(crashAttribution(kTargetLong, overOut),
            "crashAttribution resolves hook with >127-char strings");
    require(std::strlen(overOut.owner) == kMaxChars &&
                overOut.owner[kMaxChars] == '\0' &&
                overOwner.compare(0, kMaxChars, overOut.owner) == 0,
            ">127-char owner truncates cleanly at 127 chars with NUL terminator");
    require(std::strlen(overOut.name) == kMaxChars &&
                overOut.name[kMaxChars] == '\0' &&
                overName.compare(0, kMaxChars, overOut.name) == 0,
            ">127-char name truncates cleanly at 127 chars with NUL terminator");

    clearCrashAttribution();
}

} // namespace

int main()
{
    testCoreLuaReservations();
    testReservationWithExistingExternalHook();
    testCrashAttributionCapacityAndOverflow();
    testCrashAttributionLongStrings();
    std::cout << "[PASS] test_hook_registry" << std::endl;
    return 0;
}
