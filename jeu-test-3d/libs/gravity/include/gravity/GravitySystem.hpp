#pragma once

#include <phys3d/phys3d.hpp>

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace game {

enum class GravityZoneMode : std::uint8_t {
    Directional = 0, // Overrides gravity with a fixed world vector
    Scale,           // Multiplies default gravity by `scale` (e.g. 0.25 low-G, -1.0 inverted)
    Radial           // Pulls toward (strength > 0) or pushes away from (strength < 0) zone center
};

struct GravityZone {
    std::uint32_t id{0};
    bool isSphere{false};
    phys3d::Transform transform{phys3d::Transform::identity()};
    phys3d::Vec3 halfExtents{3.0f, 3.0f, 3.0f};
    float radius{5.0f};

    GravityZoneMode mode{GravityZoneMode::Directional};
    phys3d::Vec3 gravity{0.0f, -9.81f, 0.0f};
    float scale{1.0f};
    float radialStrength{16.0f};

    int priority{0};
    float lifetime{-1.0f}; // < 0 means permanent map zone, > 0 means temporary field (seconds)
    float maxLifetime{-1.0f};

    [[nodiscard]] bool containsPoint(const phys3d::Vec3& worldPoint) const noexcept;
    [[nodiscard]] phys3d::AABB worldAABB() const noexcept;
    [[nodiscard]] phys3d::Vec3 evaluate(const phys3d::Vec3& worldPoint, const phys3d::Vec3& defaultGravity) const noexcept;
};

/// Computes a shortest-arc orientation aligning `current`'s local +Y axis with `targetUp`.
[[nodiscard]] phys3d::Quat alignUpQuaternion(const phys3d::Quat& current, const phys3d::Vec3& targetUp) noexcept;

class GravitySystem {
public:
    void clear();

    void setDefaultGravity(const phys3d::Vec3& g, phys3d::PhysicsWorld* world = nullptr);
    [[nodiscard]] const phys3d::Vec3& defaultGravity() const noexcept { return m_defaultGravity; }

    std::uint32_t addZone(GravityZone zone, phys3d::PhysicsWorld* world = nullptr);
    bool removeZone(std::uint32_t zoneId, phys3d::PhysicsWorld* world = nullptr);
    [[nodiscard]] const std::vector<GravityZone>& zones() const noexcept { return m_zones; }

    void setPersonalGravity(phys3d::BodyId bodyId, const phys3d::Vec3& gravity, phys3d::PhysicsWorld* world = nullptr);
    void clearPersonalGravity(phys3d::BodyId bodyId, phys3d::PhysicsWorld* world = nullptr);
    [[nodiscard]] std::optional<phys3d::Vec3> personalGravity(phys3d::BodyId bodyId) const;

    /// Evaluates the active gravity vector for a body (Zone > Personal > Default).
    [[nodiscard]] phys3d::Vec3 computeGravityFor(phys3d::BodyId bodyId, const phys3d::Vec3& position) const;

    /// Advances temporary zone lifetimes and writes per-body gravity overrides into PhysicsWorld.
    void step(phys3d::PhysicsWorld& world, float dt);

private:
    phys3d::Vec3 m_defaultGravity{0.0f, -9.81f, 0.0f};
    std::uint32_t m_nextZoneId{1};
    std::vector<GravityZone> m_zones;
    std::unordered_map<phys3d::BodyId, phys3d::Vec3> m_personalGravities;
};

} // namespace game

