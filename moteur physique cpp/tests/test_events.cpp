#include "TestFramework.hpp"
#include "phys3d/phys3d.hpp"

using namespace phys3d;

PHYS3D_TEST(Events, CollisionEnterStayExit) {
    PhysicsWorldConfig cfg;
    cfg.gravity = Vec3::zero();
    PhysicsWorld world(cfg);

    int enterCount = 0;
    int stayCount = 0;
    int exitCount = 0;

    CollisionCallbacks cb;
    cb.onCollisionEnter = [&](const CollisionEvent&) { ++enterCount; };
    cb.onCollisionStay  = [&](const CollisionEvent&) { ++stayCount; };
    cb.onCollisionExit  = [&](const CollisionEvent&) { ++exitCount; };
    world.setCallbacks(cb);

    RigidBodyDesc aDesc;
    aDesc.type = BodyType::Static;
    aDesc.position = {0.0f, 0.0f, 0.0f};
    aDesc.collider = Collider::makeBox({1.0f, 1.0f, 1.0f});
    aDesc.material.restitution = 0.8f;
    world.createBody(aDesc);

    RigidBodyDesc bDesc;
    bDesc.type = BodyType::Dynamic;
    bDesc.position = {3.0f, 0.0f, 0.0f};
    bDesc.linearVelocity = {-6.0f, 0.0f, 0.0f};
    bDesc.collider = Collider::makeSphere(0.5f);
    bDesc.material.restitution = 0.8f;
    world.createBody(bDesc);

    // Run until sphere hits box and bounces back out
    for (int i = 0; i < 60; ++i) {
        world.fixedStep(1.0f / 60.0f);
    }

    EXPECT_EQ(enterCount, 1);
    EXPECT_EQ(exitCount, 1);
    EXPECT_TRUE(stayCount >= 0);
}

PHYS3D_TEST(Events, TriggerPassThroughAndCallbacks) {
    PhysicsWorldConfig cfg;
    cfg.gravity = Vec3::zero();
    PhysicsWorld world(cfg);

    int trigEnter = 0;
    int trigStay = 0;
    int trigExit = 0;
    BodyId reportedTrigger = INVALID_BODY_ID;
    BodyId reportedOther = INVALID_BODY_ID;

    CollisionCallbacks cb;
    cb.onTriggerEnter = [&](const TriggerEvent& ev) {
        ++trigEnter;
        reportedTrigger = ev.triggerBody;
        reportedOther = ev.otherBody;
    };
    cb.onTriggerStay = [&](const TriggerEvent&) { ++trigStay; };
    cb.onTriggerExit = [&](const TriggerEvent&) { ++trigExit; };
    world.setCallbacks(cb);

    RigidBodyDesc trigDesc;
    trigDesc.type = BodyType::Static;
    trigDesc.position = {0.0f, 0.0f, 0.0f};
    trigDesc.collider = Collider::makeBox({1.0f, 1.0f, 1.0f});
    trigDesc.isTrigger = true;
    const BodyId trigId = world.createBody(trigDesc);

    RigidBodyDesc moverDesc;
    moverDesc.type = BodyType::Dynamic;
    moverDesc.position = {-3.0f, 0.0f, 0.0f};
    moverDesc.linearVelocity = {6.0f, 0.0f, 0.0f};
    moverDesc.linearDamping = 0.0f;
    moverDesc.collider = Collider::makeSphere(0.5f);
    const BodyId moverId = world.createBody(moverDesc);

    for (int i = 0; i < 60; ++i) {
        world.fixedStep(1.0f / 60.0f);
    }

    // Mover must pass completely through without velocity change!
    const RigidBody* mover = world.getBody(moverId);
    EXPECT_NEAR(mover->linearVelocity().x, 6.0f, 1e-4f);
    EXPECT_NEAR(mover->position().x, 3.0f, 0.05f);

    EXPECT_EQ(trigEnter, 1);
    EXPECT_TRUE(trigStay > 1);
    EXPECT_EQ(trigExit, 1);
    EXPECT_EQ(reportedTrigger, trigId);
    EXPECT_EQ(reportedOther, moverId);
}

PHYS3D_TEST(Events, LayerFilteringAndDestroyBodyExit) {
    PhysicsWorldConfig cfg;
    cfg.gravity = Vec3::zero();
    PhysicsWorld world(cfg);

    int colEnter = 0;
    int trigEnter = 0;
    int trigExit = 0;
    CollisionCallbacks cb;
    cb.onCollisionEnter = [&](const CollisionEvent&) { ++colEnter; };
    cb.onTriggerEnter   = [&](const TriggerEvent&) { ++trigEnter; };
    cb.onTriggerExit    = [&](const TriggerEvent&) { ++trigExit; };
    world.setCallbacks(cb);

    // Two overlapping bodies on incompatible layers -> zero collision
    RigidBodyDesc d1;
    d1.position = {0, 0, 0};
    d1.collider = Collider::makeSphere(1.0f);
    d1.filter = {1u << 0, 1u << 0};
    world.createBody(d1);

    RigidBodyDesc d2;
    d2.position = {0.5f, 0, 0};
    d2.collider = Collider::makeSphere(1.0f);
    d2.filter = {1u << 1, 1u << 1};
    world.createBody(d2);

    world.fixedStep(1.0f / 60.0f);
    EXPECT_EQ(colEnter, 0);

    // Trigger overlap then destroy body -> must emit TriggerExit
    RigidBodyDesc tDesc;
    tDesc.type = BodyType::Static;
    tDesc.position = {20, 0, 0};
    tDesc.collider = Collider::makeSphere(2.0f);
    tDesc.isTrigger = true;
    const BodyId tId = world.createBody(tDesc);

    RigidBodyDesc bDesc;
    bDesc.position = {20, 0, 0};
    bDesc.collider = Collider::makeSphere(0.5f);
    const BodyId bId = world.createBody(bDesc);

    world.fixedStep(1.0f / 60.0f);
    EXPECT_EQ(trigEnter, 1);
    EXPECT_EQ(trigExit, 0);

    EXPECT_TRUE(world.destroyBody(bId));
    EXPECT_EQ(trigExit, 1);
    EXPECT_TRUE(world.destroyBody(tId));
}

