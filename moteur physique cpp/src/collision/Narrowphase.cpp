#include "phys3d/collision/Narrowphase.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace phys3d {

namespace {

/// Reduces a candidate list of contacts to at most 4 well-spread points while keeping the deepest point.
void reduceContacts(const std::vector<ContactPoint>& candidates, const Vec3& normal, ContactManifold& out) noexcept {
    if (candidates.empty()) {
        return;
    }
    if (candidates.size() <= ContactManifold::MAX_CONTACTS) {
        for (const auto& c : candidates) {
            out.addContact(c);
        }
        return;
    }

    // 1. Deepest point
    std::size_t idx0 = 0;
    for (std::size_t i = 1; i < candidates.size(); ++i) {
        if (candidates[i].penetration > candidates[idx0].penetration) {
            idx0 = i;
        }
    }

    // 2. Farthest point from idx0
    std::size_t idx1 = idx0;
    Scalar maxDistSq = -1.0f;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Scalar d2 = distanceSq(candidates[i].position, candidates[idx0].position);
        if (d2 > maxDistSq) {
            maxDistSq = d2;
            idx1 = i;
        }
    }

    // 3. Point maximizing triangle area (idx0, idx1, i) projected along normal
    std::size_t idx2 = idx0;
    Scalar maxArea = -1.0f;
    const Vec3 e01 = candidates[idx1].position - candidates[idx0].position;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (i == idx0 || i == idx1) continue;
        const Vec3 c = cross(e01, candidates[i].position - candidates[idx0].position);
        const Scalar area = absVal(dot(c, normal));
        if (area > maxArea) {
            maxArea = area;
            idx2 = i;
        }
    }

    // 4. Point maximizing quad area / distance on opposite side of triangle edges
    std::size_t idx3 = idx0;
    Scalar maxQuadArea = -1.0f;
    const Vec3 p0 = candidates[idx0].position;
    const Vec3 p1 = candidates[idx1].position;
    const Vec3 p2 = candidates[idx2].position;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (i == idx0 || i == idx1 || i == idx2) continue;
        const Vec3 pi = candidates[i].position;
        const Scalar a1 = absVal(dot(cross(p1 - p0, pi - p0), normal));
        const Scalar a2 = absVal(dot(cross(p2 - p1, pi - p1), normal));
        const Scalar a3 = absVal(dot(cross(p0 - p2, pi - p2), normal));
        const Scalar score = std::max({a1, a2, a3});
        if (score > maxQuadArea) {
            maxQuadArea = score;
            idx3 = i;
        }
    }

    std::array<std::size_t, 4> chosen{idx0, idx1, idx2, idx3};
    for (std::size_t k = 0; k < 4; ++k) {
        bool duplicate = false;
        for (std::size_t j = 0; j < k; ++j) {
            if (chosen[k] == chosen[j]) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            out.addContact(candidates[chosen[k]]);
        }
    }
}

/// Closest point on segment [a, b] to point p.
Vec3 closestPointOnSegment(const Vec3& a, const Vec3& b, const Vec3& p) noexcept {
    const Vec3 ab = b - a;
    const Scalar lenSq = ab.lengthSq();
    if (lenSq <= EPSILON * EPSILON) {
        return a;
    }
    const Scalar t = clamp(dot(p - a, ab) / lenSq, 0.0f, 1.0f);
    return a + ab * t;
}

/// Closest points c1 on segment [p1, q1] and c2 on segment [p2, q2].
/// Adapted from Christer Ericson, Real-Time Collision Detection.
void closestPointsSegmentSegment(
    const Vec3& p1, const Vec3& q1,
    const Vec3& p2, const Vec3& q2,
    Scalar& s, Scalar& t,
    Vec3& c1, Vec3& c2
) noexcept {
    const Vec3 d1 = q1 - p1;
    const Vec3 d2 = q2 - p2;
    const Vec3 r = p1 - p2;
    const Scalar a = d1.lengthSq();
    const Scalar e = d2.lengthSq();
    const Scalar f = dot(d2, r);

    if (a <= EPSILON * EPSILON && e <= EPSILON * EPSILON) {
        s = t = 0.0f;
        c1 = p1;
        c2 = p2;
        return;
    }
    if (a <= EPSILON * EPSILON) {
        s = 0.0f;
        t = clamp(f / e, 0.0f, 1.0f);
    } else {
        const Scalar c = dot(d1, r);
        if (e <= EPSILON * EPSILON) {
            t = 0.0f;
            s = clamp(-c / a, 0.0f, 1.0f);
        } else {
            const Scalar b = dot(d1, d2);
            const Scalar denom = a * e - b * b;
            if (denom > EPSILON * EPSILON) {
                s = clamp((b * f - c * e) / denom, 0.0f, 1.0f);
            } else {
                s = 0.0f;
            }
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }

    c1 = p1 + d1 * s;
    c2 = p2 + d2 * t;
}

/// Helper: builds 4 vertices of a box face in world space.
void getBoxFaceVertices(
    const Vec3& center, const Mat3& rot, const Vec3& halfExtents,
    int faceAxis, Scalar faceSign,
    std::array<Vec3, 4>& outVerts
) noexcept {
    const int uAxis = (faceAxis + 1) % 3;
    const int vAxis = (faceAxis + 2) % 3;

    const Vec3 faceCenter = center + rot[faceAxis] * (faceSign * halfExtents[faceAxis]);
    const Vec3 uVec = rot[uAxis] * halfExtents[uAxis];
    const Vec3 vVec = rot[vAxis] * halfExtents[vAxis];

    outVerts[0] = faceCenter - uVec - vVec;
    outVerts[1] = faceCenter + uVec - vVec;
    outVerts[2] = faceCenter + uVec + vVec;
    outVerts[3] = faceCenter - uVec + vVec;
}

/// Sutherland-Hodgman polygon clipping against plane dot(planeNormal, p) <= planeOffset.
void clipPolygonAgainstPlane(
    const std::vector<Vec3>& inPoly,
    const Vec3& planeNormal,
    Scalar planeOffset,
    std::vector<Vec3>& outPoly
) {
    outPoly.clear();
    if (inPoly.empty()) {
        return;
    }

    Vec3 prev = inPoly.back();
    Scalar prevDist = dot(planeNormal, prev) - planeOffset;

    for (const Vec3& curr : inPoly) {
        const Scalar currDist = dot(planeNormal, curr) - planeOffset;
        const bool prevInside = prevDist <= 0.0f;
        const bool currInside = currDist <= 0.0f;

        if (prevInside && currInside) {
            outPoly.push_back(curr);
        } else if (prevInside && !currInside) {
            const Scalar denom = prevDist - currDist;
            if (absVal(denom) > EPSILON) {
                const Scalar t = prevDist / denom;
                outPoly.push_back(prev + (curr - prev) * t);
            }
        } else if (!prevInside && currInside) {
            const Scalar denom = prevDist - currDist;
            if (absVal(denom) > EPSILON) {
                const Scalar t = prevDist / denom;
                outPoly.push_back(prev + (curr - prev) * t);
            }
            outPoly.push_back(curr);
        }

        prev = curr;
        prevDist = currDist;
    }
}

/// Returns the supporting edge segment [p0, p1] on a box along axis `edgeAxis` furthest in direction `dir`.
void getSupportEdge(
    const Vec3& center, const Mat3& rot, const Vec3& halfExtents,
    int edgeAxis, const Vec3& dir,
    Vec3& outP0, Vec3& outP1
) noexcept {
    Vec3 mid = center;
    for (int i = 0; i < 3; ++i) {
        if (i == edgeAxis) continue;
        const Scalar s = (dot(rot[i], dir) >= 0.0f) ? 1.0f : -1.0f;
        mid += rot[i] * (s * halfExtents[i]);
    }
    const Vec3 halfEdge = rot[edgeAxis] * halfExtents[edgeAxis];
    outP0 = mid - halfEdge;
    outP1 = mid + halfEdge;
}

/// Exact closest point between segment [a, b] and local AABB [-h, +h].
/// Minimizes the piecewise-quadratic convex function ||P(t) - clamp(P(t), -h, h)||^2 over t in [0, 1].
void closestPointSegmentAABB(
    const Vec3& a, const Vec3& b, const Vec3& h,
    Vec3& outOnSeg, Vec3& outOnBox
) noexcept {
    const Vec3 d = b - a;

    // Collect breakpoints where P(t) crosses any of the 6 AABB face planes.
    std::array<Scalar, 8> breaks{};
    std::size_t count = 0;
    breaks[count++] = 0.0f;
    breaks[count++] = 1.0f;

    for (int axis = 0; axis < 3; ++axis) {
        if (absVal(d[axis]) > EPSILON) {
            const Scalar invD = 1.0f / d[axis];
            const Scalar tNeg = (-h[axis] - a[axis]) * invD;
            const Scalar tPos = (h[axis] - a[axis]) * invD;
            if (tNeg > 0.0f && tNeg < 1.0f) breaks[count++] = tNeg;
            if (tPos > 0.0f && tPos < 1.0f) breaks[count++] = tPos;
        }
    }

    // Insertion sort (at most 8 elements, avoids introsort overhead and false bounds warnings)
    for (std::size_t i = 1; i < count; ++i) {
        const Scalar key = breaks[i];
        std::size_t j = i;
        while (j > 0 && breaks[j - 1] > key) {
            breaks[j] = breaks[j - 1];
            --j;
        }
        breaks[j] = key;
    }

    auto evalPoint = [&](Scalar t) noexcept -> std::pair<Vec3, Vec3> {
        const Vec3 p = a + d * t;
        const Vec3 q{
            clamp(p.x, -h.x, h.x),
            clamp(p.y, -h.y, h.y),
            clamp(p.z, -h.z, h.z)
        };
        return {p, q};
    };

    Scalar bestDistSq = std::numeric_limits<Scalar>::max();
    outOnSeg = a;
    outOnBox = evalPoint(0.0f).second;

    auto testT = [&](Scalar t) noexcept {
        const auto [p, q] = evalPoint(t);
        const Scalar d2 = (p - q).lengthSq();
        if (d2 < bestDistSq) {
            bestDistSq = d2;
            outOnSeg = p;
            outOnBox = q;
        }
    };

    // Test every breakpoint and the exact analytical quadratic minimum inside each sub-interval.
    for (std::size_t i = 0; i < count; ++i) {
        testT(breaks[i]);
        if (i + 1 < count) {
            const Scalar t0 = breaks[i];
            const Scalar t1 = breaks[i + 1];
            if (t1 - t0 <= EPSILON) continue;

            const Scalar tMid = 0.5f * (t0 + t1);
            const Vec3 pMid = a + d * tMid;

            // Inside (t0, t1), each axis is strictly <-h, inside [-h, h], or >+h.
            // distSq(t) = sum_{outside axes} (a_k + d_k * t - bound_k)^2
            Scalar num = 0.0f;
            Scalar den = 0.0f;
            for (int axis = 0; axis < 3; ++axis) {
                if (pMid[axis] < -h[axis]) {
                    const Scalar c = a[axis] + h[axis];
                    num -= d[axis] * c;
                    den += d[axis] * d[axis];
                } else if (pMid[axis] > h[axis]) {
                    const Scalar c = a[axis] - h[axis];
                    num -= d[axis] * c;
                    den += d[axis] * d[axis];
                }
            }
            if (den > EPSILON * EPSILON) {
                const Scalar tStar = clamp(num / den, t0, t1);
                testT(tStar);
            } else {
                // Segment sub-interval is completely inside the AABB
                testT(tMid);
            }
        }
    }
}

} // namespace

bool Narrowphase::collide(
    const Collider& colA, const Transform& tfA,
    const Collider& colB, const Transform& tfB,
    ContactManifold& outManifold
) noexcept {
    outManifold.clear();

    const ShapeType tA = colA.type;
    const ShapeType tB = colB.type;

    // Plane vs Plane: no collision
    if (tA == ShapeType::Plane && tB == ShapeType::Plane) {
        return false;
    }

    // Dispatch canonical order, flip contact geometry (keeping bodyA/bodyB intact) when reversed.
    auto flipGeometry = [](ContactManifold& m) noexcept {
        m.normal = -m.normal;
        for (std::uint32_t i = 0; i < m.contactCount; ++i) {
            std::swap(m.contacts[i].pointOnA, m.contacts[i].pointOnB);
        }
    };

    if (tA == ShapeType::Sphere && tB == ShapeType::Sphere) {
        return collideSphereSphere(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Plane && tB == ShapeType::Sphere) {
        return collidePlaneSphere(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Sphere && tB == ShapeType::Plane) {
        if (collidePlaneSphere(colB, tfB, colA, tfA, outManifold)) {
            flipGeometry(outManifold);
            return true;
        }
        return false;
    }
    if (tA == ShapeType::Box && tB == ShapeType::Sphere) {
        return collideBoxSphere(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Sphere && tB == ShapeType::Box) {
        if (collideBoxSphere(colB, tfB, colA, tfA, outManifold)) {
            flipGeometry(outManifold);
            return true;
        }
        return false;
    }
    if (tA == ShapeType::Plane && tB == ShapeType::Box) {
        return collidePlaneBox(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Box && tB == ShapeType::Plane) {
        if (collidePlaneBox(colB, tfB, colA, tfA, outManifold)) {
            flipGeometry(outManifold);
            return true;
        }
        return false;
    }
    if (tA == ShapeType::Box && tB == ShapeType::Box) {
        return collideBoxBox(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Capsule && tB == ShapeType::Sphere) {
        return collideCapsuleSphere(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Sphere && tB == ShapeType::Capsule) {
        if (collideCapsuleSphere(colB, tfB, colA, tfA, outManifold)) {
            flipGeometry(outManifold);
            return true;
        }
        return false;
    }
    if (tA == ShapeType::Plane && tB == ShapeType::Capsule) {
        return collidePlaneCapsule(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Capsule && tB == ShapeType::Plane) {
        if (collidePlaneCapsule(colB, tfB, colA, tfA, outManifold)) {
            flipGeometry(outManifold);
            return true;
        }
        return false;
    }
    if (tA == ShapeType::Capsule && tB == ShapeType::Capsule) {
        return collideCapsuleCapsule(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Box && tB == ShapeType::Capsule) {
        return collideBoxCapsule(colA, tfA, colB, tfB, outManifold);
    }
    if (tA == ShapeType::Capsule && tB == ShapeType::Box) {
        if (collideBoxCapsule(colB, tfB, colA, tfA, outManifold)) {
            flipGeometry(outManifold);
            return true;
        }
        return false;
    }

    return false;
}

bool Narrowphase::collideSphereSphere(
    const Collider& sphereA, const Transform& tfA,
    const Collider& sphereB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    const Vec3 posA = sphereA.worldTransform(tfA).position;
    const Vec3 posB = sphereB.worldTransform(tfB).position;
    const Scalar rA = sphereA.sphere.radius;
    const Scalar rB = sphereB.sphere.radius;
    const Scalar rSum = rA + rB;

    const Vec3 delta = posB - posA;
    const Scalar distSq = delta.lengthSq();
    if (distSq >= rSum * rSum) {
        return false;
    }

    const Scalar dist = std::sqrt(distSq);
    const Vec3 normal = (dist > EPSILON) ? (delta / dist) : Vec3::unitY();

    ContactPoint cp;
    cp.penetration = rSum - dist;
    cp.pointOnA = posA + normal * rA;
    cp.pointOnB = posB - normal * rB;
    cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;

    out.normal = normal;
    out.addContact(cp);
    return true;
}

bool Narrowphase::collidePlaneSphere(
    const Collider& planeA, const Transform& tfA,
    const Collider& sphereB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    Vec3 planeNormal;
    Scalar planeDist = 0.0f;
    planeA.getWorldPlane(tfA, planeNormal, planeDist);

    const Vec3 spherePos = sphereB.worldTransform(tfB).position;
    const Scalar r = sphereB.sphere.radius;

    const Scalar signedDist = dot(spherePos, planeNormal) - planeDist;
    if (signedDist >= r) {
        return false;
    }

    ContactPoint cp;
    cp.penetration = r - signedDist;
    cp.pointOnA = spherePos - planeNormal * signedDist;
    cp.pointOnB = spherePos - planeNormal * r;
    cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;

    out.normal = planeNormal;
    out.addContact(cp);
    return true;
}

bool Narrowphase::collideBoxSphere(
    const Collider& boxA, const Transform& tfA,
    const Collider& sphereB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    const Transform wtBox = boxA.worldTransform(tfA);
    const Vec3 sphereWorld = sphereB.worldTransform(tfB).position;
    const Scalar r = sphereB.sphere.radius;
    const Vec3& h = boxA.box.halfExtents;

    const Vec3 localCenter = wtBox.inverseTransformPoint(sphereWorld);
    const Vec3 closestLocal{
        clamp(localCenter.x, -h.x, h.x),
        clamp(localCenter.y, -h.y, h.y),
        clamp(localCenter.z, -h.z, h.z)
    };

    const Vec3 diff = localCenter - closestLocal;
    const Scalar distSq = diff.lengthSq();
    if (distSq >= r * r) {
        return false;
    }

    Vec3 localNormal;
    Vec3 localPointOnBox = closestLocal;
    Scalar penetration = 0.0f;

    if (distSq > EPSILON * EPSILON) {
        // Sphere center outside box
        const Scalar dist = std::sqrt(distSq);
        localNormal = diff / dist;
        penetration = r - dist;
    } else {
        // Sphere center inside box: push out along nearest face
        Scalar minDepth = h.x - absVal(localCenter.x);
        int bestAxis = 0;
        for (int i = 1; i < 3; ++i) {
            const Scalar depth = h[i] - absVal(localCenter[i]);
            if (depth < minDepth) {
                minDepth = depth;
                bestAxis = i;
            }
        }
        const Scalar sign = (localCenter[bestAxis] >= 0.0f) ? 1.0f : -1.0f;
        localNormal = Vec3::zero();
        localNormal[bestAxis] = sign;
        localPointOnBox = localCenter;
        localPointOnBox[bestAxis] = sign * h[bestAxis];
        penetration = r + minDepth;
    }

    const Vec3 worldNormal = wtBox.transformDirection(localNormal).normalized();
    ContactPoint cp;
    cp.penetration = penetration;
    cp.pointOnA = wtBox.transformPoint(localPointOnBox);
    cp.pointOnB = sphereWorld - worldNormal * r;
    cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;

    out.normal = worldNormal;
    out.addContact(cp);
    return true;
}

bool Narrowphase::collidePlaneBox(
    const Collider& planeA, const Transform& tfA,
    const Collider& boxB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    Vec3 planeNormal;
    Scalar planeDist = 0.0f;
    planeA.getWorldPlane(tfA, planeNormal, planeDist);

    const Transform wtBox = boxB.worldTransform(tfB);
    const Mat3 rot = wtBox.orientation.toMat3();
    const Vec3& h = boxB.box.halfExtents;

    // Quick center-radius reject
    const Scalar boxRadius =
        absVal(dot(rot[0], planeNormal)) * h.x +
        absVal(dot(rot[1], planeNormal)) * h.y +
        absVal(dot(rot[2], planeNormal)) * h.z;
    const Scalar centerDist = dot(wtBox.position, planeNormal) - planeDist;
    if (centerDist >= boxRadius) {
        return false;
    }

    std::vector<ContactPoint> candidates;
    candidates.reserve(8);

    const Vec3 ax = rot[0] * h.x;
    const Vec3 ay = rot[1] * h.y;
    const Vec3 az = rot[2] * h.z;

    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                const Vec3 corner = wtBox.position + ax * Scalar(sx) + ay * Scalar(sy) + az * Scalar(sz);
                const Scalar sd = dot(corner, planeNormal) - planeDist;
                if (sd < 0.0f) {
                    ContactPoint cp;
                    cp.penetration = -sd;
                    cp.pointOnB = corner;
                    cp.pointOnA = corner - planeNormal * sd;
                    cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;
                    candidates.push_back(cp);
                }
            }
        }
    }

    if (candidates.empty()) {
        return false;
    }

    out.normal = planeNormal;
    reduceContacts(candidates, planeNormal, out);
    return out.hasContacts();
}

bool Narrowphase::collideBoxBox(
    const Collider& boxA, const Transform& tfA,
    const Collider& boxB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    const Transform wtA = boxA.worldTransform(tfA);
    const Transform wtB = boxB.worldTransform(tfB);
    const Mat3 rotA = wtA.orientation.toMat3();
    const Mat3 rotB = wtB.orientation.toMat3();
    const Vec3& hA = boxA.box.halfExtents;
    const Vec3& hB = boxB.box.halfExtents;
    const Vec3 centerDiff = wtB.position - wtA.position;

    auto projectBox = [](const Mat3& rot, const Vec3& h, const Vec3& axis) noexcept -> Scalar {
        return absVal(dot(rot[0], axis)) * h.x +
               absVal(dot(rot[1], axis)) * h.y +
               absVal(dot(rot[2], axis)) * h.z;
    };

    Scalar minPen = std::numeric_limits<Scalar>::max();
    Vec3 bestAxis = Vec3::unitY();
    int bestCode = -1; // 0..2: face of A, 3..5: face of B, 6..14: edge A_i x B_j

    constexpr Scalar FACE_BIAS = 0.995f;
    constexpr Scalar EDGE_BIAS = 0.98f;

    // 1. Face axes of A (codes 0..2)
    for (int i = 0; i < 3; ++i) {
        const Vec3 axis = rotA[i];
        const Scalar rA = hA[i];
        const Scalar rB = projectBox(rotB, hB, axis);
        const Scalar dist = absVal(dot(centerDiff, axis));
        const Scalar pen = (rA + rB) - dist;
        if (pen <= 0.0f) return false;
        if (pen < minPen) {
            minPen = pen;
            bestAxis = axis;
            bestCode = i;
        }
    }

    // 2. Face axes of B (codes 3..5)
    for (int i = 0; i < 3; ++i) {
        const Vec3 axis = rotB[i];
        const Scalar rA = projectBox(rotA, hA, axis);
        const Scalar rB = hB[i];
        const Scalar dist = absVal(dot(centerDiff, axis));
        const Scalar pen = (rA + rB) - dist;
        if (pen <= 0.0f) return false;
        if (pen < minPen * FACE_BIAS) {
            minPen = pen;
            bestAxis = axis;
            bestCode = 3 + i;
        }
    }

    // 3. Edge-Edge cross axes (codes 6..14)
    const Scalar bestFacePen = minPen;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            Vec3 axis = cross(rotA[i], rotB[j]);
            const Scalar lenSq = axis.lengthSq();
            if (lenSq <= 1e-6f) {
                continue; // Nearly parallel edges, already covered by face axes
            }
            axis /= std::sqrt(lenSq);
            const Scalar rA = projectBox(rotA, hA, axis);
            const Scalar rB = projectBox(rotB, hB, axis);
            const Scalar dist = absVal(dot(centerDiff, axis));
            const Scalar pen = (rA + rB) - dist;
            if (pen <= 0.0f) return false;
            if (pen < minPen && pen < bestFacePen * EDGE_BIAS) {
                minPen = pen;
                bestAxis = axis;
                bestCode = 6 + i * 3 + j;
            }
        }
    }

    // Ensure normal points from A to B
    if (dot(centerDiff, bestAxis) < 0.0f) {
        bestAxis = -bestAxis;
    }

    out.normal = bestAxis;

    // Edge-Edge contact
    if (bestCode >= 6) {
        const int edgeA = (bestCode - 6) / 3;
        const int edgeB = (bestCode - 6) % 3;

        Vec3 a0, a1, b0, b1;
        getSupportEdge(wtA.position, rotA, hA, edgeA, bestAxis, a0, a1);
        getSupportEdge(wtB.position, rotB, hB, edgeB, -bestAxis, b0, b1);

        Scalar s = 0.0f, t = 0.0f;
        Vec3 cA, cB;
        closestPointsSegmentSegment(a0, a1, b0, b1, s, t, cA, cB);

        ContactPoint cp;
        cp.penetration = minPen;
        cp.pointOnA = cA;
        cp.pointOnB = cB;
        cp.position = (cA + cB) * 0.5f;
        out.addContact(cp);
        return true;
    }

    // Face-Face / Face-Vertex / Face-Edge contact via Sutherland-Hodgman clipping
    const bool refIsA = (bestCode < 3);
    const Vec3& refPos = refIsA ? wtA.position : wtB.position;
    const Mat3& refRot = refIsA ? rotA : rotB;
    const Vec3& refH = refIsA ? hA : hB;
    const int refAxis = refIsA ? bestCode : (bestCode - 3);

    const Vec3& incPos = refIsA ? wtB.position : wtA.position;
    const Mat3& incRot = refIsA ? rotB : rotA;
    const Vec3& incH = refIsA ? hB : hA;

    // Outward normal of reference face
    const Vec3 refNormal = refIsA ? bestAxis : -bestAxis;
    const Scalar refSign = (dot(refRot[refAxis], refNormal) >= 0.0f) ? 1.0f : -1.0f;

    // Find incident face on incident box: most anti-parallel to refNormal
    int incAxis = 0;
    Scalar incSign = 1.0f;
    Scalar minDot = std::numeric_limits<Scalar>::max();
    for (int i = 0; i < 3; ++i) {
        const Scalar dPos = dot(incRot[i], refNormal);
        if (dPos < minDot) {
            minDot = dPos;
            incAxis = i;
            incSign = 1.0f;
        }
        const Scalar dNeg = -dPos;
        if (dNeg < minDot) {
            minDot = dNeg;
            incAxis = i;
            incSign = -1.0f;
        }
    }

    std::array<Vec3, 4> incVerts;
    getBoxFaceVertices(incPos, incRot, incH, incAxis, incSign, incVerts);

    std::vector<Vec3> poly(incVerts.begin(), incVerts.end());
    std::vector<Vec3> clipped;
    clipped.reserve(8);

    // Clip incident face against the 4 side planes of the reference face
    const int uAxis = (refAxis + 1) % 3;
    const int vAxis = (refAxis + 2) % 3;
    const Vec3 uDir = refRot[uAxis];
    const Vec3 vDir = refRot[vAxis];

    const Scalar uCenter = dot(refPos, uDir);
    const Scalar vCenter = dot(refPos, vDir);

    clipPolygonAgainstPlane(poly,  uDir,  uCenter + refH[uAxis], clipped);
    clipPolygonAgainstPlane(clipped, -uDir, -uCenter + refH[uAxis], poly);
    clipPolygonAgainstPlane(poly,  vDir,  vCenter + refH[vAxis], clipped);
    clipPolygonAgainstPlane(clipped, -vDir, -vCenter + refH[vAxis], poly);

    if (poly.empty()) {
        return false;
    }

    const Vec3 refFaceCenter = refPos + refRot[refAxis] * (refSign * refH[refAxis]);
    const Scalar refPlaneOffset = dot(refNormal, refFaceCenter);

    std::vector<ContactPoint> candidates;
    candidates.reserve(poly.size());

    for (const Vec3& p : poly) {
        const Scalar sep = dot(refNormal, p) - refPlaneOffset;
        if (sep <= 0.001f) {
            const Scalar pen = std::max(0.0f, -sep);
            const Vec3 pOnRef = p - refNormal * sep;
            ContactPoint cp;
            cp.penetration = pen;
            if (refIsA) {
                cp.pointOnA = pOnRef;
                cp.pointOnB = p;
            } else {
                cp.pointOnA = p;
                cp.pointOnB = pOnRef;
            }
            cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;
            candidates.push_back(cp);
        }
    }

    if (candidates.empty()) {
        return false;
    }

    reduceContacts(candidates, out.normal, out);
    return out.hasContacts();
}

bool Narrowphase::collideCapsuleSphere(
    const Collider& capsuleA, const Transform& tfA,
    const Collider& sphereB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    Vec3 a0, a1;
    capsuleA.getWorldCapsuleSegment(tfA, a0, a1);
    const Vec3 posB = sphereB.worldTransform(tfB).position;

    const Vec3 closestA = closestPointOnSegment(a0, a1, posB);
    const Scalar rA = capsuleA.capsule.radius;
    const Scalar rB = sphereB.sphere.radius;
    const Scalar rSum = rA + rB;

    const Vec3 delta = posB - closestA;
    const Scalar distSq = delta.lengthSq();
    if (distSq >= rSum * rSum) {
        return false;
    }

    const Scalar dist = std::sqrt(distSq);
    const Vec3 normal = (dist > EPSILON) ? (delta / dist) : Vec3::unitY();

    ContactPoint cp;
    cp.penetration = rSum - dist;
    cp.pointOnA = closestA + normal * rA;
    cp.pointOnB = posB - normal * rB;
    cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;

    out.normal = normal;
    out.addContact(cp);
    return true;
}

bool Narrowphase::collidePlaneCapsule(
    const Collider& planeA, const Transform& tfA,
    const Collider& capsuleB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    Vec3 planeNormal;
    Scalar planeDist = 0.0f;
    planeA.getWorldPlane(tfA, planeNormal, planeDist);

    Vec3 b0, b1;
    capsuleB.getWorldCapsuleSegment(tfB, b0, b1);
    const Scalar r = capsuleB.capsule.radius;

    out.normal = planeNormal;

    auto testEndpoint = [&](const Vec3& p) noexcept {
        const Scalar sd = dot(p, planeNormal) - planeDist;
        if (sd < r) {
            ContactPoint cp;
            cp.penetration = r - sd;
            cp.pointOnA = p - planeNormal * sd;
            cp.pointOnB = p - planeNormal * r;
            cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;
            out.addContact(cp);
        }
    };

    testEndpoint(b0);
    if ((b1 - b0).lengthSq() > EPSILON * EPSILON) {
        testEndpoint(b1);
    }

    return out.hasContacts();
}

bool Narrowphase::collideCapsuleCapsule(
    const Collider& capsuleA, const Transform& tfA,
    const Collider& capsuleB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    Vec3 a0, a1, b0, b1;
    capsuleA.getWorldCapsuleSegment(tfA, a0, a1);
    capsuleB.getWorldCapsuleSegment(tfB, b0, b1);

    const Scalar rA = capsuleA.capsule.radius;
    const Scalar rB = capsuleB.capsule.radius;
    const Scalar rSum = rA + rB;

    Scalar s = 0.0f, t = 0.0f;
    Vec3 cA, cB;
    closestPointsSegmentSegment(a0, a1, b0, b1, s, t, cA, cB);

    const Vec3 delta = cB - cA;
    const Scalar distSq = delta.lengthSq();
    if (distSq >= rSum * rSum) {
        return false;
    }

    const Scalar dist = std::sqrt(distSq);
    Vec3 normal;
    if (dist > EPSILON) {
        normal = delta / dist;
    } else {
        // Fallback perpendicular to segment A
        const Vec3 dirA = (a1 - a0).normalized();
        Vec3 t1, t2;
        computeBasis(dirA.lengthSq() > 0.5f ? dirA : Vec3::unitY(), t1, t2);
        normal = t1;
    }

    out.normal = normal;

    // Check if segments are nearly parallel to generate a stable 2-point contact
    const Vec3 dirA = a1 - a0;
    const Vec3 dirB = b1 - b0;
    const Scalar lenASq = dirA.lengthSq();
    const Scalar lenBSq = dirB.lengthSq();
    if (lenASq > EPSILON * EPSILON && lenBSq > EPSILON * EPSILON) {
        const Vec3 uA = dirA / std::sqrt(lenASq);
        const Vec3 uB = dirB / std::sqrt(lenBSq);
        if (absVal(dot(uA, uB)) > 0.999f) {
            const Scalar lenA = std::sqrt(lenASq);
            Scalar p0 = dot(b0 - a0, uA);
            Scalar p1 = dot(b1 - a0, uA);
            if (p0 > p1) std::swap(p0, p1);
            const Scalar lo = std::max(0.0f, p0);
            const Scalar hi = std::min(lenA, p1);
            if (hi - lo > 0.01f) {
                const Scalar pen = rSum - dist;
                const Vec3 pA0 = a0 + uA * lo;
                const Vec3 pA1 = a0 + uA * hi;
                const Vec3 pB0 = closestPointOnSegment(b0, b1, pA0);
                const Vec3 pB1 = closestPointOnSegment(b0, b1, pA1);

                ContactPoint cp0;
                cp0.penetration = pen;
                cp0.pointOnA = pA0 + normal * rA;
                cp0.pointOnB = pB0 - normal * rB;
                cp0.position = (cp0.pointOnA + cp0.pointOnB) * 0.5f;
                out.addContact(cp0);

                ContactPoint cp1;
                cp1.penetration = pen;
                cp1.pointOnA = pA1 + normal * rA;
                cp1.pointOnB = pB1 - normal * rB;
                cp1.position = (cp1.pointOnA + cp1.pointOnB) * 0.5f;
                out.addContact(cp1);
                return true;
            }
        }
    }

    ContactPoint cp;
    cp.penetration = rSum - dist;
    cp.pointOnA = cA + normal * rA;
    cp.pointOnB = cB - normal * rB;
    cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;
    out.addContact(cp);
    return true;
}

bool Narrowphase::collideBoxCapsule(
    const Collider& boxA, const Transform& tfA,
    const Collider& capsuleB, const Transform& tfB,
    ContactManifold& out
) noexcept {
    const Transform wtBox = boxA.worldTransform(tfA);
    const Vec3& h = boxA.box.halfExtents;
    const Scalar r = capsuleB.capsule.radius;

    Vec3 w0, w1;
    capsuleB.getWorldCapsuleSegment(tfB, w0, w1);

    // Transform capsule segment into Box A's local space
    const Vec3 l0 = wtBox.inverseTransformPoint(w0);
    const Vec3 l1 = wtBox.inverseTransformPoint(w1);

    Vec3 pSeg, pBox;
    closestPointSegmentAABB(l0, l1, h, pSeg, pBox);

    const Vec3 diff = pSeg - pBox;
    const Scalar distSq = diff.lengthSq();
    if (distSq >= r * r) {
        return false;
    }

    Vec3 localNormal;
    Scalar penetration = 0.0f;

    if (distSq > EPSILON * EPSILON) {
        const Scalar dist = std::sqrt(distSq);
        localNormal = diff / dist;
        penetration = r - dist;
    } else {
        // Capsule inner segment intersects the box: push deepest segment point out along nearest face
        Scalar minDepth = h.x - absVal(pSeg.x);
        int bestAxis = 0;
        for (int i = 1; i < 3; ++i) {
            const Scalar depth = h[i] - absVal(pSeg[i]);
            if (depth < minDepth) {
                minDepth = depth;
                bestAxis = i;
            }
        }
        const Scalar sign = (pSeg[bestAxis] >= 0.0f) ? 1.0f : -1.0f;
        localNormal = Vec3::zero();
        localNormal[bestAxis] = sign;
        pBox = pSeg;
        pBox[bestAxis] = sign * h[bestAxis];
        penetration = r + minDepth;
    }

    const Vec3 worldNormal = wtBox.transformDirection(localNormal).normalized();
    out.normal = worldNormal;

    // If capsule is nearly parallel to the contact plane (e.g., lying flat on top of a box),
    // try adding both endpoints for a stable 2-point contact.
    const Vec3 segDir = l1 - l0;
    const Scalar segLenSq = segDir.lengthSq();
    if (segLenSq > EPSILON * EPSILON) {
        const Vec3 uSeg = segDir / std::sqrt(segLenSq);
        if (absVal(dot(uSeg, localNormal)) < 0.05f) {
            auto tryAddEndpoint = [&](const Vec3& lp) noexcept {
                const Vec3 clamped{
                    clamp(lp.x, -h.x, h.x),
                    clamp(lp.y, -h.y, h.y),
                    clamp(lp.z, -h.z, h.z)
                };
                const Vec3 d = lp - clamped;
                const Scalar d2 = d.lengthSq();
                if (d2 < r * r) {
                    const Scalar dist = std::sqrt(d2);
                    const Scalar pen = (dist > EPSILON) ? (r - dist) : penetration;
                    ContactPoint cp;
                    cp.penetration = pen;
                    cp.pointOnA = wtBox.transformPoint(clamped);
                    cp.pointOnB = wtBox.transformPoint(lp) - worldNormal * r;
                    cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;
                    out.addContact(cp);
                }
            };
            tryAddEndpoint(l0);
            tryAddEndpoint(l1);
            if (out.hasContacts()) {
                return true;
            }
        }
    }

    ContactPoint cp;
    cp.penetration = penetration;
    cp.pointOnA = wtBox.transformPoint(pBox);
    cp.pointOnB = wtBox.transformPoint(pSeg) - worldNormal * r;
    cp.position = (cp.pointOnA + cp.pointOnB) * 0.5f;
    out.addContact(cp);
    return true;
}

} // namespace phys3d
