/*
** CrabeLoader
** File description:
** Calls the RealmManager_LoadSkyDomeInZone script native with a one-argument script frame.
** The handler reads nothing from its frame but that argument, so the frame holds only it.
** The handler and the argument reader are both checked byte by byte before the first call.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/engine/engine_sky.hpp"

#include <cstring>
#include <windows.h>

#include "infrastructure/hooking/memory.hpp"
#include "infrastructure/scripting/script_call.hpp"
#include "infrastructure/scripting/script_natives.hpp"
#include "shared/logger.hpp"

namespace {

    using crabe::infrastructure::script_natives::bytesAt;

    constexpr const char* kNative = "RealmManager_LoadSkyDomeInZone";
    constexpr const char* kSymbol = "Script_RealmManager_LoadSkyDomeInZone";
    constexpr std::uintptr_t kFrameLoadOffset = 0x18;
    constexpr std::uintptr_t kPopCallOffset = 0x1E;
    constexpr std::uintptr_t kManagerLoadOffset = 0x23;

    constexpr std::uint8_t kPopStringPrologue[] = {
        0x8B, 0x51, 0x20, 0x8B, 0x02, 0x48, 0x89, 0x02, 0x8B, 0x49, 0x0C,
        0x8B, 0x11, 0x8B, 0x0A, 0x83, 0x3C, 0xC1, 0x02,
    };

} // namespace

namespace crabe::infrastructure {

EngineSky& EngineSky::get()
{
    static EngineSky instance;
    return instance;
}

void EngineSky::resolveOnce()
{
    if (_attempted)
        return;
    _attempted = true;

    auto& logger = crabe::shared::Logger::getInstance();
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const std::uintptr_t handler = script_natives::find(kNative);
    if (!handler || !script_natives::matchesProfile(base, kSymbol, handler)) {
        logger.warning("EngineSky: {} not found where expected (0x{:X}); skies cannot be loaded.", kNative, handler);
        return;
    }

    const std::uintptr_t popString = crabe::memory::resolveCall(handler + kPopCallOffset);
    if (!bytesAt(handler + kFrameLoadOffset, { 0x8B, 0x4C, 0x24, 0x1C })
        || !bytesAt(handler + kManagerLoadOffset, { 0x8B, 0x0D })
        || !popString
        || !crabe::memory::isReadable(popString, sizeof(kPopStringPrologue))
        || std::memcmp(reinterpret_cast<const void*>(popString), kPopStringPrologue, sizeof(kPopStringPrologue)) != 0) {
        logger.warning("EngineSky: {} at rva 0x{:X} does not have the expected shape; refusing.", kNative, handler - base);
        return;
    }

    _handler = handler;
    logger.info("EngineSky: resolved {} (rva 0x{:X}).", kNative, handler - base);
}

bool EngineSky::loadSkyDome(const std::string& realmName)
{
    resolveOnce();
    if (!_handler || realmName.empty())
        return false;

    ScriptCall call;
    if (!call.pushString(realmName))
        return false;

    const auto handler = reinterpret_cast<ScriptNativeFn>(_handler);
    const auto result = call.invoke(handler, "EngineSky::loadSkyDome", 0);
    const bool completed = result.has_value();
    const char* outcome = "loaded";
    if (!completed) {
        outcome = result.error() == ScriptCallError::Faulted ? "faulted" : "failed";
    }
    crabe::shared::Logger::getInstance().info("EngineSky: sky '{}' {}.", realmName, outcome);
    return completed;
}

} // namespace crabe::infrastructure
