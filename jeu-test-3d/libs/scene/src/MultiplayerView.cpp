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

PlayerInputCmd makePlayerInputCmd(
    const FrameInput& input,
    const Camera& camera,
    std::uint32_t tick,
    WeaponType weapon
) noexcept {
    PlayerInputCmd cmd;
    cmd.tick = tick;
    cmd.moveForward = input.moveForward;
    cmd.moveRight = input.moveRight;
    cmd.yaw = camera.yaw();
    cmd.pitch = camera.pitch();
    cmd.weapon = weapon;

    std::uint16_t b = 0;
    if (input.sprint)                        b |= BTN_SPRINT;
    if (input.jumpPressed)                   b |= BTN_JUMP;
    if (input.shootPressed || input.shootHeld) b |= BTN_SHOOT;
    if (input.raycastPushPressed)            b |= BTN_RAYCAST_PUSH;
    if (input.explodePressed)                b |= BTN_EXPLODE;
    if (input.gravityShiftPressed)           b |= BTN_GRAVITY_SHIFT;
    if (input.gravityResetPressed)           b |= BTN_GRAVITY_RESET;
    if (input.gravityVortexPressed)          b |= BTN_GRAVITY_VORTEX;
    if (input.invertGlobalGravityPressed)    b |= BTN_INVERT_GLOBAL;
    if (input.toggleGravityPressed)          b |= BTN_TOGGLE_LOW_G;
    if (input.grappleHeld)                   b |= BTN_GRAPPLE;
    if (input.dashPressed)                   b |= BTN_AIR_DASH;
    if (input.meleePressed)                  b |= BTN_MELEE;
    if (input.killstreakPressed)             b |= BTN_KILLSTREAK;
    if (input.jumpHeld)                      b |= BTN_GLIDE;
    cmd.buttons = b;
    return cmd;
}

void MultiplayerView::setMap(const MapData& map) {
    m_map = map;
    m_lasers.clear();
    m_explosions.clear();
    m_killfeed.clear();
    m_hitmarkerTimer = 0.0f;
    m_hitmarkerIsKill = false;
    m_hitmarkerIsHeadshot = false;
    m_camInitialized = false;
    m_wasAlive = true;
}

void MultiplayerView::pushEvents(const std::vector<SimEvent>& events, PlayerId localPlayerId) {
    for (const auto& ev : events) {
        if (ev.type == SimEventType::Laser) {
            m_lasers.push_back({ev.start, ev.end, toColor4(ev.color), 0.24f});
        } else if (ev.type == SimEventType::Explosion) {
            m_explosions.push_back({ev.start, ev.radius, 0.35f});
        } else if (ev.type == SimEventType::HitConfirm) {
            if (ev.actorId == localPlayerId) {
                const bool isHs = (ev.text == "HS");
                m_hitmarkerTimer = (ev.flag || isHs) ? 0.36f : 0.18f;
                m_hitmarkerIsKill = ev.flag;
                m_hitmarkerIsHeadshot = isHs;
            }
        } else if (ev.type == SimEventType::KillFeed && !ev.text.empty()) {
            m_killfeed.push_back({ev.text, toColor4(ev.color), 6.0f});
            while (m_killfeed.size() > 5) {
                m_killfeed.pop_front();
            }
        } else if (ev.type == SimEventType::Teleport) {
            m_explosions.push_back({ev.start, 2.0f, 0.25f});
            m_explosions.push_back({ev.end, 2.4f, 0.30f});
            if (ev.actorId == localPlayerId && ev.flag) {
                m_hasPendingTeleportYaw = true;
                m_pendingTeleportYaw = ev.radius;
            }
        }
    }
}

void MultiplayerView::updateEffects(float dt) {
    m_time += dt;
    m_hitmarkerTimer = std::max(0.0f, m_hitmarkerTimer - dt);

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
    for (auto it = m_killfeed.begin(); it != m_killfeed.end(); ) {
        it->timeLeft -= dt;
        if (it->timeLeft <= 0.0f) it = m_killfeed.erase(it);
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

    if (m_hasPendingTeleportYaw) {
        m_smoothedPos = targetPos;
        camera.setAngles(m_pendingTeleportYaw, camera.pitch());
        m_hasPendingTeleportYaw = false;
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

    if (m_hasPendingTeleportYaw) {
        camera.setAngles(m_pendingTeleportYaw, camera.pitch());
        m_hasPendingTeleportYaw = false;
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
    int height,
    bool suppressCrosshair
) {
    renderer.beginFrame(width, height, camera);
    renderer.setWireframe(false);

    // 1. Static map geometry
    if (m_map.hasGroundPlane) {
        renderer.drawGround(m_map.groundY, 260.0f, toColor4(m_map.groundColor));
    }

    for (const MapBlock& b : m_map.blocks) {
        if (b.bodyType != BodyType::Static || b.isDestructible) continue;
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

    // 3. Remote players + Grappling Hook cables (all players) + Oddball carrier halo
    std::vector<DebugLine> lines;
    for (const auto& p : currSnap.players) {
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

        const Quat lookRot = (gBasis * Quat::fromAxisAngle(Vec3::unitY(), -yaw) * Quat::fromAxisAngle(Vec3::unitX(), pitch)).normalized();
        const Vec3 up = gBasis.rotate(Vec3::unitY()).normalized();
        const Vec3 right = lookRot.rotate({1.0f, 0.0f, 0.0f});
        const Vec3 fwd = lookRot.rotate({0.0f, 0.0f, -1.0f});

        // Grappling Hook taut glowing cable (visible for local AND remote players!)
        if (p.alive && p.grappleActive) {
            const Vec3 cableOrigin = (p.id == localPlayerId)
                ? (camera.position() - camera.gravityUp() * 0.24f + camera.right() * 0.28f + camera.forward() * 0.35f)
                : (pos + up * 0.40f + right * 0.28f);
            const Color4 cableCol{0.25f, 0.96f, 1.0f, 1.0f};
            const Color4 coreCol{1.0f, 0.92f, 0.35f, 1.0f};
            lines.push_back({cableOrigin, p.grappleAnchor, cableCol});
            lines.push_back({cableOrigin + up * 0.025f, p.grappleAnchor, coreCol});
            // Anchor cross star
            const float s = 0.28f;
            lines.push_back({p.grappleAnchor - Vec3{s, 0, 0}, p.grappleAnchor + Vec3{s, 0, 0}, coreCol});
            lines.push_back({p.grappleAnchor - Vec3{0, s, 0}, p.grappleAnchor + Vec3{0, s, 0}, coreCol});
            lines.push_back({p.grappleAnchor - Vec3{0, 0, s}, p.grappleAnchor + Vec3{0, 0, s}, coreCol});
        }

        if (p.id == localPlayerId) {
            // Subtle first-person wing-tip airflow lines when gliding!
            if (p.alive && p.gliding) {
                const Vec3 wingCenter = camera.position() + camera.gravityUp() * 0.48f + camera.forward() * 0.75f;
                const Vec3 wingL = wingCenter - camera.right() * 1.15f - camera.forward() * 0.30f;
                const Vec3 wingR = wingCenter + camera.right() * 1.15f - camera.forward() * 0.30f;
                const Color4 glideCol{0.28f, 0.94f, 1.0f, 0.90f};
                lines.push_back({wingCenter, wingL, glideCol});
                lines.push_back({wingCenter, wingR, glideCol});
                lines.push_back({wingL, wingL - camera.forward() * 1.6f, {0.85f, 0.98f, 1.0f, 0.55f}});
                lines.push_back({wingR, wingR - camera.forward() * 1.6f, {0.85f, 0.98f, 1.0f, 0.55f}});
            }
            continue;
        }

        Color4 primaryCol = toColor4(p.color);
        Color4 armorDark  {0.11f, 0.14f, 0.20f, 1.0f};
        Color4 armorLight {primaryCol.r * 0.65f + 0.30f, primaryCol.g * 0.65f + 0.30f, primaryCol.b * 0.65f + 0.30f, 1.0f};
        Color4 visorCol   = p.isBot ? Color4{1.00f, 0.24f, 0.18f, 1.0f} : Color4{0.22f, 0.96f, 1.00f, 1.0f};
        if (!p.alive) {
            primaryCol = {0.32f, 0.34f, 0.38f, 1.0f};
            armorLight = {0.40f, 0.42f, 0.46f, 1.0f};
            visorCol   = {0.15f, 0.16f, 0.18f, 1.0f};
        }

        // Stylized Sci-Fi Humanoid Soldier Model (distinct silhouette: helmet + visor + shoulders + torso + animated legs + 3D weapon!)
        const Quat bodyYawRot = (gBasis * Quat::fromAxisAngle(Vec3::unitY(), -yaw)).normalized();
        const Quat rootRot = p.alive ? bodyYawRot : (bodyYawRot * Quat::fromAxisAngle(Vec3::unitX(), -HALF_PI)).normalized();
        const Vec3 rootPos = p.alive ? pos : (pos - up * 0.65f);

        auto drawPart = [&](const Vec3& localPos, const Vec3& halfExt, const Color4& col, const Quat& extraRot = Quat::identity()) {
            const Vec3 worldP = rootPos + rootRot.rotate(localPos);
            const Quat worldQ = (rootRot * extraRot).normalized();
            renderer.drawBox(Transform(worldP, worldQ), halfExt, col, false);
        };

        // Procedural leg stride animation based on horizontal speed
        const Vec3 horizVel = p.velocity - up * dot(p.velocity, up);
        const float strideAmp = p.alive ? clamp(horizVel.length() / 7.5f, 0.0f, 1.0f) * 0.55f : 0.0f;
        const float stride = std::sin(m_time * 11.0f + static_cast<float>(p.id) * 1.9f) * strideAmp;
        const Quat legRotL = Quat::fromAxisAngle(Vec3::unitX(),  stride);
        const Quat legRotR = Quat::fromAxisAngle(Vec3::unitX(), -stride);

        // 1. Two distinct legs + dark armored boots
        drawPart({-0.17f, -0.56f, 0.0f}, {0.11f, 0.34f, 0.12f}, armorDark, legRotL);
        drawPart({ 0.17f, -0.56f, 0.0f}, {0.11f, 0.34f, 0.12f}, armorDark, legRotR);
        drawPart({-0.17f, -0.92f, -0.04f}, {0.12f, 0.10f, 0.18f}, primaryCol, legRotL);
        drawPart({ 0.17f, -0.92f, -0.04f}, {0.12f, 0.10f, 0.18f}, primaryCol, legRotR);

        // 2. Pelvis / Belt + Armored Chest Torso + Chest Plate + Back Jetpack
        drawPart({0.0f, -0.18f,  0.0f},  {0.26f, 0.12f, 0.18f}, armorDark);
        drawPart({0.0f,  0.18f,  0.0f},  {0.31f, 0.28f, 0.20f}, primaryCol);
        drawPart({0.0f,  0.22f, -0.17f}, {0.22f, 0.16f, 0.06f}, armorLight); // Chest core plate
        drawPart({0.0f,  0.20f,  0.22f}, {0.21f, 0.22f, 0.11f}, armorDark);  // Back jetpack
        drawPart({-0.10f, 0.06f, 0.30f}, {0.05f, 0.07f, 0.04f}, visorCol);   // Left thruster glow
        drawPart({ 0.10f, 0.06f, 0.30f}, {0.05f, 0.07f, 0.04f}, visorCol);   // Right thruster glow

        // 3. Broad Shoulder Pauldrons + Left & Right Arms (unmistakable player silhouette!)
        drawPart({-0.42f, 0.36f, 0.0f},  {0.14f, 0.13f, 0.15f}, armorLight);
        drawPart({ 0.42f, 0.36f, 0.0f},  {0.14f, 0.13f, 0.15f}, armorLight);
        drawPart({-0.44f, 0.08f, -0.08f}, {0.09f, 0.24f, 0.10f}, armorDark, Quat::fromAxisAngle(Vec3::unitX(), 0.35f));
        drawPart({ 0.44f, 0.14f, -0.22f}, {0.09f, 0.10f, 0.24f}, armorDark);

        // 4. Helmet Sphere + Glowing Visor + Crest (rotates with pitch & yaw!)
        const Vec3 headPos = rootPos + rootRot.rotate({0.0f, 0.72f, 0.0f});
        const Quat headRot = p.alive ? lookRot : rootRot;
        renderer.drawSphere(Transform(headPos, headRot), 0.25f, primaryCol, false);
        const Vec3 visorPos = headPos + headRot.rotate({0.0f, 0.02f, -0.20f});
        renderer.drawBox(Transform(visorPos, headRot), {0.19f, 0.08f, 0.09f}, visorCol, false);
        renderer.drawBox(Transform(headPos + headRot.rotate({0.0f, 0.24f, 0.02f}), headRot), {0.05f, 0.08f, 0.18f}, armorLight, false);

        // 5. Held 3D Weapon pointing along aim direction!
        if (p.alive) {
            const Vec3 gunPos = rootPos + rootRot.rotate({0.42f, 0.20f, -0.52f});
            if (p.weapon == WeaponType::RocketLauncher) {
                renderer.drawBox(Transform(gunPos, lookRot), {0.12f, 0.12f, 0.48f}, {0.95f, 0.48f, 0.14f, 1.0f}, false);
            } else if (p.weapon == WeaponType::GravityDisruptor) {
                renderer.drawBox(Transform(gunPos, lookRot), {0.10f, 0.11f, 0.40f}, {0.72f, 0.30f, 0.98f, 1.0f}, false);
            } else if (currSnap.activeMutator == RoundMutator::SniperMode) {
                // Sleek long-barrel Sniper Rifle + top optic scope!
                renderer.drawBox(Transform(gunPos + fwd * 0.22f, lookRot), {0.06f, 0.08f, 0.68f}, {0.95f, 0.80f, 0.24f, 1.0f}, false);
                renderer.drawBox(Transform(gunPos + up * 0.13f, lookRot), {0.05f, 0.05f, 0.22f}, {0.14f, 0.18f, 0.24f, 1.0f}, false);
            } else {
                renderer.drawBox(Transform(gunPos, lookRot), {0.07f, 0.09f, 0.42f}, {0.18f, 0.86f, 0.98f, 1.0f}, false);
            }
        }

        if (p.alive) {
            lines.push_back({visorPos, visorPos + fwd * 1.4f, {visorCol.r, visorCol.g, visorCol.b, 0.85f}});

            // Deployed 3D Energy Glider (Planeur) delta wings above gliding remote players!
            if (p.gliding) {
                const Quat wingRot = (gBasis * Quat::fromAxisAngle(Vec3::unitY(), -yaw)).normalized();
                const Vec3 wingPos = pos + up * 1.45f;
                const Vec3 wRight = wingRot.rotate({1.0f, 0.0f, 0.0f});
                const Vec3 wFwd = wingRot.rotate({0.0f, 0.0f, -1.0f});
                renderer.drawBox(Transform(wingPos, wingRot), {1.65f, 0.06f, 0.58f}, {0.22f, 0.90f, 1.0f, 0.85f}, true);
                const Vec3 tipL = wingPos - wRight * 1.65f - wFwd * 0.35f;
                const Vec3 tipR = wingPos + wRight * 1.65f - wFwd * 0.35f;
                lines.push_back({wingPos + wFwd * 0.65f, tipL, {1.0f, 0.92f, 0.35f, 0.95f}});
                lines.push_back({wingPos + wFwd * 0.65f, tipR, {1.0f, 0.92f, 0.35f, 0.95f}});
                lines.push_back({tipL, tipL - wFwd * 2.2f, {0.45f, 0.96f, 1.0f, 0.70f}});
                lines.push_back({tipR, tipR - wFwd * 2.2f, {0.45f, 0.96f, 1.0f, 0.70f}});
            }

            // Killstreak Overdrive / Upgraded Weapon fiery golden aura around remote player!
            if (p.weaponUpgraded || p.overdriveTimer > 0.0f) {
                const Color4 auraCol = (p.overdriveTimer > 0.0f)
                    ? Color4{1.0f, 0.45f, 0.10f, 0.95f}
                    : Color4{1.0f, 0.84f, 0.18f, 0.88f};
                const int segs = 16;
                const float rAura = 0.72f + 0.08f * std::sin(m_time * 7.5f);
                Vec3 t1, t2;
                computeBasis(up, t1, t2);
                for (int i = 0; i < segs; ++i) {
                    const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI + m_time * 3.0f;
                    const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI + m_time * 3.0f;
                    lines.push_back({
                        pos - up * 0.2f + (t1 * std::cos(a0) + t2 * std::sin(a0)) * rAura,
                        pos - up * 0.2f + (t1 * std::cos(a1) + t2 * std::sin(a1)) * rAura,
                        auraCol
                    });
                }
            }
        }

        // Oddball (Patate Chaude) carrier golden beacon sphere + halo ring!
        if (p.alive && currSnap.oddballCarrierId == p.id) {
            const Vec3 orbPos = pos + up * 1.48f;
            const Color4 orbCol = currSnap.oddballHeavyPhase
                ? Color4{1.0f, 0.42f, 0.12f, 1.0f}
                : Color4{1.0f, 0.90f, 0.18f, 1.0f};
            renderer.drawSphere(Transform(orbPos), 0.32f, orbCol, false);
            const int segs = 16;
            const float haloR = 0.85f + 0.12f * std::sin(m_time * 6.0f);
            Vec3 t1, t2;
            computeBasis(up, t1, t2);
            for (int i = 0; i < segs; ++i) {
                const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI + m_time * 2.0f;
                const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI + m_time * 2.0f;
                lines.push_back({
                    pos + (t1 * std::cos(a0) + t2 * std::sin(a0)) * haloR,
                    pos + (t1 * std::cos(a1) + t2 * std::sin(a1)) * haloR,
                    orbCol
                });
            }
        }
    }

    // 4. Translucent utility zones, teleporters, power-ups & gravity zones
    for (const MapUtilityZone& u : m_map.utilityZones) {
        renderer.drawBox(Transform(u.position), u.halfExtents, toColor4(u.color), true);
    }

    // 4b. Momentum-preserving Teleporter Portals (animated rings + exit direction arrow!)
    for (const MapTeleporter& tp : m_map.teleporters) {
        const Quat q = eulerDegToQuat(tp.rotationDeg);
        const Vec3 exitDir = q.rotate({0.0f, 0.0f, 1.0f}).normalized();
        const Vec3 right = q.rotate({1.0f, 0.0f, 0.0f}).normalized();
        const Vec3 up = q.rotate({0.0f, 1.0f, 0.0f}).normalized();
        const Color4 c = toColor4(tp.color);
        const Color4 coreCol{c.r, c.g, c.b, 0.24f};

        renderer.drawBox(Transform(tp.position, q), {tp.radius * 0.85f, tp.radius * 0.85f, 0.08f}, coreCol, true);

        const int segs = 24;
        const float rOuter = tp.radius;
        const float rInner = tp.radius * (0.68f + 0.08f * std::sin(m_time * 4.5f + static_cast<float>(tp.id)));
        for (int i = 0; i < segs; ++i) {
            const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI + m_time * 1.4f;
            const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI + m_time * 1.4f;
            lines.push_back({
                tp.position + (right * std::cos(a0) + up * std::sin(a0)) * rOuter,
                tp.position + (right * std::cos(a1) + up * std::sin(a1)) * rOuter,
                {c.r, c.g, c.b, 0.98f}
            });
            lines.push_back({
                tp.position + (right * std::cos(-a0) + up * std::sin(-a0)) * rInner,
                tp.position + (right * std::cos(-a1) + up * std::sin(-a1)) * rInner,
                {1.0f, 1.0f, 1.0f, 0.80f}
            });
        }
        const Vec3 tip = tp.position + exitDir * (tp.radius + 1.15f);
        lines.push_back({tp.position, tip, {1.0f, 0.96f, 0.45f, 0.95f}});
        lines.push_back({tip, tip - exitDir * 0.42f + right * 0.30f, {1.0f, 0.96f, 0.45f, 0.95f}});
        lines.push_back({tip, tip - exitDir * 0.42f - right * 0.30f, {1.0f, 0.96f, 0.45f, 0.95f}});
    }

    // 4c. Server-managed Power-up Pickups (floating animated 3D icons)
    for (const PowerupNetState& pu : currSnap.powerups) {
        const Vec3 padPos = pu.position - Vec3{0.0f, 0.85f, 0.0f};
        renderer.drawBox(Transform(padPos), {0.65f, 0.06f, 0.65f}, {0.30f, 0.36f, 0.44f, 0.65f}, true);
        if (!pu.available) {
            const int segs = 12;
            for (int i = 0; i < segs; ++i) {
                const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI;
                const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI;
                lines.push_back({
                    padPos + Vec3{std::cos(a0) * 0.55f, 0.12f, std::sin(a0) * 0.55f},
                    padPos + Vec3{std::cos(a1) * 0.55f, 0.12f, std::sin(a1) * 0.55f},
                    {0.65f, 0.72f, 0.80f, 0.55f}
                });
            }
            continue;
        }

        const float bob = 0.22f * std::sin(m_time * 3.2f + static_cast<float>(pu.id) * 1.7f);
        const Vec3 iconPos = pu.position + Vec3{0.0f, bob, 0.0f};
        const Quat spin = Quat::fromAxisAngle(Vec3::unitY(), m_time * 2.2f + static_cast<float>(pu.id));

        if (pu.activeType == PowerupType::Heal) {
            const Color4 col{0.16f, 0.95f, 0.46f, 1.0f};
            renderer.drawBox(Transform(iconPos, spin), {0.42f, 0.14f, 0.14f}, col, false);
            renderer.drawBox(Transform(iconPos, spin), {0.14f, 0.42f, 0.14f}, col, false);
        } else if (pu.activeType == PowerupType::SpeedBoost) {
            const Color4 col{0.18f, 0.90f, 1.00f, 1.0f};
            const Quat tilt = (spin * Quat::fromEulerXYZ(0.78f, 0.0f, 0.78f)).normalized();
            renderer.drawBox(Transform(iconPos, tilt), {0.32f, 0.32f, 0.32f}, col, false);
        } else {
            const Color4 col{1.00f, 0.84f, 0.16f, 1.0f};
            renderer.drawSphere(Transform(iconPos), 0.36f, col, false);
            const int segs = 16;
            for (int i = 0; i < segs; ++i) {
                const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI + m_time * 2.5f;
                const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI + m_time * 2.5f;
                lines.push_back({
                    iconPos + Vec3{std::cos(a0) * 0.56f, 0.0f, std::sin(a0) * 0.56f},
                    iconPos + Vec3{std::cos(a1) * 0.56f, 0.0f, std::sin(a1) * 0.56f},
                    col
                });
            }
        }
    }

    for (const auto& z : currSnap.gravityZones) {
        Color4 col = toColor4(z.color);
        if (z.maxLifetime > 0.0f) {
            col.a *= clamp(z.lifetime / z.maxLifetime, 0.2f, 1.0f);
        }
        if (z.isSphere) {
            if (z.mode == GravityZoneMode::Radial) {
                // Dark singularity core inside translucent gravity well
                renderer.drawSphere(z.transform, 0.62f, {0.06f, 0.02f, 0.14f, 1.0f}, false);
            }
            renderer.drawSphere(z.transform, z.radius, col, true);
        } else {
            renderer.drawBox(z.transform, z.halfExtents, col, true);
        }

        if (z.isSphere) {
            const float phase = std::fmod(m_time * 1.8f, 1.0f);
            const float r = z.radius * (z.mode == GravityZoneMode::Radial ? (1.0f - phase * 0.80f) : (0.75f + 0.12f * std::sin(m_time * 2.5f)));
            const Color4 c = (z.mode == GravityZoneMode::Radial)
                ? Color4{0.72f, 0.32f, 1.0f, 0.95f}
                : Color4{0.45f, 0.88f, 1.0f, 0.85f};
            const int segs = 24;
            for (int i = 0; i < segs; ++i) {
                const float a0 = (static_cast<float>(i) / segs) * 2.0f * PI + m_time * 1.6f;
                const float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * PI + m_time * 1.6f;
                lines.push_back({
                    z.transform.position + Vec3{std::cos(a0) * r, 0.0f, std::sin(a0) * r},
                    z.transform.position + Vec3{std::cos(a1) * r, 0.0f, std::sin(a1) * r},
                    c
                });
                if (z.mode == GravityZoneMode::Radial) {
                    const float b0 = -a0;
                    const float b1 = -a1;
                    lines.push_back({
                        z.transform.position + Vec3{std::cos(b0) * r * 0.7f, std::sin(b0) * r * 0.7f, 0.0f},
                        z.transform.position + Vec3{std::cos(b1) * r * 0.7f, std::sin(b1) * r * 0.7f, 0.0f},
                        {0.25f, 0.90f, 1.0f, 0.90f}
                    });
                }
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
    if (!suppressCrosshair) {
        const float hmAlpha = clamp(m_hitmarkerTimer / 0.18f, 0.0f, 1.0f);
        renderer.drawCrosshair(width, height, false, hmAlpha, m_hitmarkerIsKill || m_hitmarkerIsHeadshot);
    }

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

