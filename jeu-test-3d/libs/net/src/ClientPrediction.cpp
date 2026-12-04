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
    m_destructibleProxies.clear();
    m_kinematics.clear();
    m_pendingInputs.clear();

    m_gravityBasis = Quat::identity();
    m_visualErrorOffset = Vec3::zero();
    m_simTime = 0.0f;
    m_wasGrounded = true;
    m_lastGroundVel = Vec3::zero();
    m_stamina = 100.0f;
    m_timeSinceStaminaUse = 999.0f;
    m_exhausted = false;
    m_alive = true;
    m_lowGravity = false;
    m_invertedGravity = false;
    m_activeMutator = RoundMutator::None;
    m_grappleActive = false;
    m_gliding = false;
    m_grappleAnchor = Vec3::zero();
    m_grappleCooldown = 0.0f;
    m_dashCooldown = 0.0f;
    m_glideCooldown = 0.0f;
    m_gravityShiftCooldown = 0.0f;
    m_speedBoostTimer = 0.0f;
    m_staminaBoostTimer = 0.0f;
    m_overdriveTimer = 0.0f;
    m_currentStreak = 0;
    m_teleportCooldown = 0.0f;
    m_prevMatchOver = false;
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

    // Add all static & moving kinematic map geometry for accurate collision + platform riding prediction
    for (std::size_t idx = 0; idx < m_map.blocks.size(); ++idx) {
        const MapBlock& mb = m_map.blocks[idx];
        if (mb.bodyType != BodyType::Static && mb.bodyType != BodyType::Kinematic) continue;
        RigidBodyDesc d;
        d.type = mb.bodyType;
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
        const BodyId bid = m_world.createBody(d);
        if (mb.bodyType == BodyType::Static && mb.isDestructible) {
            m_destructibleProxies.push_back({bid, idx, mb.position});
        } else if (mb.bodyType == BodyType::Kinematic) {
            m_kinematics.push_back({bid, mb.position, mb.kinematicVelAmp, mb.kinematicVelFreq});
        }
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

bool ClientPredictor::sampleGround(Vec3& outGroundVel) const {
    outGroundVel = Vec3::zero();
    const RigidBody* body = m_world.getBody(m_playerBodyId);
    if (!body) return false;

    const Vec3 base = body->position();
    const Vec3 up = m_gravityBasis.rotate(Vec3::unitY()).normalized();
    const Vec3 right = m_gravityBasis.rotate(Vec3::unitX());
    const Vec3 fwd = m_gravityBasis.rotate(Vec3::unitZ());

    const float rayLen = m_cfg.halfHeight + m_cfg.radius + 0.22f;
    const Vec3 offsets[5] = {
        Vec3::zero(), right * 0.25f, -right * 0.25f, fwd * 0.25f, -fwd * 0.25f
    };

    bool grounded = false;
    RaycastHit hit;
    for (const Vec3& off : offsets) {
        if (m_world.raycast(Ray(base + off, -up, rayLen), hit, LAYER_WORLD, false, m_playerBodyId)) {
            if (dot(hit.normal, up) > 0.45f) {
                grounded = true;
                if (const RigidBody* gb = m_world.getBody(hit.bodyId); gb && gb->isKinematic()) {
                    outGroundVel = gb->linearVelocity();
                    return true;
                }
            }
        }
    }
    return grounded;
}

void ClientPredictor::syncKinematicsToTime(float simTime) {
    for (const KinematicProxy& k : m_kinematics) {
        if (RigidBody* plat = m_world.getBody(k.bodyId)) {
            const float dx = (k.velFreq.x != 0.0f) ? (k.velAmp.x / k.velFreq.x) * std::sin(simTime * k.velFreq.x) : 0.0f;
            const float dy = (k.velFreq.y != 0.0f) ? (k.velAmp.y / k.velFreq.y) * (1.0f - std::cos(simTime * k.velFreq.y)) : 0.0f;
            const float dz = (k.velFreq.z != 0.0f) ? (k.velAmp.z / k.velFreq.z) * std::sin(simTime * k.velFreq.z) : 0.0f;
            const float vx = (k.velFreq.x != 0.0f) ? std::cos(simTime * k.velFreq.x) * k.velAmp.x : 0.0f;
            const float vy = (k.velFreq.y != 0.0f) ? std::sin(simTime * k.velFreq.y) * k.velAmp.y : 0.0f;
            const float vz = (k.velFreq.z != 0.0f) ? std::cos(simTime * k.velFreq.z) * k.velAmp.z : 0.0f;
            RigidBodyMotionState st;
            st.transform = Transform(k.basePos + Vec3{dx, dy, dz}, plat->orientation());
            st.linearVelocity = {vx, vy, vz};
            st.angularVelocity = Vec3::zero();
            st.isSleeping = false;
            plat->setMotionState(st, true);
        }
    }
}

void ClientPredictor::simulateStep(const PlayerInputCmd& cmd, float fixedDt) {
    RigidBody* body = m_world.getBody(m_playerBodyId);
    if (!body) return;

    // Predict personal gravity shift locally (with dedicated 6s cooldown)
    if (m_alive && m_gravityShiftCooldown <= 0.0f && ((cmd.buttons & BTN_GRAVITY_SHIFT) || (cmd.buttons & BTN_RAYCAST_PUSH))) {
        const Vec3 up = m_gravityBasis.rotate(Vec3::unitY()).normalized();
        const Vec3 eye = body->position() + up * m_cfg.eyeHeightOffset;
        const Quat lookRot = (m_gravityBasis * Quat::fromAxisAngle(Vec3::unitY(), -cmd.yaw) * Quat::fromAxisAngle(Vec3::unitX(), cmd.pitch)).normalized();
        const Vec3 dir = lookRot.rotate({0.0f, 0.0f, -1.0f}).normalized();
        RaycastHit hit;
        if (m_stamina >= m_cfg.gravityShiftStaminaCost &&
            m_world.raycast(Ray(eye, dir, 60.0f), hit, LAYER_WORLD, false, m_playerBodyId)) {
            m_stamina = std::max(0.0f, m_stamina - m_cfg.gravityShiftStaminaCost);
            m_timeSinceStaminaUse = 0.0f;
            m_gravityShiftCooldown = GameSimulation::GRAVITY_SHIFT_COOLDOWN;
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

    // Predict momentum-preserving teleporters locally to avoid LAN portal rollback!
    if (m_alive && m_teleportCooldown <= 0.0f && !m_map.teleporters.empty()) {
        for (const MapTeleporter& src : m_map.teleporters) {
            if (distanceSq(body->position(), src.position) > src.radius * src.radius) continue;
            const MapTeleporter* dst = nullptr;
            for (const MapTeleporter& cand : m_map.teleporters) {
                if (cand.id == src.targetId && cand.id != src.id) { dst = &cand; break; }
            }
            if (!dst) continue;
            const Quat qSrc = eulerDegToQuat(src.rotationDeg);
            const Quat qDst = eulerDegToQuat(dst->rotationDeg);
            const Vec3 exitDir = qDst.rotate({0.0f, 0.0f, 1.0f}).normalized();
            const Vec3 vIn = body->linearVelocity();
            const float inSpeed = vIn.length();
            const float outSpeed = std::max(inSpeed * src.exitBoost, src.minExitSpeed);
            Vec3 vOut = exitDir * outSpeed;
            if (inSpeed >= 0.25f) {
                Vec3 localV = qSrc.conjugate().rotate(vIn);
                localV.z = std::max(std::abs(localV.z), inSpeed * 0.72f);
                Vec3 outDir = qDst.rotate(localV).normalized();
                if (dot(outDir, exitDir) >= 0.5f) vOut = outDir * outSpeed;
            }
            RigidBodyMotionState st = body->motionState();
            st.transform.position = dst->position + exitDir * (dst->radius + 0.55f);
            st.linearVelocity = vOut;
            st.isSleeping = false;
            body->setMotionState(st, true);
            m_grappleActive = false;
    m_gliding = false;
            m_lastGroundVel = Vec3::zero();
            m_teleportCooldown = 0.35f;
            break;
        }
    }
        return;
    }

    // Advance moving kinematic platforms for this tick BEFORE player ground sampling
    m_simTime += fixedDt;
    for (const KinematicProxy& k : m_kinematics) {
        if (RigidBody* plat = m_world.getBody(k.bodyId)) {
            const float vx = (k.velFreq.x != 0.0f) ? std::cos(m_simTime * k.velFreq.x) * k.velAmp.x : 0.0f;
            const float vy = (k.velFreq.y != 0.0f) ? std::sin(m_simTime * k.velFreq.y) * k.velAmp.y : 0.0f;
            const float vz = (k.velFreq.z != 0.0f) ? std::cos(m_simTime * k.velFreq.z) * k.velAmp.z : 0.0f;
            plat->setLinearVelocity({vx, vy, vz});
        }
    }

    Vec3 groundVel = Vec3::zero();
    const bool grounded = sampleGround(groundVel);
    const Vec3 gN = up * dot(groundVel, up);
    const Vec3 gT = groundVel - gN;
    if (!grounded) {
        m_lastGroundVel = Vec3::zero();
    } else if (!m_wasGrounded) {
        m_lastGroundVel = gT;
    }
    m_wasGrounded = grounded;

    const bool grappleHeld = (cmd.buttons & BTN_GRAPPLE) != 0;
    const bool jumpPressed = (cmd.buttons & BTN_JUMP) != 0;
    const bool dashPressed = (cmd.buttons & BTN_AIR_DASH) != 0;
    m_grappleCooldown = std::max(0.0f, m_grappleCooldown - fixedDt);
    m_speedBoostTimer = std::max(0.0f, m_speedBoostTimer - fixedDt);
    m_staminaBoostTimer = std::max(0.0f, m_staminaBoostTimer - fixedDt);
    m_overdriveTimer = std::max(0.0f, m_overdriveTimer - fixedDt);
    m_teleportCooldown = std::max(0.0f, m_teleportCooldown - fixedDt);
    if (m_currentStreak >= 3) {
        m_stamina = std::min(100.0f, m_stamina + 15.0f * fixedDt);
    }
    if (m_staminaBoostTimer > 0.0f || m_overdriveTimer > 0.0f) {
        m_stamina = std::min(100.0f, m_stamina + 65.0f * fixedDt);
        m_exhausted = false;
    }
    m_dashCooldown = std::max(0.0f, m_dashCooldown - fixedDt * ((m_staminaBoostTimer > 0.0f || m_overdriveTimer > 0.0f) ? 2.0f : 1.0f));
    m_glideCooldown = std::max(0.0f, m_glideCooldown - fixedDt * ((m_staminaBoostTimer > 0.0f || m_overdriveTimer > 0.0f) ? 2.0f : 1.0f));
    m_gravityShiftCooldown = std::max(0.0f, m_gravityShiftCooldown - fixedDt);

    if (grappleHeld) {
        if (!m_grappleActive && m_grappleCooldown <= 0.0f) {
            const Vec3 eye = body->position() + up * m_cfg.eyeHeightOffset;
            const Quat lookRot = (m_gravityBasis * Quat::fromAxisAngle(Vec3::unitY(), -cmd.yaw) * Quat::fromAxisAngle(Vec3::unitX(), cmd.pitch)).normalized();
            const Vec3 dir = lookRot.rotate({0.0f, 0.0f, -1.0f}).normalized();
            const float maxRange = (m_activeMutator == RoundMutator::InfiniteGrapple) ? 70.0f : 38.0f;
            RaycastHit hit;
            if (m_world.raycast(Ray(eye, dir, maxRange), hit, LAYER_WORLD, false, m_playerBodyId)) {
                m_grappleActive = true;
                m_grappleAnchor = hit.point;
                if (m_activeMutator != RoundMutator::InfiniteGrapple) {
                    m_stamina = std::max(0.0f, m_stamina - 8.0f);
                    m_timeSinceStaminaUse = 0.0f;
                }
            }
        }
        if (m_grappleActive) {
            const Vec3 toAnchor = m_grappleAnchor - body->position();
            const float dist = toAnchor.length();
            if (dist < 1.35f || dist > 75.0f) {
                m_grappleActive = false;
    m_gliding = false;
                m_grappleCooldown = (m_activeMutator == RoundMutator::InfiniteGrapple) ? 0.05f : 0.25f;
            } else {
                const Vec3 pullDir = toAnchor / dist;
                Vec3 vel = body->linearVelocity();
                const float pullAccel = (m_activeMutator == RoundMutator::InfiniteGrapple) ? 46.0f : 35.0f;
                vel += pullDir * (pullAccel * fixedDt);
                const float radialSpeed = dot(vel, pullDir);
                if (radialSpeed < 0.0f) {
                    vel -= pullDir * (radialSpeed * clamp(10.0f * fixedDt, 0.0f, 1.0f));
                }
                const float maxSpeed = (m_activeMutator == RoundMutator::InfiniteGrapple) ? 34.0f : 27.0f;
                if (vel.lengthSq() > maxSpeed * maxSpeed) {
                    vel = vel.normalized() * maxSpeed;
                }
                body->setLinearVelocity(vel);
                if (jumpPressed) {
                    body->setLinearVelocity(vel + up * 7.0f + pullDir * 5.0f);
                    m_grappleActive = false;
    m_gliding = false;
                    m_grappleCooldown = (m_activeMutator == RoundMutator::InfiniteGrapple) ? 0.05f : 0.25f;
                }
            }
        }
    } else if (m_grappleActive) {
        m_grappleActive = false;
    m_gliding = false;
        m_grappleCooldown = (m_activeMutator == RoundMutator::InfiniteGrapple) ? 0.05f : 0.25f;
    }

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

    float speedMult = (m_speedBoostTimer > 0.0f) ? 1.45f : 1.0f;
    if (m_overdriveTimer > 0.0f) speedMult *= 1.20f;
    else if (m_currentStreak >= 3) speedMult *= 1.15f;
    const float speed = (sprinting ? m_cfg.sprintSpeed : m_cfg.walkSpeed) * speedMult;
    const float accelRate = m_grappleActive ? 2.2f : (grounded ? m_cfg.groundAccel : m_cfg.airAccel);

    Vec3 vel = body->linearVelocity();
    Vec3 vN = up * dot(vel, up);
    Vec3 vT = vel - vN;
    if (grounded) {
        Vec3 relVT = vT - m_lastGroundVel;
        if (!m_grappleActive || isMoving) {
            relVT += (moveDir * speed - relVT) * clamp(accelRate * fixedDt, 0.0f, 1.0f);
        }
        vT = relVT + gT;
        m_lastGroundVel = gT;
        if (!m_grappleActive && dot(gN, up) < -0.05f && dot(vN - gN, up) > 0.0f && dot(vN - gN, up) < 2.5f) {
            vN = gN;
        }
    } else {
        vT += (moveDir * speed - vT) * clamp(accelRate * fixedDt, 0.0f, 1.0f);
    }

    if (jumpPressed && !m_grappleActive && grounded && m_stamina >= 18.0f) {
        m_stamina = std::max(0.0f, m_stamina - 18.0f);
        m_timeSinceStaminaUse = 0.0f;
        if (m_stamina <= 0.0f) m_exhausted = true;
        vN = gN + up * (m_lowGravity ? m_cfg.lowGravityJumpSpeed : m_cfg.jumpSpeed);
        m_lastGroundVel = Vec3::zero();
    }

    // Predict Glider (Planeur) locally in mid-air when holding SPACE (with 4s cooldown after closing)
    const bool wantGlide = (cmd.buttons & BTN_GLIDE) != 0;
    const float vertSpeed = dot(vN, up);
    const bool glideAllowed = m_gliding || (m_glideCooldown <= 0.0f);
    if (wantGlide && glideAllowed && !grounded && !m_grappleActive && (vertSpeed < 0.8f) && !m_exhausted && m_stamina > 1.0f) {
        m_gliding = true;
        if (m_activeMutator != RoundMutator::InfiniteGrapple && m_staminaBoostTimer <= 0.0f && m_overdriveTimer <= 0.0f) {
            m_stamina = std::max(0.0f, m_stamina - 7.5f * fixedDt);
            m_timeSinceStaminaUse = 0.0f;
            if (m_stamina <= 0.0f) m_exhausted = true;
        }
        const float newVert = vertSpeed + (-2.2f - vertSpeed) * clamp(10.0f * fixedDt, 0.0f, 1.0f);
        vN = up * newVert;
        const Vec3 glideDir = isMoving ? moveDir : hFwd.normalized();
        const float baseGlideSpeed = 12.2f * speedMult;
        const float curHorizSpeed = vT.length();
        const float desiredSpeed = std::max(baseGlideSpeed, curHorizSpeed * (1.0f - 0.15f * fixedDt));
        vT += (glideDir * desiredSpeed - vT) * clamp(5.2f * fixedDt, 0.0f, 1.0f);
    } else {
        if (m_gliding) {
            m_glideCooldown = GameSimulation::GLIDE_COOLDOWN;
        }
        m_gliding = false;
    }

    body->setLinearVelocity(vT + vN);

    // Predict Air Dash locally so dashes feel instant on LAN clients!
    if (dashPressed && m_dashCooldown <= 0.0f && m_stamina >= GameSimulation::AIR_DASH_STAMINA_COST) {
        m_stamina = std::max(0.0f, m_stamina - GameSimulation::AIR_DASH_STAMINA_COST);
        m_timeSinceStaminaUse = 0.0f;
        if (m_stamina <= 0.0f) m_exhausted = true;
        const Quat lookRot = (m_gravityBasis * Quat::fromAxisAngle(Vec3::unitY(), -cmd.yaw) * Quat::fromAxisAngle(Vec3::unitX(), cmd.pitch)).normalized();
        const Vec3 aimDir = lookRot.rotate({0.0f, 0.0f, -1.0f}).normalized();
        Vec3 dashDir = isMoving ? moveDir : (grounded ? hFwd : aimDir);
        if (dashDir.lengthSq() < 1e-4f) dashDir = hFwd;
        dashDir.normalize();

        m_grappleActive = false;
    m_gliding = false;
        Vec3 dashVel = dashDir * 21.0f;
        if (!grounded && dot(dashDir, up) < 0.35f) {
            dashVel += up * 2.8f;
        }
        body->setLinearVelocity(dashVel);
        m_lastGroundVel = Vec3::zero();
        m_dashCooldown = GameSimulation::AIR_DASH_COOLDOWN;
    }

    m_world.fixedStep(fixedDt);

    // Predict momentum-preserving teleporters locally to avoid LAN portal rollback!
    if (m_alive && m_teleportCooldown <= 0.0f && !m_map.teleporters.empty()) {
        for (const MapTeleporter& src : m_map.teleporters) {
            if (distanceSq(body->position(), src.position) > src.radius * src.radius) continue;
            const MapTeleporter* dst = nullptr;
            for (const MapTeleporter& cand : m_map.teleporters) {
                if (cand.id == src.targetId && cand.id != src.id) { dst = &cand; break; }
            }
            if (!dst) continue;
            const Quat qSrc = eulerDegToQuat(src.rotationDeg);
            const Quat qDst = eulerDegToQuat(dst->rotationDeg);
            const Vec3 exitDir = qDst.rotate({0.0f, 0.0f, 1.0f}).normalized();
            const Vec3 vIn = body->linearVelocity();
            const float inSpeed = vIn.length();
            const float outSpeed = std::max(inSpeed * src.exitBoost, src.minExitSpeed);
            Vec3 vOut = exitDir * outSpeed;
            if (inSpeed >= 0.25f) {
                Vec3 localV = qSrc.conjugate().rotate(vIn);
                localV.z = std::max(std::abs(localV.z), inSpeed * 0.72f);
                Vec3 outDir = qDst.rotate(localV).normalized();
                if (dot(outDir, exitDir) >= 0.5f) vOut = outDir * outSpeed;
            }
            RigidBodyMotionState st = body->motionState();
            st.transform.position = dst->position + exitDir * (dst->radius + 0.55f);
            st.linearVelocity = vOut;
            st.isSleeping = false;
            body->setMotionState(st, true);
            m_grappleActive = false;
    m_gliding = false;
            m_lastGroundVel = Vec3::zero();
            m_teleportCooldown = 0.35f;
            break;
        }
    }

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
    m_activeMutator = snap.activeMutator;

    // On new round restart, rebuild any destructible proxies that were destroyed in the previous round
    if (m_prevMatchOver && !snap.matchOver) {
        for (auto& px : m_destructibleProxies) {
            if (px.bodyId == INVALID_BODY_ID && px.mapBlockIndex < m_map.blocks.size()) {
                const MapBlock& mb = m_map.blocks[px.mapBlockIndex];
                RigidBodyDesc d;
                d.type = BodyType::Static;
                d.position = mb.position;
                d.orientation = eulerDegToQuat(mb.rotationDeg);
                d.material = mb.material;
                d.filter = {LAYER_WORLD, LAYER_ALL};
                d.collider = (mb.shape == ShapeType::Sphere) ? Collider::makeSphere(mb.radius)
                           : (mb.shape == ShapeType::Capsule) ? Collider::makeCapsule(mb.radius, mb.halfHeight)
                           : Collider::makeBox(mb.halfExtents);
                px.bodyId = m_world.createBody(d);
            }
        }
    }
    m_prevMatchOver = snap.matchOver;

    // Remove locally predicted destructible proxies if they have been destroyed on the server
    for (auto& px : m_destructibleProxies) {
        if (px.bodyId == INVALID_BODY_ID) continue;
        bool stillExists = false;
        for (const auto& b : snap.bodies) {
            if ((b.transform.position - px.position).lengthSq() < 0.05f) {
                stillExists = true;
                break;
            }
        }
        if (!stillExists) {
            m_world.destroyBody(px.bodyId);
            px.bodyId = INVALID_BODY_ID;
        }
    }

    const Vec3 base = (m_map.defaultGravity.lengthSq() > EPSILON)
        ? m_map.defaultGravity
        : Vec3{0.0f, -9.81f, 0.0f};
    const float scale = (m_activeMutator == RoundMutator::MoonGravity) ? 0.22f
                      : (m_lowGravity ? 0.30f : 1.0f);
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
    m_simTime = serverSnap.simTime;
    syncKinematicsToTime(m_simTime);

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
    m_grappleActive = srv->grappleActive;
    m_gliding = srv->gliding;
    m_grappleAnchor = srv->grappleAnchor;
    m_dashCooldown = srv->dashCooldownRatio * GameSimulation::AIR_DASH_COOLDOWN;
    m_glideCooldown = srv->glideCooldownRatio * GameSimulation::GLIDE_COOLDOWN;
    m_gravityShiftCooldown = srv->gravityShiftCooldownRatio * GameSimulation::GRAVITY_SHIFT_COOLDOWN;
    m_speedBoostTimer = srv->speedBoostTimer;
    m_staminaBoostTimer = srv->staminaBoostTimer;
    m_overdriveTimer = srv->overdriveTimer;
    m_currentStreak = srv->currentStreak;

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

