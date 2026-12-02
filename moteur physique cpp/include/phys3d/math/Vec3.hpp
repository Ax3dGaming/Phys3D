#pragma once

#include "phys3d/core/Types.hpp"
#include <algorithm>
#include <cmath>

namespace phys3d {

struct Vec3 {
    Scalar x{0.0f};
    Scalar y{0.0f};
    Scalar z{0.0f};

    constexpr Vec3() noexcept = default;
    constexpr explicit Vec3(Scalar s) noexcept : x(s), y(s), z(s) {}
    constexpr Vec3(Scalar x_, Scalar y_, Scalar z_) noexcept : x(x_), y(y_), z(z_) {}

    [[nodiscard]] constexpr Scalar& operator[](int i) noexcept {
        return i == 0 ? x : (i == 1 ? y : z);
    }
    [[nodiscard]] constexpr const Scalar& operator[](int i) const noexcept {
        return i == 0 ? x : (i == 1 ? y : z);
    }

    [[nodiscard]] constexpr Vec3 operator+() const noexcept { return *this; }
    [[nodiscard]] constexpr Vec3 operator-() const noexcept { return {-x, -y, -z}; }

    [[nodiscard]] constexpr Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    [[nodiscard]] constexpr Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    [[nodiscard]] constexpr Vec3 operator*(Scalar s) const noexcept { return {x * s, y * s, z * s}; }
    [[nodiscard]] constexpr Vec3 operator/(Scalar s) const noexcept {
        const Scalar inv = 1.0f / s;
        return {x * inv, y * inv, z * inv};
    }

    constexpr Vec3& operator+=(const Vec3& o) noexcept { x += o.x; y += o.y; z += o.z; return *this; }
    constexpr Vec3& operator-=(const Vec3& o) noexcept { x -= o.x; y -= o.y; z -= o.z; return *this; }
    constexpr Vec3& operator*=(Scalar s) noexcept { x *= s; y *= s; z *= s; return *this; }
    constexpr Vec3& operator/=(Scalar s) noexcept {
        const Scalar inv = 1.0f / s;
        x *= inv; y *= inv; z *= inv;
        return *this;
    }

    [[nodiscard]] constexpr Scalar dot(const Vec3& o) const noexcept {
        return x * o.x + y * o.y + z * o.z;
    }

    [[nodiscard]] constexpr Vec3 cross(const Vec3& o) const noexcept {
        return {
            y * o.z - z * o.y,
            z * o.x - x * o.z,
            x * o.y - y * o.x
        };
    }

    [[nodiscard]] constexpr Vec3 hadamard(const Vec3& o) const noexcept {
        return {x * o.x, y * o.y, z * o.z};
    }

    [[nodiscard]] constexpr Scalar lengthSq() const noexcept {
        return x * x + y * y + z * z;
    }

    [[nodiscard]] Scalar length() const noexcept {
        return std::sqrt(lengthSq());
    }

    [[nodiscard]] Vec3 normalized() const noexcept {
        const Scalar lenSq = lengthSq();
        if (lenSq <= EPSILON * EPSILON) {
            return zero();
        }
        const Scalar invLen = 1.0f / std::sqrt(lenSq);
        return {x * invLen, y * invLen, z * invLen};
    }

    bool normalize() noexcept {
        const Scalar lenSq = lengthSq();
        if (lenSq <= EPSILON * EPSILON) {
            return false;
        }
        const Scalar invLen = 1.0f / std::sqrt(lenSq);
        x *= invLen; y *= invLen; z *= invLen;
        return true;
    }

    [[nodiscard]] bool isFinite() const noexcept {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }

    [[nodiscard]] constexpr Vec3 abs() const noexcept {
        return {absVal(x), absVal(y), absVal(z)};
    }

    [[nodiscard]] static constexpr Vec3 zero() noexcept { return {0.0f, 0.0f, 0.0f}; }
    [[nodiscard]] static constexpr Vec3 one() noexcept { return {1.0f, 1.0f, 1.0f}; }
    [[nodiscard]] static constexpr Vec3 unitX() noexcept { return {1.0f, 0.0f, 0.0f}; }
    [[nodiscard]] static constexpr Vec3 unitY() noexcept { return {0.0f, 1.0f, 0.0f}; }
    [[nodiscard]] static constexpr Vec3 unitZ() noexcept { return {0.0f, 0.0f, 1.0f}; }

    [[nodiscard]] static constexpr Vec3 min(const Vec3& a, const Vec3& b) noexcept {
        return {a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.z < b.z ? a.z : b.z};
    }

    [[nodiscard]] static constexpr Vec3 max(const Vec3& a, const Vec3& b) noexcept {
        return {a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y, a.z > b.z ? a.z : b.z};
    }

    [[nodiscard]] static constexpr Vec3 lerp(const Vec3& a, const Vec3& b, Scalar t) noexcept {
        return a + (b - a) * t;
    }
};

[[nodiscard]] constexpr Vec3 operator*(Scalar s, const Vec3& v) noexcept {
    return {v.x * s, v.y * s, v.z * s};
}

[[nodiscard]] constexpr Scalar dot(const Vec3& a, const Vec3& b) noexcept {
    return a.dot(b);
}

[[nodiscard]] constexpr Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return a.cross(b);
}

[[nodiscard]] inline Scalar distanceSq(const Vec3& a, const Vec3& b) noexcept {
    return (a - b).lengthSq();
}

[[nodiscard]] inline Scalar distance(const Vec3& a, const Vec3& b) noexcept {
    return (a - b).length();
}

/// Computes an orthonormal tangent basis (t1, t2) perpendicular to unit normal n.
inline void computeBasis(const Vec3& n, Vec3& t1, Vec3& t2) noexcept {
    if (absVal(n.x) >= 0.57735f) {
        t1 = Vec3(n.y, -n.x, 0.0f).normalized();
    } else {
        t1 = Vec3(0.0f, n.z, -n.y).normalized();
    }
    t2 = cross(n, t1);
}

} // namespace phys3d

