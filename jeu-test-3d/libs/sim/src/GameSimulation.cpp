#include "sim/GameSimulation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace game {

using namespace phys3d;

namespace {

const MapColor PLAYER_PALETTE[8] = {
    {0.20f, 0.62f, 0.96f, 1.0f}, // Blue
    {0.94f, 0.28f, 0.28f, 1.0f}, // Crimson
    {0.22f, 0.84f, 0.45f, 1.0f}, // Emerald
    {0.98f, 0.78f, 0.16f, 1.0f}, // Gold
    {0.72f, 0.34f, 0.94f, 1.0f}, // Violet
    {0.96f, 0.52f, 0.16f, 1.0f}, // Orange
    {0.18f, 0.86f, 0.88f, 1.0f}, // Cyan
    {0.94f, 0.36f, 0.74f, 1.0f}  // Magenta
};

} // namespace

void GameSimulation::updateGlobalGravity() {
    const Vec3 base = (m_map.defaultGravity.lengthSq() > EPSILON)
        ? m_map.defaultGravity
        : Vec3{0.0f, -9.81f, 0.0f};
    const float scale = m_lowGravity ? 0.30f : 1.0f;
    const float sign = m_invertedGravity ? -1.0f : 1.0f;
    m_gravity.setDefaultGravity(base * (scale * sign), &m_world);
}

void GameSimulation::setupCallbacks() {
    CollisionCallbacks cb;

    cb.onCollisionEnter = [this](const CollisionEvent& ev) {
        auto handlePlayerHit = [&](BodyId playerBodyId, BodyId otherBodyId) {
            auto pIt = m_bodyToPlayer.find(playerBodyId);
            if (pIt == m_bodyToPlayer.end()) return;
            auto recIt = m_players.find(pIt->second);
            if (recIt == m_players.end()) return;

            const RigidBody* pBody = m_world.getBody(playerBodyId);
            const RigidBody* oBody = m_world.getBody(otherBodyId);
            if (!pBody || !oBody || !oBody->isDynamic()) return;

            const float relSpeed = (oBody->linearVelocity() - pBody->linearVelocity()).length();
            auto dynIt = m_dynamics.find(otherBodyId);
            if (dynIt != m_dynamics.end() && dynIt->second.isProjectile) {
                if (dynIt->second.ownerId != recIt->second.id && relSpeed > 4.0f) {
                    const float dmg = clamp(relSpeed * 1.4f, 15.0f, 40.0f);
                    if (dmg > recIt->second.pendingImpactDamage) {
                        recIt->second.pendingImpactDamage = dmg;
                        recIt->second.lastAttacker = dynIt->second.ownerId;
                    }
                }
            } else if (relSpeed > 9.0f) {
                const float effMass = std::min(oBody->mass(), 5.0f);
                const float dmg = clamp((relSpeed - 9.0f) * effMass * 1.2f, 4.0f, 35.0f);
                recIt->second.pendingImpactDamage = std::max(recIt->second.pendingImpactDamage, dmg);
            }
        };

        handlePlayerHit(ev.bodyA, ev.bodyB);
        handlePlayerHit(ev.bodyB, ev.bodyA);
    };

    cb.onTriggerEnter = [this](const TriggerEvent& ev) {
        auto uIt = m_utilityZones.find(ev.triggerBody);
        if (uIt == m_utilityZones.end()) return;

        if (uIt->second.type == UtilityZoneType::JumpPad) {
            m_pendingJumps.push_back({ev.otherBody, uIt->second.impulse});
            return;
        }

        auto pIt = m_bodyToPlayer.find(ev.otherBody);
        if (pIt == m_bodyToPlayer.end()) return;
        auto recIt = m_players.find(pIt->second);
        if (recIt == m_players.end()) return;

        if (uIt->second.type == UtilityZoneType::Hazard) {
            recIt->second.activeHazards.insert(ev.triggerBody);
        } else if (uIt->second.type == UtilityZoneType::Heal) {
            recIt->second.activeHeals.insert(ev.triggerBody);
        }
    };

    cb.onTriggerExit = [this](const TriggerEvent& ev) {
        auto uIt = m_utilityZones.find(ev.triggerBody);
        if (uIt == m_utilityZones.end()) return;
        auto pIt = m_bodyToPlayer.find(ev.otherBody);
        if (pIt == m_bodyToPlayer.end()) return;
        auto recIt = m_players.find(pIt->second);
        if (recIt == m_players.end()) return;

        if (uIt->second.type == UtilityZoneType::Hazard) {
            recIt->second.activeHazards.erase(ev.triggerBody);
        } else if (uIt->second.type == UtilityZoneType::Heal) {
            recIt->second.activeHeals.erase(ev.triggerBody);
        }
    };

    m_world.setCallbacks(cb);
}

void GameSimulation::loadMap(const MapData& map) {
    m_map = map;
    reset();
}

void GameSimulation::reset() {
    // Preserve connected players' identities & scores across map reloads
    struct SavedPlayer {
        PlayerId id;
        std::string name;
        MapColor color;
        int kills;
        int deaths;
    };
    std::vector<SavedPlayer> saved;
    saved.reserve(m_players.size());
    for (const auto& [id, p] : m_players) {
        saved.push_back({p.id, p.name, p.color, p.kills, p.deaths});
    }

    m_world.clear();
    m_gravity.clear();
    m_players.clear();
    m_bodyToPlayer.clear();
    m_dynamics.clear();
    m_projectiles.clear();
    m_kinematics.clear();
    m_utilityZones.clear();
    m_gravityZoneColors.clear();
    m_pendingJumps.clear();
    m_events.clear();

    m_nextNetId = 1;
    m_tick = 0;
    m_simTime = 0.0f;
    m_lowGravity = false;
    m_invertedGravity = false;
    m_spawnCursor = 0;

    updateGlobalGravity();
    setupCallbacks();

    if (m_map.hasGroundPlane) {
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.collider = Collider::makePlane(Vec3::unitY(), m_map.groundY);
        d.material = Material{0.25f, 0.75f, 0.55f};
        d.filter = {LAYER_WORLD, LAYER_ALL};
        m_world.createBody(d);
    }

    for (const MapBlock& mb : m_map.blocks) {
        RigidBodyDesc d;
        d.type = mb.bodyType;
        d.position = mb.position;
        d.orientation = eulerDegToQuat(mb.rotationDeg);
        d.mass = mb.mass;
        d.material = mb.material;
        d.filter = {(mb.bodyType == BodyType::Dynamic) ? LAYER_DYNAMIC : LAYER_WORLD, LAYER_ALL};

        switch (mb.shape) {
            case ShapeType::Sphere:  d.collider = Collider::makeSphere(mb.radius); break;
            case ShapeType::Capsule: d.collider = Collider::makeCapsule(mb.radius, mb.halfHeight); break;
            case ShapeType::Plane:   d.collider = Collider::makePlane(Vec3::unitY(), mb.position.y); break;
            case ShapeType::Box:
            default:                 d.collider = Collider::makeBox(mb.halfExtents); break;
        }

        const BodyId id = m_world.createBody(d);
        if (mb.bodyType != BodyType::Static) {
            DynamicRecord dr;
            dr.netId = m_nextNetId++;
            dr.bodyId = id;
            dr.shape = mb.shape;
            dr.halfExtents = mb.halfExtents;
            dr.radius = mb.radius;
            dr.halfHeight = mb.halfHeight;
            dr.color = mb.color;
            m_dynamics[id] = dr;
        }
        if (mb.bodyType == BodyType::Kinematic) {
            m_kinematics.push_back({id, mb.kinematicVelAmp, mb.kinematicVelFreq});
        }
    }

    for (const MapUtilityZone& uz : m_map.utilityZones) {
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.position = uz.position;
        d.collider = Collider::makeBox(uz.halfExtents);
        d.isTrigger = true;
        d.filter = {LAYER_TRIGGER, LAYER_ALL};
        const BodyId id = m_world.createBody(d);
        m_utilityZones[id] = UtilityRecord{uz.type, uz.impulse, uz.rate};
    }

    for (const MapGravityZone& mz : m_map.gravityZones) {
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
        m_gravityZoneColors[zid] = mz.color;
    }

    // Re-add connected players cleanly on the new map
    for (const auto& sp : saved) {
        PlayerRecord p;
        p.id = sp.id;
        p.name = sp.name;
        p.color = sp.color;
        p.kills = sp.kills;
        p.deaths = sp.deaths;

        RigidBodyDesc desc;
        desc.type = BodyType::Dynamic;
        desc.collider = Collider::makeCapsule(m_playerCfg.radius, m_playerCfg.halfHeight);
        desc.mass = m_playerCfg.mass;
        desc.material = Material{0.0f, 0.0f, 0.0f};
        desc.linearDamping = 0.0f;
        desc.angularFactor = Vec3::zero();
        desc.allowSleep = false;
        desc.filter = {LAYER_PLAYER, LAYER_ALL};

        p.bodyId = m_world.createBody(desc);
        m_bodyToPlayer[p.bodyId] = p.id;
        auto [it, _] = m_players.emplace(p.id, std::move(p));
        respawnPlayer(it->second);
    }
}

void GameSimulation::respawnPlayer(PlayerRecord& p) {
    MapSpawnPoint sp;
    if (!m_map.spawnPoints.empty()) {
        sp = m_map.spawnPoints[m_spawnCursor % m_map.spawnPoints.size()];
        ++m_spawnCursor;
    }

    Vec3 gDir = (sp.gravityDir.lengthSq() > EPSILON) ? sp.gravityDir.normalized() : Vec3{0.0f, -1.0f, 0.0f};
    p.gravityBasis = alignUpQuaternion(Quat::identity(), -gDir);
    p.yaw = sp.yawDeg * DEG_TO_RAD;
    p.pitch = -0.05f;
    p.wasGrounded = true;
    p.peakFallSpeed = 0.0f;
    p.activeHazards.clear();
    p.activeHeals.clear();
    p.pendingImpactDamage = 0.0f;
    p.lastAttacker = INVALID_PLAYER_ID;
    p.vitals.reset();

    m_gravity.clearPersonalGravity(p.bodyId, &m_world);
    if (distanceSq(gDir, {0.0f, -1.0f, 0.0f}) > 1e-4f) {
        m_gravity.setPersonalGravity(p.bodyId, gDir * m_gravity.defaultGravity().length(), &m_world);
    }

    if (RigidBody* body = m_world.getBody(p.bodyId)) {
        RigidBodyMotionState st;
        st.transform = Transform(sp.position, p.gravityBasis);
        st.linearVelocity = Vec3::zero();
        st.angularVelocity = Vec3::zero();
        st.isSleeping = false;
        body->setMotionState(st, true);
    }
}

PlayerId GameSimulation::addPlayer(const std::string& name) {
    const PlayerId id = m_nextPlayerId++;
    PlayerRecord p;
    p.id = id;
    p.name = name.empty() ? ("Joueur_" + std::to_string(id)) : name;
    p.color = PLAYER_PALETTE[(id - 1) % 8];

    RigidBodyDesc desc;
    desc.type = BodyType::Dynamic;
    desc.collider = Collider::makeCapsule(m_playerCfg.radius, m_playerCfg.halfHeight);
    desc.mass = m_playerCfg.mass;
    desc.material = Material{0.0f, 0.0f, 0.0f};
    desc.linearDamping = 0.0f;
    desc.angularFactor = Vec3::zero();
    desc.allowSleep = false;
    desc.filter = {LAYER_PLAYER, LAYER_ALL};

    p.bodyId = m_world.createBody(desc);
    m_bodyToPlayer[p.bodyId] = id;

    auto [it, _] = m_players.emplace(id, std::move(p));
    respawnPlayer(it->second);
    return id;
}

bool GameSimulation::removePlayer(PlayerId id) {
    auto it = m_players.find(id);
    if (it == m_players.end()) return false;

    const BodyId bid = it->second.bodyId;
    m_gravity.clearPersonalGravity(bid, &m_world);
    m_bodyToPlayer.erase(bid);
    m_world.destroyBody(bid);
    m_players.erase(it);
    return true;
}

void GameSimulation::submitInput(PlayerId id, const PlayerInputCmd& cmd) {
    auto it = m_players.find(id);
    if (it == m_players.end()) return;
    if (cmd.tick >= it->second.latestInput.tick || it->second.latestInput.tick == 0) {
        it->second.latestInput = cmd;
    }
    it->second.latchedButtons |= cmd.buttons;
}

bool GameSimulation::isPlayerGrounded(const PlayerRecord& p) const {
    const RigidBody* body = m_world.getBody(p.bodyId);
    if (!body) return false;

    const Vec3 base = body->position();
    const Vec3 up = p.gravityBasis.rotate(Vec3::unitY()).normalized();
    const Vec3 right = p.gravityBasis.rotate(Vec3::unitX());
    const Vec3 fwd = p.gravityBasis.rotate(Vec3::unitZ());

    const float rayLen = m_playerCfg.halfHeight + m_playerCfg.radius + 0.16f;
    const Vec3 offsets[5] = {
        Vec3::zero(), right * 0.25f, -right * 0.25f, fwd * 0.25f, -fwd * 0.25f
    };

    RaycastHit hit;
    for (const Vec3& off : offsets) {
        if (m_world.raycast(Ray(base + off, -up, rayLen), hit, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false, p.bodyId)) {
            if (dot(hit.normal, up) > 0.45f) {
                return true;
            }
        }
    }
    return false;
}

Vec3 GameSimulation::playerEyePos(const PlayerRecord& p) const {
    if (const RigidBody* b = m_world.getBody(p.bodyId)) {
        const Vec3 up = p.gravityBasis.rotate(Vec3::unitY()).normalized();
        return b->position() + up * m_playerCfg.eyeHeightOffset;
    }
    return Vec3::zero();
}

Vec3 GameSimulation::playerAimDir(const PlayerRecord& p) const {
    const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -p.yaw);
    const Quat qPitch = Quat::fromAxisAngle(Vec3::unitX(), p.pitch);
    return (p.gravityBasis * qYaw * qPitch).rotate({0.0f, 0.0f, -1.0f}).normalized();
}

void GameSimulation::damagePlayer(PlayerRecord& victim, float amount, PlayerId attacker, bool bypassCooldown) {
    const bool wasAlive = victim.vitals.isAlive();
    if (!victim.vitals.takeDamage(amount, bypassCooldown)) return;

    if (wasAlive && !victim.vitals.isAlive()) {
        ++victim.deaths;
        if (attacker != INVALID_PLAYER_ID && attacker != victim.id) {
            auto aIt = m_players.find(attacker);
            if (aIt != m_players.end()) {
                ++aIt->second.kills;
                std::cout << "[Frag] " << aIt->second.name << " a elimine " << victim.name << " !\n";
            }
        }
    }
}

void GameSimulation::spawnProjectile(PlayerRecord& shooter) {
    if (shooter.shootCooldown > 0.0f) return;
    shooter.shootCooldown = 0.22f;

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);

    RigidBodyDesc b;
    b.type = BodyType::Dynamic;
    b.position = eye + dir * 1.35f;
    b.linearVelocity = dir * 26.0f;
    b.angularVelocity = Vec3{dir.z * 8.0f, 0.0f, -dir.x * 8.0f};
    b.collider = Collider::makeSphere(0.32f);
    b.mass = 3.0f;
    b.material = Material{0.62f, 0.55f, 0.4f};
    b.filter = {LAYER_DYNAMIC, LAYER_ALL};

    const BodyId bid = m_world.createBody(b);
    DynamicRecord dr;
    dr.netId = m_nextNetId++;
    dr.bodyId = bid;
    dr.shape = ShapeType::Sphere;
    dr.radius = 0.32f;
    dr.color = shooter.color;
    dr.isProjectile = true;
    dr.ownerId = shooter.id;
    dr.lifetime = 8.0f;
    m_dynamics[bid] = dr;
    m_projectiles.push_back(bid);

    if (m_projectiles.size() > 40) {
        const BodyId oldId = m_projectiles.front();
        m_projectiles.erase(m_projectiles.begin());
        m_dynamics.erase(oldId);
        m_world.destroyBody(oldId);
    }
}

void GameSimulation::fireRaycastLaser(PlayerRecord& shooter) {
    if (shooter.pushCooldown > 0.0f) return;
    shooter.pushCooldown = 0.20f;

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();

    RaycastHit hit;
    const Ray ray(eye, dir, 75.0f);
    if (m_world.raycast(ray, hit, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false, shooter.bodyId)) {
        m_events.push_back({SimEventType::Laser, eye - up * 0.12f, hit.point, 0.0f, {1.0f, 0.92f, 0.25f, 1.0f}});

        // Hit another player -> deal pulse rifle damage + knockback!
        auto pIt = m_bodyToPlayer.find(hit.bodyId);
        if (pIt != m_bodyToPlayer.end()) {
            auto vIt = m_players.find(pIt->second);
            if (vIt != m_players.end() && vIt->second.id != shooter.id) {
                damagePlayer(vIt->second, 22.0f, shooter.id, false);
                if (RigidBody* vb = m_world.getBody(vIt->second.bodyId)) {
                    vb->wakeUp();
                    vb->applyImpulse(dir * 320.0f);
                }
            }
        } else if (RigidBody* body = m_world.getBody(hit.bodyId)) {
            if (body->isDynamic()) {
                body->wakeUp();
                body->applyImpulseAtPoint(dir * 22.0f + up * 4.0f, hit.point);
            }
        }
    } else {
        m_events.push_back({SimEventType::Laser, eye - up * 0.12f, ray.pointAt(45.0f), 0.0f, {1.0f, 0.92f, 0.25f, 1.0f}});
    }
}

void GameSimulation::triggerExplosion(PlayerRecord& shooter) {
    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();

    RaycastHit hit;
    Vec3 center = eye + dir * 7.0f;
    if (m_world.raycast(Ray(eye, dir, 18.0f), hit, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false, shooter.bodyId)) {
        center = hit.point + hit.normal * 0.4f;
    }

    const float radius = 6.0f;
    std::vector<BodyId> affected;
    m_world.overlapSphere(center, radius, affected, LAYER_DYNAMIC | LAYER_PLAYER, false);

    for (BodyId id : affected) {
        if (RigidBody* body = m_world.getBody(id)) {
            if (!body->isDynamic()) continue;
            Vec3 diff = body->position() - center;
            float dist = diff.length();
            Vec3 pushDir = (dist > 0.05f) ? (diff / dist) : up;
            float falloff = clamp(1.0f - dist / radius, 0.15f, 1.0f);
            body->wakeUp();

            auto pIt = m_bodyToPlayer.find(id);
            if (pIt != m_bodyToPlayer.end()) {
                body->applyImpulse((pushDir + up * 0.5f).normalized() * (650.0f * falloff));
                auto vIt = m_players.find(pIt->second);
                if (vIt != m_players.end() && vIt->second.id != shooter.id) {
                    damagePlayer(vIt->second, 35.0f * falloff, shooter.id, false);
                }
            } else {
                body->applyImpulse((pushDir + up * 0.65f).normalized() * (26.0f * falloff));
            }
        }
    }

    m_events.push_back({SimEventType::Explosion, center, center, radius, {1.0f, 0.45f, 0.1f, 1.0f}});
}

void GameSimulation::doGravityShift(PlayerRecord& shooter) {
    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();

    RaycastHit hit;
    if (!m_world.raycast(Ray(eye, dir, 60.0f), hit, LAYER_WORLD, false, shooter.bodyId)) return;
    if (!shooter.vitals.consumeStamina(m_playerCfg.gravityShiftStaminaCost)) return;

    const float mag = m_lowGravity ? 3.5f : 9.81f;
    const Vec3 newG = (-hit.normal.normalized()) * mag;
    m_gravity.setPersonalGravity(shooter.bodyId, newG, &m_world);
    m_events.push_back({SimEventType::Laser, eye - up * 0.12f, hit.point, 0.0f, {0.65f, 0.30f, 1.0f, 1.0f}});
}

void GameSimulation::spawnVortex(PlayerRecord& shooter) {
    if (!shooter.vitals.consumeStamina(20.0f)) return;

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();

    RaycastHit hit;
    Vec3 center = eye + dir * 8.0f;
    if (m_world.raycast(Ray(eye, dir, 22.0f), hit, LAYER_WORLD | LAYER_DYNAMIC, false, shooter.bodyId)) {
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
    m_events.push_back({SimEventType::Laser, eye - up * 0.12f, center, 0.0f, {0.35f, 0.80f, 1.0f, 1.0f}});
}

void GameSimulation::stepTick(float fixedDt) {
    // 1. Step gravity zones & per-body gravity overrides
    m_gravity.step(m_world, fixedDt);

    // 2. Step every connected player deterministically
    for (auto& [pid, p] : m_players) {
        const std::uint16_t btns = p.latchedButtons | p.latestInput.buttons;
        p.latchedButtons = 0;
        p.lastProcessedInputTick = p.latestInput.tick;

        p.vitals.update(fixedDt);
        p.shootCooldown = std::max(0.0f, p.shootCooldown - fixedDt);
        p.pushCooldown = std::max(0.0f, p.pushCooldown - fixedDt);

        p.yaw = p.latestInput.yaw;
        p.pitch = clamp(p.latestInput.pitch, -1.45f, 1.45f);

        RigidBody* body = m_world.getBody(p.bodyId);
        if (!body) continue;

        const Vec3 effG = m_gravity.computeGravityFor(p.bodyId, body->position());
        if (effG.lengthSq() > 0.25f) {
            p.gravityBasis = alignUpQuaternion(p.gravityBasis, (-effG).normalized());
        }
        body->setOrientation(Quat::slerp(body->orientation(), p.gravityBasis, clamp(12.0f * fixedDt, 0.0f, 1.0f)));

        const Vec3 up = p.gravityBasis.rotate(Vec3::unitY()).normalized();

        if (!p.vitals.isAlive()) {
            Vec3 vel = body->linearVelocity();
            const Vec3 vN = up * dot(vel, up);
            Vec3 vT = vel - vN;
            vT *= (1.0f - clamp(8.0f * fixedDt, 0.0f, 1.0f));
            body->setLinearVelocity(vT + vN);
            if (p.vitals.readyToRespawn()) {
                respawnPlayer(p);
            }
            continue;
        }

        // Global gravity toggles
        if (btns & BTN_TOGGLE_LOW_G) {
            m_lowGravity = !m_lowGravity;
            updateGlobalGravity();
        }
        if (btns & BTN_INVERT_GLOBAL) {
            m_invertedGravity = !m_invertedGravity;
            updateGlobalGravity();
        }

        Vec3 vel = body->linearVelocity();
        const bool grounded = isPlayerGrounded(p);
        const float normalSpeed = dot(vel, up);

        if (!grounded) {
            if (normalSpeed < 0.0f) p.peakFallSpeed = std::max(p.peakFallSpeed, -normalSpeed);
        } else if (!p.wasGrounded) {
            if (p.peakFallSpeed > m_playerCfg.fallDamageThreshold) {
                const float dmg = (p.peakFallSpeed - m_playerCfg.fallDamageThreshold) * m_playerCfg.fallDamageScale;
                damagePlayer(p, dmg, INVALID_PLAYER_ID, true);
            }
            p.peakFallSpeed = 0.0f;
        }
        p.wasGrounded = grounded;
        if (!p.vitals.isAlive()) continue;

        const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -p.yaw);
        const Vec3 hFwd = (p.gravityBasis * qYaw).rotate({0.0f, 0.0f, -1.0f});
        const Vec3 hRight = (p.gravityBasis * qYaw).rotate({1.0f, 0.0f, 0.0f});

        Vec3 moveDir = hFwd * clamp(p.latestInput.moveForward, -1.0f, 1.0f)
                     + hRight * clamp(p.latestInput.moveRight, -1.0f, 1.0f);
        const bool isMoving = moveDir.lengthSq() > 0.001f;
        if (isMoving) moveDir.normalize();

        const bool wantSprint = (btns & BTN_SPRINT) != 0;
        const bool sprinting = wantSprint && isMoving && p.vitals.consumeSprint(fixedDt);
        const float speed = sprinting ? m_playerCfg.sprintSpeed : m_playerCfg.walkSpeed;
        const float accelRate = grounded ? m_playerCfg.groundAccel : m_playerCfg.airAccel;

        Vec3 vN = up * dot(vel, up);
        Vec3 vT = vel - vN;
        vT += (moveDir * speed - vT) * clamp(accelRate * fixedDt, 0.0f, 1.0f);

        if ((btns & BTN_JUMP) && grounded && p.vitals.consumeJump()) {
            vN = up * (m_lowGravity ? m_playerCfg.lowGravityJumpSpeed : m_playerCfg.jumpSpeed);
        }
        body->setLinearVelocity(vT + vN);

        // Combat & Gravity actions
        if (btns & BTN_SHOOT)          spawnProjectile(p);
        if (btns & BTN_RAYCAST_PUSH)   fireRaycastLaser(p);
        if (btns & BTN_EXPLODE)        triggerExplosion(p);
        if (btns & BTN_GRAVITY_SHIFT)  doGravityShift(p);
        if (btns & BTN_GRAVITY_RESET)  m_gravity.clearPersonalGravity(p.bodyId, &m_world);
        if (btns & BTN_GRAVITY_VORTEX) spawnVortex(p);
    }

    // 3. Kinematic platforms + Physics step
    m_simTime += fixedDt;
    ++m_tick;

    for (const KinematicRecord& k : m_kinematics) {
        if (RigidBody* plat = m_world.getBody(k.bodyId)) {
            const float vx = (k.velFreq.x != 0.0f) ? std::cos(m_simTime * k.velFreq.x) * k.velAmp.x : 0.0f;
            const float vy = (k.velFreq.y != 0.0f) ? std::sin(m_simTime * k.velFreq.y) * k.velAmp.y : 0.0f;
            const float vz = (k.velFreq.z != 0.0f) ? std::cos(m_simTime * k.velFreq.z) * k.velAmp.z : 0.0f;
            plat->setLinearVelocity({vx, vy, vz});
        }
    }

    m_world.fixedStep(fixedDt);

    // 4. Process Jump Pads, Impact Damage, Hazard & Heal Zones
    for (const PendingJump& pj : m_pendingJumps) {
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
    m_pendingJumps.clear();

    for (auto& [pid, p] : m_players) {
        if (p.pendingImpactDamage > 0.0f) {
            damagePlayer(p, p.pendingImpactDamage, p.lastAttacker, false);
            p.pendingImpactDamage = 0.0f;
            p.lastAttacker = INVALID_PLAYER_ID;
        }
        if (p.vitals.isAlive()) {
            for (BodyId hid : p.activeHazards) {
                auto it = m_utilityZones.find(hid);
                const float rate = (it != m_utilityZones.end()) ? it->second.rate : 28.0f;
                damagePlayer(p, rate * fixedDt, INVALID_PLAYER_ID, true);
            }
            for (BodyId hid : p.activeHeals) {
                auto it = m_utilityZones.find(hid);
                const float rate = (it != m_utilityZones.end()) ? it->second.rate : 35.0f;
                p.vitals.heal(rate * fixedDt);
                p.vitals.restoreStamina(rate * 1.3f * fixedDt);
            }
        }
    }

    // 5. Expire temporary projectiles
    for (auto it = m_projectiles.begin(); it != m_projectiles.end(); ) {
        auto dIt = m_dynamics.find(*it);
        if (dIt == m_dynamics.end()) {
            it = m_projectiles.erase(it);
            continue;
        }
        if (dIt->second.lifetime > 0.0f) {
            dIt->second.lifetime -= fixedDt;
            if (dIt->second.lifetime <= 0.0f) {
                m_world.destroyBody(*it);
                m_dynamics.erase(dIt);
                it = m_projectiles.erase(it);
                continue;
            }
        }
        ++it;
    }
}

WorldSnapshot GameSimulation::buildSnapshot() const {
    WorldSnapshot snap;
    snap.tick = m_tick;
    snap.simTime = m_simTime;
    snap.lowGravity = m_lowGravity;
    snap.invertedGravity = m_invertedGravity;

    snap.players.reserve(m_players.size());
    for (const auto& [pid, p] : m_players) {
        const RigidBody* b = m_world.getBody(p.bodyId);
        PlayerNetState ps;
        ps.id = p.id;
        ps.name = p.name;
        ps.lastInputTick = p.lastProcessedInputTick;
        if (b) {
            ps.position = b->position();
            ps.velocity = b->linearVelocity();
        }
        ps.gravityBasis = p.gravityBasis;
        ps.yaw = p.yaw;
        ps.pitch = p.pitch;
        ps.health = p.vitals.health();
        ps.maxHealth = p.vitals.maxHealth();
        ps.stamina = p.vitals.stamina();
        ps.maxStamina = p.vitals.maxStamina();
        ps.damageFlash = p.vitals.damageFlash();
        ps.healFlash = p.vitals.healFlash();
        ps.alive = p.vitals.isAlive();
        ps.exhausted = p.vitals.isExhausted();
        ps.kills = p.kills;
        ps.deaths = p.deaths;
        ps.color = p.color;
        snap.players.push_back(std::move(ps));
    }

    snap.bodies.reserve(m_dynamics.size());
    for (const auto& [bid, dr] : m_dynamics) {
        const RigidBody* b = m_world.getBody(bid);
        if (!b) continue;
        DynamicBodyNetState bs;
        bs.netId = dr.netId;
        bs.shape = dr.shape;
        bs.transform = b->transform();
        bs.halfExtents = dr.halfExtents;
        bs.radius = dr.radius;
        bs.halfHeight = dr.halfHeight;
        bs.color = dr.color;
        bs.isSleeping = b->isSleeping();
        snap.bodies.push_back(bs);
    }

    snap.gravityZones.reserve(m_gravity.zones().size());
    for (const GravityZone& z : m_gravity.zones()) {
        GravityZoneNetState gz;
        gz.id = z.id;
        gz.isSphere = z.isSphere;
        gz.transform = z.transform;
        gz.halfExtents = z.halfExtents;
        gz.radius = z.radius;
        gz.mode = z.mode;
        gz.gravity = z.gravity;
        gz.lifetime = z.lifetime;
        gz.maxLifetime = z.maxLifetime;
        auto cIt = m_gravityZoneColors.find(z.id);
        if (cIt != m_gravityZoneColors.end()) gz.color = cIt->second;
        snap.gravityZones.push_back(gz);
    }

    return snap;
}

std::vector<SimEvent> GameSimulation::drainEvents() {
    std::vector<SimEvent> out;
    out.swap(m_events);
    return out;
}

const PlayerNetState* GameSimulation::findPlayerState(PlayerId id) const {
    auto it = m_players.find(id);
    if (it == m_players.end()) return nullptr;
    const PlayerRecord& p = it->second;
    const RigidBody* b = m_world.getBody(p.bodyId);

    m_scratchPlayerState = PlayerNetState{};
    m_scratchPlayerState.id = p.id;
    m_scratchPlayerState.name = p.name;
    m_scratchPlayerState.lastInputTick = p.lastProcessedInputTick;
    if (b) {
        m_scratchPlayerState.position = b->position();
        m_scratchPlayerState.velocity = b->linearVelocity();
    }
    m_scratchPlayerState.gravityBasis = p.gravityBasis;
    m_scratchPlayerState.yaw = p.yaw;
    m_scratchPlayerState.pitch = p.pitch;
    m_scratchPlayerState.health = p.vitals.health();
    m_scratchPlayerState.maxHealth = p.vitals.maxHealth();
    m_scratchPlayerState.stamina = p.vitals.stamina();
    m_scratchPlayerState.maxStamina = p.vitals.maxStamina();
    m_scratchPlayerState.damageFlash = p.vitals.damageFlash();
    m_scratchPlayerState.healFlash = p.vitals.healFlash();
    m_scratchPlayerState.alive = p.vitals.isAlive();
    m_scratchPlayerState.exhausted = p.vitals.isExhausted();
    m_scratchPlayerState.kills = p.kills;
    m_scratchPlayerState.deaths = p.deaths;
    m_scratchPlayerState.color = p.color;
    return &m_scratchPlayerState;
}

} // namespace game

