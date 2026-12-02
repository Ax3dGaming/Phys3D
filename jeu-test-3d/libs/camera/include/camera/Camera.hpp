#pragma once

#include <phys3d/phys3d.hpp>

namespace game {

class Camera {
public:
    Camera() = default;

    void setPosition(const phys3d::Vec3& pos) noexcept { m_position = pos; }
    void setAngles(float yawRad, float pitchRad) noexcept;
    void setFov(float fovDeg) noexcept { m_fovDeg = fovDeg; }
    void setSensitivity(float sens) noexcept { m_sensitivity = sens; }

    /// Sets the gravity alignment basis (local +Y = up). If snap is false, interpolates smoothly.
    void setTargetGravityBasis(const phys3d::Quat& basis, bool snap = false) noexcept;
    void updateBasis(float dt) noexcept;

    void applyMouseDelta(int dx, int dy) noexcept;
    void resetAngles(float yawRad = 0.0f, float pitchRad = -0.10f) noexcept;

    [[nodiscard]] const phys3d::Vec3& position() const noexcept { return m_position; }
    [[nodiscard]] const phys3d::Quat& gravityBasis() const noexcept { return m_gravityBasis; }
    [[nodiscard]] const phys3d::Quat& targetGravityBasis() const noexcept { return m_targetBasis; }
    [[nodiscard]] float yaw() const noexcept { return m_yaw; }
    [[nodiscard]] float pitch() const noexcept { return m_pitch; }
    [[nodiscard]] float fovDeg() const noexcept { return m_fovDeg; }

    [[nodiscard]] phys3d::Quat worldOrientation() const noexcept;
    [[nodiscard]] phys3d::Vec3 forward() const noexcept;
    [[nodiscard]] phys3d::Vec3 right() const noexcept;
    [[nodiscard]] phys3d::Vec3 cameraUp() const noexcept;
    [[nodiscard]] phys3d::Vec3 gravityUp() const noexcept;

    [[nodiscard]] phys3d::Vec3 horizontalForward() const noexcept;
    [[nodiscard]] phys3d::Vec3 horizontalRight() const noexcept;
    [[nodiscard]] phys3d::Vec3 target() const noexcept { return m_position + forward(); }

    [[nodiscard]] phys3d::Mat4 viewMatrix() const noexcept;
    [[nodiscard]] phys3d::Mat4 projectionMatrix(float aspect, float nearZ = 0.1f, float farZ = 380.0f) const noexcept;
    [[nodiscard]] phys3d::Mat4 viewProjectionMatrix(float aspect, float nearZ = 0.1f, float farZ = 380.0f) const noexcept;

private:
    phys3d::Vec3 m_position{0.0f, 2.0f, 10.0f};
    phys3d::Quat m_gravityBasis{phys3d::Quat::identity()};
    phys3d::Quat m_targetBasis{phys3d::Quat::identity()};
    float m_yaw{0.0f};
    float m_pitch{-0.10f};
    float m_fovDeg{65.0f};
    float m_sensitivity{0.0024f};
};

} // namespace game
