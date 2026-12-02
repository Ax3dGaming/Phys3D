#include "phys3d/dynamics/ContactSolver.hpp"
#include <algorithm>
#include <cmath>

namespace phys3d {

namespace {

inline Scalar computeEffectiveMass(
    const RigidBody& a, const RigidBody& b,
    const Vec3& rA, const Vec3& rB,
    const Vec3& axis
) noexcept {
    const Vec3 rnA = cross(rA, axis);
    const Vec3 rnB = cross(rB, axis);
    const Vec3 angA = cross(a.invInertiaWorld() * rnA, rA);
    const Vec3 angB = cross(b.invInertiaWorld() * rnB, rB);
    const Scalar k = a.invMass() + b.invMass() + dot(angA + angB, axis);
    return (k > EPSILON) ? (1.0f / k) : 0.0f;
}

inline void applyContactImpulse(
    RigidBody& a, RigidBody& b,
    const Vec3& rA, const Vec3& rB,
    const Vec3& impulse
) noexcept {
    if (a.isDynamic()) {
        const Vec3 newLin = a.linearVelocity() - impulse * a.invMass();
        const Vec3 newAng = a.angularVelocity() - a.invInertiaWorld() * cross(rA, impulse);
        a.applyVelocitiesInternal(newLin, newAng);
    }
    if (b.isDynamic()) {
        const Vec3 newLin = b.linearVelocity() + impulse * b.invMass();
        const Vec3 newAng = b.angularVelocity() + b.invInertiaWorld() * cross(rB, impulse);
        b.applyVelocitiesInternal(newLin, newAng);
    }
}

} // namespace

void ContactSolver::solveVelocities(
    std::vector<ContactManifold>& manifolds,
    const std::function<RigidBody*(BodyId)>& getBody,
    const SolverConfig& config
) {
    std::vector<SolverManifold> solverManifolds;
    solverManifolds.reserve(manifolds.size());

    constexpr Scalar WARM_MATCH_DIST_SQ = 0.03f * 0.03f;

    // 1. Pre-step: prepare effective masses, restitution bias, and warm-start impulses
    for (ContactManifold& manifold : manifolds) {
        if (!manifold.hasContacts()) {
            continue;
        }
        RigidBody* bodyA = getBody(manifold.bodyA);
        RigidBody* bodyB = getBody(manifold.bodyB);
        if (!bodyA || !bodyB) {
            continue;
        }
        if (bodyA->invMass() == 0.0f && bodyB->invMass() == 0.0f) {
            continue;
        }

        SolverManifold sm;
        sm.bodyA = bodyA;
        sm.bodyB = bodyB;
        sm.pairKey = BodyPair(manifold.bodyA, manifold.bodyB);
        sm.normal = manifold.normal;
        computeBasis(sm.normal, sm.tangent1, sm.tangent2);
        sm.staticFriction = Material::combineStaticFriction(bodyA->material(), bodyB->material());
        sm.dynamicFriction = Material::combineDynamicFriction(bodyA->material(), bodyB->material());
        sm.contactCount = manifold.contactCount;
        sm.source = &manifold;

        const Scalar restitution = Material::combineRestitution(bodyA->material(), bodyB->material());

        const CachedManifold* cached = nullptr;
        if (config.enableWarmStarting) {
            auto it = m_warmStartCache.find(sm.pairKey);
            if (it != m_warmStartCache.end()) {
                cached = &it->second;
            }
        }

        for (std::uint32_t i = 0; i < manifold.contactCount; ++i) {
            const ContactPoint& cp = manifold.contacts[i];
            ConstraintContact& cc = sm.contacts[i];

            cc.rA = cp.position - bodyA->position();
            cc.rB = cp.position - bodyB->position();

            cc.normalMass = computeEffectiveMass(*bodyA, *bodyB, cc.rA, cc.rB, sm.normal);
            cc.tangentMass1 = computeEffectiveMass(*bodyA, *bodyB, cc.rA, cc.rB, sm.tangent1);
            cc.tangentMass2 = computeEffectiveMass(*bodyA, *bodyB, cc.rA, cc.rB, sm.tangent2);

            const Vec3 vA = bodyA->linearVelocity() + cross(bodyA->angularVelocity(), cc.rA);
            const Vec3 vB = bodyB->linearVelocity() + cross(bodyB->angularVelocity(), cc.rB);
            const Scalar vn = dot(vB - vA, sm.normal);

            if (vn < -config.restitutionVelocityThreshold) {
                cc.restitutionBias = restitution * vn;
            } else {
                cc.restitutionBias = 0.0f;
            }

            // Match cached impulses for warm-starting
            if (cached != nullptr) {
                Scalar bestDistSq = WARM_MATCH_DIST_SQ;
                std::int32_t bestIdx = -1;
                for (std::uint32_t k = 0; k < cached->count; ++k) {
                    const Scalar d2 = distanceSq(cp.position, cached->contacts[k].position);
                    if (d2 < bestDistSq) {
                        bestDistSq = d2;
                        bestIdx = static_cast<std::int32_t>(k);
                    }
                }
                if (bestIdx >= 0) {
                    const CachedContact& match = cached->contacts[bestIdx];
                    cc.normalImpulse = match.normalImpulse * config.warmStartScale;
                    cc.tangentImpulse1 = match.tangentImpulse1 * config.warmStartScale;
                    cc.tangentImpulse2 = match.tangentImpulse2 * config.warmStartScale;

                    const Vec3 warmP =
                        sm.normal * cc.normalImpulse +
                        sm.tangent1 * cc.tangentImpulse1 +
                        sm.tangent2 * cc.tangentImpulse2;
                    applyContactImpulse(*bodyA, *bodyB, cc.rA, cc.rB, warmP);
                }
            }
        }

        solverManifolds.push_back(sm);
    }

    // 2. Iterative Sequential Impulse velocity solve
    for (std::uint32_t iter = 0; iter < config.velocityIterations; ++iter) {
        for (SolverManifold& sm : solverManifolds) {
            RigidBody& a = *sm.bodyA;
            RigidBody& b = *sm.bodyB;

            for (std::uint32_t i = 0; i < sm.contactCount; ++i) {
                ConstraintContact& cc = sm.contacts[i];

                // --- Normal impulse ---
                {
                    const Vec3 vA = a.linearVelocity() + cross(a.angularVelocity(), cc.rA);
                    const Vec3 vB = b.linearVelocity() + cross(b.angularVelocity(), cc.rB);
                    const Scalar vn = dot(vB - vA, sm.normal);

                    const Scalar deltaLambda = -(vn + cc.restitutionBias) * cc.normalMass;
                    const Scalar oldImpulse = cc.normalImpulse;
                    cc.normalImpulse = std::max(0.0f, oldImpulse + deltaLambda);
                    const Scalar applied = cc.normalImpulse - oldImpulse;

                    applyContactImpulse(a, b, cc.rA, cc.rB, sm.normal * applied);
                }

                // --- Isotropic 3D Coulomb friction (tangent1 & tangent2) ---
                if (cc.normalImpulse > 0.0f && (sm.staticFriction > 0.0f || sm.dynamicFriction > 0.0f)) {
                    const Vec3 vA = a.linearVelocity() + cross(a.angularVelocity(), cc.rA);
                    const Vec3 vB = b.linearVelocity() + cross(b.angularVelocity(), cc.rB);
                    const Vec3 vRel = vB - vA;

                    const Scalar dLambda1 = -dot(vRel, sm.tangent1) * cc.tangentMass1;
                    const Scalar dLambda2 = -dot(vRel, sm.tangent2) * cc.tangentMass2;

                    const Scalar old1 = cc.tangentImpulse1;
                    const Scalar old2 = cc.tangentImpulse2;
                    Scalar new1 = old1 + dLambda1;
                    Scalar new2 = old2 + dLambda2;

                    const Scalar magSq = new1 * new1 + new2 * new2;
                    const Scalar maxStatic = sm.staticFriction * cc.normalImpulse;
                    if (magSq > maxStatic * maxStatic) {
                        const Scalar maxDynamic = sm.dynamicFriction * cc.normalImpulse;
                        const Scalar mag = std::sqrt(magSq);
                        if (mag > EPSILON) {
                            const Scalar scale = maxDynamic / mag;
                            new1 *= scale;
                            new2 *= scale;
                        } else {
                            new1 = 0.0f;
                            new2 = 0.0f;
                        }
                    }

                    cc.tangentImpulse1 = new1;
                    cc.tangentImpulse2 = new2;

                    const Vec3 frictionP =
                        sm.tangent1 * (new1 - old1) +
                        sm.tangent2 * (new2 - old2);
                    applyContactImpulse(a, b, cc.rA, cc.rB, frictionP);
                }
            }
        }
    }

    // 3. Store impulses back onto manifolds and refresh warm-start cache
    m_warmStartCache.clear();
    for (const SolverManifold& sm : solverManifolds) {
        CachedManifold cm;
        cm.count = sm.contactCount;
        for (std::uint32_t i = 0; i < sm.contactCount; ++i) {
            const ConstraintContact& cc = sm.contacts[i];
            sm.source->contacts[i].normalImpulse = cc.normalImpulse;
            sm.source->contacts[i].tangentImpulse1 = cc.tangentImpulse1;
            sm.source->contacts[i].tangentImpulse2 = cc.tangentImpulse2;

            cm.contacts[i].position = sm.source->contacts[i].position;
            cm.contacts[i].normalImpulse = cc.normalImpulse;
            cm.contacts[i].tangentImpulse1 = cc.tangentImpulse1;
            cm.contacts[i].tangentImpulse2 = cc.tangentImpulse2;
        }
        if (config.enableWarmStarting) {
            m_warmStartCache.emplace(sm.pairKey, cm);
        }
    }
}

void ContactSolver::solvePositions(
    const std::vector<ContactManifold>& manifolds,
    const std::function<RigidBody*(BodyId)>& getBody,
    Scalar dt,
    const SolverConfig& config
) {
    for (const ContactManifold& manifold : manifolds) {
        if (!manifold.hasContacts()) {
            continue;
        }
        RigidBody* bodyA = getBody(manifold.bodyA);
        RigidBody* bodyB = getBody(manifold.bodyB);
        if (!bodyA || !bodyB) {
            continue;
        }

        const Scalar invMassSum = bodyA->invMass() + bodyB->invMass();
        if (invMassSum <= EPSILON) {
            continue;
        }

        // Compute maximum residual penetration after post-solve velocity separation
        Scalar maxResidualPen = 0.0f;
        for (std::uint32_t i = 0; i < manifold.contactCount; ++i) {
            const ContactPoint& cp = manifold.contacts[i];
            const Vec3 rA = cp.position - bodyA->position();
            const Vec3 rB = cp.position - bodyB->position();
            const Vec3 vA = bodyA->linearVelocity() + cross(bodyA->angularVelocity(), rA);
            const Vec3 vB = bodyB->linearVelocity() + cross(bodyB->angularVelocity(), rB);
            const Scalar separationFromVel = std::max(0.0f, dot(vB - vA, manifold.normal)) * dt;
            const Scalar residual = cp.penetration - separationFromVel;
            if (residual > maxResidualPen) {
                maxResidualPen = residual;
            }
        }

        if (maxResidualPen <= config.penetrationSlop) {
            continue;
        }

        const Scalar correctionMag =
            ((maxResidualPen - config.penetrationSlop) / invMassSum) * config.positionCorrectionPercent;
        const Vec3 correction = manifold.normal * correctionMag;

        if (bodyA->isDynamic()) {
            bodyA->applyTransformInternal(Transform(bodyA->position() - correction * bodyA->invMass(), bodyA->orientation()));
        }
        if (bodyB->isDynamic()) {
            bodyB->applyTransformInternal(Transform(bodyB->position() + correction * bodyB->invMass(), bodyB->orientation()));
        }
    }
}

} // namespace phys3d
