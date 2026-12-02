#pragma once

#include "phys3d/core/Types.hpp"

namespace phys3d {

/// Bitmask-based collision filtering (32 layers).
struct CollisionFilter {
    LayerMask layer{LAYER_DEFAULT};
    LayerMask mask{LAYER_ALL};

    [[nodiscard]] constexpr bool canCollideWith(const CollisionFilter& other) const noexcept {
        return ((layer & other.mask) != 0u) && ((other.layer & mask) != 0u);
    }

    [[nodiscard]] constexpr bool matchesMask(LayerMask queryMask) const noexcept {
        return (layer & queryMask) != 0u;
    }
};

} // namespace phys3d

