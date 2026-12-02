#include "scene/MultiplayerView.hpp"

#include <cmath>
#include <unordered_map>

namespace game {

using namespace phys3d;

namespace {

inline Color4 toColor4(const MapColor& c) noexcept {
    return Color4{c.r, c.g, c.b, c.a};
}

const PlayerNetState* findPlayer(const WorldSnapshot& snap, PlayerId id) {
    for (const auto& p : snap.players) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

} // namespace

PlayerInputCmd makePlayerInputCmd(const FrameInput& input, const Camera& camera, std::uint32_t tick) noexcept {
    PlayerInputCmd cmd;
    cmd.tick = tick;
    cmd.moveForward = input.moveForward;
    cmd.moveRight = input.moveRight;
    cmd.yaw = camera.yaw();
    cmd.pitch = camera.pitch();

    std::uint16_t b = 0;
    if (input.sprint)                     b |= BTN_SPRINT;
    if (input.jumpPressed)                b |= BTN_JUMP;
    if (input.shootPressed)               b |= BTN_SHOOT;
    if (input.raycastPushPressed)         b |= BTN_RAYCAST_PUSH;
    if (input.explodePressed)             b |= BTN_EXPLODE;
    if (input.gravityShiftPressed)        b |= BTN_GRAVITY_SHIFT;
    if (input.gravityResetPressed)        b |= BTN_GRAVITY_RESET;
    if (input.gravityVortexPressed)       b |= BTN_GRAVITY_VORTEX;
    if (input.invertGlobalGravityPressed) b |= BTN_INVERT_GLOBAL;
    if (input.toggleGravityPressed)       b |= BTN_TOGGLE_LOW_G;
    cmd.buttons = b;
    return cmd;
}

void MultiplayerView::setMap(const MapData& map) {
    m_map = map;
    m_lasers.clear();
    m_explosions.clear();
    m_camInitialized = false;
    m_wasAlive = true;
}

void MultiplayerView::pushEvents(const std::vector<SimEvent>& events) {
    for (const auto& ev : events) {
        if (ev.type == SimEventType::Laser) {
            m_lasers.push_back({ev.start, ev.end, toColor4(ev.color), 0.24f});
        } else if (ev.type == SimEventType::Explosion) {
            m_explosions.push_back({ev.start, ev.radius, 0.35f});
        }
    }
}

void MultiplayerView::updateEffects(float dt) {
    m_time += dt;
    for (auto it = m_lasers.begin(); it != m_lasers.end(); ) {
        it->timeLeft -= dt;
        if (it->timeLeft <= 0.0f) it = m_lasers.erase(it);
        else ++it;
    }
    for (auto it = m_explosions.begin(); it != m_explosions.end(); ) {
        it->timeLeft -= dt;
        if (it->timeLeft <= 0.0f) it = m_explosions.erase(it);
        else ++it;
    }
}

void MultiplayerView::syncLocalCamera(
    Camera& camera,
    const WorldSnapshot& prevSnap,
    const WorldSnapshot& currSnap,
    float alpha,
    PlayerId localPlayerId,
    float frameDt
) {
    const PlayerNetState* curr = findPlayer(currSnap, localPlayerId);
    if (!curr) return;

    const PlayerNetState* prev = findPlayer(prevSnap, localPlayerId);
    const Vec3 targetPos = prev ? Vec3::lerp(prev->position, curr->position, alpha) : curr->position;

    if (!m_camInitialized || (!m_wasAlive && curr->alive)) {
        m_smoothedPos = targetPos;
        camera.setTargetGravityBasis(curr->gravityBasis, true);
        camera.resetAngles(curr->yaw, curr->pitch);
        m_camInitialized = true;
    } else {
        // Snap if teleported (respawn), otherwise gently smooth small network jitter
        if (distance(m_smoothedPos, targetPos) > 4.0f) {
            m_smoothedPos = targetPos;
        } else {
            const float smooth = clamp(1.0f - std::exp(-28.0f * frameDt), 0.0f, 1.0f);
            m_smoothedPos = Vec3::lerp(m_smoothedPos, targetPos, smooth);
        }
        camera.setTargetGravityBasis(curr->gravityBasis, false);
    }

    m_wasAlive = curr->alive;
    camera.updateBasis(frameDt);
    camera.setPosition(m_smoothedPos + camera.gravityUp() * 0.72f);
}

void MultiplayerView::syncPredictedCamera(
    Camera& camera,
    const Vec3& predictedPos,
    const Quat& predictedBasis,
    const WorldSnapshot& latestSnap,
    PlayerId localPlayerId,
    float frameDt
) {
    const PlayerNetState* curr = findPlayer(latestSnap, localPlayerId);
    if (curr && (!m_camInitialized || (!m_wasAlive && curr->alive))) {
        camera.setTargetGravityBasis(predictedBasis, true);
        camera.resetAngles(curr->yaw, curr->pitch);
        m_camInitialized = true;
    } else {
        camera.setTargetGravityBasis(predictedBasis, false);
    }

    if (curr) {
        m_wasAlive = curr->alive;
    }
    m_smoothedPos = predictedPos;
    camera.updateBasis(frameDt);
    camera.setPosition(predictedPos + camera.gravityUp() * 0.72f);
}

void MultiplayerView::render(
    Renderer& renderer,
    const Camera& camera,
    const WorldSnapshot& prevSnap,
    const WorldSnapshot& currSnap,
    float alpha,
    PlayerId localPlayerId,
    int width,
    int height
) {
    renderer.beginFrame(width, height, camera);
    renderer.setWireframe(false);

    // 1. Static map geometry
    if (m_map.hasGroundPlane) {
        renderer.drawGround(m_map.groundY, 180.0f, toColor4(m_map.groundColor));
    }

    for (const MapBlock& b : m_map.blocks) {
        if (b.bodyType != BodyType::Static) continue;
        const Transform tf(b.position, eulerDegToQuat(b.rotationDeg));
        const Color4 col = toColor4(b.color);
        if (b.shape == ShapeType::Sphere) {
            renderer.drawSphere(tf, b.radius, col, false);
        } else if (b.shape == ShapeType::Capsule) {
            renderer.drawCapsule(tf, b.radius, b.halfHeight, col, false);
        } else {
            renderer.drawBox(tf, b.halfExtents, col, false);
        }
    }

    // 2. Dynamic & kinematic bodies from interpolated snapshot
    std::unordered_map<NetEntityId, const DynamicBodyNetState*> prevBodies;
    prevBodies.reserve(prevSnap.bodies.size());
    for (const auto& b : prevSnap.bodies) {
        prevBodies[b.netId] = &b;
    }

    for (const auto& b : currSnap.bodies) {
        Transform tf = b.transform;
        auto it = prevBodies.find(b.netId);
        if (it != prevBodies.end()) {
            tf.position = Vec3::lerp(it->second->transform.position, b.transform.position, alpha);
            tf.orientation = Quat::slerp(it->second->transform.orientation, b.transform.orientation, alpha);
        }
        const Color4 col = toColor4(b.color);
        if (b.shape == ShapeType::Sphere) {
            renderer.drawSphere(tf, b.radius, col, false);
        } else if (b.shape == ShapeType::Capsule) {
            renderer.drawCapsule(tf, b.radius, b.halfHeight, col, false);
        } else {
            renderer.drawBox(tf, b.halfExtents, col, false);
        }
    }

    // 3. Remote players (capsules aligned with their gravity + visor showing look direction!)
    std::vector<DebugLine> lines;
    for (const auto& p : currSnap.players) {
        if (p.id == localPlayerId) continue;

        Vec3 pos = p.position;
        Quat gBasis = p.gravityBasis;
        float yaw = p.yaw;
        float pitch = p.pitch;
        if (const PlayerNetState* prev = findPlayer(prevSnap, p.id)) {
            pos = Vec3::lerp(prev->position, p.position, alpha);
            gBasis = Quat::slerp(prev->gravityBasis, p.gravityBasis, alpha);
            yaw = prev->yaw + (p.yaw - prev->yaw) * alpha;
            pitch = prev->pitch + (p.pitch - prev->pitch) * alpha;
        }

        Color4 bodyCol = toColor4(p.color);
        if (!p.alive) {
            bodyCol = {0.35f, 0.35f, 0.38f, 1.0f};
        }

        // Capsule body
        renderer.drawCapsule(Transform(pos, gBasis), 0.42f, 0.65f, bodyCol, false);

        // Visor / weapon indicator pointing where this remote player is aiming
        const Quat lookRot = (gBasis * Quat::fromAxisAngle(Vec3::unitY(), -yaw) * Quat::fromAxisAngle(Vec3::unitX(), pitch)).normalized();
        const Vec3 up = gBasis.rotate(Vec3::unitY()).normalized();
        const Vec3 fwd = lookRot.rotate({0.0f, 0.0f, -1.0f});
        const Vec3 eyePos = pos + up * 0.68f;
        const Vec3 visorPos = eyePos + fwd * 0.34f;
        renderer.drawBox(Transform(visorPos, lookRot), {0.22f, 0.11f, 0.16f}, {0.10f, 0.14f, 0.20f, 1.0f}, false);

        if (p.alive) {
            lines.push_back({visorPos, visorPos + fwd * 1.4f, {bodyCol.r, bodyCol.g, bodyCol.b, 0.9f}});
        }
    }

    // 4. Translucent utility zones & gravity zones
    for (const MapUtilityZone& u : m_map.utilityZones) {
        renderer.drawBox(Transform(u.position), u.halfExtents, toColor4(u.color), true);
    }

    for (const auto& z : currSnap.gravityZones) {
        Color4 col = toColor4(z.color);
        if (z.maxLifetime > 0.0f) {
            col.a *= clamp(z.lifetime / z.maxLifetime, 0.2f, 1.0f);
        }
        if (z.isSphere) {
            renderer.drawSphere(z.transform, z.radius, col, true);
        } else {
            renderer.drawBox(z.transform, z.halfExtents, col, true);
        }

        if (z.isSphere) {
            const float phase = std::fmod(m_time * 1.4f, 1.0f);
            const float r = z.radius * (z.mode == GravityZoneMode::Radial ? (1.0f - phase * 0.75f) : (0.75f + 0.12f * std::sin(m_time * 2.5f)));
            const Color4 c{0.45f, 0.88f, 1.0f, 0.85f};
            const int segs = 24;
            for (int i = 0; i < segs; ++i) {
                const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI;
                const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI;
                lines.push_back({
                    z.transform.position + Vec3{std::cos(a0) * r, 0.0f, std::sin(a0) * r},
                    z.transform.position + Vec3{std::cos(a1) * r, 0.0f, std::sin(a1) * r},
                    c
                });
            }
        } else if (z.mode == GravityZoneMode::Directional && z.gravity.lengthSq() > 0.1f) {
            const Vec3 dir = z.gravity.normalized();
            Vec3 t1, t2;
            computeBasis(dir, t1, t2);
            const Color4 arrowCol = (dir.y > 0.5f)
                ? Color4{0.35f, 0.85f, 1.0f, 0.85f}
                : Color4{0.82f, 0.45f, 1.0f, 0.85f};
            const float scroll = std::fmod(m_time * 2.2f, 2.0f) - 1.0f;
            for (int k = -1; k <= 1; ++k) {
                const Vec3 base = z.transform.position + t1 * (static_cast<float>(k) * 2.2f) + dir * scroll;
                const Vec3 tip = base + dir * 2.2f;
                lines.push_back({base, tip, arrowCol});
                lines.push_back({tip, tip - dir * 0.45f + t1 * 0.35f, arrowCol});
                lines.push_back({tip, tip - dir * 0.45f - t1 * 0.35f, arrowCol});
            }
        }
    }

    // 5. Laser & explosion VFX
    for (const auto& l : m_lasers) {
        lines.push_back({l.start, l.end, l.color});
    }
    for (const auto& ex : m_explosions) {
        const float progress = 1.0f - (ex.timeLeft / 0.35f);
        const float r = ex.radius * (0.3f + 0.7f * progress);
        const Color4 c{1.0f, 0.45f, 0.1f, 1.0f - progress};
        const int segs = 20;
        for (int i = 0; i < segs; ++i) {
            const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI;
            const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI;
            lines.push_back({
                ex.center + Vec3{std::cos(a0) * r, 0.0f, std::sin(a0) * r},
                ex.center + Vec3{std::cos(a1) * r, 0.0f, std::sin(a1) * r},
                c
            });
        }
    }

    renderer.drawDebugLines(lines, false);
    renderer.drawCrosshair(width, height, false);

    // 6. Local player HUD (PV + Stamina + Damage/Heal Flash)
    if (const PlayerNetState* local = findPlayer(currSnap, localPlayerId)) {
        HudState hud;
        hud.healthRatio = local->maxHealth > 0.0f ? (local->health / local->maxHealth) : 0.0f;
        hud.staminaRatio = local->maxStamina > 0.0f ? (local->stamina / local->maxStamina) : 0.0f;
        hud.exhausted = local->exhausted;
        hud.alive = local->alive;
        hud.damageFlash = local->damageFlash;
        hud.healFlash = local->healFlash;
        renderer.drawHud(width, height, hud);
    }
}

} // namespace game

