/*
** CrabeLoader
** File description:
** Resolves ZoneManager::FindWorldNodeByName and Renderer::Light mutators from the active
** game profile, validating every SceneNode vtable against the Renderer::Light family before
** reading or mutating any light property.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/engine/engine_lights.hpp"

#include <algorithm>
#include <cmath>
#include <windows.h>

#include "domain/game_profile.hpp"
#include "infrastructure/diagnostics/crash_handler.hpp"
#include "infrastructure/hooking/memory.hpp"
#include "shared/logger.hpp"

namespace {

    constexpr std::uintptr_t kOffsetIntensity = 0x120;
    constexpr std::uintptr_t kOffsetColorR = 0x124;
    constexpr std::uintptr_t kOffsetColorG = 0x128;
    constexpr std::uintptr_t kOffsetColorB = 0x12C;
    constexpr std::uintptr_t kOffsetFalloffRadius = 0x130;

    using FindWorldNodeByNameFn = void**(__thiscall*)(void* zoneMgr, void** outNodePtr, const char* name);
    using ReleaseRefCountedFn = void(__thiscall*)(void** nodePtr);
    using SetFloatFn = void(__thiscall*)(void* light, float value);

    // RAII guard releasing a ZoneManager ref-counted SceneNode pointer on scope exit.
    class SceneNodeRefGuard final {
    public:
        explicit SceneNodeRefGuard(void** slot, ReleaseRefCountedFn releaseFn) noexcept
            : _slot(slot)
            , _releaseFn(releaseFn)
        {
        }

        ~SceneNodeRefGuard()
        {
            if (_slot && *_slot && _releaseFn) {
                _releaseFn(_slot);
                *_slot = nullptr;
            }
        }

        SceneNodeRefGuard(const SceneNodeRefGuard&) = delete;
        SceneNodeRefGuard& operator=(const SceneNodeRefGuard&) = delete;

    private:
        void** _slot{nullptr};
        ReleaseRefCountedFn _releaseFn{nullptr};
    };

} // namespace

namespace crabe::infrastructure {

namespace lights_detail {

float srgbToLinear(float channel) noexcept
{
    const float c = std::max(0.0f, channel);
    if (c <= 0.04045f)
        return c / 12.92f;
    return std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float linearToSrgb(float channel) noexcept
{
    const float c = std::max(0.0f, channel);
    if (c <= 0.0031308f)
        return c * 12.92f;
    return 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

} // namespace lights_detail

EngineLights& EngineLights::get()
{
    static EngineLights instance;
    return instance;
}

void EngineLights::resolveOnce()
{
    if (_attempted)
        return;
    _attempted = true;

    auto& logger = crabe::shared::Logger::getInstance();
    const crabe::domain::GameProfile* profile = crabe::domain::activeProfile();
    if (!profile) {
        logger.warning("EngineLights: no active game profile; world light controls unavailable.");
        return;
    }

    const std::uint32_t zoneMgrRva = profile->engineSymbolRva("g_ZoneMgr");
    const std::uint32_t findNodeRva = profile->engineSymbolRva("ZoneManager::FindWorldNodeByName");
    const std::uint32_t releaseRva = profile->engineSymbolRva("RefCountedPtr::Release");
    const std::uint32_t setIntensityRva = profile->engineSymbolRva("Renderer::Light::SetIntensity");
    const std::uint32_t setFalloffRva = profile->engineSymbolRva("Renderer::Light::SetFalloffRadius");
    const std::uint32_t revisionRva = profile->engineSymbolRva("LightingMgr::s_Revision");

    if (zoneMgrRva == crabe::domain::kUnmeasured
        || findNodeRva == crabe::domain::kUnmeasured
        || releaseRva == crabe::domain::kUnmeasured
        || setIntensityRva == crabe::domain::kUnmeasured
        || setFalloffRva == crabe::domain::kUnmeasured
        || revisionRva == crabe::domain::kUnmeasured) {
        logger.warning("EngineLights: profile '{}' lacks verified light RVAs; disabled.", profile->id);
        return;
    }

    _base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    _zoneMgrGlobal = _base + zoneMgrRva;
    _findWorldNodeByName = _base + findNodeRva;
    _releaseRefCounted = _base + releaseRva;
    _setIntensity = _base + setIntensityRva;
    _setFalloffRadius = _base + setFalloffRva;
    _lightingRevision = _base + revisionRva;

    logger.info("EngineLights: resolved ZoneManager/Light symbols (SetIntensity rva 0x{:X}).", setIntensityRva);
}

void* EngineLights::findAndValidateLight(const std::string& nodeName, std::uintptr_t& outVtableRva,
                                         void** outSlotToRelease) const
{
    if (!_zoneMgrGlobal || !_findWorldNodeByName || !_releaseRefCounted || nodeName.empty() || !outSlotToRelease)
        return nullptr;

    *outSlotToRelease = nullptr;
    outVtableRva = 0;

    if (!crabe::memory::isReadable(_zoneMgrGlobal, sizeof(void*)))
        return nullptr;

    void* zoneMgr = *reinterpret_cast<void* const*>(_zoneMgrGlobal);
    if (!zoneMgr)
        return nullptr;

    reinterpret_cast<FindWorldNodeByNameFn>(_findWorldNodeByName)(zoneMgr, outSlotToRelease, nodeName.c_str());
    void* node = *outSlotToRelease;
    if (!node)
        return nullptr;

    const auto nodeAddr = reinterpret_cast<std::uintptr_t>(node);
    if (!crabe::memory::isReadable(nodeAddr, kOffsetFalloffRadius + sizeof(float)))
        return nullptr;

    const std::uintptr_t vtableAddr = *reinterpret_cast<const std::uintptr_t*>(nodeAddr);
    if (vtableAddr < _base)
        return nullptr;

    const auto vtableRva = static_cast<std::uint32_t>(vtableAddr - _base);
    if (!lights_detail::isLightVtableRva(vtableRva)) {
        crabe::shared::Logger::getInstance().warning(
            "EngineLights: node '{}' has non-light vtable rva 0x{:X}; refusing.", nodeName, vtableRva);
        return nullptr;
    }

    outVtableRva = vtableRva;
    return node;
}

void EngineLights::bumpLightingRevision() const
{
    if (_lightingRevision && crabe::memory::isReadable(_lightingRevision, sizeof(std::uint32_t))) {
        auto* revision = reinterpret_cast<std::uint32_t*>(_lightingRevision);
        ++(*revision);
    }
}

bool EngineLights::setIntensity(const std::string& nodeName, float intensity)
{
    resolveOnce();
    if (!_setIntensity || nodeName.empty() || !std::isfinite(intensity))
        return false;

    bool ok = false;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            void* nodeSlot = nullptr;
            std::uintptr_t vtableRva = 0;
            SceneNodeRefGuard guard(&nodeSlot, reinterpret_cast<ReleaseRefCountedFn>(_releaseRefCounted));
            void* light = findAndValidateLight(nodeName, vtableRva, &nodeSlot);
            if (!light)
                return;
            reinterpret_cast<SetFloatFn>(_setIntensity)(light, intensity);
            ok = true;
        },
        "EngineLights::setIntensity");
    return completed && ok;
}

bool EngineLights::setColor(const std::string& nodeName, float r, float g, float b, bool isLinear)
{
    resolveOnce();
    if (!_lightingRevision || nodeName.empty()
        || !std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) {
        return false;
    }

    bool ok = false;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            void* nodeSlot = nullptr;
            std::uintptr_t vtableRva = 0;
            SceneNodeRefGuard guard(&nodeSlot, reinterpret_cast<ReleaseRefCountedFn>(_releaseRefCounted));
            void* light = findAndValidateLight(nodeName, vtableRva, &nodeSlot);
            if (!light)
                return;
            const auto lightAddr = reinterpret_cast<std::uintptr_t>(light);
            *reinterpret_cast<float*>(lightAddr + kOffsetColorR) = isLinear ? r : lights_detail::srgbToLinear(r);
            *reinterpret_cast<float*>(lightAddr + kOffsetColorG) = isLinear ? g : lights_detail::srgbToLinear(g);
            *reinterpret_cast<float*>(lightAddr + kOffsetColorB) = isLinear ? b : lights_detail::srgbToLinear(b);
            bumpLightingRevision();
            ok = true;
        },
        "EngineLights::setColor");
    return completed && ok;
}

bool EngineLights::setFalloffRadius(const std::string& nodeName, float radius)
{
    resolveOnce();
    if (!_setFalloffRadius || nodeName.empty() || !std::isfinite(radius) || radius < 0.0f)
        return false;

    bool ok = false;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            void* nodeSlot = nullptr;
            std::uintptr_t vtableRva = 0;
            SceneNodeRefGuard guard(&nodeSlot, reinterpret_cast<ReleaseRefCountedFn>(_releaseRefCounted));
            void* light = findAndValidateLight(nodeName, vtableRva, &nodeSlot);
            if (!light)
                return;
            reinterpret_cast<SetFloatFn>(_setFalloffRadius)(light, radius);
            bumpLightingRevision();
            ok = true;
        },
        "EngineLights::setFalloffRadius");
    return completed && ok;
}

std::optional<LightInfo> EngineLights::getLightInfo(const std::string& nodeName, bool asLinear)
{
    resolveOnce();
    if (!_zoneMgrGlobal || nodeName.empty())
        return std::nullopt;

    std::optional<LightInfo> result;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            void* nodeSlot = nullptr;
            std::uintptr_t vtableRva = 0;
            SceneNodeRefGuard guard(&nodeSlot, reinterpret_cast<ReleaseRefCountedFn>(_releaseRefCounted));
            void* light = findAndValidateLight(nodeName, vtableRva, &nodeSlot);
            if (!light)
                return;
            const auto lightAddr = reinterpret_cast<std::uintptr_t>(light);
            const float linR = *reinterpret_cast<const float*>(lightAddr + kOffsetColorR);
            const float linG = *reinterpret_cast<const float*>(lightAddr + kOffsetColorG);
            const float linB = *reinterpret_cast<const float*>(lightAddr + kOffsetColorB);
            LightInfo info;
            info.intensity = *reinterpret_cast<const float*>(lightAddr + kOffsetIntensity);
            info.r = asLinear ? linR : lights_detail::linearToSrgb(linR);
            info.g = asLinear ? linG : lights_detail::linearToSrgb(linG);
            info.b = asLinear ? linB : lights_detail::linearToSrgb(linB);
            info.falloffRadius = *reinterpret_cast<const float*>(lightAddr + kOffsetFalloffRadius);
            info.vtableRva = static_cast<std::uint32_t>(vtableRva);
            result = info;
        },
        "EngineLights::getLightInfo");
    return completed ? result : std::nullopt;
}

} // namespace crabe::infrastructure
