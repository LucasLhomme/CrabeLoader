/*
** CrabeLoader
** File description:
** Declares the bridge to engine primitives the shipped Lua cannot reach: a player camera's
** eye position, an actor's position, and FullKinematicStateData::Place, the setter that moves
** an actor. Knows no gameplay: it reads positions and places one actor, Lua decides when.
**
** Authors: @LucasLhomme
*/

#ifndef ENGINE_KINEMATICS_HPP_
#define ENGINE_KINEMATICS_HPP_

#include <array>
#include <cstdint>
#include <optional>

namespace crabe::infrastructure {

class EngineKinematics final {
public:
    using Position = std::array<float, 3>;
    using Matrix4x4 = std::array<float, 16>;

    /**
     * @brief Result of projecting a 3D world position onto a 2D viewport.
     */
    struct ScreenPoint {
        float x{0.0f};
        float y{0.0f};
        float depth{0.0f};
        bool visible{false};
    };

    // Pure projection of a world position through a row-major vector*matrix ViewProj matrix.
    // DI3's Camera::m_worldToScreen (+0x120) omits viewport aspect ratio, so clipX is multiplied
    // by aspectX (viewport.h / viewport.w). Passing aspectX <= 0 derives screenHeight / screenWidth.
    [[nodiscard]] ScreenPoint projectWorldToScreen(const Matrix4x4& viewProj, const Position& world,
                                                   float screenWidth, float screenHeight,
                                                   float aspectX = 0.0f) noexcept;

    static EngineKinematics& get();

    // Eye position of the specified player camera, or free camera if active.
    [[nodiscard]] std::optional<Position> cameraEye(int playerId);

    // Reads the 4x4 ViewProjection matrix of the player's current camera (offset +0x120).
    [[nodiscard]] std::optional<Matrix4x4> cameraViewProj(int playerId);

    // Projects a 3D world coordinate to screen coordinates for the specified player viewport.
    [[nodiscard]] std::optional<ScreenPoint> worldToScreen(const Position& world, float screenWidth,
                                                           float screenHeight, int playerId,
                                                           float aspectX = 0.0f);

    // Returns world position of the actor behind the given handle.
    [[nodiscard]] std::optional<Position> actorPosition(std::uint32_t actorHandle);

    // Places the actor behind the given handle at the specified position.
    [[nodiscard]] bool placeActor(std::uint32_t actorHandle, const Position& position);

private:
    EngineKinematics() = default;

    void resolveOnce();
    bool resolvePlace(std::uintptr_t base);
    bool resolvePosition(std::uintptr_t base);
    [[nodiscard]] std::uintptr_t fullKinematicState(std::uint32_t actorHandle) const;
    bool resolveCamera(std::uintptr_t base);

    bool _attempted{false};
    std::uintptr_t _agentStateManager{0};
    std::uintptr_t _lookupState{0};
    std::uintptr_t _fullKinematicType{0};
    std::uintptr_t _place{0};
    std::uintptr_t _refreshState{0};
    std::uintptr_t _statePosition{0};
    std::uintptr_t _players{0};
};

} // namespace crabe::infrastructure

#endif
