#pragma once

#include "phys3d/math/Mat3.hpp"
#include "phys3d/math/Vec3.hpp"

namespace phys3d {

/// 4x4 Matrix stored in column-major order (OpenGL / Vulkan / glTF compatible).
struct Mat4 {
    Scalar m[16]{};

    constexpr Mat4() noexcept {
        m[0] = 1.0f;  m[4] = 0.0f;  m[8]  = 0.0f;  m[12] = 0.0f;
        m[1] = 0.0f;  m[5] = 1.0f;  m[9]  = 0.0f;  m[13] = 0.0f;
        m[2] = 0.0f;  m[6] = 0.0f;  m[10] = 1.0f;  m[14] = 0.0f;
        m[3] = 0.0f;  m[7] = 0.0f;  m[11] = 0.0f;  m[15] = 1.0f;
    }

    [[nodiscard]] static constexpr Mat4 identity() noexcept { return Mat4(); }

    [[nodiscard]] static constexpr Mat4 fromRotationTranslation(const Mat3& rot, const Vec3& pos) noexcept {
        Mat4 out;
        out.m[0] = rot.cols[0].x; out.m[1] = rot.cols[0].y; out.m[2]  = rot.cols[0].z; out.m[3]  = 0.0f;
        out.m[4] = rot.cols[1].x; out.m[5] = rot.cols[1].y; out.m[6]  = rot.cols[1].z; out.m[7]  = 0.0f;
        out.m[8] = rot.cols[2].x; out.m[9] = rot.cols[2].y; out.m[10] = rot.cols[2].z; out.m[11] = 0.0f;
        out.m[12] = pos.x;        out.m[13] = pos.y;        out.m[14] = pos.z;         out.m[15] = 1.0f;
        return out;
    }

    [[nodiscard]] constexpr Scalar* data() noexcept { return m; }
    [[nodiscard]] constexpr const Scalar* data() const noexcept { return m; }

    [[nodiscard]] constexpr Scalar operator()(int row, int col) const noexcept {
        return m[col * 4 + row];
    }

    [[nodiscard]] constexpr Scalar& operator()(int row, int col) noexcept {
        return m[col * 4 + row];
    }

    [[nodiscard]] constexpr Vec3 transformPoint(const Vec3& p) const noexcept {
        return {
            m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
            m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
            m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]
        };
    }

    [[nodiscard]] constexpr Vec3 transformDirection(const Vec3& d) const noexcept {
        return {
            m[0] * d.x + m[4] * d.y + m[8]  * d.z,
            m[1] * d.x + m[5] * d.y + m[9]  * d.z,
            m[2] * d.x + m[6] * d.y + m[10] * d.z
        };
    }

    [[nodiscard]] constexpr Mat4 operator*(const Mat4& o) const noexcept {
        Mat4 res;
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                Scalar sum = 0.0f;
                for (int k = 0; k < 4; ++k) {
                    sum += (*this)(row, k) * o(k, col);
                }
                res(row, col) = sum;
            }
        }
        return res;
    }
};

} // namespace phys3d

