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

    // No native exposes window/fullscreen state to Lua; window calls must
    // happen on the render thread, not here, hence just posting a request.
    int __cdecl nativeSetWindowMode(void* L)
    {
        const char* mode = crabe::infrastructure::LuaCall::get().argToString(L, 1);
        bool borderless = mode && std::strcmp(mode, "borderless") == 0;

        crabe::presentation::RenderHook::get().requestWindowMode(borderless ? crabe::presentation::WindowMode::BorderlessWindowed : crabe::presentation::WindowMode::Windowed);
        return 0;
    }

    // Returns the active window mode as a string: borderless or windowed.
    int __cdecl nativeGetWindowMode(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        bool borderless = (crabe::presentation::RenderHook::get().getCurrentWindowMode() == crabe::presentation::WindowMode::BorderlessWindowed);
        lua.pushString(L, borderless ? "borderless" : "windowed");
        return 1;
    }

    // Crabe._getRenderResolutionNative() -> width, height of the back buffer, or nothing
    // before the first frame.
    int __cdecl nativeGetRenderResolution(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        UINT width = 0;
        UINT height = 0;
        if (!crabe::presentation::RenderHook::get().getRenderResolution(width, height))
            return 0;
        lua.pushNumber(L, static_cast<double>(width));
        lua.pushNumber(L, static_cast<double>(height));
        return 2;
    }

    // Crabe._setFrameLimitNative(fps) -> caps the frame rate (0 = unlimited) and saves it.
    int __cdecl nativeSetFrameLimit(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const double fps = lua.argToNumber(L, 1);
        crabe::presentation::RenderHook::get().setFrameLimit(fps > 0.0 ? static_cast<std::uint32_t>(fps) : 0u, true);
        return 0;
    }

    // Crabe._getFrameLimitNative() -> the current cap, 0 when unlimited.
    int __cdecl nativeGetFrameLimit(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;
        lua.pushNumber(L, static_cast<double>(crabe::presentation::RenderHook::get().getFrameLimit()));
        return 1;
    }

    // Crabe._getRenderFpsNative() -> frames presented per second, as measured at Present.
    int __cdecl nativeGetRenderFps(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;
        lua.pushNumber(L, static_cast<double>(crabe::presentation::RenderHook::get().getRenderFps()));
        return 1;
    }

    // Crabe._setCapturedKeys(vk, ...) -> swallows those keys before the game
    // sees them. Called with no arguments, it releases every captured key.
    int __cdecl nativeSetCapturedKeys(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        std::vector<int> keys;

        int top = lua.getTop(L);
        for (int index = 1; index <= top; ++index) {
            int virtualKey = static_cast<int>(lua.argToNumber(L, index, 0.0));
            if (virtualKey > 0 && virtualKey < 256)
                keys.push_back(virtualKey);
        }

        crabe::application::Loader::get().setCapturedKeys(std::move(keys));
        return 0;
    }

    // Crabe._findGameNative(name) -> address, or nil.
    int __cdecl nativeFindGameNative(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* name = lua.argToString(L, 1);
        if (!name) return 0;

        uintptr_t address = crabe::memory::findRegisteredFunction(name);
        if (!address) return 0;

        lua.pushNumber(L, static_cast<double>(address));
        return 1;
    }

    // Crabe._moduleBase() -> base address of the game image
    int __cdecl nativeModuleBase(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        lua.pushNumber(L, static_cast<double>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))));
        return 1;
    }

    // Crabe._engineFreeCamera(playerId, skipNoControl) -> true/false (now on/off),
    // or nil when this build does not carry the engine free camera.
    int __cdecl nativeEngineFreeCamera(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const int playerId = static_cast<int>(lua.argToNumber(L, 1, 0.0));
        const bool skipNoControl = lua.argToBoolean(L, 2);

        const std::optional<bool> active = crabe::infrastructure::EngineFreeCamera::get().toggle(playerId, skipNoControl);
        if (!lua.hasReturnSupport() || !active) return 0;

        lua.pushBoolean(L, *active);
        return 1;
    }

    // Crabe._loadSkyDome(realmName) -> true when the engine loaded that realm as the
    // sky and lighting, false when the build lacks the native or the call faulted.
    int __cdecl nativeLoadSkyDome(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* raw = lua.argToString(L, 1);
        const std::string realmName = raw ? raw : "";
        const bool loaded = crabe::infrastructure::EngineSky::get().loadSkyDome(realmName);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, loaded);
        return 1;
    }

    // Crabe._skyGetRealmCrc(realmName) -> numeric CRC of the sky realm, or nil.
    int __cdecl nativeSkyGetRealmCrc(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* raw = lua.argToString(L, 1);
        const auto crc = crabe::infrastructure::EngineSky::get().getRealmCrc(raw ? raw : "");
        if (!crc) return 0;

        lua.pushNumber(L, static_cast<double>(*crc));
        return 1;
    }

    // Crabe._skySetBlendAmount(crc, amount, clampMax) -> true when applied.
    int __cdecl nativeSkySetBlendAmount(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto crc = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        const auto amount = static_cast<float>(lua.argToNumber(L, 2, 0.0));
        const auto clampMax = static_cast<float>(lua.argToNumber(L, 3, 1.0));
        const bool ok = crabe::infrastructure::EngineSky::get().setBlendAmount(crc, amount, clampMax);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, ok);
        return 1;
    }

    // Crabe._lightSetIntensity(nodeName, intensity) -> true when updated.
    int __cdecl nativeLightSetIntensity(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* raw = lua.argToString(L, 1);
        const auto intensity = static_cast<float>(lua.argToNumber(L, 2, 0.0));
        const bool ok = crabe::infrastructure::EngineLights::get().setIntensity(raw ? raw : "", intensity);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, ok);
        return 1;
    }

    // Crabe._lightSetColor(nodeName, r, g, b, isLinear) -> true when updated.
    int __cdecl nativeLightSetColor(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* raw = lua.argToString(L, 1);
        const auto r = static_cast<float>(lua.argToNumber(L, 2, 1.0));
        const auto g = static_cast<float>(lua.argToNumber(L, 3, 1.0));
        const auto b = static_cast<float>(lua.argToNumber(L, 4, 1.0));
        const bool isLinear = lua.argToBoolean(L, 5, false);
        const bool ok = crabe::infrastructure::EngineLights::get().setColor(raw ? raw : "", r, g, b, isLinear);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, ok);
        return 1;
    }

    // Crabe._lightSetFalloffRadius(nodeName, radius) -> true when updated.
    int __cdecl nativeLightSetFalloffRadius(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* raw = lua.argToString(L, 1);
        const auto radius = static_cast<float>(lua.argToNumber(L, 2, 0.0));
        const bool ok = crabe::infrastructure::EngineLights::get().setFalloffRadius(raw ? raw : "", radius);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, ok);
        return 1;
    }

    // Crabe._lightGetInfo(nodeName, asLinear) -> intensity, r, g, b, falloff, vtableRva, or nil.
    int __cdecl nativeLightGetInfo(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* raw = lua.argToString(L, 1);
        const bool asLinear = lua.argToBoolean(L, 2, false);
        const auto info = crabe::infrastructure::EngineLights::get().getLightInfo(raw ? raw : "", asLinear);
        if (!info) return 0;

        lua.pushNumber(L, static_cast<double>(info->intensity));
        lua.pushNumber(L, static_cast<double>(info->r));
        lua.pushNumber(L, static_cast<double>(info->g));
        lua.pushNumber(L, static_cast<double>(info->b));
        lua.pushNumber(L, static_cast<double>(info->falloffRadius));
        lua.pushNumber(L, static_cast<double>(info->vtableRva));
        return 6;
    }

    // Crabe._engineFreeCameraActive(playerId) -> true/false (is that player's current
    // camera the free camera), or nil when the player has no camera scene.
    int __cdecl nativeEngineFreeCameraActive(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const int playerId = static_cast<int>(lua.argToNumber(L, 1, 0.0));
        const std::optional<bool> active = crabe::infrastructure::EngineFreeCamera::get().isActive(playerId);
        if (!active) return 0;

        lua.pushBoolean(L, *active);
        return 1;
    }

    // Crabe._engineSceneGeneration() -> how many times the engine has rebuilt its
    // camera scenes, once per world load. A free camera belongs to one generation.
    int __cdecl nativeEngineSceneGeneration(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        lua.pushNumber(L, static_cast<double>(crabe::infrastructure::EngineFreeCamera::get().sceneGeneration()));
        return 1;
    }

    // Crabe._cameraEye(playerId) -> x, y, z of that player's current camera (the free
    // camera while it runs), or nothing when the player has no camera.
    int __cdecl nativeCameraEye(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const int playerId = static_cast<int>(lua.argToNumber(L, 1, 0.0));

        const auto eye = crabe::infrastructure::EngineKinematics::get().cameraEye(playerId);
        if (!lua.hasReturnSupport() || !eye) return 0;

        lua.pushNumber(L, (*eye)[0]);
        lua.pushNumber(L, (*eye)[1]);
        lua.pushNumber(L, (*eye)[2]);
        return 3;
    }

    // Crabe._worldToScreen(x, y, z, width, height, playerId) -> sx, sy, visible, depth, or nil.
    int __cdecl nativeWorldToScreen(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const crabe::infrastructure::EngineKinematics::Position world{
            static_cast<float>(lua.argToNumber(L, 1, 0.0)),
            static_cast<float>(lua.argToNumber(L, 2, 0.0)),
            static_cast<float>(lua.argToNumber(L, 3, 0.0)),
        };
        const auto width = static_cast<float>(lua.argToNumber(L, 4, 1.0));
        const auto height = static_cast<float>(lua.argToNumber(L, 5, 1.0));
        const int playerId = static_cast<int>(lua.argToNumber(L, 6, 0.0));

        float displayWidth = 0.0f;
        float displayHeight = 0.0f;
        crabe::presentation::DrawBuffer::get().displaySize(displayWidth, displayHeight);
        const float aspectX = (displayWidth > 0.0f && displayHeight > 0.0f)
            ? (displayHeight / displayWidth)
            : ((width > 0.0f && height > 0.0f) ? (height / width) : 1.0f);

        const auto projected =
            crabe::infrastructure::EngineKinematics::get().worldToScreen(world, width, height, playerId, aspectX);
        if (!projected) return 0;

        lua.pushNumber(L, static_cast<double>(projected->x));
        lua.pushNumber(L, static_cast<double>(projected->y));
        lua.pushBoolean(L, projected->visible);
        lua.pushNumber(L, static_cast<double>(projected->depth));
        return 4;
    }

    // Crabe._actorPosition(actorHandle) -> x, y, z of that actor, or nothing when the
    // handle names no kinematic actor.
    int __cdecl nativeActorPosition(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));

        const auto position = crabe::infrastructure::EngineKinematics::get().actorPosition(handle);
        if (!lua.hasReturnSupport() || !position) return 0;

        lua.pushNumber(L, (*position)[0]);
        lua.pushNumber(L, (*position)[1]);
        lua.pushNumber(L, (*position)[2]);
        return 3;
    }

    // Crabe._actorCreate(parameters, x, y, z, heading) -> the new actor's handle, or
    // nothing when the engine built none. `parameters` is an engine parameter string,
    // "DNAFile=characters/X.dnax" for an actor list entry's Parms.
    int __cdecl nativeActorCreate(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* parameters = lua.argToString(L, 1);
        const crabe::infrastructure::EngineActors::Position position{
            static_cast<float>(lua.argToNumber(L, 2, 0.0)),
            static_cast<float>(lua.argToNumber(L, 3, 0.0)),
            static_cast<float>(lua.argToNumber(L, 4, 0.0)),
        };
        const auto heading = static_cast<float>(lua.argToNumber(L, 5, 0.0));
        if (!parameters) return 0;

        const std::uint32_t handle =
            crabe::infrastructure::EngineActors::get().createActor(parameters, position, heading);
        if (!lua.hasReturnSupport() || !handle) return 0;

        lua.pushNumber(L, static_cast<double>(handle));
        return 1;
    }

    // Crabe._actorSetState(actorHandle, stateName, on) -> true when the ActorState bit
    // was set (on) or cleared. Combat teams are ActorState bits: "CombatTeam1".."4".
    int __cdecl nativeActorSetState(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        const char* state = lua.argToString(L, 2);
        const bool on = lua.argToBoolean(L, 3, true);

        const bool applied = state && crabe::infrastructure::EngineActors::get().setActorState(handle, state, on);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, applied);
        return 1;
    }

    // Crabe._actorTestState(actorHandle, stateName) -> whether the actor carries that
    // ActorState bit, or nothing when it cannot be read.
    int __cdecl nativeActorTestState(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        const char* state = lua.argToString(L, 2);
        if (!state || !lua.hasReturnSupport()) return 0;

        const auto result = crabe::infrastructure::EngineActors::get().testActorState(handle, state);
        if (!result) return 0;

        lua.pushBoolean(L, *result);
        return 1;
    }

    // Crabe._actorDismount(actorHandle) -> bool. Force-dismounts an AiAvatarDriver actor
    // from its current vehicle/mount (clears LockedToMount + triggers ForceDismountHash 0x5D6).
    int __cdecl nativeActorDismount(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        const bool ok = crabe::infrastructure::EngineActors::get().dismountActor(handle);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, ok);
        return 1;
    }

    // Crabe._avatarSetLevel(playerId, characterId, level) -> the level the game reports after
    // setting the avatar to that absolute level (0 to 20), or nothing when it could not be set.
    int __cdecl nativeAvatarSetLevel(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto playerId = static_cast<int>(lua.argToNumber(L, 1, 0.0));
        const auto characterId = static_cast<std::uint32_t>(lua.argToNumber(L, 2, 0.0));
        const auto level = static_cast<int>(lua.argToNumber(L, 3, -1.0));

        const auto result = crabe::infrastructure::EngineAvatar::get().setAvatarLevel(playerId, characterId, level);
        if (!lua.hasReturnSupport() || !result) return 0;

        lua.pushNumber(L, static_cast<double>(*result));
        return 1;
    }

    // Crabe._actorSetSpeedScale(actorHandle, factor) -> true when the actor's movement speed
    // multiplier was set; 1.0 is normal speed, 20.0 the ceiling.
    int __cdecl nativeActorSetSpeedScale(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        const auto factor = static_cast<float>(lua.argToNumber(L, 2, 1.0));

        const bool applied = crabe::infrastructure::EngineActors::get().setMoveSpeedScale(handle, factor);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, applied);
        return 1;
    }

    // Crabe._actorSpeedScale(actorHandle) -> the actor's movement speed multiplier, or nothing
    // when it cannot be read.
    int __cdecl nativeActorSpeedScale(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        if (!lua.hasReturnSupport()) return 0;

        const auto result = crabe::infrastructure::EngineActors::get().moveSpeedScale(handle);
        if (!result) return 0;

        lua.pushNumber(L, static_cast<double>(*result));
        return 1;
    }

    // Crabe._damageRadius(x, y, z, radius, damage, damageType, exceptActorHandle) -> true when the
    // engine ran the area damage. damageType is "damageExplosive", "damageNormal", "damageSpecial" or
    // a four-character code; the actor behind exceptActorHandle (0 for none) is spared.
    int __cdecl nativeDamageRadius(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const crabe::infrastructure::EngineActors::Position center{
            static_cast<float>(lua.argToNumber(L, 1, 0.0)),
            static_cast<float>(lua.argToNumber(L, 2, 0.0)),
            static_cast<float>(lua.argToNumber(L, 3, 0.0)),
        };
        const auto radius = static_cast<float>(lua.argToNumber(L, 4, 0.0));
        const auto damage = static_cast<float>(lua.argToNumber(L, 5, 0.0));
        const char* damageType = lua.argToString(L, 6);
        const auto spared = static_cast<std::uint32_t>(lua.argToNumber(L, 7, 0.0));

        const bool ran = damageType
            && crabe::infrastructure::EngineActors::get().damageRadius(center, radius, damage, damageType, spared);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, ran);
        return 1;
    }

    // Crabe._actorPlace(actorHandle, x, y, z) -> true when the engine placed the actor.
    int __cdecl nativeActorPlace(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const auto handle = static_cast<std::uint32_t>(lua.argToNumber(L, 1, 0.0));
        const crabe::infrastructure::EngineKinematics::Position position{
            static_cast<float>(lua.argToNumber(L, 2, 0.0)),
            static_cast<float>(lua.argToNumber(L, 3, 0.0)),
            static_cast<float>(lua.argToNumber(L, 4, 0.0)),
        };

        const bool placed = crabe::infrastructure::EngineKinematics::get().placeActor(handle, position);
        if (!lua.hasReturnSupport()) return 0;

        lua.pushBoolean(L, placed);
        return 1;
    }

    // Crabe._vfsGetOverrideCount() -> number of registered file overrides.
    int __cdecl nativeVfsGetOverrideCount(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        lua.pushNumber(L, static_cast<double>(crabe::infrastructure::VfsOverrideManager::get().getOverrideCount()));
        return 1;
    }

    // Crabe._vfsResolve(virtualPath) -> resolved physical path or nil.
    int __cdecl nativeVfsResolve(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* path = lua.argToString(L, 1);
        if (!path || !lua.hasReturnSupport()) return 0;

        std::filesystem::path resolved;
        if (crabe::infrastructure::VfsOverrideManager::get().resolve(path, resolved)) {
            lua.pushString(L, resolved.string());
            return 1;
        }
        return 0;
    }

    // Crabe._asiReport() -> one string, a "file\tsource\tstatus\tdetail\n" line per .asi plugin found.
    int __cdecl nativeAsiReport(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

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
            out += '\t';
            out += record.source;
            out += '\t';
            out += crabe::infrastructure::asiStatusName(record.status);
            out += '\t';
            out += record.detail;
            out += '\n';
        }
        lua.pushString(L, out);
        return 1;
    }

    // Crabe._pluginGetValue(key) -> the value a native plugin or a mod shared under key, or nil.
    int __cdecl nativePluginGetValue(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* key = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        const std::optional<std::string> value =
            key ? crabe::application::PluginApi::get().value(key) : std::nullopt;
        if (value)
            lua.pushString(L, *value);
        else
            lua.pushNil(L);
        return 1;
    }

    // Crabe._pluginSetValue(key, value) shares value with native plugins; a nil value erases the key.
    int __cdecl nativePluginSetValue(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* key = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        if (!key || !*key)
            return 0;
        const char* value = lua.getTop(L) >= 2 ? lua.argToString(L, 2) : nullptr;
        crabe::application::PluginApi::get().setValue(
            key, value ? std::optional<std::string>(value) : std::nullopt);
        return 0;
    }

    // Crabe._pluginTakeValue(key) atomically reads and erases a shared value, returning nil when unset.
    int __cdecl nativePluginTakeValue(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* key = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        const std::optional<std::string> value =
            key && *key ? crabe::application::PluginApi::get().takeValue(key) : std::nullopt;
        if (value)
            lua.pushString(L, *value);
        else
            lua.pushNil(L);
        return 1;
    }

    // Crabe._pluginEmitEvent(eventName, payload) dispatches a Lua-originated lifecycle event to native plugins.
    int __cdecl nativePluginEmitEvent(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* eventName = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        if (!eventName || !*eventName)
            return 0;
        const char* payload = lua.getTop(L) >= 2 ? lua.argToString(L, 2) : nullptr;
        crabe::application::PluginApi::get().dispatchEvent(eventName, payload ? payload : "");
        return 0;
    }

    // Crabe._vfsList([prefix]) -> returns tab-separated virtualPath and originMod lines
    // for overrides starting with prefix, or all overrides when prefix is omitted.
    int __cdecl nativeVfsList(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* rawPrefix = lua.getTop(L) >= 1 ? lua.argToString(L, 1) : nullptr;
        const std::string prefix = rawPrefix
            ? crabe::infrastructure::VfsOverrideManager::normalizeVirtualPath(rawPrefix)
            : std::string{};

        std::string out;
        for (const auto& [virtualPath, entry] :
             crabe::infrastructure::VfsOverrideManager::get().getActiveOverrides()) {
            if (!virtualPath.starts_with(prefix))
                continue;
            out += virtualPath;
            out += '\t';
            out += entry.originMod;
            out += '\n';
        }
        lua.pushString(L, out);
        return 1;
    }

    // Crabe._vfsGetStats() -> totalOverrides, totalResolutions, totalHits.
    int __cdecl nativeVfsGetStats(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        auto stats = crabe::infrastructure::VfsOverrideManager::get().getStats();
        lua.pushNumber(L, static_cast<double>(stats.totalOverrides));
        lua.pushNumber(L, static_cast<double>(stats.totalResolutions));
        lua.pushNumber(L, static_cast<double>(stats.totalHits));
        return 3;
    }

    // Crabe._vfsLastRedirected() -> path of most recently redirected asset.
    int __cdecl nativeVfsLastRedirected(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        lua.pushString(L, crabe::infrastructure::VfsOverrideManager::get().getLastRedirectedFile());
        return 1;
    }

    // Crabe._inputReport() -> which XInput slots and DirectInput devices the game has polled so far.
    int __cdecl nativeInputReport(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        lua.pushString(L, crabe::presentation::InputHook::get().report() + " | "
                              + crabe::presentation::DirectInputHook::get().report());
        return 1;
    }

    // Crabe._messageWatch(substring)
    int __cdecl nativeMessageWatch(void* L)
    {
        const char* substring = crabe::infrastructure::LuaCall::get().argToString(L, 1);
        if (substring) crabe::infrastructure::MessageHook::get().watch(substring);
        return 0;
    }

    // Crabe._messageReport() -> "name(a,b) | name(a,b) | ...", oldest first.
    int __cdecl nativeMessageReport(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        lua.pushString(L, crabe::infrastructure::MessageHook::get().report());
        return 1;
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
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* pattern = lua.argToString(L, 1);
        if (!pattern) return 0;

        uintptr_t address = crabe::memory::patternScan(pattern);
        if (!address) return 0;

        lua.pushNumber(L, static_cast<double>(address));
        return 1;
    }

    // Crabe._patchBytes(addr, "90 90 ...") -> bool
    int __cdecl nativePatchBytes(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        const char* hexStr = lua.argToString(L, 2);
        if (!addr || !hexStr) {
            if (lua.hasReturnSupport()) lua.pushBoolean(L, false);
            return 1;
        }

        std::vector<uint8_t> bytes;
        const char* p = hexStr;
        while (*p) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            char* next = nullptr;
            unsigned long b = std::strtoul(p, &next, 16);
            if (next == p) break;
            bytes.push_back(static_cast<uint8_t>(b));
            p = next;
        }

        bool ok = !bytes.empty() && crabe::infrastructure::CodeCave::patchBytes(addr, bytes.data(), bytes.size());
        if (lua.hasReturnSupport()) {
            lua.pushBoolean(L, ok);
            return 1;
        }
        return 0;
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

    // Crabe._readFloat(addr) -> number or nil
    int __cdecl nativeReadFloat(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        if (!addr || !crabe::memory::isReadable(addr, sizeof(float))) return 0;

        float val = 0.0f;
        if (!tryReadMemory(addr, &val, sizeof(val))) return 0;
        lua.pushNumber(L, static_cast<double>(val));
        return 1;
    }

    // Crabe._writeFloat(addr, val) -> bool
    int __cdecl nativeWriteFloat(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        auto val = static_cast<float>(lua.argToNumber(L, 2));
        if (!addr) {
            if (lua.hasReturnSupport()) lua.pushBoolean(L, false);
            return 1;
        }

        bool ok = crabe::infrastructure::CodeCave::patchBytes(addr, &val, sizeof(float));
        if (lua.hasReturnSupport()) {
            lua.pushBoolean(L, ok);
            return 1;
        }
        return 0;
    }

    // Crabe._readU32(addr) -> number or nil
    int __cdecl nativeReadU32(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        if (!addr || !crabe::memory::isReadable(addr, sizeof(uint32_t))) return 0;

        uint32_t val = 0;
        if (!tryReadMemory(addr, &val, sizeof(val))) return 0;
        lua.pushNumber(L, static_cast<double>(val));
        return 1;
    }

    // Crabe._writeU32(addr, val) -> bool
    int __cdecl nativeWriteU32(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        auto val = static_cast<uint32_t>(lua.argToNumber(L, 2));
        if (!addr) {
            if (lua.hasReturnSupport()) lua.pushBoolean(L, false);
            return 1;
        }

        bool ok = crabe::infrastructure::CodeCave::patchBytes(addr, &val, sizeof(uint32_t));
        if (lua.hasReturnSupport()) {
            lua.pushBoolean(L, ok);
            return 1;
        }
        return 0;
    }

    // Crabe._sharedBlock(name, size) -> address of a zeroed block that survives hot reloads, or nil
    int __cdecl nativeSharedBlock(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* name = lua.argToString(L, 1);
        auto size = static_cast<size_t>(lua.argToNumber(L, 2));
        if (!name) return 0;

        uintptr_t address = crabe::infrastructure::acquireSharedBlock(name, size);
        if (!address) return 0;

        lua.pushNumber(L, static_cast<double>(address));
        return 1;
    }

    // Crabe._installCodeCave(addr, "90 90 ...", [stolenLength = 0]) -> bool
    int __cdecl nativeInstallCodeCave(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        auto addr = static_cast<uintptr_t>(lua.argToNumber(L, 1));
        const char* hexBytes = lua.argToString(L, 2);
        auto stolenLength = static_cast<size_t>(lua.argToNumber(L, 3));
        if (!addr || !hexBytes) {
            if (lua.hasReturnSupport()) lua.pushBoolean(L, false);
            return 1;
        }

        std::vector<uint8_t> body;
        const char* p = hexBytes;
        while (*p) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            char* next = nullptr;
            unsigned long b = std::strtoul(p, &next, 16);
            if (next == p) break;
            body.push_back(static_cast<uint8_t>(b));
            p = next;
        }

        if (body.empty()) {
            if (lua.hasReturnSupport()) lua.pushBoolean(L, false);
            return 1;
        }

        auto cave = std::make_unique<crabe::infrastructure::CodeCave>();
        bool ok = cave->install(addr, body, stolenLength);
        if (ok) {
            cave.release();
        }
        if (lua.hasReturnSupport()) {
            lua.pushBoolean(L, ok);
            return 1;
        }
        return 0;
    }

    // Crabe._registerLoadOverride(matchSubstring, luaSource)
    int __cdecl nativeRegisterLoadOverride(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* matchSubstring = lua.argToString(L, 1);
        const char* luaSource = lua.argToString(L, 2);
        if (!matchSubstring || !luaSource) return 0;

        crabe::application::Loader::get().registerLoadOverride(matchSubstring, luaSource);
        return 0;
    }

    // Crabe._clearLoadOverrides()
    int __cdecl nativeClearLoadOverrides(void* L)
    {
        (void)L;
        crabe::application::Loader::get().clearLoadOverrides();
        return 0;
    }

    // Crabe._registerChunkPatch(matchSubstring, luaSource)
    int __cdecl nativeRegisterChunkPatch(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* match = lua.argToString(L, 1);
        const char* source = lua.argToString(L, 2);
        if (match && source) {
            crabe::application::Loader::get().registerChunkPatch(match, source);
        }
        return 0;
    }

    // Crabe._registerNamedPatch(exactChunkName, luaSource)
    int __cdecl nativeRegisterNamedPatch(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const char* name = lua.argToString(L, 1);
        const char* source = lua.argToString(L, 2);
        if (name && source) {
            crabe::application::Loader::get().registerNamedPatch(name, source);
        }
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
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;

        const char* name = lua.argToString(L, 1);
        if (!name) return 0;

        std::string sku = crabe::application::gateway::allocateSku(name);
        lua.pushString(L, sku);
        return 1;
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
        if (!lua.hasReturnSupport()) return 0;
        lua.pushBoolean(L, added);
        return 1;
    }

    // Crabe._gatewayRemoveTag(uidHex) -> bool. Removes a tag from the engine's registry; game thread only.
    int __cdecl nativeGatewayRemoveTag(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        const std::uint64_t uid = uidFromHex(lua.argToString(L, 1));
        const bool removed = uid != 0 && crabe::infrastructure::EngineGateway::get().removeTag(uid);
        if (!lua.hasReturnSupport()) return 0;
        lua.pushBoolean(L, removed);
        return 1;
    }

    // Crabe._gatewayVirtualAvatar() -> character id of the virtual reader's avatar tag, 0 when none.
    // Nothing when this build does not carry the bridge to the engine's registry.
    int __cdecl nativeGatewayVirtualAvatar(void* L)
    {
        crabe::infrastructure::LuaCall& lua = crabe::infrastructure::LuaCall::get();
        if (!lua.hasReturnSupport()) return 0;
        const auto id = crabe::infrastructure::EngineGateway::get().virtualAvatarTag();
        if (!id) return 0;
        lua.pushNumber(L, static_cast<double>(*id));
        return 1;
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
        { "_readFloat",             &nativeReadFloat },
        { "_writeFloat",            &nativeWriteFloat },
        { "_readU32",               &nativeReadU32 },
        { "_writeU32",              &nativeWriteU32 },
        { "_installCodeCave",       &nativeInstallCodeCave },
        { "_sharedBlock",           &nativeSharedBlock },
        { "_allocateSku",           &nativeAllocateSku },
        { "_registerLoadOverride",  &nativeRegisterLoadOverride },
        { "_clearLoadOverrides",    &nativeClearLoadOverrides },
        { "_registerChunkPatch",    &nativeRegisterChunkPatch },
        { "_registerNamedPatch",    &nativeRegisterNamedPatch },
        { "_storageSave",           &nativeStorageSave },
        { "_storageLoad",           &nativeStorageLoad },
        { "_fileLog",               &nativeFileLog },
        { "_vfsGetOverrideCount",   &nativeVfsGetOverrideCount },
        { "_vfsResolve",            &nativeVfsResolve },
        { "_vfsList",               &nativeVfsList },
        { "_asiReport",             &nativeAsiReport },
        { "_pluginGetValue",        &nativePluginGetValue },
        { "_pluginSetValue",        &nativePluginSetValue },
        { "_pluginTakeValue",       &nativePluginTakeValue },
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
