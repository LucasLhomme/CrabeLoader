/*
** CrabeLoader
** File description:
** Implements the raw C functions the game Lua can call: logging, storage, window and input.
** No native touches window state directly; a window change is posted to the render thread.
** Exposes no ImGui here -- the widget bindings are src/presentation/render/imgui_bindings.cpp.
**
** Authors: @LucasLhomme
*/

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <windows.h>

#include "shared/build_info.hpp"
#include "shared/version.hpp"
#include "presentation/render/draw_buffer.hpp"
#include "presentation/render/imgui_bindings.hpp"
#include "presentation/input/dinput_hook.hpp"
#include "presentation/input/input_hook.hpp"
#include "presentation/input/input_remap.hpp"
#include "application/scripting/gateway.hpp"
#include "application/loader/loader.hpp"
#include "application/scripting/lua_runtime.hpp"
#include "application/plugins/plugin_api.hpp"
#include "infrastructure/runtime/asi_loader.hpp"
#include "infrastructure/scripting/lua_call.hpp"
#include "infrastructure/hooking/memory.hpp"
#include "infrastructure/hooking/code_cave.hpp"
#include "infrastructure/engine/engine_free_camera.hpp"
#include "infrastructure/engine/engine_gateway.hpp"
#include "infrastructure/engine/engine_actors.hpp"
#include "infrastructure/engine/engine_avatar.hpp"
#include "infrastructure/engine/engine_kinematics.hpp"
#include "infrastructure/engine/engine_lights.hpp"
#include "infrastructure/engine/engine_script_call.hpp"
#include "infrastructure/engine/engine_sky.hpp"
#include "infrastructure/hooking/message_hook.hpp"
#include "infrastructure/vfs/vfs_override_manager.hpp"
#include "presentation/render/render_hook.hpp"
#include "shared/logger.hpp"

namespace {

    using crabe::infrastructure::LuaCall;

    int pushBool(void* L, bool value)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;
        lua.pushBoolean(L, value);
        return 1;
    }

    template <typename T>
    int pushNum(void* L, T value)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;
        lua.pushNumber(L, static_cast<double>(value));
        return 1;
    }

    int pushStr(void* L, const std::string& value)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;
        lua.pushString(L, value);
        return 1;
    }

    int pushOptBool(void* L, const std::optional<bool>& value)
    {
        return value ? pushBool(L, *value) : 0;
    }

    template <typename T>
    int pushOptNum(void* L, const std::optional<T>& value)
    {
        return value ? pushNum(L, *value) : 0;
    }

    template <typename VecOpt>
    int pushOptVec3(void* L, const VecOpt& vecOpt)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport() || !vecOpt)
            return 0;
        lua.pushNumber(L, (*vecOpt)[0]);
        lua.pushNumber(L, (*vecOpt)[1]);
        lua.pushNumber(L, (*vecOpt)[2]);
        return 3;
    }

    template <typename Pos>
    Pos argPos3(void* L, int firstIdx)
    {
        LuaCall& lua = LuaCall::get();
        return Pos{
            static_cast<float>(lua.argToNumber(L, firstIdx, 0.0)),
            static_cast<float>(lua.argToNumber(L, firstIdx + 1, 0.0)),
            static_cast<float>(lua.argToNumber(L, firstIdx + 2, 0.0)),
        };
    }

    std::string argStrOrEmpty(void* L, int idx)
    {
        const char* raw = LuaCall::get().argToString(L, idx);
        return raw ? std::string(raw) : std::string{};
    }

    std::vector<uint8_t> parseHexBytes(const char* hexStr)
    {
        std::vector<uint8_t> bytes;
        if (!hexStr)
            return bytes;
        const char* p = hexStr;
        while (*p) {
            while (*p == ' ' || *p == '\t')
                ++p;
            if (!*p)
                break;
            char* next = nullptr;
            const unsigned long b = std::strtoul(p, &next, 16);
            if (next == p)
                break;
            bytes.push_back(static_cast<uint8_t>(b));
            p = next;
        }
        return bytes;
    }

    // No native exposes window/fullscreen state to Lua; window calls must
    // happen on the render thread, not here, hence just posting a request.
    int __cdecl nativeSetWindowMode(void* L)
    {
        const char* mode = LuaCall::get().argToString(L, 1);
        const bool borderless = mode && std::strcmp(mode, "borderless") == 0;
        crabe::presentation::RenderHook::get().requestWindowMode(
            borderless ? crabe::presentation::WindowMode::BorderlessWindowed
                       : crabe::presentation::WindowMode::Windowed);
        return 0;
    }

    // Returns the active window mode as a string: borderless or windowed.
    int __cdecl nativeGetWindowMode(void* L)
    {
        const bool borderless = crabe::presentation::RenderHook::get().getCurrentWindowMode()
            == crabe::presentation::WindowMode::BorderlessWindowed;
        return pushStr(L, borderless ? "borderless" : "windowed");
    }

    // Crabe._getRenderResolutionNative() -> width, height of the back buffer, or nothing
    // before the first frame.
    int __cdecl nativeGetRenderResolution(void* L)
    {
        LuaCall& lua = LuaCall::get();
        UINT width = 0;
        UINT height = 0;
        if (!lua.hasReturnSupport() || !crabe::presentation::RenderHook::get().getRenderResolution(width, height))
            return 0;
        lua.pushNumber(L, static_cast<double>(width));
        lua.pushNumber(L, static_cast<double>(height));
        return 2;
    }

    // Crabe._setFrameLimitNative(fps) -> caps the frame rate (0 = unlimited) and saves it.
    int __cdecl nativeSetFrameLimit(void* L)
    {
        const double fps = LuaCall::get().argToNumber(L, 1);
        crabe::presentation::RenderHook::get().setFrameLimit(
            fps > 0.0 ? static_cast<std::uint32_t>(fps) : 0u, true);
        return 0;
    }

    // Crabe._getFrameLimitNative() -> the current cap, 0 when unlimited.
    int __cdecl nativeGetFrameLimit(void* L)
    {
        return pushNum(L, crabe::presentation::RenderHook::get().getFrameLimit());
    }

    // Crabe._getRenderFpsNative() -> frames presented per second, as measured at Present.
    int __cdecl nativeGetRenderFps(void* L)
    {
        return pushNum(L, crabe::presentation::RenderHook::get().getRenderFps());
    }

    // Crabe._setCapturedKeys(vk, ...) -> swallows those keys before the game
    // sees them. Called with no arguments, it releases every captured key.
    int __cdecl nativeSetCapturedKeys(void* L)
    {
        LuaCall& lua = LuaCall::get();
        std::vector<int> keys;
        const int top = lua.getTop(L);
        for (int index = 1; index <= top; ++index) {
            const int virtualKey = static_cast<int>(lua.argToNumber(L, index, 0.0));
            if (virtualKey > 0 && virtualKey < 256)
                keys.push_back(virtualKey);
        }
        crabe::application::Loader::get().setCapturedKeys(std::move(keys));
        return 0;
    }

    // Crabe._findGameNative(name) -> address, or nil.
    int __cdecl nativeFindGameNative(void* L)
    {
        const char* name = LuaCall::get().argToString(L, 1);
        const uintptr_t address = name ? crabe::memory::findRegisteredFunction(name) : 0;
        return address ? pushNum(L, address) : 0;
    }

    // Crabe._moduleBase() -> base address of the game image
    int __cdecl nativeModuleBase(void* L)
    {
        return pushNum(L, reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    }

    // Crabe._engineFreeCamera(playerId, skipNoControl) -> true/false (now on/off), or nil.
    int __cdecl nativeEngineFreeCamera(void* L)
    {
        LuaCall& lua = LuaCall::get();
        return pushOptBool(L, crabe::infrastructure::EngineFreeCamera::get().toggle(
                                  static_cast<int>(lua.argToNumber(L, 1, 0.0)), lua.argToBoolean(L, 2)));
    }

    // Crabe._loadSkyDome(realmName) -> true when loaded.
    int __cdecl nativeLoadSkyDome(void* L)
    {
        return pushBool(L, crabe::infrastructure::EngineSky::get().loadSkyDome(argStrOrEmpty(L, 1)));
    }

    // Crabe._skyGetRealmCrc(realmName) -> numeric CRC of the sky realm, or nil.
    int __cdecl nativeSkyGetRealmCrc(void* L)
    {
        return pushOptNum(L, crabe::infrastructure::EngineSky::get().getRealmCrc(argStrOrEmpty(L, 1)));
    }

    // Crabe._skySetBlendAmount(crc, amount, clampMax) -> true when applied.
    int __cdecl nativeSkySetBlendAmount(void* L)
    {
        LuaCall& lua = LuaCall::get();
        return pushBool(L, crabe::infrastructure::EngineSky::get().setBlendAmount(
                               static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0)),
                               static_cast<float>(lua.argToNumber(L, 2, 0.0)),
                               static_cast<float>(lua.argToNumber(L, 3, 1.0))));
    }

    // Crabe._lightSetIntensity(nodeName, intensity) -> true when updated.
    int __cdecl nativeLightSetIntensity(void* L)
    {
        return pushBool(L, crabe::infrastructure::EngineLights::get().setIntensity(
                               argStrOrEmpty(L, 1), static_cast<float>(LuaCall::get().argToNumber(L, 2, 0.0))));
    }

    // Crabe._lightSetColor(nodeName, r, g, b, isLinear) -> true when updated.
    int __cdecl nativeLightSetColor(void* L)
    {
        LuaCall& lua = LuaCall::get();
        return pushBool(L, crabe::infrastructure::EngineLights::get().setColor(
                               argStrOrEmpty(L, 1),
                               static_cast<float>(lua.argToNumber(L, 2, 1.0)),
                               static_cast<float>(lua.argToNumber(L, 3, 1.0)),
                               static_cast<float>(lua.argToNumber(L, 4, 1.0)),
                               lua.argToBoolean(L, 5, false)));
    }

    // Crabe._lightSetFalloffRadius(nodeName, radius) -> true when updated.
    int __cdecl nativeLightSetFalloffRadius(void* L)
    {
        return pushBool(L, crabe::infrastructure::EngineLights::get().setFalloffRadius(
                               argStrOrEmpty(L, 1), static_cast<float>(LuaCall::get().argToNumber(L, 2, 0.0))));
    }

    // Crabe._lightGetInfo(nodeName, asLinear) -> intensity, r, g, b, falloff, vtableRva, or nil.
    int __cdecl nativeLightGetInfo(void* L)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;
        const auto info = crabe::infrastructure::EngineLights::get().getLightInfo(
            argStrOrEmpty(L, 1), lua.argToBoolean(L, 2, false));
        if (!info)
            return 0;

        for (const double v : { static_cast<double>(info->intensity), static_cast<double>(info->r),
                                static_cast<double>(info->g), static_cast<double>(info->b),
                                static_cast<double>(info->falloffRadius), static_cast<double>(info->vtableRva) }) {
            lua.pushNumber(L, v);
        }
        return 6;
    }

    // Crabe._lightSetGroupIntensity(pattern, intensity) -> number of lights changed.
    int __cdecl nativeLightSetGroupIntensity(void* L)
    {
        return pushNum(L, crabe::infrastructure::EngineLights::get().setGroupIntensity(
                              argStrOrEmpty(L, 1), static_cast<float>(LuaCall::get().argToNumber(L, 2, 0.0))));
    }

    // Crabe._lightSetGroupColor(pattern, r, g, b, isLinear) -> number of lights changed.
    int __cdecl nativeLightSetGroupColor(void* L)
    {
        LuaCall& lua = LuaCall::get();
        return pushNum(L, crabe::infrastructure::EngineLights::get().setGroupColor(
                              argStrOrEmpty(L, 1),
                              static_cast<float>(lua.argToNumber(L, 2, 1.0)),
                              static_cast<float>(lua.argToNumber(L, 3, 1.0)),
                              static_cast<float>(lua.argToNumber(L, 4, 1.0)),
                              lua.argToBoolean(L, 5, false)));
    }

    // Crabe._lightSetGroupFalloffRadius(pattern, radius) -> number of lights changed.
    int __cdecl nativeLightSetGroupFalloffRadius(void* L)
    {
        return pushNum(L, crabe::infrastructure::EngineLights::get().setGroupFalloffRadius(
                              argStrOrEmpty(L, 1), static_cast<float>(LuaCall::get().argToNumber(L, 2, 0.0))));
    }

    // Crabe._lightSetBehaviorLevel(behaviorIndex, level) -> true when updated.
    int __cdecl nativeLightSetBehaviorLevel(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const double rawIndex = lua.argToNumber(L, 1, -1.0);
        if (!std::isfinite(rawIndex) || rawIndex < 0.0)
            return pushBool(L, false);
        return pushBool(L, crabe::infrastructure::EngineLights::get().setBehaviorLevel(
                               static_cast<std::uint32_t>(rawIndex),
                               static_cast<int>(lua.argToNumber(L, 2, 0.0))));
    }

    // Crabe._engineFreeCameraActive(playerId) -> true/false, or nil.
    int __cdecl nativeEngineFreeCameraActive(void* L)
    {
        return pushOptBool(L, crabe::infrastructure::EngineFreeCamera::get().isActive(
                                  static_cast<int>(LuaCall::get().argToNumber(L, 1, 0.0))));
    }

    // Crabe._engineSceneGeneration() -> camera scene rebuild counter.
    int __cdecl nativeEngineSceneGeneration(void* L)
    {
        return pushNum(L, crabe::infrastructure::EngineFreeCamera::get().sceneGeneration());
    }

    // Crabe._cameraEye(playerId) -> x, y, z, or nothing.
    int __cdecl nativeCameraEye(void* L)
    {
        return pushOptVec3(L, crabe::infrastructure::EngineKinematics::get().cameraEye(
                                  static_cast<int>(LuaCall::get().argToNumber(L, 1, 0.0))));
    }

    // Crabe._worldToScreen(x, y, z, width, height, playerId) -> sx, sy, visible, depth, or nil.
    int __cdecl nativeWorldToScreen(void* L)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;

        const auto world = argPos3<crabe::infrastructure::EngineKinematics::Position>(L, 1);
        const auto width = static_cast<float>(lua.argToNumber(L, 4, 1.0));
        const auto height = static_cast<float>(lua.argToNumber(L, 5, 1.0));
        const int playerId = static_cast<int>(lua.argToNumber(L, 6, 0.0));

        float displayW = 0.0f;
        float displayH = 0.0f;
        crabe::presentation::DrawBuffer::get().displaySize(displayW, displayH);
        const float aspectX = (displayW > 0.0f && displayH > 0.0f)
            ? (displayH / displayW)
            : ((width > 0.0f && height > 0.0f) ? (height / width) : 1.0f);

        const auto projected =
            crabe::infrastructure::EngineKinematics::get().worldToScreen(world, width, height, playerId, aspectX);
        if (!projected)
            return 0;

        lua.pushNumber(L, static_cast<double>(projected->x));
        lua.pushNumber(L, static_cast<double>(projected->y));
        lua.pushBoolean(L, projected->visible);
        lua.pushNumber(L, static_cast<double>(projected->depth));
        return 4;
    }

    // Crabe._actorPosition(actorHandle) -> x, y, z, or nothing.
    int __cdecl nativeActorPosition(void* L)
    {
        return pushOptVec3(L, crabe::infrastructure::EngineKinematics::get().actorPosition(
                                  static_cast<std::uint32_t>(LuaCall::get().argToNumber(L, 1, 0.0))));
    }

    // Crabe._actorCreate(parameters, x, y, z, heading) -> handle, or nothing.
    int __cdecl nativeActorCreate(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const char* parameters = lua.argToString(L, 1);
        if (!parameters)
            return 0;
        const std::uint32_t handle = crabe::infrastructure::EngineActors::get().createActor(
            parameters, argPos3<crabe::infrastructure::EngineActors::Position>(L, 2),
            static_cast<float>(lua.argToNumber(L, 5, 0.0)));
        return handle ? pushNum(L, handle) : 0;
    }

    // Crabe._actorSetState(actorHandle, stateName, on) -> bool.
    int __cdecl nativeActorSetState(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        const char* state = lua.argToString(L, 2);
        const bool on = lua.argToBoolean(L, 3, true);
        return pushBool(L, state && crabe::infrastructure::EngineActors::get().setActorState(handle, state, on));
    }

    // Crabe._actorTestState(actorHandle, stateName) -> bool, or nothing.
    int __cdecl nativeActorTestState(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        const char* state = lua.argToString(L, 2);
        return state ? pushOptBool(L, crabe::infrastructure::EngineActors::get().testActorState(handle, state)) : 0;
    }

    // Crabe._actorDismount(actorHandle) -> bool.
    int __cdecl nativeActorDismount(void* L)
    {
        return pushBool(L, crabe::infrastructure::EngineActors::get().dismountActor(
                               static_cast<std::uint32_t>(LuaCall::get().argToNumber(L, 1, 0.0))));
    }

    // Crabe._avatarSetLevel(playerId, characterId, level) -> reported level, or nothing.
    int __cdecl nativeAvatarSetLevel(void* L)
    {
        LuaCall& lua = LuaCall::get();
        return pushOptNum(L, crabe::infrastructure::EngineAvatar::get().setAvatarLevel(
                                 static_cast<int>(lua.argToNumber(L, 1, 0.0)),
                                 static_cast<std::uint32_t>(lua.argToNumber(L, 2, 0.0)),
                                 static_cast<int>(lua.argToNumber(L, 3, -1.0))));
    }

    // Crabe._actorSetSpeedScale(actorHandle, factor) -> bool.
    int __cdecl nativeActorSetSpeedScale(void* L)
    {
        LuaCall& lua = LuaCall::get();
        return pushBool(L, crabe::infrastructure::EngineActors::get().setMoveSpeedScale(
                               static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0)),
                               static_cast<float>(lua.argToNumber(L, 2, 1.0))));
    }

    // Crabe._actorSpeedScale(actorHandle) -> speed multiplier, or nothing.
    int __cdecl nativeActorSpeedScale(void* L)
    {
        return pushOptNum(L, crabe::infrastructure::EngineActors::get().moveSpeedScale(
                                 static_cast<std::uint32_t>(LuaCall::get().argToNumber(L, 1, 0.0))));
    }

    // Crabe._damageRadius(x, y, z, radius, damage, damageType, exceptActorHandle) -> bool.
    int __cdecl nativeDamageRadius(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const auto center = argPos3<crabe::infrastructure::EngineActors::Position>(L, 1);
        const auto radius = static_cast<float>(lua.argToNumber(L, 4, 0.0));
        const auto damage = static_cast<float>(lua.argToNumber(L, 5, 0.0));
        const char* damageType = lua.argToString(L, 6);
        const auto spared = static_cast<std::uint32_t>(lua.argToNumber(L, 7, 0.0));
        return pushBool(L, damageType && crabe::infrastructure::EngineActors::get().damageRadius(
                                             center, radius, damage, damageType, spared));
    }

    // Crabe._actorPlace(actorHandle, x, y, z) -> bool.
    int __cdecl nativeActorPlace(void* L)
    {
        return pushBool(L, crabe::infrastructure::EngineKinematics::get().placeActor(
                               static_cast<std::uint32_t>(LuaCall::get().argToNumber(L, 1, 0.0)),
                               argPos3<crabe::infrastructure::EngineKinematics::Position>(L, 2)));
    }

    // Crabe._vfsGetOverrideCount() -> number of registered file overrides.
    int __cdecl nativeVfsGetOverrideCount(void* L)
    {
        return pushNum(L, crabe::infrastructure::VfsOverrideManager::get().getOverrideCount());
    }

    // Crabe._vfsResolve(virtualPath) -> resolved physical path or nil.
    int __cdecl nativeVfsResolve(void* L)
    {
        const char* path = LuaCall::get().argToString(L, 1);
        std::filesystem::path resolved;
        if (!path || !crabe::infrastructure::VfsOverrideManager::get().resolve(path, resolved))
            return 0;
        return pushStr(L, resolved.string());
    }

    // Crabe._asiReport() -> one string, a "file\tsource\tstatus\tdetail\n" line per .asi plugin found.
    int __cdecl nativeAsiReport(void* L)
    {
        if (!LuaCall::get().hasReturnSupport())
            return 0;

        const crabe::infrastructure::AsiLoader& loader = crabe::infrastructure::AsiLoader::get();
        const std::filesystem::path root = loader.gameRoot();
        std::string out;
        for (const crabe::infrastructure::AsiLoadRecord& record : loader.records()) {
            std::error_code error;
            std::filesystem::path shown = std::filesystem::relative(record.path, root, error);
            if (error || shown.empty() || shown.native().starts_with(L".."))
                shown = record.path;
            const std::u8string file = shown.generic_u8string();
            out.append(file.begin(), file.end());
            out += std::format("\t{}\t{}\t{}\n", record.source,
                               crabe::infrastructure::asiStatusName(record.status), record.detail);
        }
        return pushStr(L, out);
    }

    // Crabe._pluginGetValue / Crabe._pluginTakeValue.
    template <bool RequireNonEmpty, bool Take>
    int __cdecl nativePluginReadValue(void* L)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;

        const char* key = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        const bool valid = RequireNonEmpty ? (key && *key) : (key != nullptr);
        const std::optional<std::string> value = valid
            ? (Take ? crabe::application::PluginApi::get().takeValue(key)
                    : crabe::application::PluginApi::get().value(key))
            : std::nullopt;
        if (value)
            lua.pushString(L, *value);
        else
            lua.pushNil(L);
        return 1;
    }

    // Crabe._pluginSetValue(key, value) shares value with native plugins; a nil value erases the key.
    int __cdecl nativePluginSetValue(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const char* key = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        if (!key || !*key)
            return 0;
        const char* value = lua.getTop(L) >= 2 ? lua.argToString(L, 2) : nullptr;
        crabe::application::PluginApi::get().setValue(
            key, value ? std::optional<std::string>(value) : std::nullopt);
        return 0;
    }

    // Crabe._pluginEmitEvent(eventName, payload) dispatches a Lua-originated lifecycle event to native plugins.
    int __cdecl nativePluginEmitEvent(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const char* eventName = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        if (!eventName || !*eventName)
            return 0;
        const char* payload = lua.getTop(L) >= 2 ? lua.argToString(L, 2) : nullptr;
        crabe::application::PluginApi::get().dispatchEvent(eventName, payload ? payload : "");
        return 0;
    }

    // Crabe._vfsList([prefix]) -> tab-separated virtualPath and originMod lines.
    int __cdecl nativeVfsList(void* L)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;

        const char* rawPrefix = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        const std::string prefix = rawPrefix
            ? crabe::infrastructure::VfsOverrideManager::normalizeVirtualPath(rawPrefix)
            : std::string{};

        std::string out;
        for (const auto& [virtualPath, entry] :
             crabe::infrastructure::VfsOverrideManager::get().getActiveOverrides()) {
            if (virtualPath.starts_with(prefix))
                out += std::format("{}\t{}\n", virtualPath, entry.originMod);
        }
        return pushStr(L, out);
    }

    // Crabe._vfsGetStats() -> totalOverrides, totalResolutions, totalHits.
    int __cdecl nativeVfsGetStats(void* L)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;
        const auto stats = crabe::infrastructure::VfsOverrideManager::get().getStats();
        lua.pushNumber(L, static_cast<double>(stats.totalOverrides));
        lua.pushNumber(L, static_cast<double>(stats.totalResolutions));
        lua.pushNumber(L, static_cast<double>(stats.totalHits));
        return 3;
    }

    // Crabe._vfsLastRedirected() -> path of most recently redirected asset.
    int __cdecl nativeVfsLastRedirected(void* L)
    {
        return pushStr(L, crabe::infrastructure::VfsOverrideManager::get().getLastRedirectedFile());
    }

    // Crabe._inputReport() -> which XInput slots and DirectInput devices the game has polled so far.
    int __cdecl nativeInputReport(void* L)
    {
        return pushStr(L, crabe::presentation::InputHook::get().report() + " | "
                              + crabe::presentation::DirectInputHook::get().report());
    }

    // Crabe._messageWatch(substring)
    int __cdecl nativeMessageWatch(void* L)
    {
        if (const char* substring = LuaCall::get().argToString(L, 1))
            crabe::infrastructure::MessageHook::get().watch(substring);
        return 0;
    }

    // Crabe._messageReport() -> "name(a,b) | name(a,b) | ...", oldest first.
    int __cdecl nativeMessageReport(void* L)
    {
        return pushStr(L, crabe::infrastructure::MessageHook::get().report());
    }

    int __cdecl nativeMessageClear(void* L)
    {
        (void)L;
        crabe::infrastructure::MessageHook::get().clear();
        return 0;
    }

    // Crabe._patternScan("55 8B EC ...") -> address, or nil
    int __cdecl nativePatternScan(void* L)
    {
        const char* pattern = LuaCall::get().argToString(L, 1);
        const uintptr_t address = pattern ? crabe::memory::patternScan(pattern) : 0;
        return address ? pushNum(L, address) : 0;
    }

    // Crabe._patchBytes(addr, "90 90 ...") -> bool
    int __cdecl nativePatchBytes(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        const std::vector<uint8_t> bytes = parseHexBytes(lua.argToString(L, 2));
        const bool ok = addr != 0 && !bytes.empty()
            && crabe::infrastructure::CodeCave::patchBytes(addr, bytes.data(), bytes.size());
        return pushBool(L, ok);
    }

    // Copies size bytes from addr into out, returning false if an access fault occurs.
    bool tryReadMemory(uintptr_t addr, void* out, size_t size) noexcept
    {
        __try {
            std::memcpy(out, reinterpret_cast<const void*>(addr), size);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    // Crabe._readFloat / Crabe._readU32
    template <typename T>
    int __cdecl nativeReadScalar(void* L)
    {
        LuaCall& lua = LuaCall::get();
        if (!lua.hasReturnSupport())
            return 0;
        const auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        T val{};
        if (!addr || !crabe::memory::isReadable(addr, sizeof(T)) || !tryReadMemory(addr, &val, sizeof(T)))
            return 0;
        lua.pushNumber(L, static_cast<double>(val));
        return 1;
    }

    // Crabe._writeFloat / Crabe._writeU32
    template <typename T>
    int __cdecl nativeWriteScalar(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        const auto val = static_cast<T>(lua.argToNumber(L, 2));
        return pushBool(L, addr != 0 && crabe::infrastructure::CodeCave::patchBytes(addr, &val, sizeof(T)));
    }

    // Crabe._sharedBlock(name, size) -> address of a zeroed block that survives hot reloads, or nil
    int __cdecl nativeSharedBlock(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const char* name = lua.argToString(L, 1);
        const uintptr_t address = name
            ? crabe::infrastructure::acquireSharedBlock(name, static_cast<size_t>(lua.argToNumber(L, 2)))
            : 0;
        return address ? pushNum(L, address) : 0;
    }

    // Crabe._installCodeCave(addr, "90 90 ...", [stolenLength = 0]) -> bool
    int __cdecl nativeInstallCodeCave(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        const std::vector<uint8_t> body = parseHexBytes(lua.argToString(L, 2));
        const auto stolenLength = static_cast<size_t>(lua.argToNumber(L, 3));
        if (!addr || body.empty())
            return pushBool(L, false);

        auto cave = std::make_unique<crabe::infrastructure::CodeCave>();
        const bool ok = cave->install(addr, body, stolenLength);
        if (ok)
            cave.release();
        return pushBool(L, ok);
    }

    using LoaderRuleFn = void (crabe::application::Loader::*)(std::string, std::string, std::string);

    template <LoaderRuleFn Method>
    int __cdecl nativeRegisterRule(void* L)
    {
        LuaCall& lua = LuaCall::get();
        const char* key = lua.argToString(L, 1);
        const char* source = lua.argToString(L, 2);
        if (key && source)
            (crabe::application::Loader::get().*Method)(key, source, {});
        return 0;
    }

    // Crabe._clearLoadOverrides()
    int __cdecl nativeClearLoadOverrides(void* L)
    {
        (void)L;
        crabe::application::Loader::get().clearLoadOverrides();
        return 0;
    }

    // Saves string content to <GameRoot>/storage/<relPath>.
    int __cdecl nativeStorageSave(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* relPath = lua.argToString(L, 1);
        const char* content = lua.argToString(L, 2);
        if (!relPath) {
            lua.pushBoolean(L, false);
            return 1;
        }

        std::filesystem::path storageDir = std::filesystem::current_path() / "storage";
        std::filesystem::path fullPath = storageDir / relPath;
        std::error_code ec;
        std::filesystem::create_directories(fullPath.parent_path(), ec);

        std::ofstream stream(fullPath, std::ios::out | std::ios::trunc | std::ios::binary);
        if (!stream.is_open()) {
            lua.pushBoolean(L, false);
            return 1;
        }

        if (content) stream << content;
        stream.close();
        lua.pushBoolean(L, true);
        return 1;
    }

    // Reads string content from <GameRoot>/storage/<relPath>.
    int __cdecl nativeStorageLoad(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* relPath = lua.argToString(L, 1);
        if (!relPath) {
            lua.pushNil(L);
            return 1;
        }

        std::filesystem::path storageDir = std::filesystem::current_path() / "storage";
        std::filesystem::path fullPath = storageDir / relPath;
        if (!std::filesystem::exists(fullPath)) {
            lua.pushNil(L);
            return 1;
        }

        std::ifstream stream(fullPath, std::ios::in | std::ios::binary);
        if (!stream.is_open()) {
            lua.pushNil(L);
            return 1;
        }

        std::string content((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        lua.pushString(L, content);
        return 1;
    }

    // Appends a log entry to <GameRoot>/logs/mods/<modName>.log.
    int __cdecl nativeFileLog(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* modName = lua.argToString(L, 1);
        const char* level = lua.argToString(L, 2);
        const char* message = lua.argToString(L, 3);
        if (!modName || !message) return 0;

        std::filesystem::path logDir = std::filesystem::current_path() / "logs" / "mods";
        std::error_code ec;
        std::filesystem::create_directories(logDir, ec);

        std::filesystem::path logFile = logDir / (std::string(modName) + ".log");
        std::ofstream stream(logFile, std::ios::app);
        if (stream.is_open()) {
            stream << std::format("[{}] [{}] {}\n",
                                  crabe::shared::Logger::getInstance().getCurrentTime(),
                                  level ? level : "INFO",
                                  message);
        }
        return 0;
    }

    // Crabe._allocateSku(name) -> deterministic string sku inside mod range
    int __cdecl nativeAllocateSku(void* L)
    {
        const char* name = LuaCall::get().argToString(L, 1);
        return name ? pushStr(L, crabe::application::gateway::allocateSku(name)) : 0;
    }

    // Hex text of a tag UID, the way UIDs travel to Lua: 7 bytes do not fit a Lua number exactly.
    std::string uidToHex(std::uint64_t uid)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%014llx", static_cast<unsigned long long>(uid));
        return text;
    }

    // Tag UID from its hex text. Zero for anything that is not plain hex.
    std::uint64_t uidFromHex(const char* text)
    {
        if (!text || !*text) return 0;
        char* end = nullptr;
        const unsigned long long uid = std::strtoull(text, &end, 16);
        return end && *end == '\0' ? uid : 0;
    }

    // Hex text of the 8 skill bytes, as stored on a tag.
    std::string skillBitsToHex(const std::array<std::uint8_t, 8>& bits)
    {
        char text[17];
        for (std::size_t i = 0; i < bits.size(); ++i)
            std::snprintf(text + 2 * i, 3, "%02x", bits[i]);
        return text;
    }

    // The 8 skill bytes from exactly 16 hex digits. std::nullopt for anything else.
    std::optional<std::array<std::uint8_t, 8>> skillBitsFromHex(const char* text)
    {
        if (!text || std::strlen(text) != 16) return std::nullopt;
        std::array<std::uint8_t, 8> bits{};
        for (std::size_t i = 0; i < bits.size(); ++i) {
            const char pair[3] = { text[2 * i], text[2 * i + 1], '\0' };
            char* end = nullptr;
            const unsigned long value = std::strtoul(pair, &end, 16);
            if (!end || *end != '\0') return std::nullopt;
            bits[i] = static_cast<std::uint8_t>(value);
        }
        return bits;
    }

    // Crabe._gatewayAddTag(uidHex, characterId, antenna, watch, experience, level, lastPlayed, action,
    // owner [, skillBitsHex]) -> bool. Adds a tag to the engine's own figure registry, as a reader would.
    // With watch, the game's writes to it come back through _gatewayPollWrite; game thread only.
    int __cdecl nativeGatewayAddTag(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const std::uint64_t uid = uidFromHex(lua.argToString(L, 1));
        const auto characterId = static_cast<std::uint32_t>(lua.argToNumber(L, 2, 0.0));
        const auto antenna = static_cast<std::uint8_t>(lua.argToNumber(L, 3, 0.0));
        const bool watch = lua.argToBoolean(L, 4);
        crabe::infrastructure::EngineGateway::TagData data;
        data.experience = static_cast<std::uint32_t>(lua.argToNumber(L, 5, 0.0));
        data.level = static_cast<std::uint8_t>(lua.argToNumber(L, 6, 0.0));
        data.lastPlayed = static_cast<std::uint32_t>(lua.argToNumber(L, 7, 0.0));
        data.action = static_cast<std::uint8_t>(lua.argToNumber(L, 8, 0.0));
        data.owner = static_cast<std::uint8_t>(lua.argToNumber(L, 9, 0.0));
        data.progression = skillBitsFromHex(lua.argToString(L, 10));

        const bool added = uid != 0 && characterId != 0 &&
                           crabe::infrastructure::EngineGateway::get().addTag(uid, characterId, antenna, data, watch);
        return pushBool(L, added);
    }

    // Crabe._gatewayRemoveTag(uidHex) -> bool. Removes a tag from the engine's registry; game thread only.
    int __cdecl nativeGatewayRemoveTag(void* L)
    {
        const std::uint64_t uid = uidFromHex(LuaCall::get().argToString(L, 1));
        return pushBool(L, uid != 0 && crabe::infrastructure::EngineGateway::get().removeTag(uid));
    }

    // Crabe._gatewayVirtualAvatar() -> character id of the virtual reader's avatar tag, 0 when none.
    int __cdecl nativeGatewayVirtualAvatar(void* L)
    {
        return pushOptNum(L, crabe::infrastructure::EngineGateway::get().virtualAvatarTag());
    }

    // Crabe._gatewayPollWrite() -> uidHex, field, value, or nothing when the queue is empty.
    // The oldest write the game made to a watched tag; value is a number, or skill hex for progression.
    int __cdecl nativeGatewayPollWrite(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;
        const auto write = crabe::infrastructure::EngineGateway::get().pollWrite();
        if (!write) return 0;

        using Field = crabe::infrastructure::EngineGateway::Field;
        lua.pushString(L, uidToHex(write->uid));
        lua.pushString(L, crabe::infrastructure::EngineGateway::fieldName(write->field));
        if (write->field == Field::Progression)
            lua.pushString(L, skillBitsToHex(write->progression));
        else
            lua.pushNumber(L, static_cast<double>(write->value));
        return 3;
    }


    int invokeScriptNative(void* L, int nameIndex, std::uint32_t ownerHandle)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        using crabe::infrastructure::EngineScriptCall;
        const char* name = lua.argToString(L, nameIndex);
        if (!name || !lua.hasReturnSupport()) return 0;

        std::vector<EngineScriptCall::Value> args;
        const int top = lua.getTop(L);
        for (int i = nameIndex + 1; i <= top; ++i) {
            EngineScriptCall::Value value;
            if (lua.isNumber(L, i)) {
                const double number = lua.argToNumber(L, i);
                const double integral = static_cast<double>(static_cast<std::int64_t>(number));
                if (integral == number && number >= -2147483648.0 && number <= 4294967295.0) {
                    value.type = EngineScriptCall::Type::Int;
                    value.bits = static_cast<std::uint32_t>(static_cast<std::int64_t>(number));
                } else {
                    const float single = static_cast<float>(number);
                    value.type = EngineScriptCall::Type::Float;
                    std::memcpy(&value.bits, &single, sizeof(single));
                }
            } else if (const char* text = lua.argToString(L, i)) {
                value.type = EngineScriptCall::Type::String;
                value.bits = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(text));
            } else {
                value.type = EngineScriptCall::Type::Int;
                value.bits = lua.argToBoolean(L, i) ? 1u : 0u;
            }
            args.push_back(value);
        }

        std::vector<EngineScriptCall::Value> results;
        const bool ok = EngineScriptCall::get().call(name, args, results, ownerHandle);
        lua.pushBoolean(L, ok);
        for (const EngineScriptCall::Value& value : results) {
            switch (value.type) {
            case EngineScriptCall::Type::Float: {
                float single = 0.0f;
                std::memcpy(&single, &value.bits, sizeof(single));
                lua.pushNumber(L, static_cast<double>(single));
                break;
            }
            case EngineScriptCall::Type::String: {
                const auto* text = reinterpret_cast<const char*>(static_cast<std::uintptr_t>(value.bits));
                if (text && crabe::memory::isReadable(value.bits, 1))
                    lua.pushString(L, text);
                else
                    lua.pushNil(L);
                break;
            }
            case EngineScriptCall::Type::Handle:
                lua.pushNumber(L, static_cast<double>(value.bits));
                break;
            default:
                lua.pushNumber(L, static_cast<double>(static_cast<std::int32_t>(value.bits)));
                break;
            }
        }
        return 1 + static_cast<int>(results.size());
    }

    // Crabe._callNative(name, ...) -> ok, results...
    int __cdecl nativeCallNative(void* L)
    {
        return invokeScriptNative(L, 1, 0);
    }

    // Crabe._callNativeForActor(ownerHandle, name, ...) -> ok, results...
    // Sets ScriptFrame+0x34 to ownerHandle before calling actor-scoped Script VM natives.
    int __cdecl nativeCallNativeForActor(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const double raw = lua.argToNumber(L, 1, 0.0);
        const auto ownerHandle = static_cast<std::uint32_t>(static_cast<std::int64_t>(raw));
        return invokeScriptNative(L, 2, ownerHandle);
    }
} // namespace

// Registers all Crabe native C functions into the game Lua state.
bool crabe::lua_runtime::registerNatives(void* L)
{
    struct Entry {
        const char* name;
        crabe::infrastructure::LuaCall::t_lua_cfunction fn;
    };

    static constexpr Entry kNatives[] = {
        { "_setWindowModeNative",   &nativeSetWindowMode },
        { "_getWindowModeNative",   &nativeGetWindowMode },
        { "_getRenderResolutionNative", &nativeGetRenderResolution },
        { "_setFrameLimitNative",   &nativeSetFrameLimit },
        { "_getFrameLimitNative",   &nativeGetFrameLimit },
        { "_getRenderFpsNative",    &nativeGetRenderFps },
        { "_findGameNative",        &nativeFindGameNative },
        { "_moduleBase",            &nativeModuleBase },
        { "_engineFreeCamera",      &nativeEngineFreeCamera },
        { "_loadSkyDome",           &nativeLoadSkyDome },
        { "_skyGetRealmCrc",        &nativeSkyGetRealmCrc },
        { "_skySetBlendAmount",     &nativeSkySetBlendAmount },
        { "_lightSetIntensity",     &nativeLightSetIntensity },
        { "_lightSetColor",         &nativeLightSetColor },
        { "_lightSetFalloffRadius", &nativeLightSetFalloffRadius },
        { "_lightGetInfo",          &nativeLightGetInfo },
        { "_lightSetGroupIntensity",     &nativeLightSetGroupIntensity },
        { "_lightSetGroupColor",         &nativeLightSetGroupColor },
        { "_lightSetGroupFalloffRadius", &nativeLightSetGroupFalloffRadius },
        { "_lightSetBehaviorLevel",      &nativeLightSetBehaviorLevel },
        { "_callNative",            &nativeCallNative },
        { "_callNativeForActor",    &nativeCallNativeForActor },
        { "_engineFreeCameraActive", &nativeEngineFreeCameraActive },
        { "_engineSceneGeneration", &nativeEngineSceneGeneration },
        { "_cameraEye",             &nativeCameraEye },
        { "_worldToScreen",         &nativeWorldToScreen },
        { "_actorPlace",            &nativeActorPlace },
        { "_actorPosition",         &nativeActorPosition },
        { "_actorCreate",           &nativeActorCreate },
        { "_actorSetState",         &nativeActorSetState },
        { "_actorTestState",        &nativeActorTestState },
        { "_actorDismount",         &nativeActorDismount },
        { "_avatarSetLevel",        &nativeAvatarSetLevel },
        { "_actorSetSpeedScale",    &nativeActorSetSpeedScale },
        { "_actorSpeedScale",       &nativeActorSpeedScale },
        { "_damageRadius",          &nativeDamageRadius },
        { "_inputReport",           &nativeInputReport },
        { "_keyDown",               &crabe::input_natives::keyDown },
        { "_padState",              &crabe::input_natives::padState },
        { "_setPadCaptured",        &crabe::input_natives::setPadCaptured },
        { "_setDirectInputCaptured", &crabe::input_natives::setDirectInputCaptured },
        { "_inputRemap",            &crabe::input_natives::remapSet },
        { "_inputRemapClear",       &crabe::input_natives::remapClear },
        { "_inputStatus",           &crabe::input_natives::inputStatus },
        { "_keyScanCode",           &crabe::input_natives::keyScanCode },
        { "_mouseWheel",            &crabe::input_natives::mouseWheel },
        { "_keyName",               &crabe::input_natives::keyName },
        { "_setCapturedKeys",       &nativeSetCapturedKeys },
        { "_messageWatch",          &nativeMessageWatch },
        { "_messageReport",         &nativeMessageReport },
        { "_messageClear",          &nativeMessageClear },
        { "_patternScan",           &nativePatternScan },
        { "_patchBytes",            &nativePatchBytes },
        { "_readFloat",             &nativeReadScalar<float> },
        { "_writeFloat",            &nativeWriteScalar<float> },
        { "_readU32",               &nativeReadScalar<uint32_t> },
        { "_writeU32",              &nativeWriteScalar<uint32_t> },
        { "_installCodeCave",       &nativeInstallCodeCave },
        { "_sharedBlock",           &nativeSharedBlock },
        { "_allocateSku",           &nativeAllocateSku },
        { "_registerLoadOverride",  &nativeRegisterRule<&crabe::application::Loader::registerLoadOverride> },
        { "_clearLoadOverrides",    &nativeClearLoadOverrides },
        { "_registerChunkPatch",    &nativeRegisterRule<&crabe::application::Loader::registerChunkPatch> },
        { "_registerNamedPatch",    &nativeRegisterRule<&crabe::application::Loader::registerNamedPatch> },
        { "_storageSave",           &nativeStorageSave },
        { "_storageLoad",           &nativeStorageLoad },
        { "_fileLog",               &nativeFileLog },
        { "_vfsGetOverrideCount",   &nativeVfsGetOverrideCount },
        { "_vfsResolve",            &nativeVfsResolve },
        { "_vfsList",               &nativeVfsList },
        { "_asiReport",             &nativeAsiReport },
        { "_pluginGetValue",        &nativePluginReadValue<false, false> },
        { "_pluginSetValue",        &nativePluginSetValue },
        { "_pluginTakeValue",       &nativePluginReadValue<true, true> },
        { "_pluginEmitEvent",       &nativePluginEmitEvent },
        { "_vfsGetStats",           &nativeVfsGetStats },
        { "_vfsLastRedirected",     &nativeVfsLastRedirected },
        { "_gatewayAddTag",         &nativeGatewayAddTag },
        { "_gatewayRemoveTag",      &nativeGatewayRemoveTag },
        { "_gatewayVirtualAvatar",  &nativeGatewayVirtualAvatar },
        { "_gatewayPollWrite",      &nativeGatewayPollWrite },
    };

    bool allOk = true;
    crabe::presentation::ImGuiBindings::registerBindings(L);

    crabe::infrastructure::LuaCall::get().runSnippet(L, std::format(
        "Crabe = Crabe or {{}}; Crabe.version = '{}'; Crabe.versionMajor = {}; "
        "Crabe.versionMinor = {}; Crabe.versionPatch = {}; Crabe.versionFull = '{}'; Crabe.buildCommit = '{}';",
        crabe::version::String, crabe::version::Major, crabe::version::Minor, crabe::version::Patch,
        crabe::build::label(), crabe::build::commit()));

    for (const auto& entry : kNatives) {
        if (crabe::infrastructure::LuaCall::get().registerNativeFunction(L, "Crabe", entry.name, entry.fn)) continue;

        crabe::shared::Logger::getInstance().error("LuaRuntime: failed to register Crabe.{}.", entry.name);
        allOk = false;
    }

    return allOk;
}
