#include "phys3d/dynamics/RigidBody.hpp"

namespace phys3d {

RigidBody::RigidBody(BodyId id, const RigidBodyDesc& desc)
    : m_id(id),
      m_type(desc.type),
      m_transform(desc.position, desc.orientation.normalized()),
      m_prevTransform(m_transform),
      m_linearVelocity(desc.type == BodyType::Static ? Vec3::zero() : desc.linearVelocity),
      m_angularVelocity(desc.type == BodyType::Static ? Vec3::zero() : desc.angularVelocity),
      m_mass(desc.mass),
      m_angularFactor(desc.angularFactor),
      m_linearDamping(clamp(desc.linearDamping, 0.0f, 1.0f)),
      m_angularDamping(clamp(desc.angularDamping, 0.0f, 1.0f)),
      m_gravityScale(desc.gravityScale),
      m_gravityOverride(desc.gravityOverride),
      m_collider(desc.collider),
      m_material(desc.material),
      m_filter(desc.filter),
      m_isTrigger(desc.isTrigger),
      m_allowSleep(desc.allowSleep),
      m_userData(desc.userData) {
    // Planes are always static
    if (m_collider.type == ShapeType::Plane) {
        m_type = BodyType::Static;
        m_linearVelocity = Vec3::zero();
        m_angularVelocity = Vec3::zero();
    }
    recomputeMassData();
}

Transform RigidBody::interpolatedTransform(Scalar alpha) const noexcept {
    const Scalar t = clamp(alpha, 0.0f, 1.0f);
    return Transform(
        Vec3::lerp(m_prevTransform.position, m_transform.position, t),
        Quat::slerp(m_prevTransform.orientation, m_transform.orientation, t)
    );
}

void RigidBody::setPosition(const Vec3& pos) noexcept {
    m_transform.position = pos;
    m_transformDirty = true;
    wakeUp();
}

void RigidBody::setOrientation(const Quat& rot) noexcept {
    m_transform.orientation = rot.normalized();
    updateWorldInertia();
    m_transformDirty = true;
    wakeUp();
}

void RigidBody::setTransform(const Transform& tf) noexcept {
    m_transform.position = tf.position;
    m_transform.orientation = tf.orientation.normalized();
    updateWorldInertia();
    m_transformDirty = true;
    wakeUp();
}

void RigidBody::applyTransformInternal(const Transform& tf) noexcept {
    m_transform.position = tf.position;
    m_transform.orientation = tf.orientation.normalized();
    updateWorldInertia();
    m_transformDirty = true;
}

void RigidBody::applyVelocitiesInternal(const Vec3& linVel, const Vec3& angVel) noexcept {
    if (m_type == BodyType::Static) {
        return;
    }
    m_linearVelocity = linVel;
    m_angularVelocity = angVel.hadamard(m_angularFactor);
}

void RigidBody::setLinearVelocity(const Vec3& v) noexcept {
    if (m_type == BodyType::Static) {
        return;
    }
    m_linearVelocity = v;
    if (v.lengthSq() > EPSILON * EPSILON) {
        wakeUp();
    }
}

void RigidBody::setAngularVelocity(const Vec3& w) noexcept {
    if (m_type == BodyType::Static) {
        return;
    }
    m_angularVelocity = w.hadamard(m_angularFactor);
    if (m_angularVelocity.lengthSq() > EPSILON * EPSILON) {
        wakeUp();
    }
}

void RigidBody::applyForce(const Vec3& force) noexcept {
    if (m_type != BodyType::Dynamic) {
        return;
    }
    if (force.lengthSq() > 0.0f) {
        wakeUp();
        m_force += force;
    }
}

void RigidBody::applyForceAtPoint(const Vec3& force, const Vec3& worldPoint) noexcept {
    if (m_type != BodyType::Dynamic) {
        return;
    }
    if (force.lengthSq() > 0.0f) {
        wakeUp();
        m_force += force;
        m_torque += cross(worldPoint - m_transform.position, force);
    }
}

void RigidBody::applyTorque(const Vec3& torque) noexcept {
    if (m_type != BodyType::Dynamic) {
        return;
    }
    if (torque.lengthSq() > 0.0f) {
        wakeUp();
        m_torque += torque;
    }
}

void RigidBody::applyImpulse(const Vec3& impulse) noexcept {
    if (m_type != BodyType::Dynamic) {
        return;
    }
    if (impulse.lengthSq() > 0.0f) {
        wakeUp();
        m_linearVelocity += impulse * m_invMass;
    }
}

void RigidBody::applyImpulseAtPoint(const Vec3& impulse, const Vec3& worldPoint) noexcept {
    if (m_type != BodyType::Dynamic) {
        return;
    }
    if (impulse.lengthSq() > 0.0f) {
        wakeUp();
        m_linearVelocity += impulse * m_invMass;
        const Vec3 angDelta = m_invInertiaWorld * cross(worldPoint - m_transform.position, impulse);
        m_angularVelocity += angDelta.hadamard(m_angularFactor);
    }
}

void RigidBody::applyAngularImpulse(const Vec3& angularImpulse) noexcept {
    if (m_type != BodyType::Dynamic) {
        return;
    }
    if (angularImpulse.lengthSq() > 0.0f) {
        wakeUp();
        const Vec3 angDelta = m_invInertiaWorld * angularImpulse;
        m_angularVelocity += angDelta.hadamard(m_angularFactor);
    }
}

void RigidBody::clearForces() noexcept {
    m_force = Vec3::zero();
    m_torque = Vec3::zero();
}

void RigidBody::setMass(Scalar mass) noexcept {
    m_mass = mass;
    recomputeMassData();
}

void RigidBody::setAngularFactor(const Vec3& factor) noexcept {
    m_angularFactor = factor;
    m_angularVelocity = m_angularVelocity.hadamard(m_angularFactor);
    updateWorldInertia();
}

void RigidBody::setCollider(const Collider& collider) noexcept {
    m_collider = collider;
    if (m_collider.type == ShapeType::Plane) {
        m_type = BodyType::Static;
        m_linearVelocity = Vec3::zero();
        m_angularVelocity = Vec3::zero();
    }
    recomputeMassData();
    m_transformDirty = true;
}

void RigidBody::setAllowSleep(bool allow) noexcept {
    m_allowSleep = allow;
    if (!allow) {
        wakeUp();
    }
}

void RigidBody::setGravityOverride(const Vec3& gravity) noexcept {
    const bool changed = !m_gravityOverride.has_value() ||
                         (*m_gravityOverride - gravity).lengthSq() > EPSILON * EPSILON;
    m_gravityOverride = gravity;
    if (changed && m_type == BodyType::Dynamic) {
        wakeUp();
    }
}

void RigidBody::clearGravityOverride() noexcept {
    if (m_gravityOverride.has_value()) {
        m_gravityOverride.reset();
        if (m_type == BodyType::Dynamic) {
            wakeUp();
        }
    }
}

RigidBodyMotionState RigidBody::motionState() const noexcept {
    return RigidBodyMotionState{
        m_transform,
        m_linearVelocity,
        m_angularVelocity,
        m_isSleeping
    };
}

void RigidBody::setMotionState(const RigidBodyMotionState& state, bool syncPrevious) noexcept {
    m_transform.position = state.transform.position;
    m_transform.orientation = state.transform.orientation.normalized();
    if (syncPrevious) {
        m_prevTransform = m_transform;
    }
    if (m_type != BodyType::Static) {
        m_linearVelocity = state.linearVelocity;
        m_angularVelocity = state.angularVelocity.hadamard(m_angularFactor);
    }
    updateWorldInertia();
    m_transformDirty = true;
    if (m_type == BodyType::Dynamic) {
        if (state.isSleeping && m_allowSleep) {
            putToSleep();
        } else {
            wakeUp();
        }
    }
}

void RigidBody::wakeUp() noexcept {
    if (m_type == BodyType::Static) {
        return;
    }
    m_isSleeping = false;
    m_sleepTimer = 0.0f;
}

void RigidBody::putToSleep() noexcept {
    if (m_type != BodyType::Dynamic || !m_allowSleep) {
        return;
    }
    m_isSleeping = true;
    m_sleepTimer = 0.0f;
    m_linearVelocity = Vec3::zero();
    m_angularVelocity = Vec3::zero();
    clearForces();
}

void RigidBody::recomputeMassData() noexcept {
    if (m_type != BodyType::Dynamic || m_mass <= EPSILON) {
        m_mass = 0.0f;
        m_invMass = 0.0f;
        m_invInertiaLocal = Mat3::zero();
        m_invInertiaWorld = Mat3::zero();
        return;
    }

    m_invMass = 1.0f / m_mass;
    const Mat3 inertia = m_collider.computeLocalInertia(m_mass);
    m_invInertiaLocal = inertia.inverse();
    updateWorldInertia();
}

void RigidBody::updateWorldInertia() noexcept {
    if (m_type != BodyType::Dynamic) {
        m_invInertiaWorld = Mat3::zero();
        return;
    }
    const Mat3 rot = m_transform.orientation.toMat3();
    Mat3 worldInv = rot * m_invInertiaLocal * rot.transposed();

    // Scale rows and columns by angularFactor to cleanly lock selected world axes
    const Mat3 factorMat = Mat3::diagonal(m_angularFactor.x, m_angularFactor.y, m_angularFactor.z);
    m_invInertiaWorld = factorMat * worldInv * factorMat;
}

} // namespace phys3d
