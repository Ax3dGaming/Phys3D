#include "TestFramework.hpp"
#include "phys3d/phys3d.hpp"

using namespace phys3d;

PHYS3D_TEST(Collision, SphereSphere) {
    const Collider s1 = Collider::makeSphere(1.0f);
    const Collider s2 = Collider::makeSphere(1.0f);
    ContactManifold m;

    EXPECT_TRUE(Narrowphase::collide(s1, Transform({0, 0, 0}), s2, Transform({1.5f, 0, 0}), m));
    EXPECT_EQ(m.contactCount, 1u);
    EXPECT_VEC3_NEAR(m.normal, Vec3(1.0f, 0.0f, 0.0f), 1e-5f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.5f, 1e-5f);

    EXPECT_FALSE(Narrowphase::collide(s1, Transform({0, 0, 0}), s2, Transform({2.5f, 0, 0}), m));
}

PHYS3D_TEST(Collision, PlaneSphereSymmetry) {
    const Collider plane = Collider::makePlane(Vec3::unitY(), 0.0f);
    const Collider sphere = Collider::makeSphere(1.0f);
    ContactManifold m1, m2;

    // Plane A, Sphere B -> normal from A to B is +Y
    EXPECT_TRUE(Narrowphase::collide(plane, Transform::identity(), sphere, Transform({0, 0.7f, 0}), m1));
    EXPECT_VEC3_NEAR(m1.normal, Vec3::unitY(), 1e-5f);
    EXPECT_NEAR(m1.contacts[0].penetration, 0.3f, 1e-5f);

    // Sphere A, Plane B -> normal from A to B is -Y
    EXPECT_TRUE(Narrowphase::collide(sphere, Transform({0, 0.7f, 0}), plane, Transform::identity(), m2));
    EXPECT_VEC3_NEAR(m2.normal, -Vec3::unitY(), 1e-5f);
    EXPECT_NEAR(m2.contacts[0].penetration, 0.3f, 1e-5f);

    EXPECT_FALSE(Narrowphase::collide(plane, Transform::identity(), sphere, Transform({0, 1.2f, 0}), m1));
}

PHYS3D_TEST(Collision, BoxSphereRotatedAndInside) {
    const Collider box = Collider::makeBox({1.0f, 1.0f, 1.0f});
    const Collider sphere = Collider::makeSphere(0.5f);
    const Transform boxTf({0, 0, 0}, Quat::fromAxisAngle(Vec3::unitY(), PI * 0.25f));
    ContactManifold m;

    // Corner of rotated box is at x = sqrt(2) ~ 1.4142
    EXPECT_TRUE(Narrowphase::collide(box, boxTf, sphere, Transform({1.7f, 0, 0}), m));
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitX(), 1e-4f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.5f - (1.7f - std::sqrt(2.0f)), 1e-4f);

    // Sphere center inside box
    EXPECT_TRUE(Narrowphase::collide(box, Transform::identity(), sphere, Transform({0.8f, 0.0f, 0.0f}), m));
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitX(), 1e-5f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.7f, 1e-5f);

    // Separated
    EXPECT_FALSE(Narrowphase::collide(box, boxTf, sphere, Transform({2.5f, 0, 0}), m));
}

PHYS3D_TEST(Collision, PlaneBoxMultiContact) {
    const Collider plane = Collider::makePlane(Vec3::unitY(), 0.0f);
    const Collider box = Collider::makeBox({1.0f, 1.0f, 1.0f});
    ContactManifold m;

    // Flat box resting slightly into plane -> 4 corner contacts
    EXPECT_TRUE(Narrowphase::collide(plane, Transform::identity(), box, Transform({0, 0.9f, 0}), m));
    EXPECT_EQ(m.contactCount, 4u);
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitY(), 1e-5f);
    for (std::uint32_t i = 0; i < m.contactCount; ++i) {
        EXPECT_NEAR(m.contacts[i].penetration, 0.1f, 1e-5f);
    }

    // Box above plane -> no collision
    EXPECT_FALSE(Narrowphase::collide(plane, Transform::identity(), box, Transform({0, 1.5f, 0}), m));
}

PHYS3D_TEST(Collision, BoxBoxFaceAndEdge) {
    const Collider box = Collider::makeBox({1.0f, 1.0f, 1.0f});
    ContactManifold m;

    // Stacked aligned boxes: should generate 4 face-clipped contacts
    EXPECT_TRUE(Narrowphase::collide(box, Transform({0, 0, 0}), box, Transform({0, 1.8f, 0}), m));
    EXPECT_EQ(m.contactCount, 4u);
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitY(), 1e-5f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.2f, 1e-4f);

    // Rotated 45 deg around Y stacked box: still face-face overlap with 4 contacts
    const Transform rotB({0, 1.9f, 0}, Quat::fromAxisAngle(Vec3::unitY(), PI * 0.25f));
    EXPECT_TRUE(Narrowphase::collide(box, Transform({0, 0, 0}), box, rotB, m));
    EXPECT_TRUE(m.contactCount >= 3u);
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitY(), 1e-4f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.1f, 1e-4f);

    // Edge-edge collision: two boxes rotated 45 deg around different axes
    const Transform eA({0, 0, 0}, Quat::fromAxisAngle(Vec3::unitZ(), PI * 0.25f));
    const Transform eB({2.5f, 0, 0}, Quat::fromAxisAngle(Vec3::unitY(), PI * 0.25f));
    EXPECT_TRUE(Narrowphase::collide(box, eA, box, eB, m));
    EXPECT_TRUE(m.contactCount >= 1u);
    EXPECT_TRUE(dot(m.normal, Vec3::unitX()) > 0.9f);

    // Separated
    EXPECT_FALSE(Narrowphase::collide(box, Transform({0, 0, 0}), box, Transform({3.0f, 0, 0}), m));
}

PHYS3D_TEST(Collision, CapsulePairs) {
    const Collider cap = Collider::makeCapsule(0.5f, 1.0f);
    const Collider sphere = Collider::makeSphere(0.5f);
    const Collider plane = Collider::makePlane(Vec3::unitY(), 0.0f);
    const Collider box = Collider::makeBox({1.0f, 1.0f, 1.0f});
    ContactManifold m;

    // Capsule vs Sphere (hitting side of cylinder)
    EXPECT_TRUE(Narrowphase::collide(cap, Transform({0, 0, 0}), sphere, Transform({0.8f, 0.5f, 0}), m));
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitX(), 1e-5f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.2f, 1e-5f);

    // Plane vs Horizontal Capsule -> 2 contacts (one per end)
    const Transform horizCap({0, 0.4f, 0}, Quat::fromAxisAngle(Vec3::unitZ(), HALF_PI));
    EXPECT_TRUE(Narrowphase::collide(plane, Transform::identity(), cap, horizCap, m));
    EXPECT_EQ(m.contactCount, 2u);
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitY(), 1e-5f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.1f, 1e-4f);
    EXPECT_NEAR(m.contacts[1].penetration, 0.1f, 1e-4f);

    // Capsule vs Capsule (parallel overlapping -> 2 contacts)
    EXPECT_TRUE(Narrowphase::collide(cap, Transform({0, 0, 0}), cap, Transform({0.8f, 0.2f, 0}), m));
    EXPECT_EQ(m.contactCount, 2u);
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitX(), 1e-5f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.2f, 1e-5f);

    // Box vs Capsule (standing on top of box)
    EXPECT_TRUE(Narrowphase::collide(box, Transform({0, 0, 0}), cap, Transform({0, 2.3f, 0}), m));
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitY(), 1e-4f);
    EXPECT_NEAR(m.contacts[0].penetration, 0.2f, 1e-4f);

    // Box vs Horizontal Capsule lying flat on top -> 2 contacts
    const Transform flatOnBox({0, 1.4f, 0}, Quat::fromAxisAngle(Vec3::unitZ(), HALF_PI));
    EXPECT_TRUE(Narrowphase::collide(box, Transform({0, 0, 0}), cap, flatOnBox, m));
    EXPECT_EQ(m.contactCount, 2u);
    EXPECT_VEC3_NEAR(m.normal, Vec3::unitY(), 1e-4f);

    // Box vs Capsule separated
    EXPECT_FALSE(Narrowphase::collide(box, Transform({0, 0, 0}), cap, Transform({0, 3.0f, 0}), m));
}

