/*
** CrabeLoader
** File description:
** Offline unit tests for EngineKinematics::projectWorldToScreen aspectX correction
** matching DI3 Camera::ToScreen (RVA 0x14B02A0).
**
** Authors: @LucasLhomme
*/

#include "infrastructure/engine/engine_kinematics.hpp"
#include "test_harness.hpp"

#include <cmath>

using crabe::infrastructure::EngineKinematics;
using crabe::testing::printPass;
using crabe::testing::require;

namespace {

constexpr float kEpsilon = 1e-3f;

} // namespace

int main()
{
    EngineKinematics& kin = EngineKinematics::get();

    // Identity-like ViewProj with Z copied into W (clipW = z, clipZ = 0.5 * z).
    const EngineKinematics::Matrix4x4 viewProj = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.5f, 1.0f,
        0.0f, 0.0f, 0.0f, 0.0f,
    };

    // Center point stays centered regardless of aspectX.
    const auto center = kin.projectWorldToScreen(viewProj, { 0.0f, 0.0f, 10.0f }, 1920.0f, 1080.0f);
    require(center.visible, "center point is visible");
    require(std::fabs(center.x - 960.0f) < kEpsilon, "center X stays at half width");
    require(std::fabs(center.y - 540.0f) < kEpsilon, "center Y stays at half height");

    // In 16:9, aspectX defaults to 1080/1920 = 0.5625 (NOT 1.0).
    // world=(10, 0, 10) -> raw clipX=10, clipW=10 -> ndcX = 1.0 * 0.5625 = 0.5625.
    const auto right16x9 = kin.projectWorldToScreen(viewProj, { 10.0f, 0.0f, 10.0f }, 1920.0f, 1080.0f);
    require(right16x9.visible, "aspect-scaled X point stays inside frustum");
    const float expectedX = (0.5625f * 0.5f + 0.5f) * 1920.0f;
    require(std::fabs(right16x9.x - expectedX) < kEpsilon, "16:9 horizontal scale matches Camera::ToScreen");
    require(std::fabs(right16x9.y - 540.0f) < kEpsilon, "Y coordinate unaffected by aspectX");

    // Explicit aspectX overrides width/height (used by WorldToScreenNormalized with w=1, h=1).
    const auto norm = kin.projectWorldToScreen(viewProj, { 10.0f, 0.0f, 10.0f }, 1.0f, 1.0f, 0.5625f);
    require(norm.visible, "normalized point visible");
    require(std::fabs(norm.x - (0.5625f * 0.5f + 0.5f)) < kEpsilon, "explicit aspectX applies to normalized space");

    // Points behind the camera are culled cleanly.
    const auto behind = kin.projectWorldToScreen(viewProj, { 0.0f, 0.0f, -5.0f }, 1920.0f, 1080.0f);
    require(!behind.visible, "point behind camera is not visible");
    require(behind.depth < 0.0f, "depth preserves negative clipW");

    return printPass("test_kinematics");
}
