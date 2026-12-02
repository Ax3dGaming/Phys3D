#pragma once

#include "phys3d/collision/Collider.hpp"
#include "phys3d/core/Types.hpp"
#include "phys3d/math/Ray.hpp"
#include "phys3d/math/Transform.hpp"
#include "phys3d/math/Vec3.hpp"

namespace phys3d {

struct RaycastHit {
    bool hit{false};
    BodyId bodyId{INVALID_BODY_ID};
    Vec3 point{0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Scalar distance{0.0f};
};

/// Analytical ray vs collider intersection tests.
class Raycast {
public:
    static bool intersect(
        const Ray& ray,
        const Collider& collider,
        const Transform& bodyTransform,
        RaycastHit& outHit
    ) noexcept;

    static bool intersectSphere(
        const Ray& ray,
        const Collider& sphere,
        const Transform& bodyTransform,
        RaycastHit& outHit
    ) noexcept;

    static bool intersectPlane(
        const Ray& ray,
        const Collider& plane,
        const Transform& bodyTransform,
        RaycastHit& outHit
    ) noexcept;

    static bool intersectBox(
        const Ray& ray,
        const Collider& box,
        const Transform& bodyTransform,
        RaycastHit& outHit
    ) noexcept;

    static bool intersectCapsule(
        const Ray& ray,
        const Collider& capsule,
        const Transform& bodyTransform,
        RaycastHit& outHit
    ) noexcept;
};

} // namespace phys3d

