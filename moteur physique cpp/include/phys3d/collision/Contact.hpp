#pragma once

#include "phys3d/core/Types.hpp"
#include "phys3d/math/Vec3.hpp"
#include <array>
#include <cstdint>

namespace phys3d {

struct ContactPoint {
    Vec3 position{0.0f, 0.0f, 0.0f};      // World-space contact point (midpoint between surface points)
    Vec3 pointOnA{0.0f, 0.0f, 0.0f};      // Contact point on body A's surface
    Vec3 pointOnB{0.0f, 0.0f, 0.0f};      // Contact point on body B's surface
    Scalar penetration{0.0f};             // Positive overlap depth

    // Solver runtime accumulated impulses (per-step)
    Scalar normalImpulse{0.0f};
    Scalar tangentImpulse1{0.0f};
    Scalar tangentImpulse2{0.0f};
};

/// Contact manifold between body A and body B.
/// Convention: normal ALWAYS points from body A toward body B.
struct ContactManifold {
    static constexpr std::size_t MAX_CONTACTS = 4;

    BodyId bodyA{INVALID_BODY_ID};
    BodyId bodyB{INVALID_BODY_ID};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    std::array<ContactPoint, MAX_CONTACTS> contacts{};
    std::uint32_t contactCount{0};

    [[nodiscard]] bool hasContacts() const noexcept { return contactCount > 0; }

    void clear() noexcept {
        contactCount = 0;
    }

    void addContact(const ContactPoint& cp) noexcept {
        if (contactCount < MAX_CONTACTS) {
            contacts[contactCount++] = cp;
        }
    }

    /// Swaps A and B and flips the contact normal while preserving contact geometry.
    void flip() noexcept {
        std::swap(bodyA, bodyB);
        normal = -normal;
        for (std::uint32_t i = 0; i < contactCount; ++i) {
            std::swap(contacts[i].pointOnA, contacts[i].pointOnB);
        }
    }
};

} // namespace phys3d

