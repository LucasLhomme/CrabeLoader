/*
** CrabeLoader
** File description:
** Declares the bridge to Renderer::Light nodes looked up through
** ZoneManager::FindWorldNodeByName. Every pointer is validated against
** the verified Renderer::Light vtable family before mutation.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_ENGINE_LIGHTS_HPP_
#define CRABELOADER_INFRASTRUCTURE_ENGINE_LIGHTS_HPP_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace crabe::infrastructure {

    /**
     * @brief Snapshot of a Renderer::Light node's editable properties.
     */
    struct LightInfo {
        float intensity{0.0f};
        float r{0.0f};
        float g{0.0f};
        float b{0.0f};
        float falloffRadius{0.0f};
        std::uint32_t vtableRva{0};
    };

    namespace lights_detail {

        /**
         * @brief Verified DI3 Gold 1.0 vtable RVAs for the Renderer::Light class hierarchy.
         */
        inline constexpr std::array<std::uint32_t, 9> kLightVtableRvas = {
            0x0173CBECu, // Renderer::Light
            0x0173CC4Cu, // Renderer::PointLight
            0x0173CDF4u, // Renderer::RigCubeLight
            0x0173CE64u, // Renderer::SpotLight
            0x0173CEC4u, // Renderer::WedgeLight
            0x0173CF2Cu, // Renderer::AmbientLight
            0x0173CF8Cu, // Renderer::BoxLight
            0x0173CFFCu, // Renderer::CapsuleLight
            0x0173D07Cu, // Renderer::DirectionalLight
        };

        // Returns true if vtableRva matches one of the verified Renderer::Light family vtables.
        [[nodiscard]] constexpr bool isLightVtableRva(std::uint32_t vtableRva) noexcept
        {
            for (const std::uint32_t known : kLightVtableRvas) {
                if (known == vtableRva)
                    return true;
            }
            return false;
        }

        /**
         * @brief Validated contiguous range within LightingMgr::m_behaviorTable.
         */
        struct BehaviorSlice {
            std::uint32_t offset{0};
            std::uint32_t size{0};
        };

        /**
         * @brief Returns true if lightName starts with pattern (with optional trailing '*').
         */
        [[nodiscard]] bool matchesLightPrefix(std::string_view lightName, std::string_view pattern) noexcept;

        /**
         * @brief Clamps a light behavior level to the engine's [0, 100] percentage range.
         */
        [[nodiscard]] constexpr std::uint8_t clampBehaviorLevel(int level) noexcept
        {
            if (level <= 0)
                return 0;
            if (level >= 100)
                return 100;
            return static_cast<std::uint8_t>(level);
        }

        /**
         * @brief Validates a 0-based behavior index against the behavior offset, size, and value arrays.
         */
        [[nodiscard]] std::optional<BehaviorSlice> resolveBehaviorSlice(
            std::uint32_t behaviorIndex,
            const std::uint32_t* starts, std::uint32_t startsCount,
            const std::uint32_t* sizes, std::uint32_t sizesCount,
            std::uint32_t valuesCount) noexcept;

        // Converts an sRGB colour channel (clamped >= 0) to linear space.
        [[nodiscard]] float srgbToLinear(float channel) noexcept;

        // Converts a linear colour channel (clamped >= 0) to sRGB space.
        [[nodiscard]] float linearToSrgb(float channel) noexcept;

    } // namespace lights_detail

    /**
     * @brief Thread-guarded engine bridge for modifying world light nodes by name.
     */
    class EngineLights final {
    public:
        static EngineLights& get();

        EngineLights(const EngineLights&) = delete;
        EngineLights& operator=(const EngineLights&) = delete;

        // Sets the intensity of the named world light node.
        [[nodiscard]] bool setIntensity(const std::string& nodeName, float intensity);

        // Sets the diffuse RGB colour of the named world light node (sRGB by default).
        [[nodiscard]] bool setColor(const std::string& nodeName, float r, float g, float b, bool isLinear = false);

        // Sets the falloff radius of the named world light node.
        [[nodiscard]] bool setFalloffRadius(const std::string& nodeName, float radius);

        // Reads intensity, colour (sRGB by default), falloff radius, and vtable RVA of a world light node.
        [[nodiscard]] std::optional<LightInfo> getLightInfo(const std::string& nodeName, bool asLinear = false);

        // Sets the intensity of every active world light matching pattern (prefix, optional trailing '*').
        [[nodiscard]] std::uint32_t setGroupIntensity(const std::string& pattern, float intensity);

        // Sets the diffuse RGB colour of every active world light matching pattern (sRGB by default).
        [[nodiscard]] std::uint32_t setGroupColor(const std::string& pattern, float r, float g, float b,
                                                  bool isLinear = false);

        // Sets the falloff radius of every active world light matching pattern.
        [[nodiscard]] std::uint32_t setGroupFalloffRadius(const std::string& pattern, float radius);

        // Writes a constant level (0 = off, 100 = full) across every sample of a 0-based light behavior.
        [[nodiscard]] bool setBehaviorLevel(std::uint32_t behaviorIndex, int level);

    private:
        EngineLights() = default;

        void resolveOnce();
        [[nodiscard]] void* findAndValidateLight(const std::string& nodeName, std::uintptr_t& outVtableRva,
                                                 void** outSlotToRelease) const;
        template <typename Fn>
        [[nodiscard]] bool withLightNode(const std::string& nodeName, const char* context, Fn&& fn) const;
        template <typename Fn>
        [[nodiscard]] std::uint32_t forEachMatchingLight(const std::string& pattern, const char* context,
                                                         Fn&& fn) const;
        void bumpLightingRevision() const;

        bool _attempted{false};
        std::uintptr_t _base{0};
        std::uintptr_t _zoneMgrGlobal{0};
        std::uintptr_t _lightingMgrGlobal{0};
        std::uintptr_t _findWorldNodeByName{0};
        std::uintptr_t _releaseRefCounted{0};
        std::uintptr_t _setIntensity{0};
        std::uintptr_t _setFalloffRadius{0};
        std::uintptr_t _lightingRevision{0};
    };

} // namespace crabe::infrastructure

#endif /* !CRABELOADER_INFRASTRUCTURE_ENGINE_LIGHTS_HPP_ */
