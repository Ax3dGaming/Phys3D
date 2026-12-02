#pragma once

#include "phys3d/core/Types.hpp"
#include "phys3d/math/AABB.hpp"
#include "phys3d/math/Ray.hpp"
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace phys3d {

using ProxyId = std::int32_t;
inline constexpr ProxyId INVALID_PROXY_ID = -1;

struct BroadphasePair {
    BodyId bodyA{INVALID_BODY_ID};
    BodyId bodyB{INVALID_BODY_ID};
};

/// Dynamic AABB Tree (BVH) broadphase with separate handling for unbounded shapes (infinite planes).
class Broadphase {
public:
    Broadphase();

    /// Inserts a finite-AABB body into the dynamic BVH and returns its proxy handle.
    ProxyId insert(BodyId bodyId, const AABB& tightAABB);

    /// Registers an unbounded body (e.g. infinite plane).
    void insertUnbounded(BodyId bodyId);

    /// Removes a finite body proxy from the BVH.
    void remove(ProxyId proxyId);

    /// Removes an unbounded body.
    void removeUnbounded(BodyId bodyId);

    /// Updates a finite body's AABB. Returns true if the BVH was updated (left fat AABB).
    bool update(ProxyId proxyId, const AABB& tightAABB, const Vec3& displacement = Vec3::zero());

    /// Returns the fattened AABB stored for a proxy.
    [[nodiscard]] const AABB& getFatAABB(ProxyId proxyId) const noexcept;

    /// Computes all candidate overlapping pairs (bodyA < bodyB).
    void computePairs(std::vector<BroadphasePair>& outPairs) const;

    /// Queries all bodies (finite + unbounded) whose fat AABB overlaps queryAABB.
    void queryAABB(const AABB& queryAABB, const std::function<bool(BodyId)>& callback) const;

    /// Queries all bodies (finite + unbounded) whose fat AABB intersects the ray.
    /// Callback receives (BodyId, currentMaxDist) and returns new maxDist (shrinks ray for nearest-hit queries).
    void raycast(const Ray& ray, const std::function<Scalar(BodyId, Scalar)>& callback) const;

    /// Clears the broadphase completely.
    void clear();

    [[nodiscard]] std::size_t finiteCount() const noexcept { return m_leafProxies.size(); }
    [[nodiscard]] std::size_t unboundedCount() const noexcept { return m_unboundedBodies.size(); }

private:
    struct Node {
        AABB aabb{};
        BodyId bodyId{INVALID_BODY_ID};
        ProxyId parent{INVALID_PROXY_ID};
        ProxyId left{INVALID_PROXY_ID};
        ProxyId right{INVALID_PROXY_ID};
        std::int32_t height{-1}; // -1 means free node

        [[nodiscard]] bool isLeaf() const noexcept { return left == INVALID_PROXY_ID; }
    };

    ProxyId allocateNode();
    void freeNode(ProxyId nodeId);
    void insertLeaf(ProxyId leaf);
    void removeLeaf(ProxyId leaf);
    ProxyId balance(ProxyId indexA);
    void syncHierarchy(ProxyId index);

    static constexpr Scalar FAT_MARGIN = 0.1f;
    static constexpr Scalar DISPLACEMENT_MULTIPLIER = 2.0f;

    std::vector<Node> m_nodes;
    ProxyId m_root{INVALID_PROXY_ID};
    ProxyId m_freeList{INVALID_PROXY_ID};
    std::vector<ProxyId> m_leafProxies;
    std::vector<BodyId> m_unboundedBodies;
};

} // namespace phys3d

