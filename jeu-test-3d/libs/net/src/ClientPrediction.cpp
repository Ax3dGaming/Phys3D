#include "net/ClientPrediction.hpp"

#include <algorithm>
#include <cmath>

namespace game::net {

using namespace phys3d;

void ClientPredictor::init(const MapData& map) {
    m_map = map;
    reset();
}

void ClientPredictor::reset() {
    m_world.clear();
    m_gravity.clear();
    m_jumpPads.clear();
    m_pendingJumpImpulses.clear();
    m_pendingInputs.clear();

    m_gravityBasis = Quat::identity();
    m_visualErrorOffset = Vec3::zero();
    m_stamina = 100.0f;
    m_timeSinceStaminaUse = 999.0f;
    m_exhausted = false;
    m_alive = true;
    m_lowGravity = false;
    m_invertedGravity = false;
    m_hasSyncedOnce = false;
    m_stats = {};

    const Vec3 baseG = (m_map.defaultGravity.lengthSq() > EPSILON)
        ? m_map.defaultGravity
        : Vec3{0.0f, -9.81f, 0.0f};
    m_gravity.setDefaultGravity(baseG, &m_world);

    // Trigger callback for JumpPads only (static world prediction)
    CollisionCallbacks cb;
    cb.onTriggerEnter = [this](const TriggerEvent& ev) {
        if (ev.otherBody != m_playerBodyId) return;
        auto it = m_jumpPads.find(ev.triggerBody);
        if (it != m_jumpPads.end()) {
            m_pendingJumpImpulses.push_back(it->second);
        }
    };
    m_world.setCallbacks(cb);

    if (m_map.hasGroundPlane) {
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.collider = Collider::makePlane(Vec3::unitY(), m_map.groundY);
        d.material = Material{0.25f, 0.75f, 0.55f};
        d.filter = {LAYER_WORLD, LAYER_ALL};
        m_world.createBody(d);
    }

    // Add all static map geometry for accurate wall/floor/ramp collision prediction
    for (const MapBlock& mb : m_map.blocks) {
        if (mb.bodyType != BodyType::Static) continue;
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.position = mb.position;
        d.orientation = eulerDegToQuat(mb.rotationDeg);
        d.material = mb.material;
        d.filter = {LAYER_WORLD, LAYER_ALL};

        switch (mb.shape) {
            case ShapeType::Sphere:  d.collider = Collider::makeSphere(mb.radius); break;
            case ShapeType::Capsule: d.collider = Collider::makeCapsule(mb.radius, mb.halfHeight); break;
            case ShapeType::Plane:   d.collider = Collider::makePlane(Vec3::unitY(), mb.position.y); break;
            case ShapeType::Box:
            default:                 d.collider = Collider::makeBox(mb.halfExtents); break;
        }
        m_world.createBody(d);
    }

    // Add JumpPad triggers
    for (const MapUtilityZone& uz : m_map.utilityZones) {
        if (uz.type != UtilityZoneType::JumpPad) continue;
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.position = uz.position;
        d.collider = Collider::makeBox(uz.halfExtents);
        d.isTrigger = true;
        d.filter = {LAYER_TRIGGER, LAYER_ALL};
        const BodyId id = m_world.createBody(d);
        m_jumpPads[id] = uz.impulse;
    }

    // Initial map gravity zones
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
        m_gravity.addZone(z, &m_world);
    }

    // Local player prediction capsule
    RigidBodyDesc pDesc;
    pDesc.type = BodyType::Dynamic;
    pDesc.position = m_map.spawnPoints.empty() ? Vec3{0.0f, 1.8f, 10.0f} : m_map.spawnPoints.front().position;
    pDesc.collider = Collider::makeCapsule(m_cfg.radius, m_cfg.halfHeight);
    pDesc.mass = m_cfg.mass;
    pDesc.material = Material{0.0f, 0.0f, 0.0f};
    pDesc.linearDamping = 0.0f;
    pDesc.angularFactor = Vec3::zero();
    pDesc.allowSleep = false;
    pDesc.filter = {LAYER_PLAYER, LAYER_ALL};
    m_playerBodyId = m_world.createBody(pDesc);

    m_initialized = true;
}

bool ClientPredictor::isGrounded() const {
    const RigidBody* body = m_world.getBody(m_playerBodyId);
    if (!body) return false;

    const Vec3 base = body->position();
    const Vec3 up = m_gravityBasis.rotate(Vec3::unitY()).normalized();
    const Vec3 right = m_gravityBasis.rotate(Vec3::unitX());
    const Vec3 fwd = m_gravityBasis.rotate(Vec3::unitZ());

    const float rayLen = m_cfg.halfHeight + m_cfg.radius + 0.16f;
    const Vec3 offsets[5] = {
        Vec3::zero(), right * 0.25f, -right * 0.25f, fwd * 0.25f, -fwd * 0.25f
    };

    RaycastHit hit;
    for (const Vec3& off : offsets) {
        if (m_world.raycast(Ray(base + off, -up, rayLen), hit, LAYER_WORLD, false, m_playerBodyId)) {
            if (dot(hit.normal, up) > 0.45f) {
                return true;
            }
        }
    }
    return false;
}

void ClientPredictor::simulateStep(const PlayerInputCmd& cmd, float fixedDt) {
    RigidBody* body = m_world.getBody(m_playerBodyId);
    if (!body) return;

    // Predict gravity shift locally if pressed
    if (m_alive && (cmd.buttons & BTN_GRAVITY_SHIFT)) {
        const Vec3 up = m_gravityBasis.rotate(Vec3::unitY()).normalized();
        const Vec3 eye = body->position() + up * m_cfg.eyeHeightOffset;
        const Quat lookRot = (m_gravityBasis * Quat::fromAxisAngle(Vec3::unitY(), -cmd.yaw) * Quat::fromAxisAngle(Vec3::unitX(), cmd.pitch)).normalized();
        const Vec3 dir = lookRot.rotate({0.0f, 0.0f, -1.0f}).normalized();
        RaycastHit hit;
        if (m_stamina >= m_cfg.gravityShiftStaminaCost &&
            m_world.raycast(Ray(eye, dir, 60.0f), hit, LAYER_WORLD, false, m_playerBodyId)) {
            m_stamina = std::max(0.0f, m_stamina - m_cfg.gravityShiftStaminaCost);
            m_timeSinceStaminaUse = 0.0f;
            const float mag = m_lowGravity ? 3.5f : 9.81f;
            m_gravity.setPersonalGravity(m_playerBodyId, (-hit.normal.normalized()) * mag, &m_world);
        }
    }
    if (m_alive && (cmd.buttons & BTN_GRAVITY_RESET)) {
        m_gravity.clearPersonalGravity(m_playerBodyId, &m_world);
    }

    m_gravity.step(m_world, fixedDt);

    const Vec3 effG = m_gravity.computeGravityFor(m_playerBodyId, body->position());
    if (effG.lengthSq() > 0.25f) {
        m_gravityBasis = alignUpQuaternion(m_gravityBasis, (-effG).normalized());
    }
    body->setOrientation(Quat::slerp(body->orientation(), m_gravityBasis, clamp(12.0f * fixedDt, 0.0f, 1.0f)));

    const Vec3 up = m_gravityBasis.rotate(Vec3::unitY()).normalized();

    // Stamina regen matching VitalsConfig
    m_timeSinceStaminaUse += fixedDt;
    if (m_alive && m_stamina < 100.0f && m_timeSinceStaminaUse >= 1.1f) {
        m_stamina = std::min(100.0f, m_stamina + 26.0f * fixedDt);
        if (m_exhausted && m_stamina >= 20.0f) m_exhausted = false;
    }

    if (!m_alive) {
        Vec3 vel = body->linearVelocity();
        const Vec3 vN = up * dot(vel, up);
        Vec3 vT = vel - vN;
        vT *= (1.0f - clamp(8.0f * fixedDt, 0.0f, 1.0f));
        body->setLinearVelocity(vT + vN);
        m_world.fixedStep(fixedDt);
        return;
    }

    const bool grounded = isGrounded();
    const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -cmd.yaw);
    const Vec3 hFwd = (m_gravityBasis * qYaw).rotate({0.0f, 0.0f, -1.0f});
    const Vec3 hRight = (m_gravityBasis * qYaw).rotate({1.0f, 0.0f, 0.0f});

    Vec3 moveDir = hFwd * clamp(cmd.moveForward, -1.0f, 1.0f)
                 + hRight * clamp(cmd.moveRight, -1.0f, 1.0f);
    const bool isMoving = moveDir.lengthSq() > 0.001f;
    if (isMoving) moveDir.normalize();

    bool sprinting = false;
    if ((cmd.buttons & BTN_SPRINT) && isMoving && !m_exhausted && m_stamina > 0.5f) {
        m_stamina = std::max(0.0f, m_stamina - 28.0f * fixedDt);
        m_timeSinceStaminaUse = 0.0f;
        if (m_stamina <= 0.0f) m_exhausted = true;
        sprinting = true;
    }

    const float speed = sprinting ? m_cfg.sprintSpeed : m_cfg.walkSpeed;
    const float accelRate = grounded ? m_cfg.groundAccel : m_cfg.airAccel;

    Vec3 vel = body->linearVelocity();
    Vec3 vN = up * dot(vel, up);
    Vec3 vT = vel - vN;
    vT += (moveDir * speed - vT) * clamp(accelRate * fixedDt, 0.0f, 1.0f);

    if ((cmd.buttons & BTN_JUMP) && grounded && m_stamina >= 18.0f) {
        m_stamina = std::max(0.0f, m_stamina - 18.0f);
        m_timeSinceStaminaUse = 0.0f;
        if (m_stamina <= 0.0f) m_exhausted = true;
        vN = up * (m_lowGravity ? m_cfg.lowGravityJumpSpeed : m_cfg.jumpSpeed);
    }

    body->setLinearVelocity(vT + vN);
    m_world.fixedStep(fixedDt);

    for (const Vec3& imp : m_pendingJumpImpulses) {
        Vec3 v = body->linearVelocity();
        const float scale = m_lowGravity ? 0.65f : 1.0f;
        if (std::abs(imp.x) > EPSILON) v.x = imp.x * scale;
        if (std::abs(imp.y) > EPSILON) v.y = imp.y * scale;
        if (std::abs(imp.z) > EPSILON) v.z = imp.z * scale;
        body->setLinearVelocity(v);
    }
    m_pendingJumpImpulses.clear();
}

void ClientPredictor::predictTick(const PlayerInputCmd& cmd, float fixedDt) {
    if (!m_initialized) return;

    m_pendingInputs.push_back(cmd);
    if (m_pendingInputs.size() > 120) {
        m_pendingInputs.pop_front();
    }

    simulateStep(cmd, fixedDt);
    m_stats.pendingInputs = m_pendingInputs.size();
}

void ClientPredictor::syncGravityFromSnapshot(const WorldSnapshot& snap) {
    m_lowGravity = snap.lowGravity;
    m_invertedGravity = snap.invertedGravity;

    const Vec3 base = (m_map.defaultGravity.lengthSq() > EPSILON)
        ? m_map.defaultGravity
        : Vec3{0.0f, -9.81f, 0.0f};
    const float scale = m_lowGravity ? 0.30f : 1.0f;
    const float sign = m_invertedGravity ? -1.0f : 1.0f;
    m_gravity.setDefaultGravity(base * (scale * sign), &m_world);

    // Keep personal gravity across zone refresh
    const auto savedPersonal = m_gravity.personalGravity(m_playerBodyId);
    m_gravity.clear();
    if (savedPersonal.has_value()) {
        m_gravity.setPersonalGravity(m_playerBodyId, *savedPersonal, &m_world);
    }

    for (const GravityZoneNetState& gz : snap.gravityZones) {
        GravityZone z;
        z.isSphere = gz.isSphere;
        z.transform = gz.transform;
        z.halfExtents = gz.halfExtents;
        z.radius = gz.radius;
        z.mode = gz.mode;
        z.gravity = gz.gravity;
        z.scale = 0.2f;
        z.radialStrength = 20.0f;
        z.priority = gz.isSphere ? 25 : 10;
        z.lifetime = gz.lifetime;
        z.maxLifetime = gz.maxLifetime;
        m_gravity.addZone(z, &m_world);
    }
}

void ClientPredictor::reconcile(const WorldSnapshot& serverSnap, PlayerId localPlayerId) {
    if (!m_initialized) return;

    const PlayerNetState* srv = nullptr;
    for (const auto& p : serverSnap.players) {
        if (p.id == localPlayerId) {
            srv = &p;
            break;
        }
    }
    if (!srv) return;

    RigidBody* body = m_world.getBody(m_playerBodyId);
    if (!body) return;

    syncGravityFromSnapshot(serverSnap);

    // Drop inputs already processed by the server
    while (!m_pendingInputs.empty() && m_pendingInputs.front().tick <= srv->lastInputTick) {
        m_pendingInputs.pop_front();
    }
    m_stats.lastAckTick = srv->lastInputTick;
    m_stats.pendingInputs = m_pendingInputs.size();

    const Vec3 oldPredictedPos = body->position();
    const bool wasAlive = m_alive;

    // Reset local body to authoritative server state at ackTick
    m_gravityBasis = srv->gravityBasis;
    m_stamina = srv->stamina;
    m_exhausted = srv->exhausted;
    m_alive = srv->alive;

    // Match server personal gravity direction if outside zones
    const Vec3 srvUp = m_gravityBasis.rotate(Vec3::unitY()).normalized();
    const Vec3 zoneOrDef = m_gravity.computeGravityFor(m_playerBodyId, srv->position);
    if (zoneOrDef.lengthSq() > 0.25f) {
        const Vec3 expectedUp = (-zoneOrDef).normalized();
        if (dot(expectedUp, srvUp) < 0.95f) {
            const float mag = m_lowGravity ? 3.5f : 9.81f;
            m_gravity.setPersonalGravity(m_playerBodyId, -srvUp * mag, &m_world);
        }
    }

    RigidBodyMotionState st;
    st.transform = Transform(srv->position, srv->gravityBasis);
    st.linearVelocity = srv->velocity;
    st.angularVelocity = Vec3::zero();
    st.isSleeping = false;
    body->setMotionState(st, true);
    m_pendingJumpImpulses.clear();

    // Replay all unacknowledged inputs cleanly on top of authoritative server state
    for (const PlayerInputCmd& cmd : m_pendingInputs) {
        simulateStep(cmd, FIXED_DT);
    }

    const Vec3 reconciledPos = body->position();
    const Vec3 diff = oldPredictedPos - reconciledPos;
    const float errLen = diff.length();
    m_stats.lastErrorMeters = errLen;

    if (!m_hasSyncedOnce || (!wasAlive && m_alive) || errLen > 3.5f) {
        m_visualErrorOffset = Vec3::zero();
        m_hasSyncedOnce = true;
    } else if (errLen > 0.02f) {
        ++m_stats.reconciliations;
        m_visualErrorOffset += diff;
        if (m_visualErrorOffset.length() > 3.5f) {
            m_visualErrorOffset = m_visualErrorOffset.normalized() * 3.5f;
        }
    }
}

void ClientPredictor::decayVisualError(float frameDt) noexcept {
    if (frameDt <= 0.0f) return;
    const float factor = std::exp(-18.0f * frameDt);
    m_visualErrorOffset *= factor;
    if (m_visualErrorOffset.lengthSq() < 1e-6f) {
        m_visualErrorOffset = Vec3::zero();
    }
}

Vec3 ClientPredictor::predictedPosition(float alpha) const noexcept {
    if (const RigidBody* body = m_world.getBody(m_playerBodyId)) {
        return body->interpolatedTransform(alpha).position + m_visualErrorOffset;
    }
    return Vec3::zero();
}

} // namespace game::net

