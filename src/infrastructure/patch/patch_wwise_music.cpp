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
#include <windows.h>

#include "domain/game_profile.hpp"
#include "infrastructure/hooking/hook.hpp"
#include "infrastructure/hooking/memory.hpp"
#include "shared/logger.hpp"

#pragma intrinsic(_ReturnAddress)

namespace crabe::infrastructure::patch {

namespace {

using SeekOnStarvationFn = int(__thiscall*)(void* self, std::uint32_t arg);

constexpr const char* kHookOwner = "CrabeLoader:WwiseMusicFix";
constexpr const char* kHookName = "CAkMusicPBI::SeekOnStarvation";

std::mutex g_mutex;
Hook g_seekHook;
std::atomic<bool> g_installed{false};
std::atomic<std::uintptr_t> g_moduleBase{0};
std::atomic<std::uint32_t> g_callerRva{domain::kUnmeasured};

// Verifies the position-independent prologue bytes at target before installing a detour.
[[nodiscard]] bool verifyTargetPrologue(std::uintptr_t target) noexcept
{
    if (!memory::isReadable(target, kMusicSeekPrologue.size()))
        return false;
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(target);
    return matchesMusicSeekPrologue(std::span<const std::uint8_t>(bytes, kMusicSeekPrologue.size()));
}

// Verifies the `call edx; cmp eax, 1` sequence immediately around the recorded return address.
[[nodiscard]] bool verifyCallerSite(std::uintptr_t callerReturnAddress) noexcept
{
    if (callerReturnAddress < 2)
        return false;
    const std::uintptr_t site = callerReturnAddress - 2;
    if (!memory::isReadable(site, kMusicSeekCallerSite.size()))
        return false;
    return std::memcmp(reinterpret_cast<const void*>(site),
                       kMusicSeekCallerSite.data(),
                       kMusicSeekCallerSite.size()) == 0;
}

// __thiscall detour matching CAkMusicPBI slot 13 (this in ECX, one stack arg, callee cleans 4).
int __fastcall hkSeekOnStarvation(void* self, void* /*edx*/, std::uint32_t arg)
{
    const auto returnAddress = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const std::uintptr_t moduleBase = g_moduleBase.load(std::memory_order_acquire);
    const std::uint32_t callerRva = g_callerRva.load(std::memory_order_acquire);
    if (shouldSuppressMusicSeek(returnAddress, moduleBase, callerRva))
        return 0;

    auto orig = reinterpret_cast<SeekOnStarvationFn>(g_seekHook.getOriginal());
    return orig ? orig(self, arg) : 0;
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
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_installed.load(std::memory_order_relaxed))
        return true;

    shared::Logger& logger = shared::Logger::getInstance();
    const domain::GameProfile* profile = domain::activeProfile();
    const std::uint32_t seekRva = profile ? profile->wwiseMusicSeekRva() : domain::kUnmeasured;
    const std::uint32_t callerRva = profile ? profile->wwiseMusicSeekCallerRva() : domain::kUnmeasured;
    if (seekRva == domain::kUnmeasured || callerRva == domain::kUnmeasured) {
        logger.info("PatchWwiseMusic: active profile has no Wwise music seek RVAs; skipping.");
        return false;
    }

    const HMODULE mainModule = GetModuleHandleW(nullptr);
    if (!mainModule) {
        logger.warning("PatchWwiseMusic: failed to resolve main module handle.");
        return false;
    }

    const auto base = reinterpret_cast<std::uintptr_t>(mainModule);
    const std::uintptr_t target = base + seekRva;
    const std::uintptr_t callerReturn = base + callerRva;

    if (!verifyTargetPrologue(target)) {
        logger.warning(
            "PatchWwiseMusic: target at rva 0x{:X} does not match expected prologue; refusing.",
            seekRva);
        return false;
    }
    if (!verifyCallerSite(callerReturn)) {
        logger.warning(
            "PatchWwiseMusic: caller site at rva 0x{:X} does not match expected bytes; refusing.",
            callerRva);
        return false;
    }

    g_moduleBase.store(base, std::memory_order_release);
    g_callerRva.store(callerRva, std::memory_order_release);

    const auto installed = g_seekHook.installChecked(
        kHookOwner,
        reinterpret_cast<void*>(target),
        reinterpret_cast<void*>(&hkSeekOnStarvation),
        kHookName);
    if (!installed) {
        g_moduleBase.store(0, std::memory_order_release);
        g_callerRva.store(domain::kUnmeasured, std::memory_order_release);
        logger.warning("PatchWwiseMusic: could not hook {} at rva 0x{:X}: {}.",
                       kHookName, seekRva, describe(installed.error()));
        return false;
    }

    g_installed.store(true, std::memory_order_release);
    logger.info("PatchWwiseMusic: installed seek-loop fix (target rva 0x{:X}, caller rva 0x{:X}).",
                seekRva, callerRva);
    return true;
}

// Removes the detour if currently installed.
void PatchWwiseMusic::remove()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_installed.load(std::memory_order_relaxed))
        return;

    g_seekHook.remove();
    g_moduleBase.store(0, std::memory_order_release);
    g_callerRva.store(domain::kUnmeasured, std::memory_order_release);
    g_installed.store(false, std::memory_order_release);
    shared::Logger::getInstance().info("PatchWwiseMusic: removed seek-loop fix.");
}

// Returns true when the Wwise music stream detour is active.
bool PatchWwiseMusic::isInstalled() const noexcept
{
    return g_installed.load(std::memory_order_acquire);
}

} // namespace crabe::infrastructure::patch
