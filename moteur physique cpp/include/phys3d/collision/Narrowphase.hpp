#pragma once

#include "phys3d/collision/Collider.hpp"
#include "phys3d/collision/Contact.hpp"
#include "phys3d/math/Transform.hpp"

namespace phys3d {

/// Narrowphase collision detection dispatching all pairs of Sphere, Box (OBB), Plane, and Capsule.
/// Invariant: outManifold.normal ALWAYS points from collider A toward collider B.
class Narrowphase {
public:
    static bool collide(
        const Collider& colA, const Transform& tfA,
        const Collider& colB, const Transform& tfB,
        ContactManifold& outManifold
    ) noexcept;

    static bool collideSphereSphere(
        const Collider& sphereA, const Transform& tfA,
        const Collider& sphereB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;

    static bool collidePlaneSphere(
        const Collider& planeA, const Transform& tfA,
        const Collider& sphereB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;

    static bool collideBoxSphere(
        const Collider& boxA, const Transform& tfA,
        const Collider& sphereB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;

    static bool collidePlaneBox(
        const Collider& planeA, const Transform& tfA,
        const Collider& boxB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;

    static bool collideBoxBox(
        const Collider& boxA, const Transform& tfA,
        const Collider& boxB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;

    static bool collideCapsuleSphere(
        const Collider& capsuleA, const Transform& tfA,
        const Collider& sphereB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;

    static bool collidePlaneCapsule(
        const Collider& planeA, const Transform& tfA,
        const Collider& capsuleB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;

    static bool collideCapsuleCapsule(
        const Collider& capsuleA, const Transform& tfA,
        const Collider& capsuleB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;

    static bool collideBoxCapsule(
        const Collider& boxA, const Transform& tfA,
        const Collider& capsuleB, const Transform& tfB,
        ContactManifold& out
    ) noexcept;
};

} // namespace phys3d

