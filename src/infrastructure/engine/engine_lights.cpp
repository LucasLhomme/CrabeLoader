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
#include <cstring>
#include <limits>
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

    // SceneNode::m_Name (ManagedStringInstanceA -> ManagedString<char>* -> inline char m_Data[1] at +0x0C).
    constexpr std::uintptr_t kOffsetSceneNodeName = 0x20;
    constexpr std::uintptr_t kOffsetManagedStringText = 0x0C;
    constexpr std::size_t kMaxLightNameLength = 256;

    // Verified LightingMgr DynamicArray offsets (LightingMgr.h / LoadBehaviorList @ 0x2FB960).
    constexpr std::uintptr_t kOffsetLightsData = 0x00;
    constexpr std::uintptr_t kOffsetLightsCount = 0x04;
    constexpr std::uintptr_t kOffsetBehaviorValuesData = 0x54;
    constexpr std::uintptr_t kOffsetBehaviorValuesCount = 0x58;
    constexpr std::uintptr_t kOffsetBehaviorStartsData = 0x64;
    constexpr std::uintptr_t kOffsetBehaviorStartsCount = 0x68;
    constexpr std::uintptr_t kOffsetBehaviorSizesData = 0x74;
    constexpr std::uintptr_t kOffsetBehaviorSizesCount = 0x78;

    constexpr std::uintptr_t kMinUserAddress = 0x10000;

    template <typename T>
    [[nodiscard]] bool arrayBytesInRange(std::uint32_t count, std::size_t& outBytes) noexcept
    {
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T))
            return false;
        outBytes = static_cast<std::size_t>(count) * sizeof(T);
        return true;
    }

    [[nodiscard]] std::uintptr_t readLightingMgr(std::uintptr_t globalAddr, std::size_t minReadableBytes)
    {
        if (!globalAddr || !crabe::memory::isReadable(globalAddr, sizeof(void*)))
            return 0;
        const auto mgr = *reinterpret_cast<const std::uintptr_t*>(globalAddr);
        if (mgr < kMinUserAddress || !crabe::memory::isReadable(mgr, minReadableBytes))
            return 0;
        return mgr;
    }

    // Reads the inline C string of a SceneNode's ManagedString<char> name (caller must run inside runGuarded).
    [[nodiscard]] std::string_view readLightName(std::uintptr_t lightAddr) noexcept
    {
        const auto nameObj = *reinterpret_cast<const std::uintptr_t*>(lightAddr + kOffsetSceneNodeName);
        if (nameObj < kMinUserAddress)
            return {};
        const char* text = reinterpret_cast<const char*>(nameObj + kOffsetManagedStringText);
        return { text, strnlen(text, kMaxLightNameLength) };
    }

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

bool matchesLightPrefix(std::string_view lightName, std::string_view pattern) noexcept
{
    if (pattern.empty() || lightName.empty())
        return false;
    if (pattern.back() == '*')
        pattern.remove_suffix(1);
    if (pattern.empty())
        return true;
    return lightName.starts_with(pattern);
}

std::optional<BehaviorSlice> resolveBehaviorSlice(
    std::uint32_t behaviorIndex,
    const std::uint32_t* starts, std::uint32_t startsCount,
    const std::uint32_t* sizes, std::uint32_t sizesCount,
    std::uint32_t valuesCount) noexcept
{
    if (!starts || !sizes)
        return std::nullopt;
    if (behaviorIndex >= startsCount || behaviorIndex >= sizesCount)
        return std::nullopt;

    const std::uint32_t offset = starts[behaviorIndex];
    const std::uint32_t size = sizes[behaviorIndex];
    if (size == 0 || offset > valuesCount || size > valuesCount - offset)
        return std::nullopt;

    return BehaviorSlice{ .offset = offset, .size = size };
}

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
    const std::uint32_t lightingMgrRva = profile->engineSymbolRva("g_LightingMgr");
    const std::uint32_t findNodeRva = profile->engineSymbolRva("ZoneManager::FindWorldNodeByName");
    const std::uint32_t releaseRva = profile->engineSymbolRva("RefCountedPtr::Release");
    const std::uint32_t setIntensityRva = profile->engineSymbolRva("Renderer::Light::SetIntensity");
    const std::uint32_t setFalloffRva = profile->engineSymbolRva("Renderer::Light::SetFalloffRadius");
    const std::uint32_t revisionRva = profile->engineSymbolRva("LightingMgr::s_Revision");

    _base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (lightingMgrRva != crabe::domain::kUnmeasured)
        _lightingMgrGlobal = _base + lightingMgrRva;
    if (setIntensityRva != crabe::domain::kUnmeasured)
        _setIntensity = _base + setIntensityRva;
    if (setFalloffRva != crabe::domain::kUnmeasured)
        _setFalloffRadius = _base + setFalloffRva;
    if (revisionRva != crabe::domain::kUnmeasured)
        _lightingRevision = _base + revisionRva;

    if (zoneMgrRva == crabe::domain::kUnmeasured
        || findNodeRva == crabe::domain::kUnmeasured
        || releaseRva == crabe::domain::kUnmeasured
        || setIntensityRva == crabe::domain::kUnmeasured
        || setFalloffRva == crabe::domain::kUnmeasured
        || revisionRva == crabe::domain::kUnmeasured) {
        logger.warning("EngineLights: profile '{}' lacks verified light RVAs; single-light lookup disabled.",
                       profile->id);
        return;
    }

    _zoneMgrGlobal = _base + zoneMgrRva;
    _findWorldNodeByName = _base + findNodeRva;
    _releaseRefCounted = _base + releaseRva;

    logger.info("EngineLights: resolved ZoneManager/LightingMgr symbols (SetIntensity rva 0x{:X}, LightingMgr rva 0x{:X}).",
                setIntensityRva, lightingMgrRva);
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

template <typename Fn>
bool EngineLights::withLightNode(const std::string& nodeName, const char* context, Fn&& fn) const
{
    bool ok = false;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            void* nodeSlot = nullptr;
            std::uintptr_t vtableRva = 0;
            SceneNodeRefGuard guard(&nodeSlot, reinterpret_cast<ReleaseRefCountedFn>(_releaseRefCounted));
            if (void* light = findAndValidateLight(nodeName, vtableRva, &nodeSlot)) {
                fn(light, static_cast<std::uint32_t>(vtableRva));
                ok = true;
            }
        },
        context);
    return completed && ok;
}

bool EngineLights::setIntensity(const std::string& nodeName, float intensity)
{
    resolveOnce();
    if (!_setIntensity || nodeName.empty() || !std::isfinite(intensity))
        return false;

    return withLightNode(nodeName, "EngineLights::setIntensity", [&](void* light, std::uint32_t) {
        reinterpret_cast<SetFloatFn>(_setIntensity)(light, intensity);
    });
}

bool EngineLights::setColor(const std::string& nodeName, float r, float g, float b, bool isLinear)
{
    resolveOnce();
    if (!_lightingRevision || nodeName.empty()
        || !std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) {
        return false;
    }

    return withLightNode(nodeName, "EngineLights::setColor", [&](void* light, std::uint32_t) {
        const auto lightAddr = reinterpret_cast<std::uintptr_t>(light);
        *reinterpret_cast<float*>(lightAddr + kOffsetColorR) = isLinear ? r : lights_detail::srgbToLinear(r);
        *reinterpret_cast<float*>(lightAddr + kOffsetColorG) = isLinear ? g : lights_detail::srgbToLinear(g);
        *reinterpret_cast<float*>(lightAddr + kOffsetColorB) = isLinear ? b : lights_detail::srgbToLinear(b);
        bumpLightingRevision();
    });
}

bool EngineLights::setFalloffRadius(const std::string& nodeName, float radius)
{
    resolveOnce();
    if (!_setFalloffRadius || nodeName.empty() || !std::isfinite(radius) || radius < 0.0f)
        return false;

    return withLightNode(nodeName, "EngineLights::setFalloffRadius", [&](void* light, std::uint32_t) {
        reinterpret_cast<SetFloatFn>(_setFalloffRadius)(light, radius);
        bumpLightingRevision();
    });
}

std::optional<LightInfo> EngineLights::getLightInfo(const std::string& nodeName, bool asLinear)
{
    resolveOnce();
    if (!_zoneMgrGlobal || nodeName.empty())
        return std::nullopt;

    std::optional<LightInfo> result;
    if (!withLightNode(nodeName, "EngineLights::getLightInfo", [&](void* light, std::uint32_t vtableRva) {
            const auto lightAddr = reinterpret_cast<std::uintptr_t>(light);
            const float linR = *reinterpret_cast<const float*>(lightAddr + kOffsetColorR);
            const float linG = *reinterpret_cast<const float*>(lightAddr + kOffsetColorG);
            const float linB = *reinterpret_cast<const float*>(lightAddr + kOffsetColorB);
            result = LightInfo{
                .intensity = *reinterpret_cast<const float*>(lightAddr + kOffsetIntensity),
                .r = asLinear ? linR : lights_detail::linearToSrgb(linR),
                .g = asLinear ? linG : lights_detail::linearToSrgb(linG),
                .b = asLinear ? linB : lights_detail::linearToSrgb(linB),
                .falloffRadius = *reinterpret_cast<const float*>(lightAddr + kOffsetFalloffRadius),
                .vtableRva = vtableRva,
            };
        })) {
        return std::nullopt;
    }
    return result;
}

template <typename Fn>
std::uint32_t EngineLights::forEachMatchingLight(const std::string& pattern, const char* context, Fn&& fn) const
{
    if (!_lightingMgrGlobal || pattern.empty())
        return 0;

    std::uint32_t changed = 0;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            // Re-read LightingMgr::m_Lights on every call because light pointers die with the world.
            const std::uintptr_t mgr = readLightingMgr(_lightingMgrGlobal, kOffsetLightsCount + sizeof(std::uint32_t));
            if (!mgr)
                return;

            void* const* lights = *reinterpret_cast<void* const* const*>(mgr + kOffsetLightsData);
            const std::uint32_t count = *reinterpret_cast<const std::uint32_t*>(mgr + kOffsetLightsCount);
            if (!lights || count == 0)
                return;

            std::size_t tableBytes = 0;
            if (!arrayBytesInRange<void*>(count, tableBytes)
                || !crabe::memory::isReadable(reinterpret_cast<std::uintptr_t>(lights), tableBytes)) {
                return;
            }

            // Validate each element without per-light VirtualQuery calls; SEH guards against stale pointers.
            for (std::uint32_t i = 0; i < count; ++i) {
                void* light = lights[i];
                const auto lightAddr = reinterpret_cast<std::uintptr_t>(light);
                if (lightAddr < kMinUserAddress)
                    continue;

                const std::uintptr_t vtableAddr = *reinterpret_cast<const std::uintptr_t*>(lightAddr);
                if (vtableAddr < _base)
                    continue;
                const std::uintptr_t vtableDelta = vtableAddr - _base;
                if (vtableDelta > std::numeric_limits<std::uint32_t>::max()
                    || !lights_detail::isLightVtableRva(static_cast<std::uint32_t>(vtableDelta))) {
                    continue;
                }

                const std::string_view name = readLightName(lightAddr);
                if (!lights_detail::matchesLightPrefix(name, pattern))
                    continue;

                fn(light);
                ++changed;
            }
        },
        context);
    return completed ? changed : 0;
}

std::uint32_t EngineLights::setGroupIntensity(const std::string& pattern, float intensity)
{
    resolveOnce();
    if (!_setIntensity || pattern.empty() || !std::isfinite(intensity))
        return 0;

    return forEachMatchingLight(pattern, "EngineLights::setGroupIntensity", [&](void* light) {
        reinterpret_cast<SetFloatFn>(_setIntensity)(light, intensity);
    });
}

std::uint32_t EngineLights::setGroupColor(const std::string& pattern, float r, float g, float b, bool isLinear)
{
    resolveOnce();
    if (!_lightingRevision || pattern.empty()
        || !std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) {
        return 0;
    }

    const float linR = isLinear ? r : lights_detail::srgbToLinear(r);
    const float linG = isLinear ? g : lights_detail::srgbToLinear(g);
    const float linB = isLinear ? b : lights_detail::srgbToLinear(b);

    const std::uint32_t changed = forEachMatchingLight(pattern, "EngineLights::setGroupColor", [&](void* light) {
        const auto lightAddr = reinterpret_cast<std::uintptr_t>(light);
        *reinterpret_cast<float*>(lightAddr + kOffsetColorR) = linR;
        *reinterpret_cast<float*>(lightAddr + kOffsetColorG) = linG;
        *reinterpret_cast<float*>(lightAddr + kOffsetColorB) = linB;
    });
    if (changed > 0)
        bumpLightingRevision();
    return changed;
}

std::uint32_t EngineLights::setGroupFalloffRadius(const std::string& pattern, float radius)
{
    resolveOnce();
    if (!_setFalloffRadius || pattern.empty() || !std::isfinite(radius) || radius < 0.0f)
        return 0;

    const std::uint32_t changed = forEachMatchingLight(
        pattern, "EngineLights::setGroupFalloffRadius", [&](void* light) {
            reinterpret_cast<SetFloatFn>(_setFalloffRadius)(light, radius);
        });
    if (changed > 0)
        bumpLightingRevision();
    return changed;
}

bool EngineLights::setBehaviorLevel(std::uint32_t behaviorIndex, int level)
{
    resolveOnce();
    if (!_lightingMgrGlobal)
        return false;

    const std::uint8_t clampedLevel = lights_detail::clampBehaviorLevel(level);
    bool updated = false;
    const bool completed = CrashHandler::runGuarded(
        [&] {
            const std::uintptr_t mgr =
                readLightingMgr(_lightingMgrGlobal, kOffsetBehaviorSizesCount + sizeof(std::uint32_t));
            if (!mgr)
                return;

            auto* values = *reinterpret_cast<std::uint8_t* const*>(mgr + kOffsetBehaviorValuesData);
            const std::uint32_t valuesCount = *reinterpret_cast<const std::uint32_t*>(mgr + kOffsetBehaviorValuesCount);
            const auto* starts = *reinterpret_cast<const std::uint32_t* const*>(mgr + kOffsetBehaviorStartsData);
            const std::uint32_t startsCount = *reinterpret_cast<const std::uint32_t*>(mgr + kOffsetBehaviorStartsCount);
            const auto* sizes = *reinterpret_cast<const std::uint32_t* const*>(mgr + kOffsetBehaviorSizesData);
            const std::uint32_t sizesCount = *reinterpret_cast<const std::uint32_t*>(mgr + kOffsetBehaviorSizesCount);

            std::size_t startsBytes = 0;
            std::size_t sizesBytes = 0;
            if (!values || !starts || !sizes
                || !arrayBytesInRange<std::uint32_t>(startsCount, startsBytes)
                || !arrayBytesInRange<std::uint32_t>(sizesCount, sizesBytes)
                || !crabe::memory::isReadable(reinterpret_cast<std::uintptr_t>(starts), startsBytes)
                || !crabe::memory::isReadable(reinterpret_cast<std::uintptr_t>(sizes), sizesBytes)) {
                return;
            }

            const auto slice = lights_detail::resolveBehaviorSlice(
                behaviorIndex, starts, startsCount, sizes, sizesCount, valuesCount);
            if (!slice)
                return;

            std::uint8_t* dst = values + slice->offset;
            if (!crabe::memory::isReadable(reinterpret_cast<std::uintptr_t>(dst), slice->size))
                return;

            std::memset(dst, clampedLevel, slice->size);
            bumpLightingRevision();
            updated = true;
        },
        "EngineLights::setBehaviorLevel");
    return completed && updated;
}

} // namespace crabe::infrastructure
