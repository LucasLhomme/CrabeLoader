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

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <windows.h>

#include "domain/game_profile.hpp"
#include "infrastructure/diagnostics/crash_handler.hpp"
#include "infrastructure/hooking/memory.hpp"
#include "infrastructure/scripting/script_call.hpp"
#include "infrastructure/scripting/script_natives.hpp"
#include "shared/logger.hpp"

namespace {

    using crabe::infrastructure::script_natives::bytesAt;
    using GetRealmCrcFn = std::uint32_t(__stdcall*)(const char* realmName);
    using SetBlendAmountAllFn = void(__thiscall*)(void* realmMgr, std::uint32_t crc, float amount, float clampMax);

    constexpr const char* kNative = "RealmManager_LoadSkyDomeInZone";
    constexpr const char* kSymbol = "Script_RealmManager_LoadSkyDomeInZone";
    constexpr std::uintptr_t kFrameLoadOffset = 0x18;
    constexpr std::uintptr_t kPopCallOffset = 0x1E;
    constexpr std::uintptr_t kManagerLoadOffset = 0x23;

    constexpr std::uint8_t kPopStringPrologue[] = {
        0x8B, 0x51, 0x20, 0x8B, 0x02, 0x48, 0x89, 0x02, 0x8B, 0x49, 0x0C,
        0x8B, 0x11, 0x8B, 0x0A, 0x83, 0x3C, 0xC1, 0x02,
    };

    bool endsWithZipCaseInsensitive(const std::string& name)
    {
        if (name.size() < 4)
            return false;
        const std::size_t off = name.size() - 4;
        return name[off] == '.'
            && std::tolower(static_cast<unsigned char>(name[off + 1])) == 'z'
            && std::tolower(static_cast<unsigned char>(name[off + 2])) == 'i'
            && std::tolower(static_cast<unsigned char>(name[off + 3])) == 'p';
    }

    bool realmExistsInAssets(const std::string& realmName)
    {
        if (realmName.find("..") != std::string::npos)
            return false;

        char exePath[MAX_PATH] = {};
        if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) == 0)
            return true;

        const std::filesystem::path realmsDir = std::filesystem::path(exePath).parent_path() / "assets" / "realms";
        const DWORD dirAttrs = GetFileAttributesA(realmsDir.string().c_str());
        if (dirAttrs == INVALID_FILE_ATTRIBUTES || (dirAttrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
            return true;

        const std::string fileName = endsWithZipCaseInsensitive(realmName) ? realmName : (realmName + ".zip");
        const std::string candidate = (realmsDir / fileName).string();
        return GetFileAttributesA(candidate.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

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

    if (const crabe::domain::GameProfile* profile = crabe::domain::activeProfile()) {
        const std::uint32_t mgrRva = profile->engineSymbolRva("g_RealmManager");
        const std::uint32_t crcRva = profile->engineSymbolRva("RealmManager::GetRealmCrc");
        const std::uint32_t blendRva = profile->engineSymbolRva("RealmManager::SetBlendAmountAll");
        if (mgrRva != crabe::domain::kUnmeasured
            && crcRva != crabe::domain::kUnmeasured
            && blendRva != crabe::domain::kUnmeasured) {
            _realmMgrGlobal = base + mgrRva;
            _getRealmCrc = base + crcRva;
            _setBlendAmountAll = base + blendRva;
            logger.info("EngineSky: resolved RealmManager blend symbols (SetBlendAmountAll rva 0x{:X}).", blendRva);
        }
    }
}

bool EngineSky::loadSkyDome(const std::string& realmName)
{
    resolveOnce();
    if (!_handler || realmName.empty())
        return false;

    // RealmManager_LoadSkyDomeInZone unconditionally clears active realms before loading.
    // Validate via VFS-aware GetFileAttributesA first so missing names never leave a black sky.
    if (!realmExistsInAssets(realmName)) {
        crabe::shared::Logger::getInstance().warning(
            "EngineSky: realm '{}' not found in assets/realms; refusing to clear active sky.", realmName);
        return false;
    }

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

std::optional<std::uint32_t> EngineSky::getRealmCrc(const std::string& realmName)
{
    resolveOnce();
    if (!_getRealmCrc || realmName.empty())
        return std::nullopt;

    std::optional<std::uint32_t> crc;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            crc = reinterpret_cast<GetRealmCrcFn>(_getRealmCrc)(realmName.c_str());
        },
        "EngineSky::getRealmCrc");
    return completed ? crc : std::nullopt;
}

bool EngineSky::setBlendAmount(std::uint32_t realmCrc, float amount, float clampMax)
{
    resolveOnce();
    if (!_realmMgrGlobal || !_setBlendAmountAll || !std::isfinite(amount) || !std::isfinite(clampMax))
        return false;

    const float clampedMax = std::max(0.0f, clampMax);
    const float clampedAmount = std::clamp(amount, 0.0f, clampedMax);
    bool ok = false;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            if (!crabe::memory::isReadable(_realmMgrGlobal, sizeof(void*)))
                return;
            void* mgr = *reinterpret_cast<void* const*>(_realmMgrGlobal);
            if (!mgr)
                return;
            reinterpret_cast<SetBlendAmountAllFn>(_setBlendAmountAll)(mgr, realmCrc, clampedAmount, clampedMax);
            ok = true;
        },
        "EngineSky::setBlendAmount");
    return completed && ok;
}

} // namespace crabe::infrastructure
