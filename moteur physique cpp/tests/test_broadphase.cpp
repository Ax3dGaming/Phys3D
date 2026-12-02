#include "TestFramework.hpp"
#include "phys3d/phys3d.hpp"
#include <set>

using namespace phys3d;

PHYS3D_TEST(Broadphase, PairsMatchBruteForce) {
    Broadphase bp;
    struct Item {
        BodyId id;
        AABB aabb;
        ProxyId proxy;
    };

    std::vector<Item> items;
    // Create a 4x4x4 grid of partially overlapping boxes
    BodyId nextId = 1;
    for (int x = 0; x < 4; ++x) {
        for (int y = 0; y < 4; ++y) {
            for (int z = 0; z < 4; ++z) {
                const Vec3 center(Scalar(x) * 1.5f, Scalar(y) * 1.5f, Scalar(z) * 1.5f);
                const AABB box = AABB::fromCenterHalfExtents(center, Vec3(0.8f));
                const ProxyId proxy = bp.insert(nextId, box);
                items.push_back({nextId, box, proxy});
                ++nextId;
            }
        }
    }

    std::vector<BroadphasePair> bpPairs;
    bp.computePairs(bpPairs);

    std::set<std::pair<BodyId, BodyId>> bpSet;
    for (const auto& p : bpPairs) {
        EXPECT_TRUE(p.bodyA < p.bodyB);
        bpSet.emplace(p.bodyA, p.bodyB);
    }

    // Every true tight-AABB overlap MUST be reported by the BVH broadphase
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (std::size_t j = i + 1; j < items.size(); ++j) {
            if (items[i].aabb.intersects(items[j].aabb)) {
                EXPECT_TRUE(bpSet.count({items[i].id, items[j].id}) == 1u);
            }
        }
    }

    // Move first item far away and verify it no longer pairs with neighbors
    items[0].aabb = AABB::fromCenterHalfExtents({100.0f, 100.0f, 100.0f}, Vec3(0.8f));
    bp.update(items[0].proxy, items[0].aabb, {100.0f, 100.0f, 100.0f});

    bp.computePairs(bpPairs);
    for (const auto& p : bpPairs) {
        EXPECT_FALSE(p.bodyA == items[0].id || p.bodyB == items[0].id);
    }

    // Remove half of the items and verify tree integrity
    for (std::size_t i = 0; i < items.size(); i += 2) {
        bp.remove(items[i].proxy);
    }
    EXPECT_EQ(bp.finiteCount(), items.size() / 2);

    // Unbounded plane pairs with all remaining finite items
    const BodyId planeId = 999;
    bp.insertUnbounded(planeId);
    bp.computePairs(bpPairs);
    std::size_t planePairCount = 0;
    for (const auto& p : bpPairs) {
        if (p.bodyA == planeId || p.bodyB == planeId) {
            ++planePairCount;
        }
    }
    EXPECT_EQ(planePairCount, items.size() / 2);
}

PHYS3D_TEST(Broadphase, QueryAABBAndRaycast) {
    Broadphase bp;
    bp.insert(1, AABB({-1, -1, -1}, {1, 1, 1}));
    bp.insert(2, AABB({4, -1, -1}, {6, 1, 1}));
    bp.insert(3, AABB({10, 10, 10}, {12, 12, 12}));

    std::vector<BodyId> found;
    bp.queryAABB(AABB({-2, -2, -2}, {2, 2, 2}), [&](BodyId id) {
        found.push_back(id);
        return true;
    });
    EXPECT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0], 1u);

    std::set<BodyId> rayHits;
    const Ray ray({-5, 0, 0}, {1, 0, 0}, 20.0f);
    bp.raycast(ray, [&](BodyId id, Scalar maxDist) {
        rayHits.insert(id);
        return maxDist;
    });
    EXPECT_TRUE(rayHits.count(1) == 1u);
    EXPECT_TRUE(rayHits.count(2) == 1u);
    EXPECT_TRUE(rayHits.count(3) == 0u);
}

