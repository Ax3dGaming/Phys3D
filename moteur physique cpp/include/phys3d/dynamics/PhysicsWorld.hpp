#pragma once

#include "phys3d/collision/Broadphase.hpp"
#include "phys3d/collision/Contact.hpp"
#include "phys3d/collision/Raycast.hpp"
#include "phys3d/core/Types.hpp"
#include "phys3d/dynamics/CollisionEvents.hpp"
#include "phys3d/dynamics/ContactSolver.hpp"
#include "phys3d/dynamics/RigidBody.hpp"
#include "phys3d/math/AABB.hpp"
#include "phys3d/math/Ray.hpp"
#include "phys3d/math/Vec3.hpp"
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace phys3d {

struct PhysicsWorldConfig {
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    Scalar fixedTimeStep{1.0f / 60.0f};
    std::uint32_t maxSubSteps{8};
    SolverConfig solver{};

    // Sleeping thresholds
    Scalar linearSleepThreshold{0.05f};
    Scalar angularSleepThreshold{0.05f};
    Scalar timeToSleep{0.5f};
};

/// Main 3D physics simulation world.
class PhysicsWorld {
public:
    explicit PhysicsWorld(const PhysicsWorldConfig& config = PhysicsWorldConfig{});
    ~PhysicsWorld() = default;

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    // Configuration
    [[nodiscard]] const Vec3& gravity() const noexcept { return m_config.gravity; }
    void setGravity(const Vec3& g) noexcept;
    [[nodiscard]] const PhysicsWorldConfig& config() const noexcept { return m_config; }
    [[nodiscard]] PhysicsWorldConfig& config() noexcept { return m_config; }

    // Body lifecycle
    BodyId createBody(const RigidBodyDesc& desc);
    bool destroyBody(BodyId id);
    [[nodiscard]] RigidBody* getBody(BodyId id) noexcept;
    [[nodiscard]] const RigidBody* getBody(BodyId id) const noexcept;
    [[nodiscard]] std::size_t bodyCount() const noexcept { return m_bodies.size(); }
    void clear();

    void forEachBody(const std::function<void(RigidBody&)>& fn);
    void forEachBody(const std::function<void(const RigidBody&)>& fn) const;

    // Simulation stepping
    /// Advances the simulation using a fixed-timestep accumulator. Returns number of fixed substeps executed.
    std::uint32_t step(Scalar deltaTime);

    /// Executes a single deterministic fixed physics step of duration fixedDt.
    void fixedStep(Scalar fixedDt);

    /// Interpolation factor [0, 1) remaining in the accumulator (for RigidBody::interpolatedTransform).
    [[nodiscard]] Scalar interpolationAlpha() const noexcept;

    // Event callbacks
    void setCallbacks(CollisionCallbacks callbacks) { m_callbacks = std::move(callbacks); }
    [[nodiscard]] const CollisionCallbacks& callbacks() const noexcept { return m_callbacks; }

    // Spatial queries
    bool raycast(
        const Ray& ray,
        RaycastHit& outHit,
        LayerMask layerMask = LAYER_ALL,
        bool includeTriggers = false,
        BodyId ignoreBodyId = INVALID_BODY_ID
    ) const;

    void raycastAll(
        const Ray& ray,
        std::vector<RaycastHit>& outHits,
        LayerMask layerMask = LAYER_ALL,
        bool includeTriggers = false,
        BodyId ignoreBodyId = INVALID_BODY_ID
    ) const;

    void overlapSphere(
        const Vec3& center,
        Scalar radius,
        std::vector<BodyId>& outBodies,
        LayerMask layerMask = LAYER_ALL,
        bool includeTriggers = true
    ) const;

    void overlapAABB(
        const AABB& aabb,
        std::vector<BodyId>& outBodies,
        LayerMask layerMask = LAYER_ALL,
        bool includeTriggers = true
    ) const;

    /// Wakes all sleeping dynamic bodies whose AABB overlaps the given region.
    void wakeBodiesInAABB(const AABB& region);
    void wakeBodiesInSphere(const Vec3& center, Scalar radius);

    /// Returns the contact manifolds generated during the most recent physics step (useful for debugging).
    [[nodiscard]] const std::vector<ContactManifold>& lastManifolds() const noexcept { return m_manifolds; }

private:
    void syncBroadphase(Scalar dt);
    void updateSleeping(Scalar dt);
    void dispatchEvents(
        const std::vector<ContactManifold>& solidManifolds,
        const std::vector<std::pair<BodyId, BodyId>>& triggerPairs
    );
    void wakeTouchingBodies(const AABB& region);

    PhysicsWorldConfig m_config;
    BodyId m_nextBodyId{1};
    Scalar m_accumulator{0.0f};

    std::unordered_map<BodyId, std::unique_ptr<RigidBody>> m_bodies;
    Broadphase m_broadphase;
    ContactSolver m_solver;
    CollisionCallbacks m_callbacks;

    std::vector<BroadphasePair> m_broadphasePairs;
    std::vector<ContactManifold> m_manifolds;

    std::unordered_set<BodyPair, BodyPairHash> m_activeCollisions;
    std::unordered_set<BodyPair, BodyPairHash> m_activeTriggers;
};

} // namespace phys3d

