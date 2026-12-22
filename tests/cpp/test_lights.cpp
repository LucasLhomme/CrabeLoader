/*
** CrabeLoader
** File description:
** Offline unit tests for EngineLights pure helpers: vtable whitelist and sRGB/linear conversion.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/engine/engine_lights.hpp"
#include "test_harness.hpp"

#include <cmath>

using crabe::infrastructure::lights_detail::clampBehaviorLevel;
using crabe::infrastructure::lights_detail::isLightVtableRva;
using crabe::infrastructure::lights_detail::kLightVtableRvas;
using crabe::infrastructure::lights_detail::linearToSrgb;
using crabe::infrastructure::lights_detail::matchesLightPrefix;
using crabe::infrastructure::lights_detail::resolveBehaviorSlice;
using crabe::infrastructure::lights_detail::srgbToLinear;
using crabe::testing::printPass;
using crabe::testing::require;

namespace {

constexpr float kEpsilon = 1e-4f;

} // namespace

int main()
{
    for (const std::uint32_t rva : kLightVtableRvas) {
        require(isLightVtableRva(rva), "expected verified vtable RVA to be accepted");
    }
    require(isLightVtableRva(0x0173CC4Cu), "PointLight vtable accepted");
    require(isLightVtableRva(0x0173CBECu), "base Light vtable accepted");
    require(isLightVtableRva(0x0173D07Cu), "DirectionalLight vtable accepted");

    require(!isLightVtableRva(0u), "zero vtable RVA rejected");
    require(!isLightVtableRva(0x0173CC4Du), "off-by-one vtable RVA rejected");
    require(!isLightVtableRva(0x019342ECu), "ToyBoxCameraScene vtable rejected");
    require(!isLightVtableRva(0x019FAE24u), "PointLightControlNodeState vtable rejected");

    require(std::fabs(srgbToLinear(0.0f) - 0.0f) < kEpsilon, "sRGB 0 stays 0");
    require(std::fabs(srgbToLinear(-0.5f) - 0.0f) < kEpsilon, "negative sRGB clamps to 0");
    require(std::fabs(srgbToLinear(1.0f) - 1.0f) < kEpsilon, "sRGB 1 stays 1");
    require(std::fabs(srgbToLinear(0.04045f) - (0.04045f / 12.92f)) < kEpsilon, "sRGB linear toe");
    require(std::fabs(srgbToLinear(0.5f) - 0.214041f) < kEpsilon, "mid-gray sRGB 0.5 -> ~0.214 linear");

    const float samples[] = { 0.0f, 0.002f, 0.01f, 0.1f, 0.214041f, 0.5f, 0.8f, 1.0f, 2.0f };
    for (const float s : samples) {
        const float back = linearToSrgb(srgbToLinear(s));
        require(std::fabs(back - s) < kEpsilon, "round-trip sRGB -> linear -> sRGB");
    }

    require(matchesLightPrefix("StreetLamp_01", "StreetLamp_*"), "wildcard prefix matches");
    require(matchesLightPrefix("StreetLamp_01", "StreetLamp_"), "plain prefix matches");
    require(matchesLightPrefix("AnyLight", "*"), "bare wildcard matches non-empty light");
    require(!matchesLightPrefix("Sign_01", "StreetLamp_*"), "non-matching prefix rejected");
    require(!matchesLightPrefix("", "*"), "empty name rejected");
    require(!matchesLightPrefix("StreetLamp_01", ""), "empty pattern rejected");

    require(clampBehaviorLevel(-10) == 0u, "negative behavior level clamps to 0");
    require(clampBehaviorLevel(0) == 0u, "zero behavior level stays 0");
    require(clampBehaviorLevel(55) == 55u, "mid behavior level preserved");
    require(clampBehaviorLevel(100) == 100u, "100 behavior level stays 100");
    require(clampBehaviorLevel(255) == 100u, "above-100 behavior level clamps to 100");

    const std::uint32_t starts[] = { 0u, 1u, 7u, 100u };
    const std::uint32_t sizes[] = { 1u, 6u, 6u, 0u };
    const auto strobeSlow = resolveBehaviorSlice(2u, starts, 4u, sizes, 4u, 20u);
    require(strobeSlow.has_value() && strobeSlow->offset == 7u && strobeSlow->size == 6u,
            "valid behavior slice resolves offset and size");
    require(!resolveBehaviorSlice(4u, starts, 4u, sizes, 4u, 20u).has_value(),
            "out-of-range behavior index rejected");
    require(!resolveBehaviorSlice(3u, starts, 4u, sizes, 4u, 200u).has_value(),
            "zero-size behavior rejected");
    require(!resolveBehaviorSlice(2u, starts, 4u, sizes, 4u, 12u).has_value(),
            "slice exceeding valuesCount rejected");
    require(!resolveBehaviorSlice(0u, nullptr, 4u, sizes, 4u, 20u).has_value(),
            "null starts pointer rejected");
    require(!resolveBehaviorSlice(0u, starts, 4u, nullptr, 4u, 20u).has_value(),
            "null sizes pointer rejected");

    return printPass("test_lights");
}
