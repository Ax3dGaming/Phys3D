#pragma once

#include "phys3d/collision/Contact.hpp"
#include "phys3d/core/Types.hpp"
#include "phys3d/dynamics/CollisionEvents.hpp"
#include "phys3d/dynamics/RigidBody.hpp"
#include <unordered_map>
#include <vector>

namespace phys3d {

struct SolverConfig {
    std::uint32_t velocityIterations{12};
    Scalar penetrationSlop{0.004f};
    Scalar positionCorrectionPercent{0.4f};
    Scalar restitutionVelocityThreshold{0.8f};
    bool enableWarmStarting{true};
    Scalar warmStartScale{0.85f};
};

/// Sequential Impulse contact solver with isotropic 3D Coulomb friction,
/// warm-starting cache, and bounce-free positional depenetration.
class ContactSolver {
public:
    void solveVelocities(
        std::vector<ContactManifold>& manifolds,
        const std::function<RigidBody*(BodyId)>& getBody,
        const SolverConfig& config
    );

    void solvePositions(
        const std::vector<ContactManifold>& manifolds,
        const std::function<RigidBody*(BodyId)>& getBody,
        Scalar dt,
        const SolverConfig& config
    );

    void clearCache() { m_warmStartCache.clear(); }

private:
    struct CachedContact {
        Vec3 position{0.0f, 0.0f, 0.0f};
        Scalar normalImpulse{0.0f};
        Scalar tangentImpulse1{0.0f};
        Scalar tangentImpulse2{0.0f};
    };

    struct CachedManifold {
        std::array<CachedContact, ContactManifold::MAX_CONTACTS> contacts{};
        std::uint32_t count{0};
    };

    struct ConstraintContact {
        Vec3 rA{0.0f, 0.0f, 0.0f};
        Vec3 rB{0.0f, 0.0f, 0.0f};
        Scalar normalMass{0.0f};
        Scalar tangentMass1{0.0f};
        Scalar tangentMass2{0.0f};
        Scalar restitutionBias{0.0f};
        Scalar normalImpulse{0.0f};
        Scalar tangentImpulse1{0.0f};
        Scalar tangentImpulse2{0.0f};
    };

    struct SolverManifold {
        RigidBody* bodyA{nullptr};
        RigidBody* bodyB{nullptr};
        BodyPair pairKey{};
        Vec3 normal{0.0f, 1.0f, 0.0f};
        Vec3 tangent1{1.0f, 0.0f, 0.0f};
        Vec3 tangent2{0.0f, 0.0f, 1.0f};
        Scalar staticFriction{0.5f};
        Scalar dynamicFriction{0.3f};
        std::array<ConstraintContact, ContactManifold::MAX_CONTACTS> contacts{};
        std::uint32_t contactCount{0};
        ContactManifold* source{nullptr};
    };

    std::unordered_map<BodyPair, CachedManifold, BodyPairHash> m_warmStartCache;
};

} // namespace phys3d

