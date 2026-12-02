#pragma once

#include "phys3d/math/Vec3.hpp"
#include <limits>

namespace phys3d {

struct Ray {
    Vec3 origin{0.0f, 0.0f, 0.0f};
    Vec3 direction{0.0f, 0.0f, -1.0f}; // Normalized direction
    Scalar maxDistance{std::numeric_limits<Scalar>::max()};

    constexpr Ray() noexcept = default;
    Ray(const Vec3& orig, const Vec3& dir, Scalar maxDist = std::numeric_limits<Scalar>::max()) noexcept
        : origin(orig), direction(dir.normalized()), maxDistance(maxDist) {}

    [[nodiscard]] constexpr Vec3 pointAt(Scalar t) const noexcept {
        return origin + direction * t;
    }
};

} // namespace phys3d

