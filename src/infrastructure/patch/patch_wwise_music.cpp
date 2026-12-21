/*
** CrabeLoader
** File description:
** Installs the optional Wwise custom music stream seek-starvation fix on PC 1.03.
** Uses an exact __thiscall detour and _ReturnAddress() to intercept only one call site.
** Touches no Vorbis streams or unrelated callers; all other calls pass through unchanged.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/patch/patch_wwise_music.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>

#include <intrin.h>

#include "domain/game_profile.hpp"
#include "infrastructure/hooking/memory.hpp"
#include "infrastructure/patch/rva_detour.hpp"
#include "shared/logger.hpp"

#pragma intrinsic(_ReturnAddress)

namespace crabe::infrastructure::patch {

namespace {

using SeekOnStarvationFn = int(__thiscall*)(void* self, std::uint32_t argument);

constexpr const char* kComponentName = "PatchWwiseMusic";
constexpr const char* kHookOwner = "CrabeLoader:WwiseMusicFix";
constexpr const char* kHookName = "CAkMusicPBI::SeekOnStarvation";

std::mutex g_detourMutex;
RvaDetour g_seekDetour;
std::atomic<std::uint32_t> g_callerRva{domain::kUnmeasured};

// Verifies the position-independent prologue bytes at target before installing a detour.
[[nodiscard]] bool verifyTargetPrologue(std::uintptr_t targetAddress) noexcept
{
    if (!memory::isReadable(targetAddress, kMusicSeekPrologue.size()))
        return false;
    const auto* prologueBytes = reinterpret_cast<const std::uint8_t*>(targetAddress);
    return matchesMusicSeekPrologue(
        std::span<const std::uint8_t>(prologueBytes, kMusicSeekPrologue.size()));
}

// Verifies the `call edx; cmp eax, 1` sequence immediately around the recorded return address.
[[nodiscard]] bool verifyCallerSite(std::uintptr_t callerReturnAddress) noexcept
{
    if (callerReturnAddress < 2)
        return false;
    const std::uintptr_t callSiteAddress = callerReturnAddress - 2;
    if (!memory::isReadable(callSiteAddress, kMusicSeekCallerSite.size()))
        return false;
    return std::memcmp(reinterpret_cast<const void*>(callSiteAddress),
                       kMusicSeekCallerSite.data(),
                       kMusicSeekCallerSite.size()) == 0;
}

// __thiscall detour matching CAkMusicPBI slot 13 (this in ECX, one stack arg, callee cleans 4).
int __fastcall hkSeekOnStarvation(void* self, void* /*edx*/, std::uint32_t argument)
{
    const auto returnAddress = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const std::uintptr_t moduleBase = g_seekDetour.moduleBase();
    const std::uint32_t callerRva = g_callerRva.load(std::memory_order_acquire);
    if (shouldSuppressMusicSeek(returnAddress, moduleBase, callerRva))
        return 0;

    auto originalFunction = g_seekDetour.originalAs<SeekOnStarvationFn>();
    return originalFunction ? originalFunction(self, argument) : 0;
}

} // namespace

// Returns the singleton instance managing the Wwise music stream detour.
PatchWwiseMusic& PatchWwiseMusic::get() noexcept
{
    static PatchWwiseMusic instance;
    return instance;
}

// Installs the detour after verifying active profile RVAs and target instruction bytes.
bool PatchWwiseMusic::install()
{
    std::lock_guard<std::mutex> lock(g_detourMutex);
    if (g_seekDetour.isInstalled())
        return true;

    shared::Logger& logger = shared::Logger::getInstance();
    const domain::GameProfile* activeGameProfile = domain::activeProfile();
    const std::uint32_t seekRva =
        activeGameProfile ? activeGameProfile->wwiseMusicSeekRva() : domain::kUnmeasured;
    const std::uint32_t callerRva =
        activeGameProfile ? activeGameProfile->wwiseMusicSeekCallerRva() : domain::kUnmeasured;
    if (seekRva == domain::kUnmeasured || callerRva == domain::kUnmeasured) {
        logger.info("{}: active profile has no Wwise music seek RVAs; skipping.", kComponentName);
        return false;
    }

    g_callerRva.store(callerRva, std::memory_order_release);
    const bool installed = g_seekDetour.install(
        kComponentName,
        kHookOwner,
        kHookName,
        seekRva,
        reinterpret_cast<void*>(&hkSeekOnStarvation),
        "active profile has no Wwise music seek RVAs",
        [&](std::uintptr_t targetAddress, std::uintptr_t moduleBase) {
            if (!verifyTargetPrologue(targetAddress)) {
                logger.warning(
                    "{}: target at rva 0x{:X} does not match expected prologue; refusing.",
                    kComponentName, seekRva);
                return false;
            }
            if (!verifyCallerSite(moduleBase + callerRva)) {
                logger.warning(
                    "{}: caller site at rva 0x{:X} does not match expected bytes; refusing.",
                    kComponentName, callerRva);
                return false;
            }
            return true;
        });

    if (!installed) {
        g_callerRva.store(domain::kUnmeasured, std::memory_order_release);
        return false;
    }

    logger.info("{}: installed seek-loop fix (target rva 0x{:X}, caller rva 0x{:X}).",
                kComponentName, seekRva, callerRva);
    return true;
}

// Removes the detour if currently installed.
void PatchWwiseMusic::remove()
{
    std::lock_guard<std::mutex> lock(g_detourMutex);
    if (!g_seekDetour.remove())
        return;

    g_callerRva.store(domain::kUnmeasured, std::memory_order_release);
    shared::Logger::getInstance().info("{}: removed seek-loop fix.", kComponentName);
}

// Returns true when the Wwise music stream detour is active.
bool PatchWwiseMusic::isInstalled() const noexcept
{
    return g_seekDetour.isInstalled();
}

} // namespace crabe::infrastructure::patch
