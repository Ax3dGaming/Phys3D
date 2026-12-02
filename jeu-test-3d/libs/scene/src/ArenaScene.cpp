#include "scene/ArenaScene.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace game {

using namespace phys3d;

namespace {

inline Color4 toColor4(const MapColor& c) noexcept {
    return Color4{c.r, c.g, c.b, c.a};
}

} // namespace

BodyId ArenaScene::addBody(const RigidBodyDesc& desc, const Color4& color) {
    const BodyId id = m_world.createBody(desc);
    m_visuals[id] = EntityVisual{color};
    return id;
}

void ArenaScene::updateGlobalGravity() {
    const Vec3 base = (m_currentMap.defaultGravity.lengthSq() > EPSILON)
        ? m_currentMap.defaultGravity
        : Vec3{0.0f, -9.81f, 0.0f};
    const float scale = m_lowGravity ? 0.30f : 1.0f;
    const float sign = m_invertedGravity ? -1.0f : 1.0f;
    m_gravity.setDefaultGravity(base * (scale * sign), &m_world);
}

void ArenaScene::setupCallbacks() {
    CollisionCallbacks cb;

    cb.onCollisionEnter = [this](const CollisionEvent& ev) {
        ++m_totalCollisions;

        auto checkRocket = [&](BodyId maybeRocket, BodyId other) {
            if (!m_rockets.count(maybeRocket) || other == m_player.bodyId()) return;
            if (const RigidBody* rb = m_world.getBody(maybeRocket)) {
                m_pendingDetonations.push_back({maybeRocket, rb->position()});
            }
        };
        checkRocket(ev.bodyA, ev.bodyB);
        checkRocket(ev.bodyB, ev.bodyA);

        const BodyId pid = m_player.bodyId();
        if (ev.bodyA == pid || ev.bodyB == pid) {
            const BodyId otherId = (ev.bodyA == pid) ? ev.bodyB : ev.bodyA;
            const RigidBody* player = m_world.getBody(pid);
            const RigidBody* other = m_world.getBody(otherId);
            if (player && other && other->isDynamic()) {
                const float relSpeed = (other->linearVelocity() - player->linearVelocity()).length();
                if (relSpeed > 9.0f) {
                    const float effMass = std::min(other->mass(), 5.0f);
                    const float dmg = clamp((relSpeed - 9.0f) * effMass * 1.2f, 4.0f, 35.0f);
                    m_pendingImpactDamage = std::max(m_pendingImpactDamage, dmg);
                }
            }
        }
    };

    cb.onTriggerEnter = [this](const TriggerEvent& ev) {
        auto it = m_utilityZones.find(ev.triggerBody);
        if (it == m_utilityZones.end()) return;

        const UtilityZoneEntry& uz = it->second;
        switch (uz.type) {
            case UtilityZoneType::JumpPad:
                m_pendingJumpLaunches.push_back({ev.otherBody, uz.impulse});
                break;
            case UtilityZoneType::Hazard:
                if (ev.otherBody == m_player.bodyId()) {
                    m_activeHazards.insert(ev.triggerBody);
                }
                break;
            case UtilityZoneType::Heal:
                if (ev.otherBody == m_player.bodyId()) {
                    m_activeHeals.insert(ev.triggerBody);
                }
                break;
            case UtilityZoneType::Goal:
                if (m_targetIds.count(ev.otherBody)) {
                    if (m_scoredTargets.insert(ev.otherBody).second) {
                        std::cout << "[GOAL!] Cible doree dans la zone ! Score : "
                                  << m_scoredTargets.size() << "/" << m_targetIds.size() << "\n";
                    }
                }
                break;
        }
    };

    cb.onTriggerExit = [this](const TriggerEvent& ev) {
        auto it = m_utilityZones.find(ev.triggerBody);
        if (it == m_utilityZones.end()) return;

        const UtilityZoneEntry& uz = it->second;
        if (uz.type == UtilityZoneType::Hazard && ev.otherBody == m_player.bodyId()) {
            m_activeHazards.erase(ev.triggerBody);
        } else if (uz.type == UtilityZoneType::Heal && ev.otherBody == m_player.bodyId()) {
            m_activeHeals.erase(ev.triggerBody);
        } else if (uz.type == UtilityZoneType::Goal) {
            if (m_scoredTargets.erase(ev.otherBody) > 0) {
                std::cout << "[GOAL] Une cible est sortie de la zone. Score : "
                          << m_scoredTargets.size() << "/" << m_targetIds.size() << "\n";
            }
        }
    };

    m_world.setCallbacks(cb);
}

void ArenaScene::loadMap(const MapData& map, Camera& camera) {
    m_currentMap = map;
    reset(camera);
}

void ArenaScene::reset(Camera& camera) {
    m_world.clear();
    m_gravity.clear();
    m_visuals.clear();
    m_gravityZoneColors.clear();
    m_utilityZones.clear();
    m_kinematics.clear();
    m_activeHazards.clear();
    m_activeHeals.clear();
    m_targetIds.clear();
    m_scoredTargets.clear();
    m_projectiles.clear();
    m_rockets.clear();
    m_pendingDetonations.clear();
    m_lasers.clear();
    m_explosions.clear();
    m_pendingJumpLaunches.clear();
    m_shootCooldown = 0.0f;
    m_hitmarkerTimer = 0.0f;
    m_pendingImpactDamage = 0.0f;
    m_accumulator = 0.0f;
    m_renderAlpha = 0.0f;
    m_tickCount = 0;
    m_latchedActions = {};
    m_simTime = 0.0f;
    m_invertedGravity = false;
    m_totalCollisions = 0;

    updateGlobalGravity();
    setupCallbacks();

    // 1. Optional infinite ground plane
    if (m_currentMap.hasGroundPlane) {
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.collider = Collider::makePlane(Vec3::unitY(), m_currentMap.groundY);
        d.material = Material{0.25f, 0.75f, 0.55f};
        d.filter = {LAYER_WORLD, LAYER_ALL};
        addBody(d, toColor4(m_currentMap.groundColor));
    }

    // 2. Player spawn from first spawn point
    Vec3 spawnPos{0.0f, 1.8f, 10.0f};
    float spawnYaw = 0.0f;
    Vec3 spawnGravDir{0.0f, -1.0f, 0.0f};
    if (!m_currentMap.spawnPoints.empty()) {
        const MapSpawnPoint& sp = m_currentMap.spawnPoints.front();
        spawnPos = sp.position;
        spawnYaw = sp.yawDeg * DEG_TO_RAD;
        if (sp.gravityDir.lengthSq() > EPSILON) {
            spawnGravDir = sp.gravityDir.normalized();
        }
    }

    {
        const BodyId pid = m_player.spawn(m_world, m_gravity, spawnPos, camera);
        m_visuals[pid] = EntityVisual{{0.2f, 0.6f, 0.95f, 1.0f}};
        camera.resetAngles(spawnYaw, -0.08f);
        if (distanceSq(spawnGravDir, {0.0f, -1.0f, 0.0f}) > 1e-4f) {
            const float mag = m_gravity.defaultGravity().length();
            m_gravity.setPersonalGravity(pid, spawnGravDir * mag, &m_world);
        }
    }

    // 3. Blocks (static walls/ramps, dynamic props/targets, kinematic platforms)
    for (const MapBlock& mb : m_currentMap.blocks) {
        RigidBodyDesc d;
        d.type = mb.bodyType;
        d.position = mb.position;
        d.orientation = eulerDegToQuat(mb.rotationDeg);
        d.mass = mb.mass;
        d.material = mb.material;
        d.filter = {(mb.bodyType == BodyType::Dynamic) ? LAYER_DYNAMIC : LAYER_WORLD, LAYER_ALL};

        switch (mb.shape) {
            case ShapeType::Sphere:
                d.collider = Collider::makeSphere(mb.radius);
                break;
            case ShapeType::Capsule:
                d.collider = Collider::makeCapsule(mb.radius, mb.halfHeight);
                break;
            case ShapeType::Plane:
                d.collider = Collider::makePlane(Vec3::unitY(), mb.position.y);
                break;
            case ShapeType::Box:
            default:
                d.collider = Collider::makeBox(mb.halfExtents);
                break;
        }

        const BodyId id = addBody(d, toColor4(mb.color));
        if (mb.isTarget) {
            m_targetIds.insert(id);
        }
        if (mb.bodyType == BodyType::Kinematic) {
            m_kinematics.push_back({id, mb.kinematicVelAmp, mb.kinematicVelFreq});
        }
    }

    // 4. Utility trigger zones (JumpPad, Hazard, Heal, Goal)
    for (const MapUtilityZone& uz : m_currentMap.utilityZones) {
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.position = uz.position;
        d.collider = Collider::makeBox(uz.halfExtents);
        d.isTrigger = true;
        d.filter = {LAYER_TRIGGER, LAYER_ALL};

        const BodyId id = addBody(d, toColor4(uz.color));
        m_utilityZones[id] = UtilityZoneEntry{uz.type, uz.impulse, uz.rate};
    }

    // 5. Gravity zones
    for (const MapGravityZone& mz : m_currentMap.gravityZones) {
        GravityZone z;
        z.isSphere = mz.isSphere;
        z.transform = Transform(mz.position, eulerDegToQuat(mz.rotationDeg));
        z.halfExtents = mz.halfExtents;
        z.radius = mz.radius;
        z.mode = mz.mode;
        z.gravity = mz.gravity;
        z.scale = mz.scale;
        z.radialStrength = mz.radialStrength;
        z.priority = mz.priority;

        const std::uint32_t zid = m_gravity.addZone(z, &m_world);
        m_gravityZoneColors[zid] = toColor4(mz.color);
    }

    std::cout << "[Map] Chargee : '" << m_currentMap.name << "' ("
              << m_world.bodyCount() << " corps, "
              << m_gravity.zones().size() << " zones gravite, "
              << m_targetIds.size() << " cibles).\n";
}

void ArenaScene::fireActiveWeapon(const Vec3& origin, const Vec3& dir) {
    if (m_shootCooldown > 0.0f) return;
    switch (m_activeWeapon) {
        case WeaponType::PulseRifle:       firePulseRifle(origin, dir); break;
        case WeaponType::RocketLauncher:   fireRocketLauncher(origin, dir); break;
        case WeaponType::GravityDisruptor: fireGravityDisruptor(origin, dir); break;
    }
}

void ArenaScene::firePulseRifle(const Vec3& origin, const Vec3& dir) {
    m_shootCooldown = 0.22f;
    m_shootCooldownMax = 0.22f;

    RaycastHit hit;
    const Ray ray(origin, dir, 85.0f);
    if (m_world.raycast(ray, hit, LAYER_WORLD | LAYER_DYNAMIC, false, m_player.bodyId())) {
        m_lasers.push_back({origin - m_player.upVector() * 0.12f, hit.point, {0.25f, 0.92f, 1.0f, 1.0f}, 0.22f});
        if (RigidBody* body = m_world.getBody(hit.bodyId)) {
            if (body->isDynamic()) {
                body->wakeUp();
                body->applyImpulseAtPoint(dir * 22.0f + m_player.upVector() * 3.5f, hit.point);
                m_hitmarkerTimer = 0.16f;
            }
        }
    } else {
        m_lasers.push_back({origin - m_player.upVector() * 0.12f, ray.pointAt(55.0f), {0.25f, 0.92f, 1.0f, 1.0f}, 0.18f});
    }
}

void ArenaScene::fireRocketLauncher(const Vec3& origin, const Vec3& dir) {
    m_shootCooldown = 0.70f;
    m_shootCooldownMax = 0.70f;

    RigidBodyDesc b;
    b.type = BodyType::Dynamic;
    b.position = origin + dir * 1.4f;
    b.linearVelocity = dir * 28.0f;
    b.collider = Collider::makeSphere(0.28f);
    b.mass = 2.0f;
    b.gravityScale = 0.25f;
    b.linearDamping = 0.0f;
    b.material = Material{0.1f, 0.2f, 0.1f};
    b.filter = {LAYER_DYNAMIC, LAYER_ALL};

    const BodyId id = addBody(b, {1.0f, 0.45f, 0.12f, 1.0f});
    m_projectiles.push_back(id);
    m_rockets.insert(id);

    if (m_projectiles.size() > 35) {
        const BodyId oldId = m_projectiles.front();
        m_projectiles.erase(m_projectiles.begin());
        m_rockets.erase(oldId);
        m_world.destroyBody(oldId);
        m_visuals.erase(oldId);
    }
}

void ArenaScene::fireGravityDisruptor(const Vec3& origin, const Vec3& dir) {
    m_shootCooldown = 0.80f;
    m_shootCooldownMax = 0.80f;

    RaycastHit hit;
    const Ray ray(origin, dir, 75.0f);
    if (m_world.raycast(ray, hit, LAYER_WORLD | LAYER_DYNAMIC, false, m_player.bodyId())) {
        m_lasers.push_back({origin - m_player.upVector() * 0.12f, hit.point, {0.78f, 0.25f, 1.0f, 1.0f}, 0.30f});
        if (RigidBody* body = m_world.getBody(hit.bodyId); body && body->isDynamic()) {
            // Flip that object's gravity upside down!
            const Vec3 curG = m_gravity.computeGravityFor(hit.bodyId, body->position());
            const Vec3 flippedG = (curG.lengthSq() > 0.25f) ? (-curG) : Vec3{0.0f, 9.81f, 0.0f};
            m_gravity.setPersonalGravity(hit.bodyId, flippedG, &m_world);
            body->wakeUp();
            body->applyImpulse(flippedG.normalized() * 12.0f);
            m_hitmarkerTimer = 0.20f;
        } else {
            // Spawn a 5s Gravity Vortex right where the beam hit!
            GravityZone vortex;
            vortex.isSphere = true;
            vortex.transform = Transform(hit.point + hit.normal * 2.0f);
            vortex.radius = 6.2f;
            vortex.mode = GravityZoneMode::Radial;
            vortex.radialStrength = 20.0f;
            vortex.priority = 25;
            vortex.lifetime = 5.0f;
            vortex.maxLifetime = 5.0f;
            const std::uint32_t zid = m_gravity.addZone(vortex, &m_world);
            m_gravityZoneColors[zid] = {0.32f, 0.72f, 1.0f, 0.18f};
        }
    } else {
        m_lasers.push_back({origin - m_player.upVector() * 0.12f, ray.pointAt(50.0f), {0.78f, 0.25f, 1.0f, 1.0f}, 0.22f});
    }
}

void ArenaScene::detonateAt(const Vec3& center, float radius) {
    std::vector<BodyId> affected;
    m_world.overlapSphere(center, radius, affected, LAYER_DYNAMIC | LAYER_PLAYER, false);

    for (BodyId id : affected) {
        if (RigidBody* body = m_world.getBody(id)) {
            if (!body->isDynamic()) continue;
            Vec3 diff = body->position() - center;
            float dist = diff.length();
            Vec3 pushDir = (dist > 0.05f) ? (diff / dist) : m_player.upVector();
            float falloff = clamp(1.0f - dist / radius, 0.18f, 1.0f);
            body->wakeUp();
            if (id == m_player.bodyId()) {
                body->applyImpulse((pushDir + m_player.upVector() * 0.4f).normalized() * (650.0f * falloff));
            } else {
                body->applyImpulse((pushDir + m_player.upVector() * 0.55f).normalized() * (28.0f * falloff));
            }
        }
    }
    m_explosions.push_back({center, radius, 0.35f});
}

void ArenaScene::shootBall(const Vec3& origin, const Vec3& dir) {
    RigidBodyDesc b;
    b.type = BodyType::Dynamic;
    b.position = origin + dir * 1.35f;
    b.linearVelocity = dir * 24.0f;
    b.angularVelocity = Vec3{dir.z * 8.0f, 0.0f, -dir.x * 8.0f};
    b.collider = Collider::makeSphere(0.35f);
    b.mass = 3.2f;
    b.material = Material{0.62f, 0.55f, 0.4f};
    b.filter = {LAYER_DYNAMIC, LAYER_ALL};

    const BodyId id = addBody(b, {0.18f, 0.22f, 0.28f, 1.0f});
    m_projectiles.push_back(id);

    if (m_projectiles.size() > 35) {
        const BodyId oldId = m_projectiles.front();
        m_projectiles.erase(m_projectiles.begin());
        m_world.destroyBody(oldId);
        m_visuals.erase(oldId);
    }
}

void ArenaScene::raycastPush(const Vec3& origin, const Vec3& dir) {
    RaycastHit hit;
    const Ray ray(origin, dir, 60.0f);
    if (m_world.raycast(ray, hit, LAYER_WORLD | LAYER_DYNAMIC, false, m_player.bodyId())) {
        m_lasers.push_back({origin - m_player.upVector() * 0.15f, hit.point, {1.0f, 0.92f, 0.2f, 1.0f}, 0.25f});
        if (RigidBody* body = m_world.getBody(hit.bodyId)) {
            if (body->isDynamic()) {
                body->wakeUp();
                body->applyImpulseAtPoint(dir * 22.0f + m_player.upVector() * 4.0f, hit.point);
            }
        }
    } else {
        m_lasers.push_back({origin - m_player.upVector() * 0.15f, ray.pointAt(40.0f), {1.0f, 0.92f, 0.2f, 1.0f}, 0.18f});
    }
}

void ArenaScene::spawnShape(ShapeType shape, const Vec3& origin, const Vec3& dir) {
    RigidBodyDesc d;
    d.type = BodyType::Dynamic;
    d.position = origin + dir * 3.5f;
    d.linearVelocity = dir * 3.5f;
    d.filter = {LAYER_DYNAMIC, LAYER_ALL};

    Color4 color{0.8f, 0.8f, 0.8f, 1.0f};
    if (shape == ShapeType::Box) {
        d.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
        d.mass = 2.0f;
        d.material = Material{0.2f, 0.7f, 0.5f};
        color = {0.90f, 0.48f, 0.24f, 1.0f};
    } else if (shape == ShapeType::Sphere) {
        d.collider = Collider::makeSphere(0.45f);
        d.mass = 1.6f;
        d.material = Material{0.82f, 0.45f, 0.3f};
        color = {0.20f, 0.82f, 0.65f, 1.0f};
    } else {
        d.collider = Collider::makeCapsule(0.32f, 0.55f);
        d.mass = 1.5f;
        d.material = Material{0.35f, 0.6f, 0.45f};
        color = {0.72f, 0.40f, 0.92f, 1.0f};
    }

    addBody(d, color);
}

void ArenaScene::triggerExplosion(const Vec3& origin, const Vec3& dir) {
    RaycastHit hit;
    Vec3 center = origin + dir * 6.5f;
    if (m_world.raycast(Ray(origin, dir, 18.0f), hit, LAYER_WORLD | LAYER_DYNAMIC, false, m_player.bodyId())) {
        center = hit.point + hit.normal * 0.4f;
    }

    const float radius = 6.0f;
    std::vector<BodyId> affected;
    m_world.overlapSphere(center, radius, affected, LAYER_DYNAMIC, false);

    for (BodyId id : affected) {
        if (RigidBody* body = m_world.getBody(id)) {
            if (!body->isDynamic()) continue;
            Vec3 diff = body->position() - center;
            float dist = diff.length();
            Vec3 pushDir = (dist > 0.05f) ? (diff / dist) : m_player.upVector();
            float falloff = clamp(1.0f - dist / radius, 0.15f, 1.0f);
            body->wakeUp();
            body->applyImpulse((pushDir + m_player.upVector() * 0.65f).normalized() * (26.0f * falloff));
        }
    }

    m_explosions.push_back({center, radius, 0.35f});
}

void ArenaScene::gravityShift(const Vec3& origin, const Vec3& dir) {
    RaycastHit hit;
    const Ray ray(origin, dir, 60.0f);
    if (!m_world.raycast(ray, hit, LAYER_WORLD, false, m_player.bodyId())) {
        return;
    }

    if (!m_player.vitals().consumeStamina(25.0f)) {
        std::cout << "[Gravity Shift] Pas assez de stamina !\n";
        return;
    }

    const float mag = m_lowGravity ? 3.5f : 9.81f;
    const Vec3 newGravity = (-hit.normal.normalized()) * mag;
    m_gravity.setPersonalGravity(m_player.bodyId(), newGravity, &m_world);
    m_lasers.push_back({origin - m_player.upVector() * 0.15f, hit.point, {0.65f, 0.30f, 1.0f, 1.0f}, 0.35f});
}

void ArenaScene::spawnGravityVortex(const Vec3& origin, const Vec3& dir) {
    if (!m_player.vitals().consumeStamina(20.0f)) {
        std::cout << "[Vortex] Pas assez de stamina !\n";
        return;
    }

    RaycastHit hit;
    Vec3 center = origin + dir * 8.0f;
    if (m_world.raycast(Ray(origin, dir, 22.0f), hit, LAYER_WORLD | LAYER_DYNAMIC, false, m_player.bodyId())) {
        center = hit.point + hit.normal * 2.2f;
    }

    GravityZone vortex;
    vortex.isSphere = true;
    vortex.transform = Transform(center);
    vortex.radius = 6.5f;
    vortex.mode = GravityZoneMode::Radial;
    vortex.radialStrength = 20.0f;
    vortex.priority = 25;
    vortex.lifetime = 6.0f;
    vortex.maxLifetime = 6.0f;
    const std::uint32_t zid = m_gravity.addZone(vortex, &m_world);
    m_gravityZoneColors[zid] = {0.32f, 0.72f, 1.0f, 0.18f};

    m_lasers.push_back({origin - m_player.upVector() * 0.15f, center, {0.35f, 0.80f, 1.0f, 1.0f}, 0.30f});
}

void ArenaScene::invertGlobalGravity() {
    m_invertedGravity = !m_invertedGravity;
    updateGlobalGravity();
    std::cout << "[Gravite Globale] " << (m_invertedGravity ? "INVERSEE" : "NORMALE") << "\n";
}

void ArenaScene::updateKinematicPlatforms() {
    for (const KinematicEntry& k : m_kinematics) {
        if (RigidBody* plat = m_world.getBody(k.bodyId)) {
            const float vx = (k.velFreq.x != 0.0f) ? std::cos(m_simTime * k.velFreq.x) * k.velAmp.x : 0.0f;
            const float vy = (k.velFreq.y != 0.0f) ? std::sin(m_simTime * k.velFreq.y) * k.velAmp.y : 0.0f;
            const float vz = (k.velFreq.z != 0.0f) ? std::cos(m_simTime * k.velFreq.z) * k.velAmp.z : 0.0f;
            plat->setLinearVelocity({vx, vy, vz});
        }
    }
}

void ArenaScene::processJumpLaunches() {
    for (const PendingJump& pj : m_pendingJumpLaunches) {
        if (RigidBody* b = m_world.getBody(pj.bodyId)) {
            if (b->isDynamic()) {
                b->wakeUp();
                Vec3 v = b->linearVelocity();
                const float scale = m_lowGravity ? 0.65f : 1.0f;
                if (std::abs(pj.impulse.x) > EPSILON) v.x = pj.impulse.x * scale;
                if (std::abs(pj.impulse.y) > EPSILON) v.y = pj.impulse.y * scale;
                if (std::abs(pj.impulse.z) > EPSILON) v.z = pj.impulse.z * scale;
                b->setLinearVelocity(v);
            }
        }
    }
    m_pendingJumpLaunches.clear();
}

void ArenaScene::updateEffects(float dt) {
    m_shootCooldown = std::max(0.0f, m_shootCooldown - dt);
    m_hitmarkerTimer = std::max(0.0f, m_hitmarkerTimer - dt);

    for (auto it = m_lasers.begin(); it != m_lasers.end(); ) {
        it->timeLeft -= dt;
        if (it->timeLeft <= 0.0f) it = m_lasers.erase(it);
        else ++it;
    }
    for (auto it = m_explosions.begin(); it != m_explosions.end(); ) {
        it->timeLeft -= dt;
        if (it->timeLeft <= 0.0f) it = m_explosions.erase(it);
        else ++it;
    }
}

void ArenaScene::latchActions(const FrameInput& in) {
    m_latchedActions.jumpPressed                |= in.jumpPressed;
    m_latchedActions.shootPressed               |= in.shootPressed;
    m_latchedActions.raycastPushPressed         |= in.raycastPushPressed;
    m_latchedActions.spawnBoxPressed            |= in.spawnBoxPressed;
    m_latchedActions.spawnSpherePressed         |= in.spawnSpherePressed;
    m_latchedActions.spawnCapsulePressed        |= in.spawnCapsulePressed;
    m_latchedActions.explodePressed             |= in.explodePressed;
    m_latchedActions.gravityShiftPressed        |= in.gravityShiftPressed;
    m_latchedActions.gravityResetPressed        |= in.gravityResetPressed;
    m_latchedActions.gravityVortexPressed       |= in.gravityVortexPressed;
    m_latchedActions.invertGlobalGravityPressed |= in.invertGlobalGravityPressed;
    m_latchedActions.toggleGravityPressed       |= in.toggleGravityPressed;
    m_latchedActions.toggleDebugPressed         |= in.toggleDebugPressed;
    m_latchedActions.resetPressed               |= in.resetPressed;
}

FrameInput ArenaScene::consumeLatchedActions(const FrameInput& live) {
    FrameInput combined = live;
    combined.jumpPressed                = m_latchedActions.jumpPressed;
    combined.shootPressed               = m_latchedActions.shootPressed;
    combined.raycastPushPressed         = m_latchedActions.raycastPushPressed;
    combined.spawnBoxPressed            = m_latchedActions.spawnBoxPressed;
    combined.spawnSpherePressed         = m_latchedActions.spawnSpherePressed;
    combined.spawnCapsulePressed        = m_latchedActions.spawnCapsulePressed;
    combined.explodePressed             = m_latchedActions.explodePressed;
    combined.gravityShiftPressed        = m_latchedActions.gravityShiftPressed;
    combined.gravityResetPressed        = m_latchedActions.gravityResetPressed;
    combined.gravityVortexPressed       = m_latchedActions.gravityVortexPressed;
    combined.invertGlobalGravityPressed = m_latchedActions.invertGlobalGravityPressed;
    combined.toggleGravityPressed       = m_latchedActions.toggleGravityPressed;
    combined.toggleDebugPressed         = m_latchedActions.toggleDebugPressed;
    combined.resetPressed               = m_latchedActions.resetPressed;
    m_latchedActions = {};
    return combined;
}

void ArenaScene::stepFixed(Camera& camera, const FrameInput& input, float fixedDt) {
    if (input.resetPressed) {
        reset(camera);
        return;
    }

    if (input.toggleGravityPressed) {
        m_lowGravity = !m_lowGravity;
        updateGlobalGravity();
        std::cout << "[Gravite] " << (m_lowGravity ? "Lune" : "Terre") << "\n";
    }

    if (input.invertGlobalGravityPressed) {
        invertGlobalGravity();
    }

    if (input.toggleDebugPressed) {
        m_debugMode = !m_debugMode;
    }

    m_gravity.step(m_world, fixedDt);
    m_player.stepFixed(m_world, m_gravity, camera, input, fixedDt, m_lowGravity);

    if (m_player.vitals().isAlive()) {
        const Vec3 eye = m_player.eyePosition(m_world);
        const Vec3 dir = camera.forward();

        if (input.shootPressed || input.shootHeld) fireActiveWeapon(eye, dir);
        if (input.raycastPushPressed || input.gravityShiftPressed) gravityShift(eye, dir);
        if (input.spawnBoxPressed)      spawnShape(ShapeType::Box, eye, dir);
        if (input.spawnSpherePressed)   spawnShape(ShapeType::Sphere, eye, dir);
        if (input.spawnCapsulePressed)  spawnShape(ShapeType::Capsule, eye, dir);
        if (input.explodePressed)       triggerExplosion(eye, dir);
        if (input.gravityResetPressed)  m_gravity.clearPersonalGravity(m_player.bodyId(), &m_world);
        if (input.gravityVortexPressed) spawnGravityVortex(eye, dir);
    }

    m_simTime += fixedDt;
    ++m_tickCount;
    updateKinematicPlatforms();
    m_world.fixedStep(fixedDt);

    if (!m_pendingDetonations.empty()) {
        std::unordered_set<BodyId> done;
        for (const auto& det : m_pendingDetonations) {
            if (!done.insert(det.rocketBodyId).second) continue;
            if (m_rockets.erase(det.rocketBodyId) > 0) {
                m_projectiles.erase(std::remove(m_projectiles.begin(), m_projectiles.end(), det.rocketBodyId), m_projectiles.end());
                m_visuals.erase(det.rocketBodyId);
                m_world.destroyBody(det.rocketBodyId);
                detonateAt(det.position, 5.5f);
            }
        }
        m_pendingDetonations.clear();
    }

    processJumpLaunches();

    if (m_pendingImpactDamage > 0.0f) {
        if (m_player.vitals().takeDamage(m_pendingImpactDamage)) {
            if (!m_player.vitals().isAlive()) {
                std::cout << "[Mort] Vous etes mort ! Respawn automatique dans 2s...\n";
            }
        }
        m_pendingImpactDamage = 0.0f;
    }

    if (m_player.vitals().isAlive()) {
        for (BodyId hid : m_activeHazards) {
            auto it = m_utilityZones.find(hid);
            const float rate = (it != m_utilityZones.end()) ? it->second.rate : 28.0f;
            const bool wasAlive = m_player.vitals().isAlive();
            m_player.vitals().takeDamage(rate * fixedDt, true);
            if (wasAlive && !m_player.vitals().isAlive()) {
                std::cout << "[Mort] Zone de danger ! Respawn automatique dans 2s...\n";
            }
        }
        for (BodyId hid : m_activeHeals) {
            auto it = m_utilityZones.find(hid);
            const float rate = (it != m_utilityZones.end()) ? it->second.rate : 35.0f;
            m_player.vitals().heal(rate * fixedDt);
            m_player.vitals().restoreStamina(rate * 1.3f * fixedDt);
        }
    }

    updateEffects(fixedDt);
}

void ArenaScene::update(const FrameInput& input, Camera& camera, float frameDt) {
    if (m_player.vitals().isAlive() && (input.mouseDeltaX != 0 || input.mouseDeltaY != 0)) {
        camera.applyMouseDelta(input.mouseDeltaX, input.mouseDeltaY);
    }

    // Weapon switching via 1/2/3 or mouse wheel in Solo mode too!
    if (input.weaponSelect >= 1 && input.weaponSelect <= 3) {
        m_activeWeapon = static_cast<WeaponType>(input.weaponSelect - 1);
    }
    if (input.weaponWheelDelta != 0) {
        int w = static_cast<int>(m_activeWeapon);
        w = (w + (input.weaponWheelDelta > 0 ? 2 : 1)) % 3;
        m_activeWeapon = static_cast<WeaponType>(w);
    }

    latchActions(input);

    const float clampedDt = std::min(frameDt, FIXED_DT * static_cast<float>(MAX_SUBSTEPS));
    m_accumulator += clampedDt;

    int steps = 0;
    while (m_accumulator >= FIXED_DT && steps < MAX_SUBSTEPS) {
        const FrameInput tickInput = consumeLatchedActions(input);
        stepFixed(camera, tickInput, FIXED_DT);
        m_accumulator -= FIXED_DT;
        ++steps;
    }

    m_renderAlpha = clamp(m_accumulator / FIXED_DT, 0.0f, 1.0f);
    m_player.syncCamera(m_world, camera, m_renderAlpha, frameDt);
}

void ArenaScene::render(Renderer& renderer, const Camera& camera, int width, int height) {
    const Scalar alpha = m_renderAlpha;

    renderer.beginFrame(width, height, camera);
    renderer.setWireframe(m_debugMode);

    RaycastHit aimHit;
    bool aimingAtDynamic = false;
    if (m_world.raycast(Ray(camera.position(), camera.forward(), 60.0f), aimHit, LAYER_WORLD | LAYER_DYNAMIC, false, m_player.bodyId())) {
        if (const RigidBody* hitBody = m_world.getBody(aimHit.bodyId)) {
            aimingAtDynamic = hitBody->isDynamic();
        }
    }

    // Pass 1: Opaque bodies
    std::vector<const RigidBody*> triggers;
    m_world.forEachBody([&](const RigidBody& body) {
        if (body.id() == m_player.bodyId()) return;
        if (body.isTrigger()) {
            triggers.push_back(&body);
            return;
        }

        const auto visIt = m_visuals.find(body.id());
        Color4 color = (visIt != m_visuals.end()) ? visIt->second.color : Color4{0.8f, 0.8f, 0.8f, 1.0f};

        if (m_debugMode && body.isDynamic() && body.isSleeping()) {
            color = {color.r * 0.45f + 0.15f, color.g * 0.45f + 0.25f, color.b * 0.45f + 0.45f, 1.0f};
        }

        const Transform tf = body.interpolatedTransform(alpha);
        const Collider& col = body.collider();
        const Transform colTf = col.worldTransform(tf);

        switch (col.type) {
            case ShapeType::Plane:
                renderer.drawGround(col.plane.distance, 180.0f, color);
                break;
            case ShapeType::Box:
                renderer.drawBox(colTf, col.box.halfExtents, color, false);
                break;
            case ShapeType::Sphere:
                renderer.drawSphere(colTf, col.sphere.radius, color, false);
                break;
            case ShapeType::Capsule:
                renderer.drawCapsule(colTf, col.capsule.radius, col.capsule.halfHeight, color, false);
                break;
        }
    });

    // Pass 2: Translucent trigger zones & gravity zones
    for (const RigidBody* trig : triggers) {
        const auto visIt = m_visuals.find(trig->id());
        Color4 color = (visIt != m_visuals.end()) ? visIt->second.color : Color4{0.2f, 0.9f, 0.4f, 0.35f};

        auto uIt = m_utilityZones.find(trig->id());
        if (uIt != m_utilityZones.end() && uIt->second.type == UtilityZoneType::Goal &&
            m_scoredTargets.size() == m_targetIds.size() && !m_targetIds.empty()) {
            color = {0.25f, 1.0f, 0.35f, 0.35f + 0.15f * std::sin(m_simTime * 6.0f)};
        }

        const Transform tf = trig->interpolatedTransform(alpha);
        const Collider& col = trig->collider();
        if (col.type == ShapeType::Box) {
            renderer.drawBox(col.worldTransform(tf), col.box.halfExtents, color, true);
        }
    }

    for (const GravityZone& z : m_gravity.zones()) {
        auto cIt = m_gravityZoneColors.find(z.id);
        Color4 col = (cIt != m_gravityZoneColors.end()) ? cIt->second : Color4{0.55f, 0.30f, 0.95f, 0.18f};
        if (z.maxLifetime > 0.0f) {
            col.a *= clamp(z.lifetime / z.maxLifetime, 0.2f, 1.0f);
        }
        if (z.isSphere) {
            renderer.drawSphere(z.transform, z.radius, col, true);
        } else {
            renderer.drawBox(z.transform, z.halfExtents, col, true);
        }
    }

    // Pass 3: Debug & visual effect lines
    std::vector<DebugLine> lines;

    for (const GravityZone& z : m_gravity.zones()) {
        if (z.isSphere) {
            const float phase = std::fmod(m_simTime * 1.4f, 1.0f);
            const float r = z.radius * (z.mode == GravityZoneMode::Radial ? (1.0f - phase * 0.75f) : (0.75f + 0.12f * std::sin(m_simTime * 2.5f)));
            const Color4 c{0.45f, 0.88f, 1.0f, 0.85f};
            const int segs = 24;
            for (int i = 0; i < segs; ++i) {
                const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI;
                const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI;
                lines.push_back({
                    z.transform.position + Vec3{std::cos(a0) * r, 0.0f, std::sin(a0) * r},
                    z.transform.position + Vec3{std::cos(a1) * r, 0.0f, std::sin(a1) * r},
                    c
                });
                lines.push_back({
                    z.transform.position + Vec3{0.0f, std::cos(a0) * r, std::sin(a0) * r},
                    z.transform.position + Vec3{0.0f, std::cos(a1) * r, std::sin(a1) * r},
                    c
                });
            }
        } else if (z.mode == GravityZoneMode::Directional && z.gravity.lengthSq() > 0.1f) {
            const Vec3 dir = z.gravity.normalized();
            Vec3 t1, t2;
            computeBasis(dir, t1, t2);
            const Color4 arrowCol = (dir.y > 0.5f)
                ? Color4{0.35f, 0.85f, 1.0f, 0.85f}
                : Color4{0.82f, 0.45f, 1.0f, 0.85f};
            const float scroll = std::fmod(m_simTime * 2.2f, 2.0f) - 1.0f;

            for (int k = -1; k <= 1; ++k) {
                const Vec3 base = z.transform.position + t1 * (static_cast<float>(k) * 2.2f) + dir * scroll;
                const Vec3 tip = base + dir * 2.2f;
                lines.push_back({base, tip, arrowCol});
                lines.push_back({tip, tip - dir * 0.45f + t1 * 0.35f, arrowCol});
                lines.push_back({tip, tip - dir * 0.45f - t1 * 0.35f, arrowCol});
            }
        }
    }

    for (const auto& l : m_lasers) {
        lines.push_back({l.start, l.end, l.color});
    }

    for (const auto& ex : m_explosions) {
        const float progress = 1.0f - (ex.timeLeft / 0.35f);
        const float r = ex.radius * (0.3f + 0.7f * progress);
        const Color4 c{1.0f, 0.45f, 0.1f, 1.0f - progress};
        const int segs = 20;
        for (int i = 0; i < segs; ++i) {
            const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI;
            const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI;
            lines.push_back({
                ex.center + Vec3{std::cos(a0) * r, 0.0f, std::sin(a0) * r},
                ex.center + Vec3{std::cos(a1) * r, 0.0f, std::sin(a1) * r},
                c
            });
            lines.push_back({
                ex.center + Vec3{std::cos(a0) * r, std::sin(a0) * r, 0.0f},
                ex.center + Vec3{std::cos(a1) * r, std::sin(a1) * r, 0.0f},
                c
            });
        }
    }

    if (m_debugMode) {
        for (const auto& m : m_world.lastManifolds()) {
            for (std::uint32_t i = 0; i < m.contactCount; ++i) {
                const Vec3& pt = m.contacts[i].position;
                const Vec3& n = m.normal;
                lines.push_back({pt, pt + n * 0.65f, {0.1f, 1.0f, 0.2f, 1.0f}});
                lines.push_back({pt - Vec3{0.1f, 0.0f, 0.0f}, pt + Vec3{0.1f, 0.0f, 0.0f}, {1.0f, 0.15f, 0.15f, 1.0f}});
                lines.push_back({pt - Vec3{0.0f, 0.0f, 0.1f}, pt + Vec3{0.0f, 0.0f, 0.1f}, {1.0f, 0.15f, 0.15f, 1.0f}});
            }
        }
    }

    renderer.setWireframe(false);
    renderer.drawDebugLines(lines);
    renderer.drawCrosshair(width, height, aimingAtDynamic, clamp(m_hitmarkerTimer / 0.16f, 0.0f, 1.0f), false);

    const Vitals& v = m_player.vitals();
    HudState hud;
    hud.healthRatio = v.healthRatio();
    hud.staminaRatio = v.staminaRatio();
    hud.exhausted = v.isExhausted();
    hud.alive = v.isAlive();
    hud.damageFlash = v.damageFlash();
    hud.healFlash = v.healFlash();
    renderer.drawHud(width, height, hud);
}

SceneStats ArenaScene::stats() const {
    SceneStats s;
    s.tickCount = m_tickCount;
    s.mapName = m_currentMap.name;
    s.scoredTargets = m_scoredTargets.size();
    s.totalTargets = m_targetIds.size();
    s.bodyCount = m_world.bodyCount();
    s.gravityZoneCount = m_gravity.zones().size();
    s.totalCollisions = m_totalCollisions;
    s.lowGravity = m_lowGravity;
    s.invertedGravity = m_invertedGravity;
    s.debugMode = m_debugMode;
    s.health = m_player.vitals().health();
    s.maxHealth = m_player.vitals().maxHealth();
    s.stamina = m_player.vitals().stamina();
    s.maxStamina = m_player.vitals().maxStamina();
    s.alive = m_player.vitals().isAlive();
    s.exhausted = m_player.vitals().isExhausted();
    s.activeWeapon = m_activeWeapon;
    s.weaponCooldownRatio = (m_shootCooldownMax > EPSILON) ? clamp(m_shootCooldown / m_shootCooldownMax, 0.0f, 1.0f) : 0.0f;
    s.playerUp = m_player.upVector();

    m_world.forEachBody([&](const RigidBody& body) {
        if (body.id() != m_player.bodyId() && body.isDynamic() && body.isSleeping()) {
            ++s.sleepingCount;
        }
    });

    for (const auto& m : m_world.lastManifolds()) {
        s.activeContacts += static_cast<int>(m.contactCount);
    }
    return s;
}

} // namespace game
