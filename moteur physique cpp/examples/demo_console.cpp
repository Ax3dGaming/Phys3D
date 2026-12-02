#include "phys3d/phys3d.hpp"
#include <iomanip>
#include <iostream>

int main() {
    using namespace phys3d;

    PhysicsWorld world;

    // 1. Static ground plane at y = 0
    RigidBodyDesc groundDesc;
    groundDesc.type = BodyType::Static;
    groundDesc.collider = Collider::makePlane(Vec3::unitY(), 0.0f);
    groundDesc.material = Material{0.3f, 0.7f, 0.5f};
    const BodyId groundId = world.createBody(groundDesc);

    // 2. Trigger zone near the ground
    RigidBodyDesc zoneDesc;
    zoneDesc.type = BodyType::Static;
    zoneDesc.position = {0.0f, 1.5f, 0.0f};
    zoneDesc.collider = Collider::makeBox({2.0f, 1.0f, 2.0f});
    zoneDesc.isTrigger = true;
    const BodyId zoneId = world.createBody(zoneDesc);

    // 3. Dynamic box falling from height
    RigidBodyDesc boxDesc;
    boxDesc.type = BodyType::Dynamic;
    boxDesc.position = {0.0f, 6.0f, 0.0f};
    boxDesc.orientation = Quat::fromEulerXYZ(0.2f, 0.4f, 0.1f);
    boxDesc.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
    boxDesc.mass = 2.0f;
    boxDesc.material = Material{0.4f, 0.6f, 0.4f};
    const BodyId boxId = world.createBody(boxDesc);

    // 4. Register callbacks
    CollisionCallbacks callbacks;
    callbacks.onCollisionEnter = [&](const CollisionEvent& ev) {
        std::cout << "[CollisionEnter] body " << ev.bodyA << " <-> body " << ev.bodyB
                  << " (contacts=" << ev.manifold.contactCount << ")\n";
    };
    callbacks.onTriggerEnter = [&](const TriggerEvent& ev) {
        std::cout << "[TriggerEnter] trigger=" << ev.triggerBody
                  << " entered by body=" << ev.otherBody << "\n";
    };
    callbacks.onTriggerExit = [&](const TriggerEvent& ev) {
        std::cout << "[TriggerExit] trigger=" << ev.triggerBody
                  << " exited by body=" << ev.otherBody << "\n";
    };
    world.setCallbacks(callbacks);

    std::cout << "Ground=" << groundId << ", Trigger=" << zoneId << ", Box=" << boxId << "\n";

    // Simulate 2.5 seconds at 60 Hz
    constexpr Scalar dt = 1.0f / 60.0f;
    for (int frame = 0; frame <= 150; ++frame) {
        if (frame % 30 == 0) {
            const RigidBody* box = world.getBody(boxId);
            const Vec3 p = box->position();
            std::cout << std::fixed << std::setprecision(3)
                      << "t=" << (frame * dt) << "s | box pos=("
                      << p.x << ", " << p.y << ", " << p.z << ")"
                      << (box->isSleeping() ? " [SLEEPING]" : "") << "\n";
        }
        world.fixedStep(dt);
    }

    // 5. Raycast downward to locate the box
    RaycastHit hit;
    if (world.raycast(Ray({0.0f, 10.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 20.0f), hit)) {
        std::cout << "[Raycast] Hit body " << hit.bodyId
                  << " at dist=" << hit.distance
                  << " point=(" << hit.point.x << ", " << hit.point.y << ", " << hit.point.z << ")\n";
    }

    return 0;
}

