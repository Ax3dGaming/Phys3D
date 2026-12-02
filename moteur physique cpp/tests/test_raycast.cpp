#include "TestFramework.hpp"
#include "phys3d/phys3d.hpp"

using namespace phys3d;

PHYS3D_TEST(Raycast, PrimitiveIntersections) {
    RaycastHit hit;

    // Sphere
    const Collider sphere = Collider::makeSphere(1.0f);
    EXPECT_TRUE(Raycast::intersect(Ray({0, 0, -5}, {0, 0, 1}, 20.0f), sphere, Transform::identity(), hit));
    EXPECT_NEAR(hit.distance, 4.0f, 1e-5f);
    EXPECT_VEC3_NEAR(hit.point, Vec3(0, 0, -1), 1e-5f);
    EXPECT_VEC3_NEAR(hit.normal, Vec3(0, 0, -1), 1e-5f);
    EXPECT_FALSE(Raycast::intersect(Ray({0, 2, -5}, {0, 0, 1}, 20.0f), sphere, Transform::identity(), hit));
    EXPECT_FALSE(Raycast::intersect(Ray({0, 0, -5}, {0, 0, 1}, 3.0f), sphere, Transform::identity(), hit));

    // Plane
    const Collider plane = Collider::makePlane(Vec3::unitY(), 0.0f);
    EXPECT_TRUE(Raycast::intersect(Ray({0, 5, 0}, {0, -1, 0}, 10.0f), plane, Transform::identity(), hit));
    EXPECT_NEAR(hit.distance, 5.0f, 1e-5f);
    EXPECT_VEC3_NEAR(hit.normal, Vec3::unitY(), 1e-5f);
    EXPECT_FALSE(Raycast::intersect(Ray({0, 5, 0}, {1, 0, 0}, 10.0f), plane, Transform::identity(), hit));

    // Rotated OBB (rotated 45 deg around Y, halfExtent=1)
    const Collider box = Collider::makeBox({1.0f, 1.0f, 1.0f});
    const Transform rotBox({0, 0, 0}, Quat::fromAxisAngle(Vec3::unitY(), PI * 0.25f));
    EXPECT_TRUE(Raycast::intersect(Ray({0, 0, -5}, {0, 0, 1}, 20.0f), box, rotBox, hit));
    EXPECT_NEAR(hit.distance, 5.0f - std::sqrt(2.0f), 1e-4f);

    // Capsule (cylinder side hit & top cap hit)
    const Collider cap = Collider::makeCapsule(0.5f, 1.0f);
    EXPECT_TRUE(Raycast::intersect(Ray({-5, 0.2f, 0}, {1, 0, 0}, 20.0f), cap, Transform::identity(), hit));
    EXPECT_NEAR(hit.distance, 4.5f, 1e-5f);
    EXPECT_VEC3_NEAR(hit.normal, Vec3(-1, 0, 0), 1e-5f);

    EXPECT_TRUE(Raycast::intersect(Ray({0, 5, 0}, {0, -1, 0}, 20.0f), cap, Transform::identity(), hit));
    EXPECT_NEAR(hit.distance, 3.5f, 1e-5f); // top is at y = halfHeight + radius = 1.5
    EXPECT_VEC3_NEAR(hit.normal, Vec3::unitY(), 1e-5f);
}

PHYS3D_TEST(Raycast, WorldRaycastLayersTriggersAndOverlaps) {
    PhysicsWorld world;

    constexpr LayerMask LAYER_WORLD = 1u << 0;
    constexpr LayerMask LAYER_ENEMY = 1u << 1;

    RigidBodyDesc d1;
    d1.type = BodyType::Static;
    d1.position = {0, 0, 5};
    d1.collider = Collider::makeSphere(1.0f);
    d1.filter.layer = LAYER_WORLD;
    const BodyId b1 = world.createBody(d1);

    RigidBodyDesc d2;
    d2.type = BodyType::Static;
    d2.position = {0, 0, 10};
    d2.collider = Collider::makeBox({1, 1, 1});
    d2.filter.layer = LAYER_ENEMY;
    const BodyId b2 = world.createBody(d2);

    RigidBodyDesc dTrig;
    dTrig.type = BodyType::Static;
    dTrig.position = {0, 0, 2.5f};
    dTrig.collider = Collider::makeSphere(0.5f);
    dTrig.isTrigger = true;
    const BodyId bTrig = world.createBody(dTrig);

    const Ray ray({0, 0, 0}, {0, 0, 1}, 50.0f);
    RaycastHit hit;

    // Default excludes triggers -> hits b1
    EXPECT_TRUE(world.raycast(ray, hit));
    EXPECT_EQ(hit.bodyId, b1);
    EXPECT_NEAR(hit.distance, 4.0f, 1e-4f);

    // Include triggers -> hits bTrig first
    EXPECT_TRUE(world.raycast(ray, hit, LAYER_ALL, true));
    EXPECT_EQ(hit.bodyId, bTrig);

    // Filter to LAYER_ENEMY -> skips b1, hits b2
    EXPECT_TRUE(world.raycast(ray, hit, LAYER_ENEMY, false));
    EXPECT_EQ(hit.bodyId, b2);
    EXPECT_NEAR(hit.distance, 9.0f, 1e-4f);

    // raycastAll sorted by distance
    std::vector<RaycastHit> hits;
    world.raycastAll(ray, hits, LAYER_ALL, true);
    EXPECT_EQ(hits.size(), 3u);
    EXPECT_EQ(hits[0].bodyId, bTrig);
    EXPECT_EQ(hits[1].bodyId, b1);
    EXPECT_EQ(hits[2].bodyId, b2);

    // Overlap sphere around b1
    std::vector<BodyId> overlapped;
    world.overlapSphere({0, 0, 5}, 1.5f, overlapped);
    EXPECT_EQ(overlapped.size(), 1u);
    EXPECT_EQ(overlapped[0], b1);

    // Overlap AABB spanning bTrig and b1
    world.overlapAABB(AABB({-2, -2, 1}, {2, 2, 7}), overlapped);
    EXPECT_EQ(overlapped.size(), 2u);
}

