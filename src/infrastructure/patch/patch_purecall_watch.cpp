/*
** CrabeLoader
** File description:
** Installs an optional diagnostic detour on CRT _purecall (R6025) to record caller backtraces.
** Logs a bounded stack walk and crash breadcrumb under a mutex with a fixed call count cap.
** Always forwards to the original CRT handler; never swallows or suppresses pure virtual calls.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/patch/patch_purecall_watch.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>

#include <intrin.h>
#include <windows.h>

#include "domain/game_profile.hpp"
#include "infrastructure/diagnostics/crash_reporter.hpp"
#include "infrastructure/hooking/hook.hpp"
#include "infrastructure/hooking/memory.hpp"
#include "shared/logger.hpp"

#pragma intrinsic(_ReturnAddress)

namespace crabe::infrastructure::patch {

namespace {

using PureCallFn = int(__cdecl*)();

constexpr const char* kHookOwner = "CrabeLoader:PureCallWatch";
constexpr const char* kHookName = "_purecall";

std::mutex g_mutex;
Hook g_pureCallHook;
std::atomic<bool> g_installed{false};
std::atomic<std::uintptr_t> g_moduleBase{0};
std::atomic<std::size_t> g_moduleSize{0};
std::size_t g_loggedCalls{0};

// Verifies the readable prologue bytes at target against the expected _purecall sequence.
[[nodiscard]] bool verifyTargetPrologue(std::uintptr_t target,
                                        std::uintptr_t moduleBase) noexcept
{
    if (!memory::isReadable(target, kPureCallPrologue.size()))
        return false;
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(target);
    return matchesPureCallPrologue(
        std::span<const std::uint8_t>(bytes, kPureCallPrologue.size()), moduleBase);
}

// Logs the caller RVA and bounded backtrace, then delegates unconditionally to original _purecall.
int __cdecl hkPureCall()
{
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const std::uintptr_t moduleBase = g_moduleBase.load(std::memory_order_acquire);
    const std::size_t moduleSize = g_moduleSize.load(std::memory_order_acquire);

    std::size_t callIndex = 0;
    bool shouldLog = false;
    std::string callerFrame;
    std::string stackSummary;

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_loggedCalls < kPureCallMaxLoggedCalls) {
            callIndex = ++g_loggedCalls;
            shouldLog = true;
            callerFrame = formatPureCallFrame(caller, moduleBase, moduleSize);

            std::array<void*, kPureCallMaxFrames> frames{};
            const USHORT captured = RtlCaptureStackBackTrace(
                1u, static_cast<ULONG>(frames.size()), frames.data(), nullptr);
            for (USHORT i = 0; i < captured; ++i) {
                if (i != 0)
                    stackSummary += " -> ";
                stackSummary += formatPureCallFrame(
                    reinterpret_cast<std::uintptr_t>(frames[i]), moduleBase, moduleSize);
            }
        }
    }

    if (shouldLog) {
        shared::Logger& logger = shared::Logger::getInstance();
        logger.error(
            "PatchPureCallWatch: _purecall (R6025) #{}/{} from {} | stack: {}",
            callIndex,
            kPureCallMaxLoggedCalls,
            callerFrame,
            stackSummary.empty() ? std::string("<unavailable>") : stackSummary);
        CrashReporter::pushBreadcrumb("purecall", callerFrame);
        if (callIndex == kPureCallMaxLoggedCalls) {
            logger.warning(
                "PatchPureCallWatch: reached log cap ({}); further calls pass through silently.",
                kPureCallMaxLoggedCalls);
        }
    }

    auto orig = reinterpret_cast<PureCallFn>(g_pureCallHook.getOriginal());
    return orig ? orig() : 0;
}

} // namespace

// Returns the singleton instance managing the CRT _purecall diagnostic watcher.
PatchPureCallWatch& PatchPureCallWatch::get() noexcept
{
    static PatchPureCallWatch instance;
    return instance;
}

// Installs the watcher after verifying the active profile RVA and prologue bytes.
bool PatchPureCallWatch::install()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_installed.load(std::memory_order_relaxed))
        return true;

    shared::Logger& logger = shared::Logger::getInstance();
    const domain::GameProfile* profile = domain::activeProfile();
    const std::uint32_t pureCallRva = profile ? profile->pureCallRva() : domain::kUnmeasured;
    if (pureCallRva == domain::kUnmeasured) {
        logger.info("PatchPureCallWatch: active profile has no _purecall RVA; skipping.");
        return false;
    }

    const HMODULE mainModule = GetModuleHandleW(nullptr);
    if (!mainModule) {
        logger.warning("PatchPureCallWatch: failed to resolve main module handle.");
        return false;
    }

    const auto base = reinterpret_cast<std::uintptr_t>(mainModule);
    std::size_t size = domain::runningGameIdentity().sizeOfImage;
    if (size == 0)
        size = profile->sizeOfImage;
    const std::uintptr_t target = base + pureCallRva;

    if (!verifyTargetPrologue(target, base)) {
        logger.warning(
            "PatchPureCallWatch: target at rva 0x{:X} does not match expected prologue; refusing.",
            pureCallRva);
        return false;
    }

    g_moduleBase.store(base, std::memory_order_release);
    g_moduleSize.store(size, std::memory_order_release);
    g_loggedCalls = 0;

    const auto installed = g_pureCallHook.installChecked(
        kHookOwner,
        reinterpret_cast<void*>(target),
        reinterpret_cast<void*>(&hkPureCall),
        kHookName);
    if (!installed) {
        g_moduleBase.store(0, std::memory_order_release);
        g_moduleSize.store(0, std::memory_order_release);
        logger.warning("PatchPureCallWatch: could not hook {} at rva 0x{:X}: {}.",
                       kHookName, pureCallRva, describe(installed.error()));
        return false;
    }

    g_installed.store(true, std::memory_order_release);
    logger.info("PatchPureCallWatch: installed CRT _purecall watcher (rva 0x{:X}).",
                pureCallRva);
    return true;
}

// Removes the watcher if currently installed.
void PatchPureCallWatch::remove()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_installed.load(std::memory_order_relaxed))
        return;

    g_pureCallHook.remove();
    g_moduleBase.store(0, std::memory_order_release);
    g_moduleSize.store(0, std::memory_order_release);
    g_installed.store(false, std::memory_order_release);
    shared::Logger::getInstance().info("PatchPureCallWatch: removed CRT _purecall watcher.");
}

// Returns true when the CRT _purecall diagnostic watcher is active.
bool PatchPureCallWatch::isInstalled() const noexcept
{
    return g_installed.load(std::memory_order_acquire);
}

} // namespace crabe::infrastructure::patch
