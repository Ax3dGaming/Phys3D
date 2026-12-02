#pragma once

#include "phys3d/math/Vec3.hpp"

namespace phys3d {

/// 3x3 Matrix stored in column-major order (cols[0], cols[1], cols[2]).
struct Mat3 {
    Vec3 cols[3];

    constexpr Mat3() noexcept
        : cols{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}} {}

    constexpr Mat3(const Vec3& c0, const Vec3& c1, const Vec3& c2) noexcept
        : cols{c0, c1, c2} {}

    [[nodiscard]] static constexpr Mat3 identity() noexcept { return Mat3(); }

    [[nodiscard]] static constexpr Mat3 zero() noexcept {
        return Mat3(Vec3::zero(), Vec3::zero(), Vec3::zero());
    }

    [[nodiscard]] static constexpr Mat3 diagonal(Scalar d0, Scalar d1, Scalar d2) noexcept {
        return Mat3({d0, 0.0f, 0.0f}, {0.0f, d1, 0.0f}, {0.0f, 0.0f, d2});
    }

    [[nodiscard]] constexpr Vec3& operator[](int col) noexcept { return cols[col]; }
    [[nodiscard]] constexpr const Vec3& operator[](int col) const noexcept { return cols[col]; }

    [[nodiscard]] constexpr Scalar at(int row, int col) const noexcept {
        return cols[col][row];
    }

    [[nodiscard]] constexpr Vec3 row(int r) const noexcept {
        return {cols[0][r], cols[1][r], cols[2][r]};
    }

    [[nodiscard]] constexpr Vec3 operator*(const Vec3& v) const noexcept {
        return cols[0] * v.x + cols[1] * v.y + cols[2] * v.z;
    }

    [[nodiscard]] constexpr Mat3 operator*(const Mat3& o) const noexcept {
        return Mat3((*this) * o.cols[0], (*this) * o.cols[1], (*this) * o.cols[2]);
    }

    [[nodiscard]] constexpr Mat3 operator*(Scalar s) const noexcept {
        return Mat3(cols[0] * s, cols[1] * s, cols[2] * s);
    }

    [[nodiscard]] constexpr Mat3 operator+(const Mat3& o) const noexcept {
        return Mat3(cols[0] + o.cols[0], cols[1] + o.cols[1], cols[2] + o.cols[2]);
    }

    [[nodiscard]] constexpr Mat3 transposed() const noexcept {
        return Mat3(
            {cols[0].x, cols[1].x, cols[2].x},
            {cols[0].y, cols[1].y, cols[2].y},
            {cols[0].z, cols[1].z, cols[2].z}
        );
    }

    [[nodiscard]] constexpr Scalar determinant() const noexcept {
        return dot(cols[0], cross(cols[1], cols[2]));
    }

    [[nodiscard]] Mat3 inverse() const noexcept {
        const Vec3 c0 = cross(cols[1], cols[2]);
        const Vec3 c1 = cross(cols[2], cols[0]);
        const Vec3 c2 = cross(cols[0], cols[1]);
        const Scalar det = dot(cols[0], c0);
        if (absVal(det) <= EPSILON * EPSILON) {
            return zero();
        }
        const Scalar invDet = 1.0f / det;
        // Adjugate is transpose of cofactor matrix [c0, c1, c2]
        return Mat3(c0 * invDet, c1 * invDet, c2 * invDet).transposed();
    }

    [[nodiscard]] constexpr Mat3 abs() const noexcept {
        return Mat3(cols[0].abs(), cols[1].abs(), cols[2].abs());
    }

    [[nodiscard]] static constexpr Mat3 skewSymmetric(const Vec3& v) noexcept {
        return Mat3(
            {0.0f, v.z, -v.y},
            {-v.z, 0.0f, v.x},
            {v.y, -v.x, 0.0f}
        );
    }
};

} // namespace phys3d

