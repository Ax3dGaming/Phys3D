#pragma once

#include "phys3d/math/Mat4.hpp"
#include "phys3d/math/Quat.hpp"
#include "phys3d/math/Vec3.hpp"

namespace phys3d {

struct Transform {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Quat orientation{Quat::identity()};

    constexpr Transform() noexcept = default;
    constexpr Transform(const Vec3& pos, const Quat& rot = Quat::identity()) noexcept
        : position(pos), orientation(rot) {}

    [[nodiscard]] static constexpr Transform identity() noexcept { return Transform(); }

    [[nodiscard]] constexpr Vec3 transformPoint(const Vec3& localPoint) const noexcept {
        return position + orientation.rotate(localPoint);
    }

    [[nodiscard]] constexpr Vec3 inverseTransformPoint(const Vec3& worldPoint) const noexcept {
        return orientation.inverseRotate(worldPoint - position);
    }

    [[nodiscard]] constexpr Vec3 transformDirection(const Vec3& localDir) const noexcept {
        return orientation.rotate(localDir);
    }

    [[nodiscard]] constexpr Vec3 inverseTransformDirection(const Vec3& worldDir) const noexcept {
        return orientation.inverseRotate(worldDir);
    }

    [[nodiscard]] constexpr Mat4 toMat4() const noexcept {
        return orientation.toMat4(position);
    }

    [[nodiscard]] constexpr Transform inverse() const noexcept {
        const Quat invRot = orientation.conjugate();
        return Transform(invRot.rotate(-position), invRot);
    }

    [[nodiscard]] constexpr Transform operator*(const Transform& child) const noexcept {
        return Transform(
            position + orientation.rotate(child.position),
            orientation * child.orientation
        );
    }
};

} // namespace phys3d

