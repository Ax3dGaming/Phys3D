#include "phys3d/dynamics/PhysicsWorld.hpp"
#include "phys3d/collision/Narrowphase.hpp"
#include <algorithm>
#include <cmath>

namespace phys3d {

PhysicsWorld::PhysicsWorld(const PhysicsWorldConfig& config)
    : m_config(config) {}

void PhysicsWorld::setGravity(const Vec3& g) noexcept {
    m_config.gravity = g;
    for (auto& [id, body] : m_bodies) {
        if (body->isDynamic()) {
            body->wakeUp();
        }
    }
}

BodyId PhysicsWorld::createBody(const RigidBodyDesc& desc) {
    const BodyId id = m_nextBodyId++;
    auto body = std::make_unique<RigidBody>(id, desc);

    if (body->collider().isUnbounded()) {
        m_broadphase.insertUnbounded(id);
    } else {
        const ProxyId proxy = m_broadphase.insert(id, body->worldAABB());
        body->setBroadphaseProxy(proxy);
    }
    body->clearTransformDirty();

    m_bodies.emplace(id, std::move(body));
    return id;
}

bool PhysicsWorld::destroyBody(BodyId id) {
    auto it = m_bodies.find(id);
    if (it == m_bodies.end()) {
        return false;
    }

    RigidBody* body = it->second.get();
    const bool unbounded = body->collider().isUnbounded();
    const AABB region = unbounded ? AABB{} : body->worldAABB().expanded(0.2f);

    // Emit Exit events for any active pairs involving this body
    for (auto colIt = m_activeCollisions.begin(); colIt != m_activeCollisions.end(); ) {
        if (colIt->bodyA == id || colIt->bodyB == id) {
            if (m_callbacks.onCollisionExit) {
                CollisionEvent ev;
                ev.bodyA = colIt->bodyA;
                ev.bodyB = colIt->bodyB;
                m_callbacks.onCollisionExit(ev);
            }
            colIt = m_activeCollisions.erase(colIt);
        } else {
            ++colIt;
        }
    }

    for (auto trigIt = m_activeTriggers.begin(); trigIt != m_activeTriggers.end(); ) {
        if (trigIt->bodyA == id || trigIt->bodyB == id) {
            if (m_callbacks.onTriggerExit) {
                const BodyId other = (trigIt->bodyA == id) ? trigIt->bodyB : trigIt->bodyA;
                const RigidBody* otherBody = getBody(other);
                TriggerEvent ev;
                if (body->isTrigger()) {
                    ev.triggerBody = id;
                    ev.otherBody = other;
                } else if (otherBody && otherBody->isTrigger()) {
                    ev.triggerBody = other;
                    ev.otherBody = id;
                } else {
                    ev.triggerBody = trigIt->bodyA;
                    ev.otherBody = trigIt->bodyB;
                }
                m_callbacks.onTriggerExit(ev);
            }
            trigIt = m_activeTriggers.erase(trigIt);
        } else {
            ++trigIt;
        }
    }

    if (unbounded) {
        m_broadphase.removeUnbounded(id);
        // Wake all dynamic bodies when a plane is removed
        for (auto& [otherId, otherBody] : m_bodies) {
            if (otherId != id && otherBody->isDynamic()) {
                otherBody->wakeUp();
            }
        }
    } else {
        m_broadphase.remove(body->broadphaseProxy());
        wakeTouchingBodies(region);
    }

    m_bodies.erase(it);
    return true;
}

RigidBody* PhysicsWorld::getBody(BodyId id) noexcept {
    auto it = m_bodies.find(id);
    return (it != m_bodies.end()) ? it->second.get() : nullptr;
}

const RigidBody* PhysicsWorld::getBody(BodyId id) const noexcept {
    auto it = m_bodies.find(id);
    return (it != m_bodies.end()) ? it->second.get() : nullptr;
}

void PhysicsWorld::clear() {
    m_bodies.clear();
    m_broadphase.clear();
    m_solver.clearCache();
    m_broadphasePairs.clear();
    m_manifolds.clear();
    m_activeCollisions.clear();
    m_activeTriggers.clear();
    m_accumulator = 0.0f;
}

void PhysicsWorld::forEachBody(const std::function<void(RigidBody&)>& fn) {
    for (auto& [id, body] : m_bodies) {
        fn(*body);
    }
}

void PhysicsWorld::forEachBody(const std::function<void(const RigidBody&)>& fn) const {
    for (const auto& [id, body] : m_bodies) {
        fn(*body);
    }
}

std::uint32_t PhysicsWorld::step(Scalar deltaTime) {
    if (deltaTime <= 0.0f) {
        return 0;
    }

    const Scalar fixedDt = m_config.fixedTimeStep;
    // Clamp spiral-of-death spikes
    const Scalar maxFrameTime = fixedDt * static_cast<Scalar>(m_config.maxSubSteps);
    m_accumulator += std::min(deltaTime, maxFrameTime);

    std::uint32_t steps = 0;
    while (m_accumulator >= fixedDt && steps < m_config.maxSubSteps) {
        fixedStep(fixedDt);
        m_accumulator -= fixedDt;
        ++steps;
    }
    return steps;
}

Scalar PhysicsWorld::interpolationAlpha() const noexcept {
    if (m_config.fixedTimeStep <= EPSILON) {
        return 0.0f;
    }
    return clamp(m_accumulator / m_config.fixedTimeStep, 0.0f, 1.0f);
}

void PhysicsWorld::fixedStep(Scalar dt) {
    if (dt <= 0.0f) {
        return;
    }

    // 1. Save previous transforms & integrate forces into velocities (Semi-Implicit Euler)
    for (auto& [id, body] : m_bodies) {
        body->syncPreviousTransform();

        if (!body->isDynamic() || body->isSleeping()) {
            continue;
        }

        const Vec3 bodyGravity = body->hasGravityOverride()
            ? *body->gravityOverride()
            : (m_config.gravity * body->gravityScale());
        const Vec3 accel = bodyGravity + body->forceAccumulator() * body->invMass();
        Vec3 linVel = body->linearVelocity() + accel * dt;

        const Vec3 angAccel = body->invInertiaWorld() * body->torqueAccumulator();
        Vec3 angVel = body->angularVelocity() + angAccel * dt;

        // Exponential damping
        const Scalar linDamp = std::pow(1.0f - body->linearDamping(), dt);
        const Scalar angDamp = std::pow(1.0f - body->angularDamping(), dt);
        linVel *= linDamp;
        angVel *= angDamp;

        body->applyVelocitiesInternal(linVel, angVel);
        body->clearForces();
    }

    // 2. Sync broadphase for any externally moved/dirty bodies and generate candidate pairs
    syncBroadphase(dt);
    m_broadphase.computePairs(m_broadphasePairs);

    // 3. Narrowphase collision detection
    m_manifolds.clear();
    std::vector<std::pair<BodyId, BodyId>> triggerPairs;

    for (const BroadphasePair& pair : m_broadphasePairs) {
        RigidBody* bodyA = getBody(pair.bodyA);
        RigidBody* bodyB = getBody(pair.bodyB);
        if (!bodyA || !bodyB) {
            continue;
        }

        // Layer/mask filtering
        if (!bodyA->filter().canCollideWith(bodyB->filter())) {
            continue;
        }

        const bool anyTrigger = bodyA->isTrigger() || bodyB->isTrigger();

        // Skip static-static pairs (unless one is a trigger with a kinematic body)
        if (!anyTrigger && !bodyA->isDynamic() && !bodyB->isDynamic()) {
            continue;
        }
        if (anyTrigger && bodyA->isStatic() && bodyB->isStatic()) {
            continue;
        }

        // Skip pairs where both bodies are sleeping/static (and not triggers)
        const bool aInactive = bodyA->isStatic() || (bodyA->isDynamic() && bodyA->isSleeping());
        const bool bInactive = bodyB->isStatic() || (bodyB->isDynamic() && bodyB->isSleeping());
        if (!anyTrigger && aInactive && bInactive) {
            continue;
        }

        ContactManifold manifold;
        manifold.bodyA = pair.bodyA;
        manifold.bodyB = pair.bodyB;

        if (!Narrowphase::collide(bodyA->collider(), bodyA->transform(), bodyB->collider(), bodyB->transform(), manifold)) {
            continue;
        }

        if (anyTrigger) {
            triggerPairs.emplace_back(pair.bodyA, pair.bodyB);
        } else {
            // Wake sleeping dynamic body if hit by an awake moving body
            if (bodyA->isDynamic() && bodyA->isSleeping() && !bInactive) {
                bodyA->wakeUp();
            }
            if (bodyB->isDynamic() && bodyB->isSleeping() && !aInactive) {
                bodyB->wakeUp();
            }
            m_manifolds.push_back(manifold);
        }
    }

    // 4. Solve contact velocity constraints
    auto bodyLookup = [this](BodyId id) -> RigidBody* { return getBody(id); };
    m_solver.solveVelocities(m_manifolds, bodyLookup, m_config.solver);

    // 5. Integrate velocities into positions and orientations
    for (auto& [id, body] : m_bodies) {
        if (body->isStatic() || (body->isDynamic() && body->isSleeping())) {
            continue;
        }

        const Vec3 displacement = body->linearVelocity() * dt;
        const Vec3 newPos = body->position() + displacement;
        const Quat newRot = body->orientation().integrated(body->angularVelocity(), dt);

        body->applyTransformInternal(Transform(newPos, newRot));
    }

    // 6. Bounce-free positional depenetration
    m_solver.solvePositions(m_manifolds, bodyLookup, dt, m_config.solver);

    // 7. Update broadphase AABBs for moved bodies
    syncBroadphase(dt);

    // 8. Update sleeping state
    updateSleeping(dt);

    // 9. Dispatch Collision & Trigger Enter/Stay/Exit callbacks
    dispatchEvents(m_manifolds, triggerPairs);
}

void PhysicsWorld::syncBroadphase(Scalar dt) {
    for (auto& [id, body] : m_bodies) {
        if (body->collider().isUnbounded()) {
            continue;
        }
        if (body->transformDirty()) {
            const Vec3 disp = body->linearVelocity() * dt;
            m_broadphase.update(body->broadphaseProxy(), body->worldAABB(), disp);
            body->clearTransformDirty();
        }
    }
}

void PhysicsWorld::updateSleeping(Scalar dt) {
    const Scalar linThreshSq = m_config.linearSleepThreshold * m_config.linearSleepThreshold;
    const Scalar angThreshSq = m_config.angularSleepThreshold * m_config.angularSleepThreshold;

    // 1. Update individual sleep timers for awake dynamic bodies
    for (auto& [id, body] : m_bodies) {
        if (!body->isDynamic() || body->isSleeping()) {
            continue;
        }
        if (!body->allowSleep()) {
            body->setSleepTimer(0.0f);
            continue;
        }

        const bool slowEnough =
            body->linearVelocity().lengthSq() < linThreshSq &&
            body->angularVelocity().lengthSq() < angThreshSq;

        if (slowEnough) {
            body->setSleepTimer(body->sleepTimer() + dt);
        } else {
            body->setSleepTimer(0.0f);
        }
    }

    // 2. Build dynamic-dynamic contact adjacency graph so connected islands sleep together
    std::unordered_map<BodyId, std::vector<BodyId>> adj;
    for (const ContactManifold& m : m_manifolds) {
        const RigidBody* a = getBody(m.bodyA);
        const RigidBody* b = getBody(m.bodyB);
        if (a && b && a->isDynamic() && b->isDynamic()) {
            adj[m.bodyA].push_back(m.bodyB);
            adj[m.bodyB].push_back(m.bodyA);
        }
    }

    std::unordered_set<BodyId> visited;
    visited.reserve(m_bodies.size());
    std::vector<BodyId> island;
    std::vector<BodyId> queue;

    for (auto& [id, body] : m_bodies) {
        if (!body->isDynamic() || body->isSleeping() || visited.count(id)) {
            continue;
        }

        island.clear();
        queue.clear();
        queue.push_back(id);
        visited.insert(id);

        bool canIslandSleep = true;
        Scalar minTimer = std::numeric_limits<Scalar>::max();

        while (!queue.empty()) {
            const BodyId currId = queue.back();
            queue.pop_back();
            island.push_back(currId);

            const RigidBody* curr = getBody(currId);
            if (!curr || !curr->allowSleep()) {
                canIslandSleep = false;
            } else {
                minTimer = std::min(minTimer, curr->sleepTimer());
            }

            auto adjIt = adj.find(currId);
            if (adjIt != adj.end()) {
                for (BodyId neighborId : adjIt->second) {
                    if (!visited.count(neighborId)) {
                        const RigidBody* neighbor = getBody(neighborId);
                        if (neighbor && neighbor->isDynamic() && !neighbor->isSleeping()) {
                            visited.insert(neighborId);
                            queue.push_back(neighborId);
                        }
                    }
                }
            }
        }

        if (canIslandSleep && minTimer >= m_config.timeToSleep) {
            for (BodyId memberId : island) {
                if (RigidBody* member = getBody(memberId)) {
                    member->putToSleep();
                }
            }
        }
    }
}

void PhysicsWorld::dispatchEvents(
    const std::vector<ContactManifold>& solidManifolds,
    const std::vector<std::pair<BodyId, BodyId>>& triggerPairs
) {
    // --- Solid collisions ---
    std::unordered_set<BodyPair, BodyPairHash> currentCollisions;
    currentCollisions.reserve(solidManifolds.size());

    for (const ContactManifold& manifold : solidManifolds) {
        const BodyPair pair(manifold.bodyA, manifold.bodyB);
        currentCollisions.insert(pair);

        const bool wasActive = m_activeCollisions.find(pair) != m_activeCollisions.end();
        if (!wasActive) {
            if (m_callbacks.onCollisionEnter) {
                CollisionEvent ev{manifold.bodyA, manifold.bodyB, manifold};
                m_callbacks.onCollisionEnter(ev);
            }
        } else {
            if (m_callbacks.onCollisionStay) {
                CollisionEvent ev{manifold.bodyA, manifold.bodyB, manifold};
                m_callbacks.onCollisionStay(ev);
            }
        }
    }

    // Preserve sleeping pairs so sleeping bodies don't spuriously fire CollisionExit
    for (const BodyPair& oldPair : m_activeCollisions) {
        if (currentCollisions.find(oldPair) != currentCollisions.end()) {
            continue;
        }
        const RigidBody* a = getBody(oldPair.bodyA);
        const RigidBody* b = getBody(oldPair.bodyB);
        const bool bothAsleepOrStatic =
            a && b &&
            (a->isStatic() || a->isSleeping()) &&
            (b->isStatic() || b->isSleeping());

        if (bothAsleepOrStatic) {
            // Still resting together while asleep
            currentCollisions.insert(oldPair);
        } else if (m_callbacks.onCollisionExit) {
            CollisionEvent ev;
            ev.bodyA = oldPair.bodyA;
            ev.bodyB = oldPair.bodyB;
            m_callbacks.onCollisionExit(ev);
        }
    }
    m_activeCollisions = std::move(currentCollisions);

    // --- Trigger overlaps ---
    std::unordered_set<BodyPair, BodyPairHash> currentTriggers;
    currentTriggers.reserve(triggerPairs.size());

    auto makeTriggerEvent = [this](BodyPair pair) -> TriggerEvent {
        const RigidBody* a = getBody(pair.bodyA);
        if (a && a->isTrigger()) {
            return TriggerEvent{pair.bodyA, pair.bodyB};
        }
        return TriggerEvent{pair.bodyB, pair.bodyA};
    };

    for (const auto& [idA, idB] : triggerPairs) {
        const BodyPair pair(idA, idB);
        currentTriggers.insert(pair);

        const bool wasActive = m_activeTriggers.find(pair) != m_activeTriggers.end();
        if (!wasActive) {
            if (m_callbacks.onTriggerEnter) {
                m_callbacks.onTriggerEnter(makeTriggerEvent(pair));
            }
        } else {
            if (m_callbacks.onTriggerStay) {
                m_callbacks.onTriggerStay(makeTriggerEvent(pair));
            }
        }
    }

    for (const BodyPair& oldPair : m_activeTriggers) {
        if (currentTriggers.find(oldPair) == currentTriggers.end()) {
            if (m_callbacks.onTriggerExit) {
                m_callbacks.onTriggerExit(makeTriggerEvent(oldPair));
            }
        }
    }
    m_activeTriggers = std::move(currentTriggers);
}

void PhysicsWorld::wakeTouchingBodies(const AABB& region) {
    m_broadphase.queryAABB(region, [this](BodyId id) -> bool {
        if (RigidBody* body = getBody(id)) {
            if (body->isDynamic() && body->isSleeping()) {
                body->wakeUp();
            }
        }
        return true;
    });
}

void PhysicsWorld::wakeBodiesInAABB(const AABB& region) {
    wakeTouchingBodies(region);
}

void PhysicsWorld::wakeBodiesInSphere(const Vec3& center, Scalar radius) {
    const Vec3 ext(radius);
    wakeTouchingBodies(AABB(center - ext, center + ext));
}

bool PhysicsWorld::raycast(
    const Ray& ray,
    RaycastHit& outHit,
    LayerMask layerMask,
    bool includeTriggers,
    BodyId ignoreBodyId
) const {
    outHit = RaycastHit{};
    Scalar bestDist = ray.maxDistance;

    m_broadphase.raycast(ray, [&](BodyId id, Scalar currentMax) -> Scalar {
        if (id == ignoreBodyId) {
            return currentMax;
        }
        const RigidBody* body = getBody(id);
        if (!body) {
            return currentMax;
        }
        if (!includeTriggers && body->isTrigger()) {
            return currentMax;
        }
        if (!body->filter().matchesMask(layerMask)) {
            return currentMax;
        }

        Ray limitedRay = ray;
        limitedRay.maxDistance = std::min(currentMax, bestDist);

        RaycastHit hit;
        if (Raycast::intersect(limitedRay, body->collider(), body->transform(), hit)) {
            if (hit.distance < bestDist) {
                bestDist = hit.distance;
                outHit = hit;
                outHit.bodyId = id;
            }
        }
        return bestDist;
    });

    return outHit.hit;
}

void PhysicsWorld::raycastAll(
    const Ray& ray,
    std::vector<RaycastHit>& outHits,
    LayerMask layerMask,
    bool includeTriggers,
    BodyId ignoreBodyId
) const {
    outHits.clear();

    m_broadphase.raycast(ray, [&](BodyId id, Scalar currentMax) -> Scalar {
        if (id == ignoreBodyId) {
            return currentMax;
        }
        const RigidBody* body = getBody(id);
        if (!body) {
            return currentMax;
        }
        if (!includeTriggers && body->isTrigger()) {
            return currentMax;
        }
        if (!body->filter().matchesMask(layerMask)) {
            return currentMax;
        }

        RaycastHit hit;
        if (Raycast::intersect(ray, body->collider(), body->transform(), hit)) {
            hit.bodyId = id;
            outHits.push_back(hit);
        }
        // Keep full ray distance so we collect every intersected body
        return currentMax;
    });

    std::sort(outHits.begin(), outHits.end(), [](const RaycastHit& a, const RaycastHit& b) {
        return a.distance < b.distance;
    });
}

void PhysicsWorld::overlapSphere(
    const Vec3& center,
    Scalar radius,
    std::vector<BodyId>& outBodies,
    LayerMask layerMask,
    bool includeTriggers
) const {
    outBodies.clear();
    const Vec3 ext(radius);
    const AABB queryBox(center - ext, center + ext);
    const Collider sphereCol = Collider::makeSphere(radius);
    const Transform sphereTf(center);

    m_broadphase.queryAABB(queryBox, [&](BodyId id) -> bool {
        const RigidBody* body = getBody(id);
        if (!body) return true;
        if (!includeTriggers && body->isTrigger()) return true;
        if (!body->filter().matchesMask(layerMask)) return true;

        ContactManifold manifold;
        if (Narrowphase::collide(sphereCol, sphereTf, body->collider(), body->transform(), manifold)) {
            outBodies.push_back(id);
        }
        return true;
    });
}

void PhysicsWorld::overlapAABB(
    const AABB& aabb,
    std::vector<BodyId>& outBodies,
    LayerMask layerMask,
    bool includeTriggers
) const {
    outBodies.clear();
    const Collider boxCol = Collider::makeBox(aabb.halfExtents());
    const Transform boxTf(aabb.center());

    m_broadphase.queryAABB(aabb, [&](BodyId id) -> bool {
        const RigidBody* body = getBody(id);
        if (!body) return true;
        if (!includeTriggers && body->isTrigger()) return true;
        if (!body->filter().matchesMask(layerMask)) return true;

        ContactManifold manifold;
        if (Narrowphase::collide(boxCol, boxTf, body->collider(), body->transform(), manifold)) {
            outBodies.push_back(id);
        }
        return true;
    });
}

} // namespace phys3d
