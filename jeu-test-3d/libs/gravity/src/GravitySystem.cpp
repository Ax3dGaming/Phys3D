#include "gravity/GravitySystem.hpp"

#include <algorithm>
#include <cmath>

namespace game {

using namespace phys3d;

bool GravityZone::containsPoint(const Vec3& worldPoint) const noexcept {
    if (isSphere) {
        return distanceSq(worldPoint, transform.position) <= radius * radius;
    }
    const Vec3 local = transform.inverseTransformPoint(worldPoint);
    return std::abs(local.x) <= halfExtents.x &&
           std::abs(local.y) <= halfExtents.y &&
           std::abs(local.z) <= halfExtents.z;
}

AABB GravityZone::worldAABB() const noexcept {
    if (isSphere) {
        const Vec3 ext(radius);
        return AABB(transform.position - ext, transform.position + ext);
    }
    return Collider::makeBox(halfExtents).computeWorldAABB(transform);
}

Vec3 GravityZone::evaluate(const Vec3& worldPoint, const Vec3& defaultGravity) const noexcept {
    switch (mode) {
        case GravityZoneMode::Directional:
            return gravity;
        case GravityZoneMode::Scale:
            return defaultGravity * scale;
        case GravityZoneMode::Radial: {
            const Vec3 toCenter = transform.position - worldPoint;
            const float dist = toCenter.length();
            if (dist <= 0.15f) {
                return Vec3::zero();
            }
            const float maxR = isSphere ? radius : halfExtents.length();
            const float falloff = clamp(1.0f - (dist / std::max(maxR, 0.5f)) * 0.35f, 0.35f, 1.0f);
            return (toCenter / dist) * (radialStrength * falloff);
        }
    }
    return defaultGravity;
}

Quat alignUpQuaternion(const Quat& current, const Vec3& targetUp) noexcept {
    const Vec3 desiredUp = targetUp.normalized();
    if (desiredUp.lengthSq() <= EPSILON * EPSILON) {
        return current;
    }

    const Vec3 currentUp = current.rotate(Vec3::unitY()).normalized();
    const float d = clamp(dot(currentUp, desiredUp), -1.0f, 1.0f);

    if (d > 0.9999f) {
        return current;
    }

    if (d < -0.9999f) {
        // 180-degree flip: rotate cleanly around local right axis to avoid gimbal singularity
        Vec3 axis = current.rotate(Vec3::unitX());
        if (axis.lengthSq() <= EPSILON * EPSILON) {
            axis = Vec3::unitX();
        }
        return (Quat::fromAxisAngle(axis, PI) * current).normalized();
    }

    const Vec3 axis = cross(currentUp, desiredUp).normalized();
    const float angle = std::acos(d);
    return (Quat::fromAxisAngle(axis, angle) * current).normalized();
}

void GravitySystem::clear() {
    m_zones.clear();
    m_personalGravities.clear();
    m_nextZoneId = 1;
}

void GravitySystem::setDefaultGravity(const Vec3& g, PhysicsWorld* world) {
    m_defaultGravity = g;
    if (world) {
        world->setGravity(g);
    }
}

std::uint32_t GravitySystem::addZone(GravityZone zone, PhysicsWorld* world) {
    zone.id = m_nextZoneId++;
    if (zone.lifetime > 0.0f && zone.maxLifetime <= 0.0f) {
        zone.maxLifetime = zone.lifetime;
    }
    if (world) {
        world->wakeBodiesInAABB(zone.worldAABB());
    }
    m_zones.push_back(zone);
    return zone.id;
}

bool GravitySystem::removeZone(std::uint32_t zoneId, PhysicsWorld* world) {
    for (auto it = m_zones.begin(); it != m_zones.end(); ++it) {
        if (it->id == zoneId) {
            if (world) {
                world->wakeBodiesInAABB(it->worldAABB());
            }
            m_zones.erase(it);
            return true;
        }
    }
    return false;
}

void GravitySystem::setPersonalGravity(BodyId bodyId, const Vec3& gravity, PhysicsWorld* world) {
    m_personalGravities[bodyId] = gravity;
    if (world) {
        if (RigidBody* body = world->getBody(bodyId)) {
            body->setGravityOverride(gravity);
        }
    }
}

void GravitySystem::clearPersonalGravity(BodyId bodyId, PhysicsWorld* world) {
    m_personalGravities.erase(bodyId);
    if (world) {
        if (RigidBody* body = world->getBody(bodyId)) {
            body->clearGravityOverride();
        }
    }
}

std::optional<Vec3> GravitySystem::personalGravity(BodyId bodyId) const {
    auto it = m_personalGravities.find(bodyId);
    if (it != m_personalGravities.end()) {
        return it->second;
    }
    return std::nullopt;
}

Vec3 GravitySystem::computeGravityFor(BodyId bodyId, const Vec3& position) const {
    const GravityZone* bestZone = nullptr;
    for (const GravityZone& z : m_zones) {
        if (z.containsPoint(position)) {
            if (!bestZone || z.priority >= bestZone->priority) {
                bestZone = &z;
            }
        }
    }

    if (bestZone) {
        return bestZone->evaluate(position, m_defaultGravity);
    }

    auto it = m_personalGravities.find(bodyId);
    if (it != m_personalGravities.end()) {
        return it->second;
    }

    return m_defaultGravity;
}

void GravitySystem::step(PhysicsWorld& world, float dt) {
    // 1. Expire temporary gravity fields (e.g. vortex grenades) and wake affected bodies
    for (auto it = m_zones.begin(); it != m_zones.end(); ) {
        if (it->lifetime > 0.0f) {
            it->lifetime -= dt;
            if (it->lifetime <= 0.0f) {
                world.wakeBodiesInAABB(it->worldAABB());
                it = m_zones.erase(it);
                continue;
            }
        }
        ++it;
    }

    // 2. Apply effective gravity to every dynamic body
    world.forEachBody([&](RigidBody& body) {
        if (!body.isDynamic()) return;
        const Vec3 g = computeGravityFor(body.id(), body.position());
        body.setGravityOverride(g * body.gravityScale());
    });
}

} // namespace game

