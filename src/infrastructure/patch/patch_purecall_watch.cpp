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
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>

#include <intrin.h>
#include <windows.h>

#include "domain/game_profile.hpp"
#include "infrastructure/diagnostics/crash_reporter.hpp"
#include "infrastructure/hooking/memory.hpp"
#include "infrastructure/patch/rva_detour.hpp"
#include "shared/logger.hpp"

#pragma intrinsic(_ReturnAddress)

namespace crabe::infrastructure::patch {

namespace {

using PureCallFn = int(__cdecl*)();

constexpr const char* kComponentName = "PatchPureCallWatch";
constexpr const char* kHookOwner = "CrabeLoader:PureCallWatch";
constexpr const char* kHookName = "_purecall";

std::mutex g_detourMutex;
RvaDetour g_pureCallDetour;
std::size_t g_loggedCalls{0};

// Verifies the readable prologue bytes at target against the expected _purecall sequence.
[[nodiscard]] bool verifyTargetPrologue(std::uintptr_t targetAddress,
                                        std::uintptr_t moduleBase) noexcept
{
    if (!memory::isReadable(targetAddress, kPureCallPrologue.size()))
        return false;
    const auto* prologueBytes = reinterpret_cast<const std::uint8_t*>(targetAddress);
    return matchesPureCallPrologue(
        std::span<const std::uint8_t>(prologueBytes, kPureCallPrologue.size()), moduleBase);
}

// Logs the caller RVA and bounded backtrace, then delegates unconditionally to original _purecall.
int __cdecl hkPureCall()
{
    const auto callerAddress = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const std::uintptr_t moduleBase = g_pureCallDetour.moduleBase();
    const std::size_t moduleSize = g_pureCallDetour.moduleSize();

    std::size_t callIndex = 0;
    bool shouldLog = false;
    std::string callerFrame;
    std::string stackSummary;

    {
        std::lock_guard<std::mutex> lock(g_detourMutex);
        if (g_loggedCalls < kPureCallMaxLoggedCalls) {
            callIndex = ++g_loggedCalls;
            shouldLog = true;
            callerFrame = formatPureCallFrame(callerAddress, moduleBase, moduleSize);

            std::array<void*, kPureCallMaxFrames> frames{};
            const USHORT capturedCount = RtlCaptureStackBackTrace(
                1u, static_cast<ULONG>(frames.size()), frames.data(), nullptr);
            for (USHORT frameIndex = 0; frameIndex < capturedCount; ++frameIndex) {
                if (frameIndex != 0)
                    stackSummary += " -> ";
                stackSummary += formatPureCallFrame(
                    reinterpret_cast<std::uintptr_t>(frames[frameIndex]), moduleBase, moduleSize);
            }
        }
    }

    if (shouldLog) {
        shared::Logger& logger = shared::Logger::getInstance();
        logger.error(
            "{}: _purecall (R6025) #{}/{} from {} | stack: {}",
            kComponentName,
            callIndex,
            kPureCallMaxLoggedCalls,
            callerFrame,
            stackSummary.empty() ? std::string("<unavailable>") : stackSummary);
        CrashReporter::pushBreadcrumb("purecall", callerFrame);
        if (callIndex == kPureCallMaxLoggedCalls) {
            logger.warning(
                "{}: reached log cap ({}); further calls pass through silently.",
                kComponentName,
                kPureCallMaxLoggedCalls);
        }
    }

    auto originalFunction = g_pureCallDetour.originalAs<PureCallFn>();
    return originalFunction ? originalFunction() : 0;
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
    std::lock_guard<std::mutex> lock(g_detourMutex);
    if (g_pureCallDetour.isInstalled())
        return true;

    shared::Logger& logger = shared::Logger::getInstance();
    const domain::GameProfile* activeGameProfile = domain::activeProfile();
    const std::uint32_t pureCallRva =
        activeGameProfile ? activeGameProfile->pureCallRva() : domain::kUnmeasured;

    g_loggedCalls = 0;
    const bool installed = g_pureCallDetour.install(
        kComponentName,
        kHookOwner,
        kHookName,
        pureCallRva,
        reinterpret_cast<void*>(&hkPureCall),
        "active profile has no _purecall RVA",
        [&](std::uintptr_t targetAddress, std::uintptr_t moduleBase) {
            if (!verifyTargetPrologue(targetAddress, moduleBase)) {
                logger.warning(
                    "{}: target at rva 0x{:X} does not match expected prologue; refusing.",
                    kComponentName, pureCallRva);
                return false;
            }
            return true;
        });

    if (!installed)
        return false;

    logger.info("{}: installed CRT _purecall watcher (rva 0x{:X}).", kComponentName, pureCallRva);
    return true;
}

// Removes the watcher if currently installed.
void PatchPureCallWatch::remove()
{
    std::lock_guard<std::mutex> lock(g_detourMutex);
    if (!g_pureCallDetour.remove())
        return;

    shared::Logger::getInstance().info("{}: removed CRT _purecall watcher.", kComponentName);
}

// Returns true when the CRT _purecall diagnostic watcher is active.
bool PatchPureCallWatch::isInstalled() const noexcept
{
    return g_pureCallDetour.isInstalled();
}

} // namespace crabe::infrastructure::patch
