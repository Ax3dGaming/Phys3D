#pragma once

#include <cstdint>
#include <limits>
#include <cmath>

namespace phys3d {

using Scalar = float;
using BodyId = std::uint32_t;
using LayerMask = std::uint32_t;

inline constexpr BodyId INVALID_BODY_ID = 0;
inline constexpr LayerMask LAYER_DEFAULT = 1u << 0;
inline constexpr LayerMask LAYER_ALL = 0xFFFFFFFFu;

inline constexpr Scalar EPSILON = 1e-6f;
inline constexpr Scalar PI = 3.14159265358979323846f;
inline constexpr Scalar TWO_PI = 2.0f * PI;
inline constexpr Scalar HALF_PI = 0.5f * PI;
inline constexpr Scalar DEG_TO_RAD = PI / 180.0f;
inline constexpr Scalar RAD_TO_DEG = 180.0f / PI;

[[nodiscard]] constexpr Scalar clamp(Scalar v, Scalar lo, Scalar hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

[[nodiscard]] constexpr Scalar absVal(Scalar v) noexcept {
    return (v < 0.0f) ? -v : v;
}

[[nodiscard]] inline bool nearEqual(Scalar a, Scalar b, Scalar eps = EPSILON) noexcept {
    return std::abs(a - b) <= eps;
}

} // namespace phys3d

