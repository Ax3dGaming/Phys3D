#pragma once

#include "camera/Camera.hpp"
#include "gravity/GravitySystem.hpp"
#include "input/InputManager.hpp"
#include "vitals/Vitals.hpp"

#include <phys3d/phys3d.hpp>

namespace game {

constexpr phys3d::LayerMask LAYER_WORLD   = 1u << 0;
constexpr phys3d::LayerMask LAYER_DYNAMIC = 1u << 1;
constexpr phys3d::LayerMask LAYER_PLAYER  = 1u << 2;
constexpr phys3d::LayerMask LAYER_TRIGGER = 1u << 3;

struct PlayerConfig {
    float radius{0.42f};
    float halfHeight{0.65f};
    float eyeHeightOffset{0.72f};
    float mass{70.0f};
    float walkSpeed{7.5f};
    float sprintSpeed{12.5f};
    float groundAccel{16.0f};
    float airAccel{4.5f};
    float jumpSpeed{7.8f};
    float lowGravityJumpSpeed{5.8f};
    float gravityShiftStaminaCost{25.0f};
    float fallDamageThreshold{12.5f};
    float fallDamageScale{6.0f};
};

class PlayerController {
public:
    explicit PlayerController(PlayerConfig config = {}) : m_config(config) {}

    phys3d::BodyId spawn(
        phys3d::PhysicsWorld& world,
        GravitySystem& gravity,
        const phys3d::Vec3& position,
        Camera& camera
    );

    void respawn(phys3d::PhysicsWorld& world, GravitySystem& gravity, Camera& camera);

    /// Fixed-timestep gameplay tick (60 Hz) for movement, jumping, stamina, gravity orientation, and fall damage.
    void stepFixed(
        phys3d::PhysicsWorld& world,
        GravitySystem& gravity,
        Camera& camera,
        const FrameInput& input,
        float fixedDt,
        bool lowGravity
    );

    /// Synchronizes camera position & smooth gravity-basis slerp once per render frame.
    void syncCamera(const phys3d::PhysicsWorld& world, Camera& camera, phys3d::Scalar alpha, float frameDt);

    [[nodiscard]] bool isGrounded(const phys3d::PhysicsWorld& world) const;
    [[nodiscard]] phys3d::BodyId bodyId() const noexcept { return m_bodyId; }
    [[nodiscard]] phys3d::Vec3 upVector() const noexcept { return m_gravityBasis.rotate(phys3d::Vec3::unitY()).normalized(); }
    [[nodiscard]] const phys3d::Quat& gravityBasis() const noexcept { return m_gravityBasis; }
    [[nodiscard]] phys3d::Vec3 eyePosition(const phys3d::PhysicsWorld& world) const;

    [[nodiscard]] Vitals& vitals() noexcept { return m_vitals; }
    [[nodiscard]] const Vitals& vitals() const noexcept { return m_vitals; }

private:
    PlayerConfig m_config{};
    Vitals m_vitals{};
    phys3d::BodyId m_bodyId{phys3d::INVALID_BODY_ID};
    phys3d::Vec3 m_spawnPos{0.0f, 1.8f, 10.0f};
    phys3d::Vec3 m_lastPos{0.0f, 0.0f, 0.0f};
    phys3d::Quat m_gravityBasis{phys3d::Quat::identity()};
    bool m_wasGrounded{true};
    float m_peakFallSpeed{0.0f};
};

} // namespace game
