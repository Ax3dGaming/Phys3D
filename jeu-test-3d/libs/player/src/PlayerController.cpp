#include "player/PlayerController.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace game {

using namespace phys3d;

BodyId PlayerController::spawn(
    PhysicsWorld& world,
    GravitySystem& gravity,
    const Vec3& position,
    Camera& camera
) {
    RigidBodyDesc p;
    p.type = BodyType::Dynamic;
    p.position = position;
    p.collider = Collider::makeCapsule(m_config.radius, m_config.halfHeight);
    p.mass = m_config.mass;
    p.material = Material{0.0f, 0.0f, 0.0f};
    p.linearDamping = 0.0f;
    p.angularFactor = Vec3::zero();
    p.allowSleep = false;
    p.filter = {LAYER_PLAYER, LAYER_ALL};

    m_bodyId = world.createBody(p);
    m_spawnPos = position;
    m_lastPos = position;
    m_gravityBasis = Quat::identity();
    m_wasGrounded = true;
    m_peakFallSpeed = 0.0f;
    m_vitals.reset();
    gravity.clearPersonalGravity(m_bodyId, &world);

    camera.setTargetGravityBasis(m_gravityBasis, true);
    camera.setPosition(position + Vec3::unitY() * m_config.eyeHeightOffset);
    camera.resetAngles(0.0f, -0.10f);
    return m_bodyId;
}

void PlayerController::respawn(PhysicsWorld& world, GravitySystem& gravity, Camera& camera) {
    m_gravityBasis = Quat::identity();
    gravity.clearPersonalGravity(m_bodyId, &world);

    if (RigidBody* player = world.getBody(m_bodyId)) {
        RigidBodyMotionState st;
        st.transform = Transform(m_spawnPos, m_gravityBasis);
        st.linearVelocity = Vec3::zero();
        st.angularVelocity = Vec3::zero();
        st.isSleeping = false;
        player->setMotionState(st, true);
    }
    m_lastPos = m_spawnPos;
    m_wasGrounded = true;
    m_peakFallSpeed = 0.0f;
    m_vitals.reset();

    camera.setTargetGravityBasis(m_gravityBasis, true);
    camera.setPosition(m_spawnPos + Vec3::unitY() * m_config.eyeHeightOffset);
    camera.resetAngles(0.0f, -0.10f);
    std::cout << "[Respawn] Vie, stamina et gravite restaurees !\n";
}

bool PlayerController::isGrounded(const PhysicsWorld& world) const {
    const RigidBody* player = world.getBody(m_bodyId);
    if (!player) return false;

    const Vec3 base = player->position();
    const Vec3 up = upVector();
    const Vec3 right = m_gravityBasis.rotate(Vec3::unitX());
    const Vec3 fwd = m_gravityBasis.rotate(Vec3::unitZ());

    const float rayLen = m_config.halfHeight + m_config.radius + 0.16f;
    const Vec3 offsets[5] = {
        Vec3::zero(),
        right * 0.25f,
        -right * 0.25f,
        fwd * 0.25f,
        -fwd * 0.25f
    };

    RaycastHit hit;
    for (const Vec3& off : offsets) {
        if (world.raycast(Ray(base + off, -up, rayLen), hit, LAYER_WORLD | LAYER_DYNAMIC, false, m_bodyId)) {
            if (dot(hit.normal, up) > 0.45f) {
                return true;
            }
        }
    }
    return false;
}

void PlayerController::stepFixed(
    PhysicsWorld& world,
    GravitySystem& gravity,
    Camera& camera,
    const FrameInput& input,
    float fixedDt,
    bool lowGravity
) {
    m_vitals.update(fixedDt);

    RigidBody* player = world.getBody(m_bodyId);
    if (!player) return;

    // Update target gravity basis from the effective gravity vector acting on the player
    const Vec3 effG = gravity.computeGravityFor(m_bodyId, player->position());
    if (effG.lengthSq() > 0.25f) {
        const Vec3 desiredUp = (-effG).normalized();
        m_gravityBasis = alignUpQuaternion(m_gravityBasis, desiredUp);
        camera.setTargetGravityBasis(m_gravityBasis, false);
    }

    // Smoothly align physical capsule orientation with gravity up (standing perpendicular to wall/ceiling)
    const Quat smoothCapRot = Quat::slerp(player->orientation(), m_gravityBasis, clamp(12.0f * fixedDt, 0.0f, 1.0f));
    player->setOrientation(smoothCapRot);

    const Vec3 up = upVector();

    if (!m_vitals.isAlive()) {
        Vec3 vel = player->linearVelocity();
        const Vec3 vNormal = up * dot(vel, up);
        Vec3 vTangent = vel - vNormal;
        const float damp = clamp(8.0f * fixedDt, 0.0f, 1.0f);
        vTangent *= (1.0f - damp);
        player->setLinearVelocity(vTangent + vNormal);

        if (m_vitals.readyToRespawn()) {
            respawn(world, gravity, camera);
        }
        return;
    }

    Vec3 vel = player->linearVelocity();
    const bool grounded = isGrounded(world);
    const float normalSpeed = dot(vel, up);

    // Fall damage detection along current local up axis
    if (!grounded) {
        if (normalSpeed < 0.0f) {
            m_peakFallSpeed = std::max(m_peakFallSpeed, -normalSpeed);
        }
    } else if (!m_wasGrounded) {
        if (m_peakFallSpeed > m_config.fallDamageThreshold) {
            const float dmg = (m_peakFallSpeed - m_config.fallDamageThreshold) * m_config.fallDamageScale;
            if (m_vitals.takeDamage(dmg, true)) {
                std::cout << "[Degats de chute] -" << static_cast<int>(std::round(dmg))
                          << " PV (vitesse " << static_cast<int>(std::round(m_peakFallSpeed))
                          << " m/s) | PV: " << static_cast<int>(std::round(m_vitals.health())) << "\n";
                if (!m_vitals.isAlive()) {
                    std::cout << "[Mort] Vous etes mort ! Respawn automatique dans 2s...\n";
                }
            }
        }
        m_peakFallSpeed = 0.0f;
    }
    m_wasGrounded = grounded;

    if (!m_vitals.isAlive()) {
        return;
    }

    // Build tangent-plane movement direction relative to current gravity up
    const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -camera.yaw());
    const Vec3 hFwd = (m_gravityBasis * qYaw).rotate({0.0f, 0.0f, -1.0f});
    const Vec3 hRight = (m_gravityBasis * qYaw).rotate({1.0f, 0.0f, 0.0f});

    Vec3 moveDir = hFwd * input.moveForward + hRight * input.moveRight;
    const bool isMoving = moveDir.lengthSq() > 0.001f;
    if (isMoving) {
        moveDir.normalize();
    }

    const bool sprinting = input.sprint && isMoving && m_vitals.consumeSprint(fixedDt);
    const float speed = sprinting ? m_config.sprintSpeed : m_config.walkSpeed;
    const float accelRate = grounded ? m_config.groundAccel : m_config.airAccel;

    Vec3 vNormal = up * dot(vel, up);
    Vec3 vTangent = vel - vNormal;

    const Vec3 targetTangent = moveDir * speed;
    const float blend = clamp(accelRate * fixedDt, 0.0f, 1.0f);
    vTangent += (targetTangent - vTangent) * blend;

    // Jump along local up axis
    if (input.jumpPressed && grounded && m_vitals.consumeJump()) {
        const float jSpeed = lowGravity ? m_config.lowGravityJumpSpeed : m_config.jumpSpeed;
        vNormal = up * jSpeed;
    }

    player->setLinearVelocity(vTangent + vNormal);
}

void PlayerController::syncCamera(const PhysicsWorld& world, Camera& camera, Scalar alpha, float frameDt) {
    camera.updateBasis(frameDt);

    const RigidBody* player = world.getBody(m_bodyId);
    if (!player) return;

    const Vec3 curPos = player->position();
    if ((curPos - m_lastPos).length() > 2.0f) {
        std::cout << "[Diag] Saut de position joueur detecte: ("
                  << m_lastPos.x << ", " << m_lastPos.y << ", " << m_lastPos.z
                  << ") -> (" << curPos.x << ", " << curPos.y << ", " << curPos.z << ")\n";
    }
    m_lastPos = curPos;

    const Vec3 camUp = camera.gravityUp();
    camera.setPosition(player->interpolatedTransform(alpha).position + camUp * m_config.eyeHeightOffset);
}

Vec3 PlayerController::eyePosition(const PhysicsWorld& world) const {
    if (const RigidBody* player = world.getBody(m_bodyId)) {
        return player->position() + upVector() * m_config.eyeHeightOffset;
    }
    return {0.0f, 2.0f, 10.0f};
}

} // namespace game
