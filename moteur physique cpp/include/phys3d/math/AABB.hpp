#pragma once

#include "phys3d/math/Ray.hpp"
#include "phys3d/math/Vec3.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace phys3d {

struct AABB {
    Vec3 min{std::numeric_limits<Scalar>::max()};
    Vec3 max{std::numeric_limits<Scalar>::lowest()};

    constexpr AABB() noexcept = default;
    constexpr AABB(const Vec3& min_, const Vec3& max_) noexcept : min(min_), max(max_) {}

    [[nodiscard]] static constexpr AABB fromCenterHalfExtents(const Vec3& center, const Vec3& halfExtents) noexcept {
        return {center - halfExtents, center + halfExtents};
    }

    [[nodiscard]] constexpr Vec3 center() const noexcept { return (min + max) * 0.5f; }
    [[nodiscard]] constexpr Vec3 extents() const noexcept { return max - min; }
    [[nodiscard]] constexpr Vec3 halfExtents() const noexcept { return (max - min) * 0.5f; }

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return min.x <= max.x && min.y <= max.y && min.z <= max.z;
    }

    [[nodiscard]] constexpr bool intersects(const AABB& o) const noexcept {
        return (min.x <= o.max.x && max.x >= o.min.x) &&
               (min.y <= o.max.y && max.y >= o.min.y) &&
               (min.z <= o.max.z && max.z >= o.min.z);
    }

    [[nodiscard]] constexpr bool contains(const AABB& o) const noexcept {
        return min.x <= o.min.x && max.x >= o.max.x &&
               min.y <= o.min.y && max.y >= o.max.y &&
               min.z <= o.min.z && max.z >= o.max.z;
    }

    [[nodiscard]] constexpr bool containsPoint(const Vec3& p) const noexcept {
        return p.x >= min.x && p.x <= max.x &&
               p.y >= min.y && p.y <= max.y &&
               p.z >= min.z && p.z <= max.z;
    }

    [[nodiscard]] constexpr AABB expanded(Scalar margin) const noexcept {
        const Vec3 m(margin);
        return {min - m, max + m};
    }

    [[nodiscard]] static constexpr AABB merge(const AABB& a, const AABB& b) noexcept {
        return {Vec3::min(a.min, b.min), Vec3::max(a.max, b.max)};
    }

    [[nodiscard]] constexpr Scalar surfaceArea() const noexcept {
        const Vec3 d = max - min;
        return 2.0f * (d.x * d.y + d.y * d.z + d.z * d.x);
    }

    /// Slab method ray vs AABB intersection test.
    [[nodiscard]] bool intersectsRay(const Ray& ray, Scalar& outTMin, Scalar& outTMax) const noexcept {
        Scalar tmin = 0.0f;
        Scalar tmax = ray.maxDistance;

        for (int axis = 0; axis < 3; ++axis) {
            const Scalar dir = ray.direction[axis];
            const Scalar orig = ray.origin[axis];
            if (absVal(dir) < EPSILON) {
                if (orig < min[axis] || orig > max[axis]) {
                    return false;
                }
            } else {
                const Scalar invD = 1.0f / dir;
                Scalar t1 = (min[axis] - orig) * invD;
                Scalar t2 = (max[axis] - orig) * invD;
                if (t1 > t2) {
                    std::swap(t1, t2);
                }
                tmin = std::max(tmin, t1);
                tmax = std::min(tmax, t2);
                if (tmin > tmax) {
                    return false;
                }
            }
        }
        outTMin = tmin;
        outTMax = tmax;
        return true;
    }
};

} // namespace phys3d
