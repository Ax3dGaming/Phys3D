#include "TestFramework.hpp"
#include "phys3d/phys3d.hpp"
#include <cmath>

using namespace phys3d;

PHYS3D_TEST(Dynamics, FreeFallGravity) {
    PhysicsWorldConfig cfg;
    cfg.gravity = {0.0f, -10.0f, 0.0f};
    PhysicsWorld world(cfg);

    RigidBodyDesc desc;
    desc.type = BodyType::Dynamic;
    desc.position = {0.0f, 100.0f, 0.0f};
    desc.linearDamping = 0.0f;
    desc.collider = Collider::makeSphere(0.5f);
    const BodyId id = world.createBody(desc);

    // Simulate 1.0 second at 100 Hz
    for (int i = 0; i < 100; ++i) {
        world.fixedStep(0.01f);
    }

    const RigidBody* body = world.getBody(id);
    // Semi-implicit Euler: v(1) = -10, y(1) = 100 - 0.5*10*1^2 - 0.5*10*dt ~ 94.95
    EXPECT_NEAR(body->linearVelocity().y, -10.0f, 0.05f);
    EXPECT_NEAR(body->position().y, 95.0f, 0.1f);
}

PHYS3D_TEST(Dynamics, ElasticBounceAndInelasticRest) {
    PhysicsWorld world;

    // Ground plane
    RigidBodyDesc groundDesc;
    groundDesc.type = BodyType::Static;
    groundDesc.collider = Collider::makePlane(Vec3::unitY(), 0.0f);
    groundDesc.material.restitution = 0.0f;
    world.createBody(groundDesc);

    // Bouncy ball (e = 0.8) dropped from y = 5.5 (bottom at 5.0)
    RigidBodyDesc bouncyDesc;
    bouncyDesc.position = {0.0f, 5.5f, 0.0f};
    bouncyDesc.collider = Collider::makeSphere(0.5f);
    bouncyDesc.material.restitution = 0.8f;
    bouncyDesc.linearDamping = 0.0f;
    const BodyId bouncyId = world.createBody(bouncyDesc);

    // Inelastic ball (e = 0.0) dropped from y = 2.5
    RigidBodyDesc deadDesc;
    deadDesc.position = {5.0f, 2.5f, 0.0f};
    deadDesc.collider = Collider::makeSphere(0.5f);
    deadDesc.material.restitution = 0.0f;
    const BodyId deadId = world.createBody(deadDesc);

    bool bouncedUp = false;
    Scalar maxBounceHeight = 0.0f;

    for (int i = 0; i < 240; ++i) {
        world.fixedStep(1.0f / 120.0f);
        const RigidBody* b = world.getBody(bouncyId);
        if (b->linearVelocity().y > 1.0f) {
            bouncedUp = true;
        }
        if (bouncedUp && b->position().y > maxBounceHeight) {
            maxBounceHeight = b->position().y;
        }
    }

    EXPECT_TRUE(bouncedUp);
    // Expected bounce height ~ 0.5 + 0.8^2 * 5.0 = 3.7m
    EXPECT_NEAR(maxBounceHeight, 3.7f, 0.35f);

    // Inelastic ball should be resting on ground at y ~ 0.5
    const RigidBody* dead = world.getBody(deadId);
    EXPECT_NEAR(dead->position().y, 0.5f, 0.02f);
    EXPECT_NEAR(dead->linearVelocity().y, 0.0f, 0.05f);
}

PHYS3D_TEST(Dynamics, CoulombFrictionStopsSlidingBox) {
    PhysicsWorld world;

    RigidBodyDesc ground;
    ground.type = BodyType::Static;
    ground.collider = Collider::makePlane(Vec3::unitY(), 0.0f);
    ground.material = Material{0.0f, 0.6f, 0.5f};
    world.createBody(ground);

    RigidBodyDesc boxDesc;
    boxDesc.position = {0.0f, 0.5f, 0.0f};
    boxDesc.linearVelocity = {5.0f, 0.0f, 0.0f};
    boxDesc.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
    boxDesc.material = Material{0.0f, 0.6f, 0.5f};
    boxDesc.linearDamping = 0.0f;
    boxDesc.angularDamping = 0.0f;
    const BodyId boxId = world.createBody(boxDesc);

    for (int i = 0; i < 180; ++i) {
        world.fixedStep(1.0f / 60.0f);
    }

    const RigidBody* box = world.getBody(boxId);
    // Stopping distance d = v^2 / (2 * mu * g) = 25 / (2 * 0.5 * 9.81) ~ 2.55m
    EXPECT_NEAR(box->linearVelocity().x, 0.0f, 0.05f);
    EXPECT_TRUE(box->position().x > 1.5f && box->position().x < 4.0f);
}

PHYS3D_TEST(Dynamics, TorqueImpulseAndAngularFactorLock) {
    PhysicsWorldConfig cfg;
    cfg.gravity = Vec3::zero();
    PhysicsWorld world(cfg);

    RigidBodyDesc freeBox;
    freeBox.collider = Collider::makeBox({1.0f, 1.0f, 1.0f});
    freeBox.mass = 2.0f;
    const BodyId id1 = world.createBody(freeBox);

    RigidBodyDesc lockedCap;
    lockedCap.position = {10.0f, 0.0f, 0.0f};
    lockedCap.collider = Collider::makeCapsule(0.4f, 0.9f);
    lockedCap.angularFactor = Vec3::zero(); // Locked upright character
    const BodyId id2 = world.createBody(lockedCap);

    // Apply off-center impulse along +Z at x = +1 -> produces torque around -Y
    world.getBody(id1)->applyImpulseAtPoint({0.0f, 0.0f, 4.0f}, {1.0f, 0.0f, 0.0f});
    world.getBody(id2)->applyImpulseAtPoint({0.0f, 0.0f, 4.0f}, {11.0f, 0.5f, 0.0f});

    world.fixedStep(1.0f / 60.0f);

    EXPECT_TRUE(world.getBody(id1)->angularVelocity().y < -0.5f);
    EXPECT_VEC3_NEAR(world.getBody(id2)->angularVelocity(), Vec3::zero(), 1e-6f);
}

PHYS3D_TEST(Dynamics, StableBoxStackAndSleeping) {
    PhysicsWorld world;

    RigidBodyDesc ground;
    ground.type = BodyType::Static;
    ground.collider = Collider::makePlane(Vec3::unitY(), 0.0f);
    ground.material = Material{0.0f, 0.7f, 0.6f};
    world.createBody(ground);

    std::vector<BodyId> boxes;
    for (int i = 0; i < 3; ++i) {
        RigidBodyDesc desc;
        desc.position = {0.0f, 0.5f + Scalar(i) * 1.01f, 0.0f};
        desc.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
        desc.mass = 1.0f;
        desc.material = Material{0.0f, 0.7f, 0.6f};
        boxes.push_back(world.createBody(desc));
    }

    // Simulate 3 seconds (180 steps at 60 Hz)
    for (int i = 0; i < 180; ++i) {
        world.fixedStep(1.0f / 60.0f);
    }

    // Verify all 3 boxes are stably stacked at y ~ 0.5, 1.5, 2.5 and asleep
    for (int i = 0; i < 3; ++i) {
        const RigidBody* b = world.getBody(boxes[i]);
        EXPECT_NEAR(b->position().x, 0.0f, 0.05f);
        EXPECT_NEAR(b->position().z, 0.0f, 0.05f);
        EXPECT_NEAR(b->position().y, 0.5f + Scalar(i) * 1.0f, 0.06f);
        EXPECT_TRUE(b->isSleeping());
    }

    // Waking a sleeping stack by hitting the bottom box
    world.getBody(boxes[0])->applyImpulse({8.0f, 0.0f, 0.0f});
    EXPECT_FALSE(world.getBody(boxes[0])->isSleeping());
    world.fixedStep(1.0f / 60.0f);
    EXPECT_TRUE(world.getBody(boxes[0])->position().x > 0.05f);
}

PHYS3D_TEST(Dynamics, KinematicPushesDynamic) {
    PhysicsWorldConfig cfg;
    cfg.gravity = Vec3::zero();
    PhysicsWorld world(cfg);

    RigidBodyDesc kinDesc;
    kinDesc.type = BodyType::Kinematic;
    kinDesc.position = {-2.0f, 0.0f, 0.0f};
    kinDesc.linearVelocity = {4.0f, 0.0f, 0.0f};
    kinDesc.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
    const BodyId kinId = world.createBody(kinDesc);

    RigidBodyDesc dynDesc;
    dynDesc.type = BodyType::Dynamic;
    dynDesc.position = {0.0f, 0.0f, 0.0f};
    dynDesc.collider = Collider::makeSphere(0.5f);
    dynDesc.material.restitution = 0.5f;
    const BodyId dynId = world.createBody(dynDesc);

    for (int i = 0; i < 60; ++i) {
        world.fixedStep(1.0f / 60.0f);
    }

    // Kinematic body moves at constant 4 m/s unaffected by collision
    EXPECT_NEAR(world.getBody(kinId)->position().x, 2.0f, 0.02f);
    // Dynamic sphere was pushed ahead in +X
    EXPECT_TRUE(world.getBody(dynId)->position().x > 2.5f);
    EXPECT_TRUE(world.getBody(dynId)->linearVelocity().x > 2.0f);
}

PHYS3D_TEST(Dynamics, FixedTimestepAccumulatorAndInterpolation) {
    PhysicsWorldConfig cfg;
    cfg.gravity = Vec3::zero();
    cfg.fixedTimeStep = 0.02f; // 50 Hz
    PhysicsWorld world(cfg);

    RigidBodyDesc desc;
    desc.position = {0.0f, 0.0f, 0.0f};
    desc.linearVelocity = {10.0f, 0.0f, 0.0f};
    desc.linearDamping = 0.0f;
    const BodyId id = world.createBody(desc);

    // 0.05s = 2 fixed steps (0.04s) + 0.01s remainder (alpha = 0.5)
    const std::uint32_t steps = world.step(0.05f);
    EXPECT_EQ(steps, 2u);
    EXPECT_NEAR(world.interpolationAlpha(), 0.5f, 1e-5f);

    const RigidBody* b = world.getBody(id);
    EXPECT_NEAR(b->previousTransform().position.x, 0.2f, 1e-4f);
    EXPECT_NEAR(b->position().x, 0.4f, 1e-4f);
    EXPECT_NEAR(b->interpolatedTransform(world.interpolationAlpha()).position.x, 0.3f, 1e-4f);
}

PHYS3D_TEST(Dynamics, ReversedShapeOrderRepelsProperly) {
    // 1. Capsule created BEFORE Box (non-canonical narrowphase dispatch order)
    {
        PhysicsWorldConfig cfg;
        cfg.gravity = Vec3::zero();
        PhysicsWorld world(cfg);

        RigidBodyDesc capDesc;
        capDesc.type = BodyType::Dynamic;
        capDesc.position = {0.0f, 0.0f, 0.0f};
        capDesc.linearVelocity = {4.0f, 0.0f, 0.0f};
        capDesc.collider = Collider::makeCapsule(0.4f, 0.6f);
        capDesc.mass = 10.0f;
        capDesc.angularFactor = Vec3::zero();
        capDesc.material = Material{0.5f, 0.0f, 0.0f};
        const BodyId capId = world.createBody(capDesc);

        RigidBodyDesc boxDesc;
        boxDesc.type = BodyType::Dynamic;
        boxDesc.position = {1.2f, 0.0f, 0.0f};
        boxDesc.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
        boxDesc.mass = 2.0f;
        boxDesc.material = Material{0.5f, 0.0f, 0.0f};
        const BodyId boxId = world.createBody(boxDesc);

        for (int i = 0; i < 60; ++i) {
            world.fixedStep(1.0f / 60.0f);
        }

        const RigidBody* cap = world.getBody(capId);
        const RigidBody* box = world.getBody(boxId);
        // Box must be pushed ahead of the capsule (+X), never sucked into it
        EXPECT_TRUE(box->linearVelocity().x > 2.0f);
        EXPECT_TRUE(box->position().x > cap->position().x + 0.85f);
    }

    // 2. Dynamic Box created BEFORE Static Plane
    {
        PhysicsWorld world;

        RigidBodyDesc boxDesc;
        boxDesc.type = BodyType::Dynamic;
        boxDesc.position = {0.0f, 2.0f, 0.0f};
        boxDesc.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
        const BodyId boxId = world.createBody(boxDesc);

        RigidBodyDesc planeDesc;
        planeDesc.type = BodyType::Static;
        planeDesc.collider = Collider::makePlane(Vec3::unitY(), 0.0f);
        world.createBody(planeDesc);

        for (int i = 0; i < 120; ++i) {
            world.fixedStep(1.0f / 60.0f);
        }

        EXPECT_NEAR(world.getBody(boxId)->position().y, 0.5f, 0.03f);
    }
}

PHYS3D_TEST(Dynamics, PerBodyGravityOverrideAndMotionState) {
    PhysicsWorld world;

    RigidBodyDesc wallGravBox;
    wallGravBox.type = BodyType::Dynamic;
    wallGravBox.position = {0.0f, 5.0f, 0.0f};
    wallGravBox.linearDamping = 0.0f;
    wallGravBox.gravityOverride = Vec3{10.0f, 0.0f, 0.0f};
    const BodyId idA = world.createBody(wallGravBox);

    RigidBodyDesc normalBox;
    normalBox.type = BodyType::Dynamic;
    normalBox.position = {0.0f, 5.0f, 4.0f};
    normalBox.linearDamping = 0.0f;
    const BodyId idB = world.createBody(normalBox);

    const RigidBodyMotionState initialState = world.getBody(idA)->motionState();

    for (int i = 0; i < 60; ++i) {
        world.fixedStep(1.0f / 60.0f);
    }

    // Body A falls along +X, body B falls along -Y
    EXPECT_TRUE(world.getBody(idA)->position().x > 4.0f);
    EXPECT_NEAR(world.getBody(idA)->position().y, 5.0f, 1e-3f);
    EXPECT_TRUE(world.getBody(idB)->position().y < 1.0f);

    // Restoring motion state snaps body A cleanly back to initial state
    world.getBody(idA)->setMotionState(initialState);
    EXPECT_NEAR(world.getBody(idA)->position().x, 0.0f, 1e-5f);
    EXPECT_NEAR(world.getBody(idA)->linearVelocity().x, 0.0f, 1e-5f);

    // Raycast ignoreBodyId skips body A and hits body B behind it
    world.getBody(idB)->setPosition({0.0f, 5.0f, 4.0f});
    world.fixedStep(1.0f / 60.0f);
    RaycastHit hit;
    EXPECT_TRUE(world.raycast(Ray({0.0f, 5.0f, -2.0f}, {0.0f, 0.0f, 1.0f}, 20.0f), hit, LAYER_ALL, false, idA));
    EXPECT_EQ(hit.bodyId, idB);
}



