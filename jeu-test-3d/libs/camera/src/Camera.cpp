#include "camera/Camera.hpp"

#include <cmath>

namespace game {

using namespace phys3d;

void Camera::setAngles(float yawRad, float pitchRad) noexcept {
    m_yaw = yawRad;
    m_pitch = clamp(pitchRad, -1.45f, 1.45f);
}

void Camera::setTargetGravityBasis(const Quat& basis, bool snap) noexcept {
    m_targetBasis = basis.normalized();
    if (snap) {
        m_gravityBasis = m_targetBasis;
    }
}

void Camera::updateBasis(float dt) noexcept {
    if (dt <= 0.0f) return;
    const float t = clamp(1.0f - std::exp(-11.0f * dt), 0.0f, 1.0f);
    m_gravityBasis = Quat::slerp(m_gravityBasis, m_targetBasis, t);
}

void Camera::applyMouseDelta(int dx, int dy) noexcept {
    m_yaw += static_cast<float>(dx) * m_sensitivity;
    m_pitch -= static_cast<float>(dy) * m_sensitivity;
    m_pitch = clamp(m_pitch, -1.45f, 1.45f);
}

void Camera::resetAngles(float yawRad, float pitchRad) noexcept {
    setAngles(yawRad, pitchRad);
}

Quat Camera::worldOrientation() const noexcept {
    const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -m_yaw);
    const Quat qPitch = Quat::fromAxisAngle(Vec3::unitX(), m_pitch);
    return (m_gravityBasis * qYaw * qPitch).normalized();
}

Vec3 Camera::forward() const noexcept {
    return worldOrientation().rotate({0.0f, 0.0f, -1.0f}).normalized();
}

Vec3 Camera::right() const noexcept {
    return worldOrientation().rotate({1.0f, 0.0f, 0.0f}).normalized();
}

Vec3 Camera::cameraUp() const noexcept {
    return worldOrientation().rotate({0.0f, 1.0f, 0.0f}).normalized();
}

Vec3 Camera::gravityUp() const noexcept {
    return m_gravityBasis.rotate(Vec3::unitY()).normalized();
}

Vec3 Camera::horizontalForward() const noexcept {
    const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -m_yaw);
    return (m_gravityBasis * qYaw).rotate({0.0f, 0.0f, -1.0f}).normalized();
}

Vec3 Camera::horizontalRight() const noexcept {
    const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -m_yaw);
    return (m_gravityBasis * qYaw).rotate({1.0f, 0.0f, 0.0f}).normalized();
}

Mat4 Camera::viewMatrix() const noexcept {
    const Vec3 r = right();
    const Vec3 u = cameraUp();
    const Vec3 f = forward();

    Mat4 m = Mat4::identity();
    m(0, 0) = r.x;  m(0, 1) = r.y;  m(0, 2) = r.z;  m(0, 3) = -dot(r, m_position);
    m(1, 0) = u.x;  m(1, 1) = u.y;  m(1, 2) = u.z;  m(1, 3) = -dot(u, m_position);
    m(2, 0) = -f.x; m(2, 1) = -f.y; m(2, 2) = -f.z; m(2, 3) =  dot(f, m_position);
    return m;
}

Mat4 Camera::projectionMatrix(float aspect, float nearZ, float farZ) const noexcept {
    const float fovYRad = m_fovDeg * PI / 180.0f;
    const float f = 1.0f / std::tan(fovYRad * 0.5f);
    Mat4 m;
    for (int i = 0; i < 16; ++i) m.m[i] = 0.0f;

    m(0, 0) = f / aspect;
    m(1, 1) = f;
    m(2, 2) = (farZ + nearZ) / (nearZ - farZ);
    m(3, 2) = -1.0f;
    m(2, 3) = (2.0f * farZ * nearZ) / (nearZ - farZ);
    return m;
}

Mat4 Camera::viewProjectionMatrix(float aspect, float nearZ, float farZ) const noexcept {
    return projectionMatrix(aspect, nearZ, farZ) * viewMatrix();
}

} // namespace game
