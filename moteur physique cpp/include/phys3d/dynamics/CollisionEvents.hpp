#pragma once

#include "phys3d/collision/Contact.hpp"
#include "phys3d/core/Types.hpp"
#include <cstdint>
#include <functional>

namespace phys3d {

struct BodyPair {
    BodyId bodyA{INVALID_BODY_ID};
    BodyId bodyB{INVALID_BODY_ID};

    constexpr BodyPair() noexcept = default;
    constexpr BodyPair(BodyId a, BodyId b) noexcept
        : bodyA(a < b ? a : b), bodyB(a < b ? b : a) {}

    [[nodiscard]] constexpr bool operator==(const BodyPair& o) const noexcept {
        return bodyA == o.bodyA && bodyB == o.bodyB;
    }
};

struct BodyPairHash {
    [[nodiscard]] std::size_t operator()(const BodyPair& p) const noexcept {
        const std::uint64_t key = (static_cast<std::uint64_t>(p.bodyA) << 32) | static_cast<std::uint64_t>(p.bodyB);
        return std::hash<std::uint64_t>{}(key);
    }
};

struct CollisionEvent {
    BodyId bodyA{INVALID_BODY_ID};
    BodyId bodyB{INVALID_BODY_ID};
    ContactManifold manifold{};
};

struct TriggerEvent {
    BodyId triggerBody{INVALID_BODY_ID};
    BodyId otherBody{INVALID_BODY_ID};
};

struct CollisionCallbacks {
    std::function<void(const CollisionEvent&)> onCollisionEnter;
    std::function<void(const CollisionEvent&)> onCollisionStay;
    std::function<void(const CollisionEvent&)> onCollisionExit;

    std::function<void(const TriggerEvent&)> onTriggerEnter;
    std::function<void(const TriggerEvent&)> onTriggerStay;
    std::function<void(const TriggerEvent&)> onTriggerExit;
};

} // namespace phys3d

