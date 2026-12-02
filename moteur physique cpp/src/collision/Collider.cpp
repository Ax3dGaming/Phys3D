#include "phys3d/collision/Collider.hpp"
#include <cmath>

namespace phys3d {

void Collider::getWorldPlane(const Transform& bodyTransform, Vec3& outNormal, Scalar& outDistance) const noexcept {
    const Transform wt = worldTransform(bodyTransform);
    outNormal = wt.transformDirection(plane.normal).normalized();
    const Vec3 pointOnPlane = wt.transformPoint(plane.normal * plane.distance);
    outDistance = dot(outNormal, pointOnPlane);
}

void Collider::getWorldCapsuleSegment(const Transform& bodyTransform, Vec3& outA, Vec3& outB) const noexcept {
    const Transform wt = worldTransform(bodyTransform);
    const Vec3 axis = wt.transformDirection(Vec3::unitY()) * capsule.halfHeight;
    outA = wt.position - axis;
    outB = wt.position + axis;
}

AABB Collider::computeWorldAABB(const Transform& bodyTransform) const noexcept {
    const Transform wt = worldTransform(bodyTransform);

    switch (type) {
        case ShapeType::Sphere: {
            const Vec3 r(sphere.radius);
            return AABB(wt.position - r, wt.position + r);
        }
        case ShapeType::Box: {
            const Mat3 rotAbs = wt.orientation.toMat3().abs();
            const Vec3 worldHalf = rotAbs * box.halfExtents;
            return AABB(wt.position - worldHalf, wt.position + worldHalf);
        }
        case ShapeType::Capsule: {
            Vec3 a, b;
            getWorldCapsuleSegment(bodyTransform, a, b);
            const Vec3 r(capsule.radius);
            return AABB(Vec3::min(a, b) - r, Vec3::max(a, b) + r);
        }
        case ShapeType::Plane: {
            // Planes are handled as unbounded in broadphase, return a huge fallback AABB.
            constexpr Scalar HUGE_EXTENT = 1e6f;
            return AABB(Vec3(-HUGE_EXTENT), Vec3(HUGE_EXTENT));
        }
    }
    return AABB(wt.position, wt.position);
}

Mat3 Collider::computeLocalInertia(Scalar mass) const noexcept {
    if (mass <= 0.0f) {
        return Mat3::zero();
    }

    switch (type) {
        case ShapeType::Sphere: {
            const Scalar i = 0.4f * mass * sphere.radius * sphere.radius;
            return Mat3::diagonal(i, i, i);
        }
        case ShapeType::Box: {
            const Scalar w = 2.0f * box.halfExtents.x;
            const Scalar h = 2.0f * box.halfExtents.y;
            const Scalar d = 2.0f * box.halfExtents.z;
            const Scalar factor = mass / 12.0f;
            return Mat3::diagonal(
                factor * (h * h + d * d),
                factor * (w * w + d * d),
                factor * (w * w + h * h)
            );
        }
        case ShapeType::Capsule: {
            // Exact solid capsule inertia: cylinder of height H = 2*halfHeight + 2 hemispheres of radius r.
            const Scalar r = capsule.radius;
            const Scalar h = 2.0f * capsule.halfHeight;
            const Scalar r2 = r * r;
            const Scalar cylVol = PI * r2 * h;
            const Scalar sphVol = (4.0f / 3.0f) * PI * r2 * r;
            const Scalar totalVol = cylVol + sphVol;
            if (totalVol <= EPSILON) {
                const Scalar i = 0.4f * mass * r2;
                return Mat3::diagonal(i, i, i);
            }
            const Scalar mCyl = mass * (cylVol / totalVol);
            const Scalar mSph = mass * (sphVol / totalVol);

            // Around Y (symmetry axis)
            const Scalar iY = 0.5f * mCyl * r2 + 0.4f * mSph * r2;

            // Around X and Z (perpendicular axes), using parallel axis theorem for hemispheres
            const Scalar iCylPerp = mCyl * (0.25f * r2 + (h * h) / 12.0f);
            // Distance from capsule center to hemisphere centroid is h/2 + 3r/8
            // Standard exact formula for combined hemispheres around center:
            // I_hemis = mSph * (2/5 r^2 + h^2/4 + 3/8 r*h)
            const Scalar iSphPerp = mSph * (0.4f * r2 + 0.25f * h * h + 0.375f * r * h);
            const Scalar iXZ = iCylPerp + iSphPerp;

            return Mat3::diagonal(iXZ, iY, iXZ);
        }
        case ShapeType::Plane:
            return Mat3::zero();
    }
    return Mat3::identity();
}

} // namespace phys3d

