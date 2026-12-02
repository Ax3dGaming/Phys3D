#pragma once

#include "phys3d/core/Types.hpp"
#include "phys3d/math/AABB.hpp"
#include "phys3d/math/Mat3.hpp"
#include "phys3d/math/Transform.hpp"
#include "phys3d/math/Vec3.hpp"

namespace phys3d {

enum class ShapeType : std::uint8_t {
    Sphere = 0,
    Box,
    Plane,
    Capsule
};

struct SphereShape {
    Scalar radius{0.5f};
};

struct BoxShape {
    Vec3 halfExtents{0.5f, 0.5f, 0.5f};
};

/// Infinite static half-space defined by dot(normal, p) = distance in local space.
struct PlaneShape {
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Scalar distance{0.0f};
};

/// Capsule aligned along local Y axis: cylinder of length 2*halfHeight capped by two hemispheres of radius.
struct CapsuleShape {
    Scalar radius{0.5f};
    Scalar halfHeight{0.5f};
};

struct Collider {
    ShapeType type{ShapeType::Sphere};
    Transform localOffset{Transform::identity()};

    SphereShape sphere{};
    BoxShape box{};
    PlaneShape plane{};
    CapsuleShape capsule{};

    [[nodiscard]] static Collider makeSphere(Scalar radius, const Transform& offset = Transform::identity()) noexcept {
        Collider c;
        c.type = ShapeType::Sphere;
        c.localOffset = offset;
        c.sphere.radius = radius > EPSILON ? radius : EPSILON;
        return c;
    }

    [[nodiscard]] static Collider makeBox(const Vec3& halfExtents, const Transform& offset = Transform::identity()) noexcept {
        Collider c;
        c.type = ShapeType::Box;
        c.localOffset = offset;
        c.box.halfExtents = {
            halfExtents.x > EPSILON ? halfExtents.x : EPSILON,
            halfExtents.y > EPSILON ? halfExtents.y : EPSILON,
            halfExtents.z > EPSILON ? halfExtents.z : EPSILON
        };
        return c;
    }

    [[nodiscard]] static Collider makePlane(const Vec3& normal, Scalar distance = 0.0f) noexcept {
        Collider c;
        c.type = ShapeType::Plane;
        c.plane.normal = normal.normalized();
        if (c.plane.normal.lengthSq() <= EPSILON * EPSILON) {
            c.plane.normal = Vec3::unitY();
        }
        c.plane.distance = distance;
        return c;
    }

    [[nodiscard]] static Collider makeCapsule(Scalar radius, Scalar halfHeight, const Transform& offset = Transform::identity()) noexcept {
        Collider c;
        c.type = ShapeType::Capsule;
        c.localOffset = offset;
        c.capsule.radius = radius > EPSILON ? radius : EPSILON;
        c.capsule.halfHeight = halfHeight >= 0.0f ? halfHeight : 0.0f;
        return c;
    }

    [[nodiscard]] bool isUnbounded() const noexcept {
        return type == ShapeType::Plane;
    }

    [[nodiscard]] Transform worldTransform(const Transform& bodyTransform) const noexcept {
        return bodyTransform * localOffset;
    }

    /// Computes world-space plane normal and signed offset from origin.
    void getWorldPlane(const Transform& bodyTransform, Vec3& outNormal, Scalar& outDistance) const noexcept;

    /// Computes world-space endpoints of the capsule inner segment.
    void getWorldCapsuleSegment(const Transform& bodyTransform, Vec3& outA, Vec3& outB) const noexcept;

    /// Computes world-space AABB for finite shapes.
    [[nodiscard]] AABB computeWorldAABB(const Transform& bodyTransform) const noexcept;

    /// Computes analytical local inertia tensor for the given mass.
    [[nodiscard]] Mat3 computeLocalInertia(Scalar mass) const noexcept;
};

} // namespace phys3d

