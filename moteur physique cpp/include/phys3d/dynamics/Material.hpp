#pragma once

#include "phys3d/core/Types.hpp"
#include <algorithm>
#include <cmath>

namespace phys3d {

struct Material {
    Scalar restitution{0.2f};       // Bounciness in [0, 1]
    Scalar staticFriction{0.6f};    // Static Coulomb friction coefficient >= 0
    Scalar dynamicFriction{0.4f};   // Dynamic Coulomb friction coefficient >= 0

    [[nodiscard]] static Scalar combineRestitution(const Material& a, const Material& b) noexcept {
        return std::max(a.restitution, b.restitution);
    }

    [[nodiscard]] static Scalar combineStaticFriction(const Material& a, const Material& b) noexcept {
        return std::sqrt(std::max(0.0f, a.staticFriction * b.staticFriction));
    }

    [[nodiscard]] static Scalar combineDynamicFriction(const Material& a, const Material& b) noexcept {
        return std::sqrt(std::max(0.0f, a.dynamicFriction * b.dynamicFriction));
    }
};

} // namespace phys3d

