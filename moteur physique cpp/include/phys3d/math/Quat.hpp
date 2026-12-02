#pragma once

#include "phys3d/math/Mat3.hpp"
#include "phys3d/math/Mat4.hpp"
#include "phys3d/math/Vec3.hpp"
#include <cmath>

namespace phys3d {

/// Unit quaternion representing 3D orientation (x, y, z, w).
struct Quat {
    Scalar x{0.0f};
    Scalar y{0.0f};
    Scalar z{0.0f};
    Scalar w{1.0f};

    constexpr Quat() noexcept = default;
    constexpr Quat(Scalar x_, Scalar y_, Scalar z_, Scalar w_) noexcept
        : x(x_), y(y_), z(z_), w(w_) {}

    [[nodiscard]] static constexpr Quat identity() noexcept {
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }

    [[nodiscard]] static Quat fromAxisAngle(const Vec3& axis, Scalar angleRadians) noexcept {
        const Vec3 n = axis.normalized();
        if (n.lengthSq() <= EPSILON * EPSILON) {
            return identity();
        }
        const Scalar half = 0.5f * angleRadians;
        const Scalar s = std::sin(half);
        const Scalar c = std::cos(half);
        return Quat(n.x * s, n.y * s, n.z * s, c).normalized();
    }

    /// Creates a quaternion from Euler angles (pitch around X, yaw around Y, roll around Z) in radians.
    [[nodiscard]] static Quat fromEulerXYZ(Scalar pitchX, Scalar yawY, Scalar rollZ) noexcept {
        const Quat qx = fromAxisAngle(Vec3::unitX(), pitchX);
        const Quat qy = fromAxisAngle(Vec3::unitY(), yawY);
        const Quat qz = fromAxisAngle(Vec3::unitZ(), rollZ);
        return (qz * qy * qx).normalized();
    }

    [[nodiscard]] constexpr Scalar lengthSq() const noexcept {
        return x * x + y * y + z * z + w * w;
    }

    [[nodiscard]] Scalar length() const noexcept {
        return std::sqrt(lengthSq());
    }

    [[nodiscard]] Quat normalized() const noexcept {
        const Scalar lenSq = lengthSq();
        if (lenSq <= EPSILON * EPSILON) {
            return identity();
        }
        const Scalar invLen = 1.0f / std::sqrt(lenSq);
        return {x * invLen, y * invLen, z * invLen, w * invLen};
    }

    void normalize() noexcept {
        *this = normalized();
    }

    [[nodiscard]] constexpr Quat conjugate() const noexcept {
        return {-x, -y, -z, w};
    }

    [[nodiscard]] constexpr Quat operator*(const Quat& o) const noexcept {
        return {
            w * o.x + x * o.w + y * o.z - z * o.y,
            w * o.y - x * o.z + y * o.w + z * o.x,
            w * o.z + x * o.y - y * o.x + z * o.w,
            w * o.w - x * o.x - y * o.y - z * o.z
        };
    }

    /// Rotates vector v by this unit quaternion: q * v * q^-1.
    [[nodiscard]] constexpr Vec3 rotate(const Vec3& v) const noexcept {
        const Vec3 qv{x, y, z};
        const Vec3 t = 2.0f * cross(qv, v);
        return v + w * t + cross(qv, t);
    }

    /// Rotates vector v by the inverse (conjugate) of this unit quaternion.
    [[nodiscard]] constexpr Vec3 inverseRotate(const Vec3& v) const noexcept {
        return conjugate().rotate(v);
    }

    [[nodiscard]] constexpr Mat3 toMat3() const noexcept {
        const Scalar xx = x * x;
        const Scalar yy = y * y;
        const Scalar zz = z * z;
        const Scalar xy = x * y;
        const Scalar xz = x * z;
        const Scalar yz = y * z;
        const Scalar wx = w * x;
        const Scalar wy = w * y;
        const Scalar wz = w * z;

        return Mat3(
            {1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz),        2.0f * (xz - wy)},
            {2.0f * (xy - wz),        1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx)},
            {2.0f * (xz + wy),        2.0f * (yz - wx),        1.0f - 2.0f * (xx + yy)}
        );
    }

    [[nodiscard]] constexpr Mat4 toMat4(const Vec3& translation = Vec3::zero()) const noexcept {
        return Mat4::fromRotationTranslation(toMat3(), translation);
    }

    /// Integrates orientation by angular velocity vector omega over dt seconds.
    [[nodiscard]] Quat integrated(const Vec3& omega, Scalar dt) const noexcept {
        const Scalar halfDt = 0.5f * dt;
        const Quat dq(omega.x * halfDt, omega.y * halfDt, omega.z * halfDt, 0.0f);
        const Quat delta = dq * (*this);
        return Quat(x + delta.x, y + delta.y, z + delta.z, w + delta.w).normalized();
    }

    [[nodiscard]] static Quat slerp(const Quat& a, const Quat& b, Scalar t) noexcept {
        Scalar cosTheta = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
        Quat target = b;
        if (cosTheta < 0.0f) {
            cosTheta = -cosTheta;
            target = {-b.x, -b.y, -b.z, -b.w};
        }
        if (cosTheta > 0.9995f) {
            return Quat(
                a.x + t * (target.x - a.x),
                a.y + t * (target.y - a.y),
                a.z + t * (target.z - a.z),
                a.w + t * (target.w - a.w)
            ).normalized();
        }
        const Scalar theta = std::acos(clamp(cosTheta, -1.0f, 1.0f));
        const Scalar sinTheta = std::sin(theta);
        const Scalar wa = std::sin((1.0f - t) * theta) / sinTheta;
        const Scalar wb = std::sin(t * theta) / sinTheta;
        return Quat(
            wa * a.x + wb * target.x,
            wa * a.y + wb * target.y,
            wa * a.z + wb * target.z,
            wa * a.w + wb * target.w
        ).normalized();
    }
};

} // namespace phys3d

