#include "phys3d/collision/Raycast.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace phys3d {

namespace {

bool intersectLocalSphere(
    const Vec3& orig, const Vec3& dir, Scalar maxDist,
    const Vec3& center, Scalar radius,
    Scalar& outT, Vec3& outNormal
) noexcept {
    const Vec3 oc = orig - center;
    const Scalar b = dot(oc, dir);
    const Scalar c = oc.lengthSq() - radius * radius;

    // Origin inside sphere
    if (c <= 0.0f) {
        outT = 0.0f;
        outNormal = (oc.lengthSq() > EPSILON * EPSILON) ? oc.normalized() : -dir;
        return true;
    }

    if (b > 0.0f) {
        return false; // Sphere behind ray
    }

    const Scalar disc = b * b - c;
    if (disc < 0.0f) {
        return false;
    }

    const Scalar t = -b - std::sqrt(disc);
    if (t < 0.0f || t > maxDist) {
        return false;
    }

    outT = t;
    const Vec3 hitPos = orig + dir * t;
    outNormal = (hitPos - center) / radius;
    return true;
}

} // namespace

bool Raycast::intersect(
    const Ray& ray,
    const Collider& collider,
    const Transform& bodyTransform,
    RaycastHit& outHit
) noexcept {
    outHit = RaycastHit{};
    switch (collider.type) {
        case ShapeType::Sphere:
            return intersectSphere(ray, collider, bodyTransform, outHit);
        case ShapeType::Plane:
            return intersectPlane(ray, collider, bodyTransform, outHit);
        case ShapeType::Box:
            return intersectBox(ray, collider, bodyTransform, outHit);
        case ShapeType::Capsule:
            return intersectCapsule(ray, collider, bodyTransform, outHit);
    }
    return false;
}

bool Raycast::intersectSphere(
    const Ray& ray,
    const Collider& sphere,
    const Transform& bodyTransform,
    RaycastHit& outHit
) noexcept {
    const Vec3 center = sphere.worldTransform(bodyTransform).position;
    Scalar t = 0.0f;
    Vec3 normal;
    if (!intersectLocalSphere(ray.origin, ray.direction, ray.maxDistance, center, sphere.sphere.radius, t, normal)) {
        return false;
    }
    outHit.hit = true;
    outHit.distance = t;
    outHit.point = ray.pointAt(t);
    outHit.normal = normal.normalized();
    return true;
}

bool Raycast::intersectPlane(
    const Ray& ray,
    const Collider& plane,
    const Transform& bodyTransform,
    RaycastHit& outHit
) noexcept {
    Vec3 planeNormal;
    Scalar planeDist = 0.0f;
    plane.getWorldPlane(bodyTransform, planeNormal, planeDist);

    const Scalar denom = dot(ray.direction, planeNormal);
    if (absVal(denom) < EPSILON) {
        return false;
    }

    const Scalar t = (planeDist - dot(ray.origin, planeNormal)) / denom;
    if (t < 0.0f || t > ray.maxDistance) {
        return false;
    }

    outHit.hit = true;
    outHit.distance = t;
    outHit.point = ray.pointAt(t);
    outHit.normal = (denom < 0.0f) ? planeNormal : -planeNormal;
    return true;
}

bool Raycast::intersectBox(
    const Ray& ray,
    const Collider& box,
    const Transform& bodyTransform,
    RaycastHit& outHit
) noexcept {
    const Transform wt = box.worldTransform(bodyTransform);
    const Vec3 orig = wt.inverseTransformPoint(ray.origin);
    const Vec3 dir = wt.inverseTransformDirection(ray.direction);
    const Vec3& h = box.box.halfExtents;

    Scalar tMin = 0.0f;
    Scalar tMax = ray.maxDistance;
    int hitAxis = -1;
    Scalar hitSign = 1.0f;

    // Check if origin starts inside the box
    const bool inside =
        absVal(orig.x) <= h.x &&
        absVal(orig.y) <= h.y &&
        absVal(orig.z) <= h.z;

    if (inside) {
        outHit.hit = true;
        outHit.distance = 0.0f;
        outHit.point = ray.origin;
        outHit.normal = -ray.direction;
        return true;
    }

    for (int axis = 0; axis < 3; ++axis) {
        if (absVal(dir[axis]) < EPSILON) {
            if (orig[axis] < -h[axis] || orig[axis] > h[axis]) {
                return false;
            }
        } else {
            const Scalar invD = 1.0f / dir[axis];
            Scalar t1 = (-h[axis] - orig[axis]) * invD;
            Scalar t2 = ( h[axis] - orig[axis]) * invD;
            Scalar sign = -1.0f;
            if (t1 > t2) {
                std::swap(t1, t2);
                sign = 1.0f;
            }
            if (t1 > tMin) {
                tMin = t1;
                hitAxis = axis;
                hitSign = sign;
            }
            tMax = std::min(tMax, t2);
            if (tMin > tMax) {
                return false;
            }
        }
    }

    if (hitAxis < 0 || tMin < 0.0f || tMin > ray.maxDistance) {
        return false;
    }

    Vec3 localNormal = Vec3::zero();
    localNormal[hitAxis] = hitSign;

    outHit.hit = true;
    outHit.distance = tMin;
    outHit.point = ray.pointAt(tMin);
    outHit.normal = wt.transformDirection(localNormal).normalized();
    return true;
}

bool Raycast::intersectCapsule(
    const Ray& ray,
    const Collider& capsule,
    const Transform& bodyTransform,
    RaycastHit& outHit
) noexcept {
    const Transform wt = capsule.worldTransform(bodyTransform);
    const Vec3 orig = wt.inverseTransformPoint(ray.origin);
    const Vec3 dir = wt.inverseTransformDirection(ray.direction);
    const Scalar r = capsule.capsule.radius;
    const Scalar hh = capsule.capsule.halfHeight;

    // Check if origin starts inside the capsule
    const Vec3 clampedAxisPoint{0.0f, clamp(orig.y, -hh, hh), 0.0f};
    if ((orig - clampedAxisPoint).lengthSq() <= r * r) {
        outHit.hit = true;
        outHit.distance = 0.0f;
        outHit.point = ray.origin;
        outHit.normal = -ray.direction;
        return true;
    }

    bool anyHit = false;
    Scalar bestT = ray.maxDistance;
    Vec3 bestLocalNormal = Vec3::unitY();

    // 1. Finite cylinder body: x^2 + z^2 = r^2, y in [-hh, +hh]
    if (hh > EPSILON) {
        const Scalar a = dir.x * dir.x + dir.z * dir.z;
        const Scalar b = orig.x * dir.x + orig.z * dir.z;
        const Scalar c = orig.x * orig.x + orig.z * orig.z - r * r;

        if (a > EPSILON * EPSILON) {
            const Scalar disc = b * b - a * c;
            if (disc >= 0.0f) {
                const Scalar sqrtDisc = std::sqrt(disc);
                const Scalar t = (-b - sqrtDisc) / a;
                if (t >= 0.0f && t <= bestT) {
                    const Vec3 p = orig + dir * t;
                    if (p.y >= -hh && p.y <= hh) {
                        anyHit = true;
                        bestT = t;
                        bestLocalNormal = Vec3(p.x, 0.0f, p.z).normalized();
                    }
                }
            }
        }
    }

    // 2. Bottom hemisphere cap at (0, -hh, 0)
    {
        Scalar t = 0.0f;
        Vec3 n;
        if (intersectLocalSphere(orig, dir, bestT, Vec3(0.0f, -hh, 0.0f), r, t, n)) {
            if (t <= bestT) {
                anyHit = true;
                bestT = t;
                bestLocalNormal = n;
            }
        }
    }

    // 3. Top hemisphere cap at (0, +hh, 0)
    {
        Scalar t = 0.0f;
        Vec3 n;
        if (intersectLocalSphere(orig, dir, bestT, Vec3(0.0f, hh, 0.0f), r, t, n)) {
            if (t <= bestT) {
                anyHit = true;
                bestT = t;
                bestLocalNormal = n;
            }
        }
    }

    if (!anyHit) {
        return false;
    }

    outHit.hit = true;
    outHit.distance = bestT;
    outHit.point = ray.pointAt(bestT);
    outHit.normal = wt.transformDirection(bestLocalNormal).normalized();
    return true;
}

} // namespace phys3d

