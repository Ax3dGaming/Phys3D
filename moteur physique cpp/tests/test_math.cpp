#include "TestFramework.hpp"
#include "phys3d/phys3d.hpp"

using namespace phys3d;

PHYS3D_TEST(Math, Vec3Operations) {
    const Vec3 a(1.0f, 2.0f, 3.0f);
    const Vec3 b(4.0f, -5.0f, 6.0f);

    EXPECT_VEC3_NEAR(a + b, Vec3(5.0f, -3.0f, 9.0f), 1e-5f);
    EXPECT_VEC3_NEAR(a - b, Vec3(-3.0f, 7.0f, -3.0f), 1e-5f);
    EXPECT_NEAR(dot(a, b), 12.0f, 1e-5f);
    EXPECT_VEC3_NEAR(cross(Vec3::unitX(), Vec3::unitY()), Vec3::unitZ(), 1e-5f);
    EXPECT_NEAR(Vec3(3.0f, 4.0f, 0.0f).length(), 5.0f, 1e-5f);
    EXPECT_VEC3_NEAR(Vec3(0.0f, 5.0f, 0.0f).normalized(), Vec3::unitY(), 1e-5f);

    Vec3 t1, t2;
    const Vec3 n = Vec3(1.0f, 2.0f, -3.0f).normalized();
    computeBasis(n, t1, t2);
    EXPECT_NEAR(t1.length(), 1.0f, 1e-5f);
    EXPECT_NEAR(t2.length(), 1.0f, 1e-5f);
    EXPECT_NEAR(dot(n, t1), 0.0f, 1e-5f);
    EXPECT_NEAR(dot(n, t2), 0.0f, 1e-5f);
    EXPECT_NEAR(dot(t1, t2), 0.0f, 1e-5f);
}

PHYS3D_TEST(Math, Mat3InverseAndTranspose) {
    const Mat3 m(
        {2.0f, 0.0f, 1.0f},
        {1.0f, 3.0f, -1.0f},
        {0.0f, 2.0f, 4.0f}
    );
    const Mat3 inv = m.inverse();
    const Mat3 id = m * inv;

    EXPECT_VEC3_NEAR(id[0], Vec3::unitX(), 1e-4f);
    EXPECT_VEC3_NEAR(id[1], Vec3::unitY(), 1e-4f);
    EXPECT_VEC3_NEAR(id[2], Vec3::unitZ(), 1e-4f);

    const Mat3 mt = m.transposed();
    EXPECT_NEAR(mt.at(0, 1), m.at(1, 0), 1e-6f);
    EXPECT_NEAR(mt.at(2, 0), m.at(0, 2), 1e-6f);
}

PHYS3D_TEST(Math, QuatRotationAndMat4Layout) {
    // 90 deg rotation around +Y maps +X -> -Z
    const Quat q = Quat::fromAxisAngle(Vec3::unitY(), HALF_PI);
    EXPECT_VEC3_NEAR(q.rotate(Vec3::unitX()), Vec3(0.0f, 0.0f, -1.0f), 1e-5f);
    EXPECT_VEC3_NEAR(q.inverseRotate(Vec3(0.0f, 0.0f, -1.0f)), Vec3::unitX(), 1e-5f);

    // toMat3 matches Quat::rotate
    const Mat3 rotMat = q.toMat3();
    const Vec3 sample(1.5f, -2.0f, 3.25f);
    EXPECT_VEC3_NEAR(rotMat * sample, q.rotate(sample), 1e-5f);

    // Mat4 column-major OpenGL compatibility: translation at indices 12, 13, 14
    const Vec3 pos(10.0f, 20.0f, 30.0f);
    const Mat4 m4 = q.toMat4(pos);
    EXPECT_NEAR(m4.data()[12], 10.0f, 1e-5f);
    EXPECT_NEAR(m4.data()[13], 20.0f, 1e-5f);
    EXPECT_NEAR(m4.data()[14], 30.0f, 1e-5f);
    EXPECT_NEAR(m4.data()[15], 1.0f, 1e-5f);
    EXPECT_VEC3_NEAR(m4.transformPoint(Vec3::unitX()), pos + Vec3(0.0f, 0.0f, -1.0f), 1e-5f);

    // Slerp halfway between 0 and 90 deg around Y -> 45 deg
    const Quat mid = Quat::slerp(Quat::identity(), q, 0.5f);
    const Vec3 r45 = mid.rotate(Vec3::unitX());
    EXPECT_NEAR(r45.x, std::cos(HALF_PI * 0.5f), 1e-4f);
    EXPECT_NEAR(r45.z, -std::sin(HALF_PI * 0.5f), 1e-4f);
}

PHYS3D_TEST(Math, TransformCompositionAndInverse) {
    const Transform tf(Vec3(3.0f, -4.0f, 5.0f), Quat::fromEulerXYZ(0.3f, 0.7f, -0.2f));
    const Transform inv = tf.inverse();
    const Transform id = tf * inv;

    EXPECT_VEC3_NEAR(id.position, Vec3::zero(), 1e-4f);
    EXPECT_VEC3_NEAR(id.orientation.rotate(Vec3(1.0f, 2.0f, 3.0f)), Vec3(1.0f, 2.0f, 3.0f), 1e-4f);

    const Vec3 p(2.0f, -1.0f, 4.0f);
    EXPECT_VEC3_NEAR(tf.inverseTransformPoint(tf.transformPoint(p)), p, 1e-4f);
}

PHYS3D_TEST(Math, AABBQueriesAndRay) {
    const AABB a({0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 2.0f});
    const AABB b({1.5f, 1.5f, 1.5f}, {3.0f, 3.0f, 3.0f});
    const AABB c({5.0f, 5.0f, 5.0f}, {6.0f, 6.0f, 6.0f});

    EXPECT_TRUE(a.intersects(b));
    EXPECT_FALSE(a.intersects(c));
    EXPECT_TRUE(a.containsPoint({1.0f, 1.0f, 1.0f}));
    EXPECT_FALSE(a.containsPoint({2.5f, 1.0f, 1.0f}));

    const AABB merged = AABB::merge(a, b);
    EXPECT_VEC3_NEAR(merged.min, Vec3(0.0f, 0.0f, 0.0f), 1e-5f);
    EXPECT_VEC3_NEAR(merged.max, Vec3(3.0f, 3.0f, 3.0f), 1e-5f);

    const Ray ray({-5.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, 20.0f);
    Scalar tMin = 0.0f, tMax = 0.0f;
    EXPECT_TRUE(a.intersectsRay(ray, tMin, tMax));
    EXPECT_NEAR(tMin, 5.0f, 1e-5f);
    EXPECT_NEAR(tMax, 7.0f, 1e-5f);
}

