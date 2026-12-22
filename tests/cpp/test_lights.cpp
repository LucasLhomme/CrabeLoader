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

using crabe::infrastructure::lights_detail::isLightVtableRva;
using crabe::infrastructure::lights_detail::kLightVtableRvas;
using crabe::infrastructure::lights_detail::linearToSrgb;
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

    return printPass("test_lights");
}
