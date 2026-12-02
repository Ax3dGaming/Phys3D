#pragma once

#include "phys3d/collision/Broadphase.hpp"
#include "phys3d/collision/Collider.hpp"
#include "phys3d/collision/CollisionFilter.hpp"
#include "phys3d/core/Types.hpp"
#include "phys3d/dynamics/Material.hpp"
#include "phys3d/math/AABB.hpp"
#include "phys3d/math/Mat3.hpp"
#include "phys3d/math/Mat4.hpp"
#include "phys3d/math/Quat.hpp"
#include "phys3d/math/Transform.hpp"
#include "phys3d/math/Vec3.hpp"
#include <optional>

namespace phys3d {

enum class BodyType : std::uint8_t {
    Static = 0,     // Infinite mass, never moves
    Dynamic,        // Simulated by forces, gravity, and impulses
    Kinematic       // Infinite mass, moved manually via velocity/transform
};

struct RigidBodyDesc {
    BodyType type{BodyType::Dynamic};
    Vec3 position{0.0f, 0.0f, 0.0f};
    Quat orientation{Quat::identity()};
    Vec3 linearVelocity{0.0f, 0.0f, 0.0f};
    Vec3 angularVelocity{0.0f, 0.0f, 0.0f};

    Collider collider{Collider::makeSphere(0.5f)};
    Material material{};
    CollisionFilter filter{};

    Scalar mass{1.0f};
    Scalar linearDamping{0.01f};
    Scalar angularDamping{0.05f};
    Scalar gravityScale{1.0f};
    std::optional<Vec3> gravityOverride{std::nullopt};
    Vec3 angularFactor{1.0f, 1.0f, 1.0f}; // Set e.g. {0,0,0} to lock rotation (useful for characters)

    bool isTrigger{false};
    bool allowSleep{true};
    void* userData{nullptr};
};

struct RigidBodyMotionState {
    Transform transform{Transform::identity()};
    Vec3 linearVelocity{0.0f, 0.0f, 0.0f};
    Vec3 angularVelocity{0.0f, 0.0f, 0.0f};
    bool isSleeping{false};
};

class RigidBody {
public:
    RigidBody(BodyId id, const RigidBodyDesc& desc);

    [[nodiscard]] BodyId id() const noexcept { return m_id; }
    [[nodiscard]] BodyType type() const noexcept { return m_type; }
    [[nodiscard]] bool isStatic() const noexcept { return m_type == BodyType::Static; }
    [[nodiscard]] bool isDynamic() const noexcept { return m_type == BodyType::Dynamic; }
    [[nodiscard]] bool isKinematic() const noexcept { return m_type == BodyType::Kinematic; }

    // Transform & rendering helpers
    [[nodiscard]] const Transform& transform() const noexcept { return m_transform; }
    [[nodiscard]] const Transform& previousTransform() const noexcept { return m_prevTransform; }
    [[nodiscard]] const Vec3& position() const noexcept { return m_transform.position; }
    [[nodiscard]] const Quat& orientation() const noexcept { return m_transform.orientation; }

    /// Column-major 4x4 model matrix ready to pass to OpenGL/Vulkan shaders.
    [[nodiscard]] Mat4 modelMatrix() const noexcept { return m_transform.toMat4(); }

    /// Interpolated transform between previous and current fixed physics steps for smooth rendering.
    [[nodiscard]] Transform interpolatedTransform(Scalar alpha) const noexcept;

    void setPosition(const Vec3& pos) noexcept;
    void setOrientation(const Quat& rot) noexcept;
    void setTransform(const Transform& tf) noexcept;

    // Velocities
    [[nodiscard]] const Vec3& linearVelocity() const noexcept { return m_linearVelocity; }
    [[nodiscard]] const Vec3& angularVelocity() const noexcept { return m_angularVelocity; }
    void setLinearVelocity(const Vec3& v) noexcept;
    void setAngularVelocity(const Vec3& w) noexcept;

    // Forces & impulses (applied in world space)
    void applyForce(const Vec3& force) noexcept;
    void applyForceAtPoint(const Vec3& force, const Vec3& worldPoint) noexcept;
    void applyTorque(const Vec3& torque) noexcept;
    void applyImpulse(const Vec3& impulse) noexcept;
    void applyImpulseAtPoint(const Vec3& impulse, const Vec3& worldPoint) noexcept;
    void applyAngularImpulse(const Vec3& angularImpulse) noexcept;
    void clearForces() noexcept;

    // Mass & inertia
    [[nodiscard]] Scalar mass() const noexcept { return m_mass; }
    [[nodiscard]] Scalar invMass() const noexcept { return m_invMass; }
    [[nodiscard]] const Mat3& invInertiaLocal() const noexcept { return m_invInertiaLocal; }
    [[nodiscard]] const Mat3& invInertiaWorld() const noexcept { return m_invInertiaWorld; }
    [[nodiscard]] const Vec3& angularFactor() const noexcept { return m_angularFactor; }

    void setMass(Scalar mass) noexcept;
    void setAngularFactor(const Vec3& factor) noexcept;

    // Damping & gravity
    [[nodiscard]] Scalar linearDamping() const noexcept { return m_linearDamping; }
    [[nodiscard]] Scalar angularDamping() const noexcept { return m_angularDamping; }
    [[nodiscard]] Scalar gravityScale() const noexcept { return m_gravityScale; }
    [[nodiscard]] bool hasGravityOverride() const noexcept { return m_gravityOverride.has_value(); }
    [[nodiscard]] const std::optional<Vec3>& gravityOverride() const noexcept { return m_gravityOverride; }
    void setLinearDamping(Scalar d) noexcept { m_linearDamping = clamp(d, 0.0f, 1.0f); }
    void setAngularDamping(Scalar d) noexcept { m_angularDamping = clamp(d, 0.0f, 1.0f); }
    void setGravityScale(Scalar s) noexcept { m_gravityScale = s; }
    void setGravityOverride(const Vec3& gravity) noexcept;
    void clearGravityOverride() noexcept;

    // Motion state snapshot/restore (useful for networking reconciliation)
    [[nodiscard]] RigidBodyMotionState motionState() const noexcept;
    void setMotionState(const RigidBodyMotionState& state, bool syncPrevious = true) noexcept;

    // Collider, material, filtering, trigger
    [[nodiscard]] const Collider& collider() const noexcept { return m_collider; }
    void setCollider(const Collider& collider) noexcept;
    [[nodiscard]] AABB worldAABB() const noexcept { return m_collider.computeWorldAABB(m_transform); }

    [[nodiscard]] const Material& material() const noexcept { return m_material; }
    [[nodiscard]] Material& material() noexcept { return m_material; }
    void setMaterial(const Material& mat) noexcept { m_material = mat; }

    [[nodiscard]] const CollisionFilter& filter() const noexcept { return m_filter; }
    void setFilter(const CollisionFilter& f) noexcept { m_filter = f; }

    [[nodiscard]] bool isTrigger() const noexcept { return m_isTrigger; }
    void setTrigger(bool trigger) noexcept { m_isTrigger = trigger; }

    // Sleeping
    [[nodiscard]] bool isSleeping() const noexcept { return m_isSleeping; }
    [[nodiscard]] bool allowSleep() const noexcept { return m_allowSleep; }
    void setAllowSleep(bool allow) noexcept;
    void wakeUp() noexcept;
    void putToSleep() noexcept;

    // User pointer for linking to game entities / ECS
    [[nodiscard]] void* userData() const noexcept { return m_userData; }
    void setUserData(void* ptr) noexcept { m_userData = ptr; }

    // Internal simulation helpers (used by PhysicsWorld and ContactSolver)
    void recomputeMassData() noexcept;
    void updateWorldInertia() noexcept;
    void syncPreviousTransform() noexcept { m_prevTransform = m_transform; }
    void applyTransformInternal(const Transform& tf) noexcept;
    void applyVelocitiesInternal(const Vec3& linVel, const Vec3& angVel) noexcept;

    [[nodiscard]] const Vec3& forceAccumulator() const noexcept { return m_force; }
    [[nodiscard]] const Vec3& torqueAccumulator() const noexcept { return m_torque; }

    [[nodiscard]] ProxyId broadphaseProxy() const noexcept { return m_proxyId; }
    void setBroadphaseProxy(ProxyId id) noexcept { m_proxyId = id; }

    [[nodiscard]] Scalar sleepTimer() const noexcept { return m_sleepTimer; }
    void setSleepTimer(Scalar t) noexcept { m_sleepTimer = t; }

    [[nodiscard]] bool transformDirty() const noexcept { return m_transformDirty; }
    void clearTransformDirty() noexcept { m_transformDirty = false; }

private:
    BodyId m_id{INVALID_BODY_ID};
    BodyType m_type{BodyType::Dynamic};

    Transform m_transform{Transform::identity()};
    Transform m_prevTransform{Transform::identity()};
    Vec3 m_linearVelocity{0.0f, 0.0f, 0.0f};
    Vec3 m_angularVelocity{0.0f, 0.0f, 0.0f};
    Vec3 m_force{0.0f, 0.0f, 0.0f};
    Vec3 m_torque{0.0f, 0.0f, 0.0f};

    Scalar m_mass{1.0f};
    Scalar m_invMass{1.0f};
    Mat3 m_invInertiaLocal{Mat3::identity()};
    Mat3 m_invInertiaWorld{Mat3::identity()};
    Vec3 m_angularFactor{1.0f, 1.0f, 1.0f};

    Scalar m_linearDamping{0.01f};
    Scalar m_angularDamping{0.05f};
    Scalar m_gravityScale{1.0f};
    std::optional<Vec3> m_gravityOverride{std::nullopt};

    Collider m_collider{};
    Material m_material{};
    CollisionFilter m_filter{};
    bool m_isTrigger{false};

    bool m_allowSleep{true};
    bool m_isSleeping{false};
    Scalar m_sleepTimer{0.0f};

    ProxyId m_proxyId{INVALID_PROXY_ID};
    bool m_transformDirty{true};
    void* m_userData{nullptr};
};

} // namespace phys3d
