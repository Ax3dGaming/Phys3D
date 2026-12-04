#include "sim/GameSimulation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

namespace game {

using namespace phys3d;

namespace {

const MapColor PLAYER_PALETTE[8] = {
    {0.20f, 0.62f, 0.96f, 1.0f}, // Blue
    {0.94f, 0.28f, 0.28f, 1.0f}, // Crimson
    {0.22f, 0.84f, 0.45f, 1.0f}, // Emerald
    {0.98f, 0.78f, 0.16f, 1.0f}, // Gold
    {0.72f, 0.34f, 0.94f, 1.0f}, // Violet
    {0.96f, 0.52f, 0.16f, 1.0f}, // Orange
    {0.18f, 0.86f, 0.88f, 1.0f}, // Cyan
    {0.94f, 0.36f, 0.74f, 1.0f}  // Magenta
};

const char* BOT_NAMES[4] = {"Bot_Alpha", "Bot_Beta", "Bot_Gamma", "Bot_Delta"};

} // namespace

const char* mutatorDisplayName(RoundMutator m) noexcept {
    switch (m) {
        case RoundMutator::None:            return "Classique";
        case RoundMutator::MoonGravity:     return "Gravite Lunaire (0.3x)";
        case RoundMutator::PeriodicInvert:  return "Inversion toutes les 15s";
        case RoundMutator::SniperMode:      return "Sniper 1-Shot (Lunette)";
        case RoundMutator::Recoil3x:        return "Recul x3";
        case RoundMutator::InfiniteGrapple: return "Grappin Turbo Infini";
    }
    return "Classique";
}

const char* gameModeDisplayName(GameModeType m) noexcept {
    switch (m) {
        case GameModeType::Deathmatch: return "Deathmatch FFA";
        case GameModeType::Oddball:    return "Patate Chaude (Oddball)";
    }
    return "Deathmatch FFA";
}

void GameSimulation::setMatchSettings(const MatchSettings& settings) {
    m_settings = settings;
    if (m_settings.scoreLimit < 1) {
        m_settings.scoreLimit = (m_settings.gameMode == GameModeType::Oddball) ? 45 : 10;
    }
}

void GameSimulation::updateGlobalGravity() {
    const Vec3 base = (m_map.defaultGravity.lengthSq() > EPSILON)
        ? m_map.defaultGravity
        : Vec3{0.0f, -9.81f, 0.0f};
    const bool moon = m_lowGravity || (m_activeMutator == RoundMutator::MoonGravity);
    const float scale = moon ? 0.30f : 1.0f;
    const float sign = m_invertedGravity ? -1.0f : 1.0f;
    m_gravity.setDefaultGravity(base * (scale * sign), &m_world);
}

void GameSimulation::pickRoundMutator(bool isNewRound) {
    if (!m_settings.randomMutators) {
        m_activeMutator = m_settings.initialMutator;
    } else if (!isNewRound && m_settings.initialMutator != RoundMutator::None) {
        m_activeMutator = m_settings.initialMutator;
    } else {
        std::uniform_int_distribution<int> dist(1, 5);
        RoundMutator chosen = static_cast<RoundMutator>(dist(m_rng));
        if (chosen == m_activeMutator) {
            chosen = static_cast<RoundMutator>(((static_cast<int>(chosen)) % 5) + 1);
        }
        m_activeMutator = chosen;
    }

    m_mutatorCountdown = (m_activeMutator == RoundMutator::PeriodicInvert) ? 15.0f : 0.0f;
    updateGlobalGravity();

    if (m_activeMutator != RoundMutator::None) {
        SimEvent ev;
        ev.type = SimEventType::KillFeed;
        ev.color = {0.98f, 0.78f, 0.20f, 1.0f};
        ev.text = std::string("MUTATEUR : ") + mutatorDisplayName(m_activeMutator);
        m_events.push_back(std::move(ev));
        std::cout << "[Mutateur] " << mutatorDisplayName(m_activeMutator) << "\n";
    }
}

void GameSimulation::setupCallbacks() {
    CollisionCallbacks cb;

    cb.onCollisionEnter = [this](const CollisionEvent& ev) {
        // 1. Explosive rocket detonation on any impact (ignore own fresh rocket & sibling rockets from same owner)
        auto checkRocket = [&](BodyId maybeRocket, BodyId other) {
            auto dIt = m_dynamics.find(maybeRocket);
            if (dIt == m_dynamics.end() || !dIt->second.isExplosiveRocket) return;
            auto pIt = m_bodyToPlayer.find(other);
            if (pIt != m_bodyToPlayer.end() && pIt->second == dIt->second.ownerId && dIt->second.lifetime > 7.85f) {
                return;
            }
            auto oIt = m_dynamics.find(other);
            if (oIt != m_dynamics.end() && oIt->second.isExplosiveRocket && oIt->second.ownerId == dIt->second.ownerId) {
                return;
            }
            if (const RigidBody* rb = m_world.getBody(maybeRocket)) {
                m_pendingDetonations.push_back({maybeRocket, rb->position(), dIt->second.ownerId, 5.5f, 55.0f, "Rocket"});
            }
        };
        checkRocket(ev.bodyA, ev.bodyB);
        checkRocket(ev.bodyB, ev.bodyA);

        // 2. Explosive barrel detonation if slammed hard by fast object
        auto checkBarrelSlam = [&](BodyId maybeBarrel, BodyId other) {
            auto dIt = m_dynamics.find(maybeBarrel);
            if (dIt == m_dynamics.end() || !dIt->second.isExplosiveBarrel) return;
            const RigidBody* bA = m_world.getBody(maybeBarrel);
            const RigidBody* bB = m_world.getBody(other);
            if (!bA || !bB) return;
            const float relSpeed = (bA->linearVelocity() - bB->linearVelocity()).length();
            if (relSpeed > 11.5f) {
                PlayerId credit = dIt->second.lastManipulator;
                auto oDyn = m_dynamics.find(other);
                if (oDyn != m_dynamics.end() && oDyn->second.ownerId != INVALID_PLAYER_ID) {
                    credit = oDyn->second.ownerId;
                }
                m_pendingDetonations.push_back({maybeBarrel, bA->position(), credit, 7.2f, 78.0f, "Bidon Explosif"});
            }
        };
        checkBarrelSlam(ev.bodyA, ev.bodyB);
        checkBarrelSlam(ev.bodyB, ev.bodyA);

        // 3. Player hit by bouncy bullet, projectile, or heavy falling crush object!
        auto handlePlayerHit = [&](BodyId playerBodyId, BodyId otherBodyId) {
            auto pIt = m_bodyToPlayer.find(playerBodyId);
            if (pIt == m_bodyToPlayer.end()) return;
            auto recIt = m_players.find(pIt->second);
            if (recIt == m_players.end()) return;

            const RigidBody* pBody = m_world.getBody(playerBodyId);
            const RigidBody* oBody = m_world.getBody(otherBodyId);
            if (!pBody || !oBody || !oBody->isDynamic()) return;

            const float relSpeed = (oBody->linearVelocity() - pBody->linearVelocity()).length();
            auto dynIt = m_dynamics.find(otherBodyId);
            if (dynIt != m_dynamics.end()) {
                if (dynIt->second.isExplosiveRocket || dynIt->second.isOddball) return;

                // Heavy environmental crush kill (e.g. steel spheres / heavy crates falling on gravity inversion!)
                if (oBody->mass() >= 6.0f && relSpeed > 5.5f) {
                    const float crushDmg = clamp((relSpeed - 5.5f) * oBody->mass() * 1.15f, 28.0f, 120.0f);
                    if (crushDmg > recIt->second.pendingImpactDamage) {
                        recIt->second.pendingImpactDamage = crushDmg;
                        PlayerId credit = dynIt->second.lastManipulator;
                        if (credit == INVALID_PLAYER_ID) credit = m_lastGravityChanger;
                        recIt->second.lastAttacker = credit;
                        recIt->second.lastDamageCause = "Ecrasement";
                    }
                    return;
                }
            }

            if (relSpeed > 9.0f) {
                const float effMass = std::min(oBody->mass(), 5.0f);
                const float dmg = clamp((relSpeed - 9.0f) * effMass * 1.2f, 4.0f, 35.0f);
                if (dmg > recIt->second.pendingImpactDamage) {
                    recIt->second.pendingImpactDamage = dmg;
                    recIt->second.lastDamageCause = "Impact";
                }
            }
        };

        handlePlayerHit(ev.bodyA, ev.bodyB);
        handlePlayerHit(ev.bodyB, ev.bodyA);
    };

    cb.onTriggerEnter = [this](const TriggerEvent& ev) {
        auto uIt = m_utilityZones.find(ev.triggerBody);
        if (uIt == m_utilityZones.end()) return;

        if (uIt->second.type == UtilityZoneType::JumpPad) {
            m_pendingJumps.push_back({ev.otherBody, uIt->second.impulse});
            return;
        }

        auto pIt = m_bodyToPlayer.find(ev.otherBody);
        if (pIt == m_bodyToPlayer.end()) return;
        auto recIt = m_players.find(pIt->second);
        if (recIt == m_players.end()) return;

        if (uIt->second.type == UtilityZoneType::Hazard) {
            recIt->second.activeHazards.insert(ev.triggerBody);
        } else if (uIt->second.type == UtilityZoneType::Heal) {
            recIt->second.activeHeals.insert(ev.triggerBody);
        }
    };

    cb.onTriggerExit = [this](const TriggerEvent& ev) {
        auto uIt = m_utilityZones.find(ev.triggerBody);
        if (uIt == m_utilityZones.end()) return;
        auto pIt = m_bodyToPlayer.find(ev.otherBody);
        if (pIt == m_bodyToPlayer.end()) return;
        auto recIt = m_players.find(pIt->second);
        if (recIt == m_players.end()) return;

        if (uIt->second.type == UtilityZoneType::Hazard) {
            recIt->second.activeHazards.erase(ev.triggerBody);
        } else if (uIt->second.type == UtilityZoneType::Heal) {
            recIt->second.activeHeals.erase(ev.triggerBody);
        }
    };

    m_world.setCallbacks(cb);
}

void GameSimulation::spawnOddballOrb(const Vec3& pos, const Vec3& vel) {
    if (m_oddballBodyId != INVALID_BODY_ID) {
        m_dynamics.erase(m_oddballBodyId);
        m_world.destroyBody(m_oddballBodyId);
        m_oddballBodyId = INVALID_BODY_ID;
    }

    RigidBodyDesc d;
    d.type = BodyType::Dynamic;
    d.position = pos;
    d.linearVelocity = vel;
    d.collider = Collider::makeSphere(0.55f);
    d.mass = 2.0f;
    d.gravityScale = 0.45f;
    d.material = Material{0.78f, 0.3f, 0.2f};
    d.allowSleep = false;
    d.filter = {LAYER_DYNAMIC, LAYER_WORLD | LAYER_DYNAMIC};

    const BodyId id = m_world.createBody(d);
    DynamicRecord dr;
    dr.netId = m_nextNetId++;
    dr.bodyId = id;
    dr.shape = ShapeType::Sphere;
    dr.radius = 0.55f;
    dr.baseColor = {1.0f, 0.84f, 0.08f, 1.0f};
    dr.color = dr.baseColor;
    dr.isOddball = true;
    m_dynamics[id] = dr;
    m_oddballBodyId = id;
}

void GameSimulation::dropOddballFrom(PlayerRecord& carrier) {
    if (m_oddballCarrierId != carrier.id) return;
    m_oddballCarrierId = INVALID_PLAYER_ID;
    m_gravity.clearPersonalGravity(carrier.bodyId, &m_world);

    Vec3 dropPos{0.0f, 3.0f, 0.0f};
    if (const RigidBody* b = m_world.getBody(carrier.bodyId)) {
        dropPos = b->position() + carrier.gravityBasis.rotate(Vec3::unitY()) * 0.8f;
    }
    spawnOddballOrb(dropPos, {0.0f, 4.5f, 0.0f});

    SimEvent ev;
    ev.type = SimEventType::KillFeed;
    ev.color = {1.0f, 0.84f, 0.15f, 1.0f};
    ev.text = carrier.name + " a lache l'Orbe Gravitationnel !";
    m_events.push_back(std::move(ev));
}

void GameSimulation::updateOddball(float simDt) {
    if (m_settings.gameMode != GameModeType::Oddball || m_matchOver) return;

    if (m_oddballCarrierId == INVALID_PLAYER_ID) {
        if (m_oddballBodyId == INVALID_BODY_ID) {
            spawnOddballOrb({0.0f, 2.5f, 0.0f});
        }
        const RigidBody* orbBody = m_world.getBody(m_oddballBodyId);
        if (!orbBody) return;

        // Check if any alive player touches the orb to pick it up
        for (auto& [pid, p] : m_players) {
            if (!p.vitals.isAlive()) continue;
            const RigidBody* pb = m_world.getBody(p.bodyId);
            if (!pb) continue;
            if (distanceSq(pb->position(), orbBody->position()) <= 1.75f * 1.75f) {
                m_oddballCarrierId = pid;
                m_oddballPhaseTimer = 0.0f;
                m_oddballHeavyPhase = false;
                m_dynamics.erase(m_oddballBodyId);
                m_world.destroyBody(m_oddballBodyId);
                m_oddballBodyId = INVALID_BODY_ID;

                SimEvent ev;
                ev.type = SimEventType::KillFeed;
                ev.color = {1.0f, 0.84f, 0.12f, 1.0f};
                ev.text = p.name + " porte l'Orbe Instable !";
                m_events.push_back(std::move(ev));
                break;
            }
        }
    } else {
        auto it = m_players.find(m_oddballCarrierId);
        if (it == m_players.end() || !it->second.vitals.isAlive()) {
            if (it != m_players.end()) dropOddballFrom(it->second);
            else {
                m_oddballCarrierId = INVALID_PLAYER_ID;
                spawnOddballOrb({0.0f, 3.0f, 0.0f});
            }
            return;
        }

        PlayerRecord& carrier = it->second;
        // Carrier's gravity alternates every 6s between ultra-floaty (0.24x) and ultra-heavy (2.0x)!
        m_oddballPhaseTimer += simDt;
        if (m_oddballPhaseTimer >= 6.0f) {
            m_oddballPhaseTimer = 0.0f;
            m_oddballHeavyPhase = !m_oddballHeavyPhase;
        }
        const Vec3 baseDir = (m_gravity.defaultGravity().lengthSq() > EPSILON)
            ? m_gravity.defaultGravity().normalized()
            : Vec3{0.0f, -1.0f, 0.0f};
        const float oddMag = m_oddballHeavyPhase ? 20.0f : 2.4f;
        m_gravity.setPersonalGravity(carrier.bodyId, baseDir * oddMag, &m_world);

        // Score +1 point per second held!
        carrier.oddballScoreAccum += simDt;
        while (carrier.oddballScoreAccum >= 1.0f) {
            carrier.oddballScoreAccum -= 1.0f;
            ++carrier.kills;
            if (carrier.kills >= m_settings.scoreLimit) {
                triggerVictory(carrier.id, carrier.name);
                return;
            }
        }
    }
}

void GameSimulation::loadMap(const MapData& map) {
    m_map = map;
    reset(false);
}

void GameSimulation::reset(bool keepClock) {
    struct SavedPlayer {
        PlayerId id;
        std::string name;
        bool isBot;
        MapColor color;
        int kills;
        int deaths;
        std::uint16_t pingMs;
        std::uint32_t lastProcessedInputTick;
    };
    std::vector<SavedPlayer> saved;
    saved.reserve(m_players.size());
    for (const auto& [id, p] : m_players) {
        saved.push_back({p.id, p.name, p.isBot, p.color, p.kills, p.deaths, p.pingMs, p.lastProcessedInputTick});
    }

    m_world.clear();
    m_gravity.clear();
    m_players.clear();
    m_bodyToPlayer.clear();
    m_dynamics.clear();
    m_projectiles.clear();
    m_kinematics.clear();
    m_utilityZones.clear();
    m_gravityZoneColors.clear();
    m_powerups.clear();
    m_teleportCooldowns.clear();
    m_pendingJumps.clear();
    m_pendingDetonations.clear();
    m_events.clear();

    m_nextNetId = 1;
    if (keepClock) {
        ++m_roundId;
        ++m_tick; // Keep server tick strictly monotonic across rounds so LAN clients NEVER drop new-round snapshots!
        m_simTime += FIXED_DT;
    } else {
        m_tick = 0;
        m_roundId = 1;
        m_simTime = 0.0f;
    }
    m_lowGravity = false;
    m_invertedGravity = false;
    m_lastGravityChanger = INVALID_PLAYER_ID;
    m_oddballBodyId = INVALID_BODY_ID;
    m_oddballCarrierId = INVALID_PLAYER_ID;
    m_oddballPhaseTimer = 0.0f;
    m_oddballHeavyPhase = false;
    m_globalGravityCooldown = 0.0f;
    m_matchOver = false;
    m_slowMoTimer = 0.0f;
    m_winnerId = INVALID_PLAYER_ID;
    m_winnerName.clear();
    m_matchRestartTimer = 0.0f;
    m_spawnCursor = 0;

    pickRoundMutator(keepClock);
    setupCallbacks();

    if (m_map.hasGroundPlane) {
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.collider = Collider::makePlane(Vec3::unitY(), m_map.groundY);
        d.material = Material{0.25f, 0.75f, 0.55f};
        d.filter = {LAYER_WORLD, LAYER_ALL};
        m_world.createBody(d);
    }

    for (const MapBlock& mb : m_map.blocks) {
        RigidBodyDesc d;
        d.type = mb.bodyType;
        d.position = mb.position;
        d.orientation = eulerDegToQuat(mb.rotationDeg);
        d.mass = mb.mass;
        d.material = mb.material;
        d.filter = {(mb.bodyType == BodyType::Dynamic) ? LAYER_DYNAMIC : LAYER_WORLD, LAYER_ALL};

        switch (mb.shape) {
            case ShapeType::Sphere:  d.collider = Collider::makeSphere(mb.radius); break;
            case ShapeType::Capsule: d.collider = Collider::makeCapsule(mb.radius, mb.halfHeight); break;
            case ShapeType::Plane:   d.collider = Collider::makePlane(Vec3::unitY(), mb.position.y); break;
            case ShapeType::Box:
            default:                 d.collider = Collider::makeBox(mb.halfExtents); break;
        }

        const BodyId id = m_world.createBody(d);
        // Sync dynamic, kinematic, AND destructible static blocks via NetEntityId (supports Drop-in joiners!)
        if (mb.bodyType != BodyType::Static || mb.isDestructible) {
            DynamicRecord dr;
            dr.netId = m_nextNetId++;
            dr.bodyId = id;
            dr.shape = mb.shape;
            dr.halfExtents = mb.halfExtents;
            dr.radius = mb.radius;
            dr.halfHeight = mb.halfHeight;
            dr.baseColor = mb.color;
            dr.color = mb.color;
            dr.isExplosiveBarrel = mb.isExplosive;
            dr.isDestructible = mb.isDestructible;
            dr.hp = mb.blockHealth > 1.0f ? mb.blockHealth : 50.0f;
            dr.maxHp = dr.hp;
            m_dynamics[id] = dr;
        }
        if (mb.bodyType == BodyType::Kinematic) {
            m_kinematics.push_back({id, mb.kinematicVelAmp, mb.kinematicVelFreq});
        }
    }

    for (const MapUtilityZone& uz : m_map.utilityZones) {
        RigidBodyDesc d;
        d.type = BodyType::Static;
        d.position = uz.position;
        d.collider = Collider::makeBox(uz.halfExtents);
        d.isTrigger = true;
        d.filter = {LAYER_TRIGGER, LAYER_ALL};
        const BodyId id = m_world.createBody(d);
        m_utilityZones[id] = UtilityRecord{uz.type, uz.impulse, uz.rate};
    }

    for (const MapGravityZone& mz : m_map.gravityZones) {
        GravityZone z;
        z.isSphere = mz.isSphere;
        z.transform = Transform(mz.position, eulerDegToQuat(mz.rotationDeg));
        z.halfExtents = mz.halfExtents;
        z.radius = mz.radius;
        z.mode = mz.mode;
        z.gravity = mz.gravity;
        z.scale = mz.scale;
        z.radialStrength = mz.radialStrength;
        z.priority = mz.priority;
        const std::uint32_t zid = m_gravity.addZone(z, &m_world);
        m_gravityZoneColors[zid] = mz.color;
    }

    // Initialize server-managed Power-up Spawners
    std::uint32_t puId = 1;
    for (const MapPowerupSpawner& sp : m_map.powerups) {
        PowerupRecord pr;
        pr.id = puId++;
        pr.position = sp.position;
        pr.configuredType = sp.type;
        pr.activeType = rollPowerupType(sp.type);
        pr.respawnDuration = std::max(3.0f, sp.respawnTime);
        pr.respawnTimer = 0.0f;
        pr.available = true;
        m_powerups.push_back(pr);
    }

    if (m_settings.gameMode == GameModeType::Oddball) {
        spawnOddballOrb({0.0f, 3.0f, 0.0f});
    }

    for (const auto& sp : saved) {
        PlayerRecord p;
        p.id = sp.id;
        p.name = sp.name;
        p.isBot = sp.isBot;
        p.color = sp.color;
        p.kills = sp.kills;
        p.deaths = sp.deaths;
        p.pingMs = sp.pingMs;
        p.lastProcessedInputTick = sp.lastProcessedInputTick;
        p.latestInput.tick = sp.lastProcessedInputTick;

        RigidBodyDesc desc;
        desc.type = BodyType::Dynamic;
        desc.collider = Collider::makeCapsule(m_playerCfg.radius, m_playerCfg.halfHeight);
        desc.mass = m_playerCfg.mass;
        desc.material = Material{0.0f, 0.0f, 0.0f};
        desc.linearDamping = 0.0f;
        desc.angularFactor = Vec3::zero();
        desc.allowSleep = false;
        desc.filter = {LAYER_PLAYER, LAYER_ALL};

        p.bodyId = m_world.createBody(desc);
        m_bodyToPlayer[p.bodyId] = p.id;
        auto [it, _] = m_players.emplace(p.id, std::move(p));
        respawnPlayer(it->second);
    }
}

void GameSimulation::startNewRound() {
    for (auto& [pid, p] : m_players) {
        p.kills = 0;
        p.deaths = 0;
        p.currentStreak = 0;
        p.bestStreak = 0;
        p.weaponUpgraded = false;
        p.killstreakReady = false;
        p.overdriveTimer = 0.0f;
        p.gravityShiftCooldown = 0.0f;
        p.gravityGunCooldown = 0.0f;
        p.pulseAmmo = primaryMagSize();
        p.pulseReloadTimer = 0.0f;
        p.oddballScoreAccum = 0.0f;
    }
    reset(true);
    SimEvent ev;
    ev.type = SimEventType::KillFeed;
    ev.color = {0.35f, 0.95f, 0.55f, 1.0f};
    ev.text = std::string("Nouvelle manche (") + gameModeDisplayName(m_settings.gameMode) + ") !";
    m_events.push_back(std::move(ev));
}

void GameSimulation::respawnPlayer(PlayerRecord& p) {
    MapSpawnPoint chosen;
    if (!m_map.spawnPoints.empty()) {
        std::size_t bestIdx = m_spawnCursor % m_map.spawnPoints.size();
        float bestMinDistSq = -1.0f;
        bool hasOpponents = false;

        for (std::size_t i = 0; i < m_map.spawnPoints.size(); ++i) {
            const Vec3 candidatePos = m_map.spawnPoints[i].position;
            float minDistSq = std::numeric_limits<float>::max();
            for (const auto& [oid, other] : m_players) {
                if (oid == p.id || !other.vitals.isAlive()) continue;
                if (const RigidBody* ob = m_world.getBody(other.bodyId)) {
                    hasOpponents = true;
                    minDistSq = std::min(minDistSq, distanceSq(candidatePos, ob->position()));
                }
            }
            if (hasOpponents && minDistSq > bestMinDistSq) {
                bestMinDistSq = minDistSq;
                bestIdx = i;
            }
        }
        chosen = m_map.spawnPoints[bestIdx];
        ++m_spawnCursor;
    }

    Vec3 spawnPos = chosen.position;
    Vec3 gDir = (chosen.gravityDir.lengthSq() > EPSILON) ? chosen.gravityDir.normalized() : Vec3{0.0f, -1.0f, 0.0f};

    // When global gravity is inverted (+Y), spawn players cleanly standing on the ceiling!
    if (m_invertedGravity && std::abs(gDir.y) > 0.7f) {
        gDir = {0.0f, 1.0f, 0.0f};
        RaycastHit ceilHit;
        const Vec3 probeStart{chosen.position.x, chosen.position.y + 0.5f, chosen.position.z};
        if (m_world.raycast(Ray(probeStart, Vec3::unitY(), 140.0f), ceilHit, LAYER_WORLD, false, p.bodyId) &&
            ceilHit.normal.y < -0.5f) {
            spawnPos = ceilHit.point + ceilHit.normal * (m_playerCfg.halfHeight + m_playerCfg.radius + 0.16f);
        }
    }

    p.gravityBasis = alignUpQuaternion(Quat::identity(), -gDir);
    p.yaw = chosen.yawDeg * DEG_TO_RAD;
    p.pitch = -0.05f;
    p.wasGrounded = true;
    p.lastGroundVel = Vec3::zero();
    p.peakFallSpeed = 0.0f;
    p.fallDamageImmuneTimer = 2.0f;
    p.grappleActive = false;
    p.gliding = false;
    p.grappleTargetBody = INVALID_BODY_ID;
    p.grappleCooldown = 0.0f;
    p.dashCooldown = 0.0f;
    p.meleeCooldown = 0.0f;
    p.glideCooldown = 0.0f;
    p.gravityShiftCooldown = 0.0f;
    p.pulseAmmo = primaryMagSize();
    p.pulseReloadTimer = 0.0f;
    p.botReactionTimer = 0.85f;
    p.botFireDelay = 0.65f;
    p.speedBoostTimer = 0.0f;
    p.staminaBoostTimer = 0.0f;
    p.overdriveTimer = 0.0f;
    p.currentStreak = 0;
    p.weaponUpgraded = false;
    p.killstreakReady = false;
    p.activeHazards.clear();
    p.activeHeals.clear();
    p.pendingImpactDamage = 0.0f;
    p.lastAttacker = INVALID_PLAYER_ID;
    p.lastDamageCause.clear();
    p.vitals.reset();

    m_gravity.clearPersonalGravity(p.bodyId, &m_world);
    const Vec3 globalDir = (m_gravity.defaultGravity().lengthSq() > EPSILON)
        ? m_gravity.defaultGravity().normalized()
        : Vec3{0.0f, -1.0f, 0.0f};
    if (distanceSq(gDir, globalDir) > 1e-4f) {
        m_gravity.setPersonalGravity(p.bodyId, gDir * m_gravity.defaultGravity().length(), &m_world);
    }

    if (RigidBody* body = m_world.getBody(p.bodyId)) {
        RigidBodyMotionState st;
        st.transform = Transform(spawnPos, p.gravityBasis);
        st.linearVelocity = Vec3::zero();
        st.angularVelocity = Vec3::zero();
        st.isSleeping = false;
        body->setMotionState(st, true);
    }
}

PlayerId GameSimulation::addPlayer(const std::string& name, bool isBot) {
    const PlayerId id = m_nextPlayerId++;
    PlayerRecord p;
    p.id = id;
    p.isBot = isBot;
    p.name = name.empty() ? ("Joueur_" + std::to_string(id)) : name;
    p.color = PLAYER_PALETTE[(id - 1) % 8];

    RigidBodyDesc desc;
    desc.type = BodyType::Dynamic;
    desc.collider = Collider::makeCapsule(m_playerCfg.radius, m_playerCfg.halfHeight);
    desc.mass = m_playerCfg.mass;
    desc.material = Material{0.0f, 0.0f, 0.0f};
    desc.linearDamping = 0.0f;
    desc.angularFactor = Vec3::zero();
    desc.allowSleep = false;
    desc.filter = {LAYER_PLAYER, LAYER_ALL};

    p.bodyId = m_world.createBody(desc);
    m_bodyToPlayer[p.bodyId] = id;

    auto [it, _] = m_players.emplace(id, std::move(p));
    respawnPlayer(it->second);
    return id;
}

bool GameSimulation::removePlayer(PlayerId id) {
    auto it = m_players.find(id);
    if (it == m_players.end()) return false;

    if (m_oddballCarrierId == id) {
        dropOddballFrom(it->second);
    }

    const BodyId bid = it->second.bodyId;
    m_gravity.clearPersonalGravity(bid, &m_world);
    m_bodyToPlayer.erase(bid);
    m_world.destroyBody(bid);
    m_players.erase(it);
    return true;
}

PlayerId GameSimulation::addBot() {
    const int idx = botCount();
    const std::string bname = (idx < 4) ? BOT_NAMES[idx] : ("Bot_" + std::to_string(idx + 1));
    return addPlayer(bname, true);
}

bool GameSimulation::removeOneBot() {
    for (const auto& [pid, p] : m_players) {
        if (p.isBot) {
            return removePlayer(pid);
        }
    }
    return false;
}

int GameSimulation::botCount() const noexcept {
    int n = 0;
    for (const auto& [pid, p] : m_players) {
        if (p.isBot) ++n;
    }
    return n;
}

void GameSimulation::submitInput(PlayerId id, const PlayerInputCmd& cmd) {
    auto it = m_players.find(id);
    if (it == m_players.end() || it->second.isBot) return;
    if (cmd.tick >= it->second.latestInput.tick || it->second.latestInput.tick == 0) {
        it->second.latestInput = cmd;
    }
    it->second.latchedButtons |= cmd.buttons;
}

void GameSimulation::setPlayerPing(PlayerId id, std::uint16_t pingMs) noexcept {
    auto it = m_players.find(id);
    if (it != m_players.end()) {
        it->second.pingMs = pingMs;
    }
}

void GameSimulation::spawnSandboxProp(PlayerId requester, ShapeType shape) {
    auto it = m_players.find(requester);
    if (it == m_players.end()) return;
    const Vec3 eye = playerEyePos(it->second);
    const Vec3 dir = playerAimDir(it->second);

    RigidBodyDesc d;
    d.type = BodyType::Dynamic;
    d.position = eye + dir * 3.5f;
    d.linearVelocity = dir * 4.0f;
    d.filter = {LAYER_DYNAMIC, LAYER_ALL};

    DynamicRecord dr;
    dr.netId = m_nextNetId++;
    dr.shape = shape;
    dr.lastManipulator = requester;

    if (shape == ShapeType::Box) {
        d.collider = Collider::makeBox({0.6f, 0.6f, 0.6f});
        d.mass = 8.0f;
        d.material = Material{0.2f, 0.7f, 0.5f};
        dr.halfExtents = {0.6f, 0.6f, 0.6f};
        dr.baseColor = {0.90f, 0.48f, 0.24f, 1.0f};
    } else if (shape == ShapeType::Sphere) {
        d.collider = Collider::makeSphere(0.55f);
        d.mass = 12.0f;
        d.material = Material{0.65f, 0.45f, 0.3f};
        dr.radius = 0.55f;
        dr.baseColor = {0.26f, 0.32f, 0.38f, 1.0f};
    } else {
        // Spawns an Explosive Barrel!
        d.collider = Collider::makeCapsule(0.38f, 0.52f);
        d.mass = 3.0f;
        d.material = Material{0.35f, 0.6f, 0.45f};
        dr.radius = 0.38f;
        dr.halfHeight = 0.52f;
        dr.baseColor = {0.92f, 0.16f, 0.14f, 1.0f};
        dr.isExplosiveBarrel = true;
        dr.hp = 20.0f;
        dr.maxHp = 20.0f;
    }
    dr.color = dr.baseColor;
    dr.bodyId = m_world.createBody(d);
    m_dynamics[dr.bodyId] = dr;
}

void GameSimulation::updateBotAI(PlayerRecord& bot, float dt) {
    const RigidBody* botBody = m_world.getBody(bot.bodyId);
    if (!botBody || !bot.vitals.isAlive()) return;

    bot.botFireDelay = std::max(0.0f, bot.botFireDelay - dt);
    bot.botDecisionTimer -= dt;
    if (bot.botDecisionTimer <= 0.0f) {
        bot.botDecisionTimer = 1.4f + static_cast<float>(m_rng() % 100) * 0.015f;
        bot.botStrafeDir = (m_rng() % 2 == 0) ? 1.0f : -1.0f;
        // Human-like aiming inaccuracy so players can dodge, dash & react fairly!
        std::uniform_real_distribution<float> spreadDist(-0.15f, 0.15f);
        bot.botAimOffsetYaw = spreadDist(m_rng);
        bot.botAimOffsetPitch = spreadDist(m_rng) * 0.65f;

        if (m_activeMutator == RoundMutator::SniperMode) {
            bot.weapon = WeaponType::PulseRifle; // Sniper Rifle in Sniper Mode!
        } else {
            const int wRoll = static_cast<int>(m_rng() % 10);
            bot.weapon = (wRoll < 6) ? WeaponType::PulseRifle
                       : (wRoll < 8 ? WeaponType::RocketLauncher : WeaponType::GravityDisruptor);
        }
    }

    PlayerInputCmd cmd{};
    cmd.tick = m_tick;
    cmd.weapon = bot.weapon;

    Vec3 targetPos = Vec3::zero();
    bool hasTarget = false;
    bool targetIsEnemy = false;

    // Oddball priority: chase loose orb, chase carrier, or run away if carrying!
    if (m_settings.gameMode == GameModeType::Oddball) {
        if (m_oddballCarrierId == bot.id) {
            cmd.moveForward = 0.85f;
            cmd.moveRight = bot.botStrafeDir * 0.6f;
            cmd.yaw = bot.yaw + bot.botStrafeDir * 0.85f * dt;
            cmd.pitch = -0.05f;
            cmd.buttons = ((m_rng() % 110 == 0) ? BTN_JUMP : 0);
            bot.latestInput = cmd;
            return;
        } else if (m_oddballCarrierId == INVALID_PLAYER_ID && m_oddballBodyId != INVALID_BODY_ID) {
            if (const RigidBody* ob = m_world.getBody(m_oddballBodyId)) {
                targetPos = ob->position();
                hasTarget = true;
            }
        } else if (auto cIt = m_players.find(m_oddballCarrierId); cIt != m_players.end()) {
            if (const RigidBody* cb = m_world.getBody(cIt->second.bodyId)) {
                targetPos = cb->position();
                hasTarget = true;
                targetIsEnemy = true;
            }
        }
    }

    if (!hasTarget) {
        float bestDistSq = std::numeric_limits<float>::max();
        for (const auto& [oid, other] : m_players) {
            if (oid == bot.id || !other.vitals.isAlive()) continue;
            if (const RigidBody* ob = m_world.getBody(other.bodyId)) {
                const float d2 = distanceSq(botBody->position(), ob->position());
                if (d2 < bestDistSq) {
                    bestDistSq = d2;
                    targetPos = ob->position() + other.gravityBasis.rotate(Vec3::unitY()) * 0.35f;
                    hasTarget = true;
                    targetIsEnemy = true;
                }
            }
        }
    }

    if (!hasTarget) {
        bot.botReactionTimer = 0.75f;
        cmd.yaw = bot.yaw + 0.45f * dt;
        cmd.moveForward = 0.45f;
        bot.latestInput = cmd;
        return;
    }

    const Vec3 botEye = playerEyePos(bot);
    const Vec3 toTarget = targetPos - botEye;
    const float dist = toTarget.length();
    const Vec3 toTargetDir = (dist > EPSILON) ? (toTarget / dist) : Vec3{0.0f, 0.0f, -1.0f};

    // Check clear line of sight (no wall-hack instant firing when player peeks around a corner!)
    bool hasLOS = false;
    if (targetIsEnemy && dist < 42.0f) {
        RaycastHit wallHit;
        hasLOS = !m_world.raycast(Ray(botEye, toTargetDir, std::max(0.1f, dist - 0.6f)), wallHit, LAYER_WORLD, false, bot.bodyId);
    }

    if (hasLOS) {
        bot.botReactionTimer = std::max(0.0f, bot.botReactionTimer - dt);
    } else {
        // Reset reaction delay when line of sight is broken so player always gets a fair window!
        bot.botReactionTimer = std::min(0.75f, bot.botReactionTimer + dt * 1.5f);
    }

    // Transform direction to target into bot's local gravity basis + natural aim spread
    const Vec3 localDir = bot.gravityBasis.inverseRotate(toTargetDir);
    const float desiredYaw = std::atan2(localDir.x, -localDir.z) + bot.botAimOffsetYaw;
    const float desiredPitch = clamp(std::asin(clamp(localDir.y, -0.95f, 0.95f)) + bot.botAimOffsetPitch, -1.2f, 1.2f);

    // Smooth, moderate turn rate (2.6 rad/s instead of snappy aimbot)
    float yawDiff = desiredYaw - bot.yaw;
    while (yawDiff > PI)  yawDiff -= TWO_PI;
    while (yawDiff < -PI) yawDiff += TWO_PI;

    cmd.yaw = bot.yaw + clamp(yawDiff, -2.6f * dt, 2.6f * dt);
    cmd.pitch = bot.pitch + clamp(desiredPitch - bot.pitch, -2.4f * dt, 2.4f * dt);

    // Relaxed movement & strafing
    cmd.moveForward = (dist > 13.0f) ? 0.85f : (dist < 5.5f && targetIsEnemy ? -0.45f : 0.25f);
    cmd.moveRight = bot.botStrafeDir * 0.55f;
    if ((m_rng() % 150) == 0) cmd.buttons |= BTN_JUMP;

    // Fire only with clear LOS, after human reaction delay, with spaced-out cadence!
    if (hasLOS && bot.botReactionTimer <= 0.0f && bot.botFireDelay <= 0.0f &&
        std::abs(yawDiff) < 0.26f && dist < 38.0f && bot.shootCooldown <= 0.0f) {
        cmd.buttons |= BTN_SHOOT;
        bot.botFireDelay = 0.72f + static_cast<float>(m_rng() % 45) * 0.01f; // ~0.72s..1.17s between bot shots
        std::uniform_real_distribution<float> spreadDist(-0.15f, 0.15f);
        bot.botAimOffsetYaw = spreadDist(m_rng);
        bot.botAimOffsetPitch = spreadDist(m_rng) * 0.65f;
    }

    bot.latestInput = cmd;
}

bool GameSimulation::samplePlayerGround(const PlayerRecord& p, Vec3& outGroundVel) const {
    outGroundVel = Vec3::zero();
    const RigidBody* body = m_world.getBody(p.bodyId);
    if (!body) return false;

    const Vec3 base = body->position();
    const Vec3 up = p.gravityBasis.rotate(Vec3::unitY()).normalized();
    const Vec3 right = p.gravityBasis.rotate(Vec3::unitX());
    const Vec3 fwd = p.gravityBasis.rotate(Vec3::unitZ());

    const float rayLen = m_playerCfg.halfHeight + m_playerCfg.radius + 0.22f;
    const Vec3 offsets[5] = {
        Vec3::zero(), right * 0.25f, -right * 0.25f, fwd * 0.25f, -fwd * 0.25f
    };

    bool grounded = false;
    RaycastHit hit;
    for (const Vec3& off : offsets) {
        if (m_world.raycast(Ray(base + off, -up, rayLen), hit, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false, p.bodyId)) {
            if (dot(hit.normal, up) > 0.45f) {
                grounded = true;
                if (const RigidBody* gb = m_world.getBody(hit.bodyId); gb && gb->isKinematic()) {
                    outGroundVel = gb->linearVelocity();
                    return true;
                }
            }
        }
    }
    return grounded;
}

Vec3 GameSimulation::playerEyePos(const PlayerRecord& p) const {
    if (const RigidBody* b = m_world.getBody(p.bodyId)) {
        const Vec3 up = p.gravityBasis.rotate(Vec3::unitY()).normalized();
        return b->position() + up * m_playerCfg.eyeHeightOffset;
    }
    return Vec3::zero();
}

Vec3 GameSimulation::playerAimDir(const PlayerRecord& p) const {
    const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -p.yaw);
    const Quat qPitch = Quat::fromAxisAngle(Vec3::unitX(), p.pitch);
    return (p.gravityBasis * qYaw * qPitch).rotate({0.0f, 0.0f, -1.0f}).normalized();
}

void GameSimulation::applyRecoil(PlayerRecord& shooter, float baseImpulse) {
    if (RigidBody* body = m_world.getBody(shooter.bodyId)) {
        const float mult = (m_activeMutator == RoundMutator::Recoil3x) ? 3.0f : 1.0f;
        const Vec3 dir = playerAimDir(shooter);
        body->wakeUp();
        body->applyImpulse(-dir * (baseImpulse * mult));
    }
}

void GameSimulation::doAirDash(PlayerRecord& p, RigidBody& body, const Vec3& moveDir, bool isMoving, bool grounded) {
    if (p.dashCooldown > 0.0f || m_matchOver) return;
    if (!p.vitals.consumeStamina(AIR_DASH_STAMINA_COST)) return;

    const Vec3 up = p.gravityBasis.rotate(Vec3::unitY()).normalized();
    const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -p.yaw);
    const Vec3 hFwd = (p.gravityBasis * qYaw).rotate({0.0f, 0.0f, -1.0f}).normalized();
    const Vec3 aimDir = playerAimDir(p);

    Vec3 dashDir = isMoving ? moveDir : (grounded ? hFwd : aimDir);
    if (dashDir.lengthSq() < 1e-4f) dashDir = hFwd;
    dashDir.normalize();

    // Release grapple cleanly so Grapple -> Air Dash combos feel super snappy!
    if (p.grappleActive) {
        p.grappleActive = false;
        p.grappleTargetBody = INVALID_BODY_ID;
    }

    Vec3 newVel = dashDir * 21.0f;
    if (!grounded && dot(dashDir, up) < 0.35f) {
        newVel += up * 2.8f;
    }
    body.wakeUp();
    body.setLinearVelocity(newVel);
    p.peakFallSpeed = 0.0f;
    p.lastGroundVel = Vec3::zero();
    p.dashCooldown = AIR_DASH_COOLDOWN;

    // Speed-trail visual cue
    const Vec3 pos = body.position();
    m_events.push_back({SimEventType::Laser, pos, pos - dashDir * 2.6f, 0.0f, {0.32f, 0.96f, 1.0f, 1.0f}, p.id, false, {}});
}

void GameSimulation::doMeleeAttack(PlayerRecord& shooter) {
    if (shooter.meleeCooldown > 0.0f || m_matchOver) return;
    shooter.meleeCooldown = MELEE_COOLDOWN;

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();
    const Vec3 rRaw = cross(dir, up);
    const Vec3 right = (rRaw.lengthSq() > 1e-4f) ? rRaw.normalized() : Vec3::unitX();

    // Forward melee lunge for responsive close-quarters combat
    if (RigidBody* sb = m_world.getBody(shooter.bodyId)) {
        const float fwdSpeed = dot(sb->linearVelocity(), dir);
        if (fwdSpeed < 10.5f) {
            sb->wakeUp();
            sb->setLinearVelocity(sb->linearVelocity() + dir * 4.8f);
        }
    }

    // Crisp silver-cyan blade slash arc in front of shooter
    const Vec3 slashA = eye + dir * 1.10f - right * 0.58f + up * 0.22f;
    const Vec3 slashB = eye + dir * 1.55f + right * 0.58f - up * 0.26f;
    m_events.push_back({SimEventType::Laser, slashA, slashB, 0.0f, {0.88f, 0.97f, 1.0f, 1.0f}, shooter.id, false, {}});

    constexpr float MELEE_RANGE = 3.1f;

    // 1. Generous close-range cone check against enemy players (with wall occlusion check)
    PlayerRecord* bestTarget = nullptr;
    float bestDist = MELEE_RANGE + 1.0f;
    Vec3 bestHitPos = eye + dir * 1.5f;

    for (auto& [vid, victim] : m_players) {
        if (vid == shooter.id || !victim.vitals.isAlive()) continue;
        const RigidBody* vb = m_world.getBody(victim.bodyId);
        if (!vb) continue;

        const Vec3 vCenter = vb->position() + victim.gravityBasis.rotate(Vec3::unitY()) * 0.30f;
        const Vec3 toV = vCenter - eye;
        const float d = toV.length();
        if (d < 0.05f || d > MELEE_RANGE) continue;

        const Vec3 toDir = toV / d;
        if (dot(toDir, dir) < 0.62f) continue;

        // Ensure no solid wall blocks the slash
        RaycastHit wallHit;
        if (m_world.raycast(Ray(eye, toDir, d - 0.35f), wallHit, LAYER_WORLD, false, shooter.bodyId)) {
            continue;
        }
        if (d < bestDist) {
            bestDist = d;
            bestTarget = &victim;
            bestHitPos = vCenter;
        }
    }

    if (bestTarget) {
        const Quat vYaw = Quat::fromAxisAngle(Vec3::unitY(), -bestTarget->yaw);
        const Vec3 victimFwd = (bestTarget->gravityBasis * vYaw).rotate({0.0f, 0.0f, -1.0f}).normalized();
        const bool isBackstab = dot(victimFwd, dir) > 0.45f;
        const float dmg = isBackstab ? 100.0f : 55.0f;
        const char* cause = isBackstab ? "Couteau (Dos)" : "Couteau";

        damagePlayer(*bestTarget, dmg, shooter.id, cause, true);
        if (RigidBody* vb = m_world.getBody(bestTarget->bodyId)) {
            vb->wakeUp();
            vb->applyImpulse(dir * 420.0f + up * 170.0f);
        }
        m_events.push_back({SimEventType::Laser, eye + dir * 0.6f, bestHitPos, 0.0f,
                            isBackstab ? MapColor{1.0f, 0.22f, 0.22f, 1.0f} : MapColor{1.0f, 0.85f, 0.28f, 1.0f},
                            shooter.id, false, {}});
        return;
    }

    // 2. Otherwise hit dynamic props, explosive barrels, or destructible walls!
    RaycastHit hit;
    if (m_world.raycast(Ray(eye, dir, MELEE_RANGE), hit, LAYER_WORLD | LAYER_DYNAMIC, false, shooter.bodyId)) {
        damageObject(hit.bodyId, 45.0f, shooter.id);
        if (RigidBody* b = m_world.getBody(hit.bodyId); b && b->isDynamic()) {
            b->wakeUp();
            b->applyImpulseAtPoint(dir * 48.0f + up * 10.0f, hit.point);
        }
        m_events.push_back({SimEventType::Laser, slashA, hit.point, 0.0f, {1.0f, 0.78f, 0.28f, 1.0f}, shooter.id, false, {}});
    }
}

void GameSimulation::updateGrapple(PlayerRecord& p, RigidBody& body, bool grappleHeld, bool jumpPressed, float simDt) {
    p.grappleCooldown = std::max(0.0f, p.grappleCooldown - simDt);

    if (!p.vitals.isAlive()) {
        p.grappleActive = false;
        p.grappleTargetBody = INVALID_BODY_ID;
        return;
    }

    if (grappleHeld) {
        if (!p.grappleActive && p.grappleCooldown <= 0.0f) {
            const Vec3 eye = playerEyePos(p);
            const Vec3 dir = playerAimDir(p);
            RaycastHit hit;
            if (m_world.raycast(Ray(eye, dir, 52.0f), hit, LAYER_WORLD | LAYER_DYNAMIC, false, p.bodyId)) {
                p.grappleActive = true;
                p.grappleAnchor = hit.point;
                p.grappleTargetBody = hit.bodyId;
                if (const RigidBody* tb = m_world.getBody(hit.bodyId)) {
                    p.grappleLocalOffset = tb->transform().inverseTransformPoint(hit.point);
                }
            }
        }

        if (p.grappleActive) {
            // Track anchor if attached to a moving platform or dynamic crate
            if (p.grappleTargetBody != INVALID_BODY_ID) {
                if (const RigidBody* tb = m_world.getBody(p.grappleTargetBody)) {
                    p.grappleAnchor = tb->transform().transformPoint(p.grappleLocalOffset);
                } else {
                    p.grappleActive = false;
                    p.grappleTargetBody = INVALID_BODY_ID;
                    return;
                }
            }

            const Vec3 toAnchor = p.grappleAnchor - body.position();
            const float dist = toAnchor.length();
            if (dist > 1.4f) {
                const Vec3 pullDir = toAnchor / dist;
                const bool turbo = (m_activeMutator == RoundMutator::InfiniteGrapple);
                const float pullAccel = turbo ? 52.0f : 36.0f;
                const float maxGrappleSpeed = turbo ? 34.0f : 24.0f;

                Vec3 vel = body.linearVelocity();
                // Pendulum swing constraint: damp outward radial velocity so you whip around corners!
                const float radialVel = dot(vel, pullDir);
                if (radialVel < 0.0f) {
                    vel -= pullDir * (radialVel * 0.85f);
                }
                vel += pullDir * (pullAccel * simDt);
                if (vel.length() > maxGrappleSpeed) {
                    vel = vel.normalized() * maxGrappleSpeed;
                }
                body.setLinearVelocity(vel);
            }

            // Pressing Jump while grappling launches you off with a slingshot boost!
            if (jumpPressed) {
                const Vec3 up = p.gravityBasis.rotate(Vec3::unitY()).normalized();
                body.setLinearVelocity(body.linearVelocity() + up * 6.5f);
                p.grappleActive = false;
                p.grappleTargetBody = INVALID_BODY_ID;
                p.grappleCooldown = (m_activeMutator == RoundMutator::InfiniteGrapple) ? 0.0f : 0.45f;
            }
        }
    } else if (p.grappleActive) {
        p.grappleActive = false;
        p.grappleTargetBody = INVALID_BODY_ID;
        p.grappleCooldown = (m_activeMutator == RoundMutator::InfiniteGrapple) ? 0.0f : 0.55f;
    }
}

void GameSimulation::damageObject(BodyId bodyId, float amount, PlayerId attacker) {
    auto it = m_dynamics.find(bodyId);
    if (it == m_dynamics.end()) return;
    DynamicRecord& dr = it->second;
    if (!dr.isExplosiveBarrel && !dr.isDestructible) return;

    dr.hp -= amount;
    dr.lastManipulator = attacker;

    // Darken damaged destructible blocks visually so players see cracks/wear
    const float ratio = clamp(dr.hp / std::max(dr.maxHp, 1.0f), 0.25f, 1.0f);
    dr.color = {dr.baseColor.r * ratio, dr.baseColor.g * ratio, dr.baseColor.b * ratio, dr.baseColor.a};

    if (dr.hp <= 0.0f) {
        const RigidBody* b = m_world.getBody(bodyId);
        const Vec3 pos = b ? b->position() : Vec3::zero();
        if (dr.isExplosiveBarrel) {
            m_pendingDetonations.push_back({bodyId, pos, attacker, 7.2f, 78.0f, "Bidon Explosif"});
        } else if (dr.isDestructible) {
            m_dynamics.erase(it);
            m_world.destroyBody(bodyId);
            m_events.push_back({SimEventType::Explosion, pos, pos, 2.2f, {0.85f, 0.70f, 0.45f, 1.0f}, attacker, false, {}});
        }
    }
}

void GameSimulation::triggerVictory(PlayerId winnerId, const std::string& winnerName) {
    if (m_matchOver) return;
    m_matchOver = true;
    m_winnerId = winnerId;
    m_winnerName = winnerName;
    m_slowMoTimer = 3.0f;       // 3 seconds of cinematic bullet-time slow-motion on final kill!
    m_matchRestartTimer = 6.0f; // 3s slow-mo + 3s victory scoreboard -> auto next round!
    std::cout << "[VICTOIRE + RALENTI FINAL] " << m_winnerName << " remporte la manche !\n";
}

void GameSimulation::damagePlayer(PlayerRecord& victim, float amount, PlayerId attacker, const char* cause, bool bypassCooldown, bool isHeadshot) {
    if (m_matchOver) return;
    // Scale down AI bot damage so training bots feel fair and give players time to react!
    if (attacker != INVALID_PLAYER_ID && attacker != victim.id) {
        if (auto aIt = m_players.find(attacker); aIt != m_players.end() && aIt->second.isBot) {
            amount *= 0.55f;
        }
    }
    const bool wasAlive = victim.vitals.isAlive();
    if (!victim.vitals.takeDamage(amount, bypassCooldown)) return;

    const bool killed = wasAlive && !victim.vitals.isAlive();

    if (attacker != INVALID_PLAYER_ID && attacker != victim.id) {
        SimEvent hitEv;
        hitEv.type = SimEventType::HitConfirm;
        hitEv.actorId = attacker;
        hitEv.flag = killed;
        hitEv.radius = amount;
        if (isHeadshot) hitEv.text = "HS";
        m_events.push_back(hitEv);
    }

    if (killed) {
        ++victim.deaths;
        victim.currentStreak = 0;
        victim.weaponUpgraded = false;
        victim.killstreakReady = false;
        victim.overdriveTimer = 0.0f;
        if (m_oddballCarrierId == victim.id) {
            dropOddballFrom(victim);
        }

        SimEvent kf;
        kf.type = SimEventType::KillFeed;

        if (attacker != INVALID_PLAYER_ID && attacker != victim.id) {
            auto aIt = m_players.find(attacker);
            if (aIt != m_players.end()) {
                PlayerRecord& killer = aIt->second;
                if (m_settings.gameMode == GameModeType::Deathmatch) {
                    ++killer.kills;
                }
                ++killer.currentStreak;
                if (killer.currentStreak > killer.bestStreak) {
                    killer.bestStreak = killer.currentStreak;
                }

                kf.color = killer.color;
                kf.text = killer.name + " [" + cause + "] " + victim.name;
                std::cout << "[Frag] " << kf.text << "\n";

                if (killer.currentStreak == 3) {
                    SimEvent ks;
                    ks.type = SimEventType::KillFeed;
                    ks.color = {1.0f, 0.84f, 0.22f, 1.0f};
                    ks.text = killer.name + " SERIE DE 3 (Momentum : +15% vitesse) !";
                    m_events.push_back(std::move(ks));
                } else if (killer.currentStreak >= 5 && (killer.currentStreak % 5) == 0) {
                    killer.weaponUpgraded = true;
                    killer.killstreakReady = true;
                    SimEvent ks;
                    ks.type = SimEventType::KillFeed;
                    ks.color = {1.0f, 0.56f, 0.14f, 1.0f};
                    ks.text = killer.name + " SERIE DE " + std::to_string(killer.currentStreak) + " ! Arme Superchargee + [R] Overdrive !";
                    m_events.push_back(std::move(ks));
                }

                if (m_settings.gameMode == GameModeType::Deathmatch && killer.kills >= m_settings.scoreLimit) {
                    triggerVictory(killer.id, killer.name);
                }
            }
        } else {
            kf.color = {0.95f, 0.45f, 0.35f, 1.0f};
            kf.text = victim.name + " [" + cause + "]";
        }
        m_events.push_back(std::move(kf));
    }
}

void GameSimulation::activateKillstreak(PlayerRecord& shooter) {
    if (!shooter.killstreakReady || m_matchOver) return;
    shooter.killstreakReady = false;
    shooter.weaponUpgraded = true;
    shooter.overdriveTimer = 10.0f;
    shooter.pulseAmmo = primaryMagSize();
    shooter.pulseReloadTimer = 0.0f;
    shooter.vitals.heal(40.0f);
    shooter.vitals.restoreStamina(100.0f);

    // Launch a 3-rocket overdrive fan barrage!
    const Vec3 eye = playerEyePos(shooter);
    const Vec3 fwd = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();
    const Vec3 rRaw = cross(fwd, up);
    const Vec3 right = (rRaw.lengthSq() > 1e-4f) ? rRaw.normalized() : Vec3::unitX();

    const float spreads[3] = {-0.16f, 0.0f, 0.16f};
    const float lateralOffsets[3] = {-0.62f, 0.0f, 0.62f};
    for (int i = 0; i < 3; ++i) {
        const Vec3 dir = (fwd + right * spreads[i]).normalized();
        RigidBodyDesc desc;
        desc.type = BodyType::Dynamic;
        desc.position = eye + fwd * 1.45f + right * lateralOffsets[i] - up * 0.06f;
        desc.collider = Collider::makeSphere(0.24f);
        desc.mass = 1.1f;
        desc.material = Material{0.1f, 0.2f, 0.1f};
        desc.linearVelocity = dir * 38.0f;
        desc.linearDamping = 0.0f;
        desc.allowSleep = false;
        desc.gravityOverride = Vec3::zero();
        desc.filter = {LAYER_DYNAMIC, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER};

        const BodyId rid = m_world.createBody(desc);
        DynamicRecord dr;
        dr.netId = m_nextNetId++;
        dr.bodyId = rid;
        dr.shape = ShapeType::Sphere;
        dr.radius = 0.24f;
        dr.baseColor = {1.0f, 0.78f, 0.12f, 1.0f};
        dr.color = dr.baseColor;
        dr.isProjectile = true;
        dr.isExplosiveRocket = true;
        dr.ownerId = shooter.id;
        dr.lastManipulator = shooter.id;
        dr.lifetime = 8.0f;
        m_dynamics[rid] = dr;
        m_projectiles.push_back(rid);
    }

    applyRecoil(shooter, 260.0f);
    SimEvent ev;
    ev.type = SimEventType::KillFeed;
    ev.color = {1.0f, 0.72f, 0.14f, 1.0f};
    ev.text = shooter.name + " DECLENCHE OVERDRIVE + SALVE !";
    m_events.push_back(std::move(ev));
}

void GameSimulation::fireActiveWeapon(PlayerRecord& shooter) {
    if (shooter.shootCooldown > 0.0f || m_matchOver) return;
    // Oddball carrier cannot shoot normal weapons (must flee using parkour / grapple / gravity shift!)
    if (m_settings.gameMode == GameModeType::Oddball && m_oddballCarrierId == shooter.id) return;

    switch (shooter.weapon) {
        case WeaponType::PulseRifle:
            if (m_activeMutator == RoundMutator::SniperMode) fireSniperRifle(shooter);
            else firePulseRifle(shooter);
            break;
        case WeaponType::RocketLauncher:
            fireRocketLauncher(shooter);
            break;
        case WeaponType::GravityDisruptor:
            fireGravityDisruptor(shooter);
            break;
    }
}

void GameSimulation::firePulseRifle(PlayerRecord& shooter) {
    if (shooter.pulseReloadTimer > 0.0f) return;
    if (shooter.pulseAmmo <= 0) {
        shooter.pulseReloadTimer = PULSE_RELOAD_TIME;
        return;
    }
    --shooter.pulseAmmo;
    if (shooter.pulseAmmo <= 0) {
        shooter.pulseReloadTimer = PULSE_RELOAD_TIME;
    }

    const float cdScale = (shooter.weaponUpgraded || shooter.overdriveTimer > 0.0f) ? 0.72f : 1.0f;
    const float dmgBonus = (shooter.weaponUpgraded || shooter.overdriveTimer > 0.0f) ? 1.25f : 1.0f;
    shooter.shootCooldown = 0.22f * cdScale;
    shooter.shootCooldownMax = shooter.shootCooldown;
    applyRecoil(shooter, 140.0f);

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();
    const MapColor beamCol = (shooter.weaponUpgraded || shooter.overdriveTimer > 0.0f)
        ? MapColor{1.0f, 0.78f, 0.18f, 1.0f}
        : MapColor{0.25f, 0.92f, 1.0f, 1.0f};

    RaycastHit hit;
    const Ray ray(eye, dir, 110.0f);
    if (m_world.raycast(ray, hit, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false, shooter.bodyId)) {
        m_events.push_back({SimEventType::Laser, eye - up * 0.12f, hit.point, 0.0f, beamCol, shooter.id, false, {}});

        auto pIt = m_bodyToPlayer.find(hit.bodyId);
        if (pIt != m_bodyToPlayer.end()) {
            auto vIt = m_players.find(pIt->second);
            if (vIt != m_players.end() && vIt->second.id != shooter.id) {
                bool isHeadshot = false;
                if (const RigidBody* vbRO = m_world.getBody(vIt->second.bodyId)) {
                    const Vec3 vUp = vIt->second.gravityBasis.rotate(Vec3::unitY()).normalized();
                    const float localHitY = dot(hit.point - vbRO->position(), vUp);
                    isHeadshot = (localHitY >= 0.48f);
                }
                // Headshot deals exact 3/4 HP (75 dmg); bodyshot deals 24 dmg!
                const float baseDmg = isHeadshot ? 75.0f : 24.0f;
                const char* cause = isHeadshot
                    ? (shooter.weaponUpgraded ? "Pulse+ [HS]" : "Pulse [HS]")
                    : (shooter.weaponUpgraded ? "Pulse+" : "Pulse");
                damagePlayer(vIt->second, baseDmg * dmgBonus, shooter.id, cause, true, isHeadshot);
                if (RigidBody* vb = m_world.getBody(vIt->second.bodyId)) {
                    vb->wakeUp();
                    vb->applyImpulse(dir * (isHeadshot ? 360.0f : 280.0f));
                }
            }
        } else {
            damageObject(hit.bodyId, 24.0f * dmgBonus, shooter.id);
            if (RigidBody* body = m_world.getBody(hit.bodyId); body && body->isDynamic()) {
                body->wakeUp();
                body->applyImpulseAtPoint(dir * 22.0f + up * 3.0f, hit.point);
            }
        }
    } else {
        m_events.push_back({SimEventType::Laser, eye - up * 0.12f, ray.pointAt(65.0f), 0.0f, beamCol, shooter.id, false, {}});
    }
}

void GameSimulation::fireSniperRifle(PlayerRecord& shooter) {
    if (shooter.pulseReloadTimer > 0.0f) return;
    if (shooter.pulseAmmo <= 0) {
        shooter.pulseReloadTimer = SNIPER_RELOAD_TIME;
        return;
    }
    --shooter.pulseAmmo;
    if (shooter.pulseAmmo <= 0) {
        shooter.pulseReloadTimer = SNIPER_RELOAD_TIME;
    }

    const float cdScale = (shooter.weaponUpgraded || shooter.overdriveTimer > 0.0f) ? 0.72f : 1.0f;
    shooter.shootCooldown = 1.20f * cdScale;
    shooter.shootCooldownMax = shooter.shootCooldown;
    applyRecoil(shooter, 240.0f);

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();
    const MapColor beamCol{1.0f, 0.90f, 0.36f, 1.0f};

    RaycastHit hit;
    const Ray ray(eye, dir, 240.0f);
    if (m_world.raycast(ray, hit, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false, shooter.bodyId)) {
        m_events.push_back({SimEventType::Laser, eye - up * 0.08f, hit.point, 0.0f, beamCol, shooter.id, false, {}});

        auto pIt = m_bodyToPlayer.find(hit.bodyId);
        if (pIt != m_bodyToPlayer.end()) {
            auto vIt = m_players.find(pIt->second);
            if (vIt != m_players.end() && vIt->second.id != shooter.id) {
                bool isHeadshot = false;
                if (const RigidBody* vbRO = m_world.getBody(vIt->second.bodyId)) {
                    const Vec3 vUp = vIt->second.gravityBasis.rotate(Vec3::unitY()).normalized();
                    const float localHitY = dot(hit.point - vbRO->position(), vUp);
                    isHeadshot = (localHitY >= 0.48f);
                }
                // Instant-kill Sniper (120 dmg on any hit!)
                damagePlayer(vIt->second, 120.0f, shooter.id, isHeadshot ? "Sniper [HS]" : "Sniper", true, isHeadshot);
                if (RigidBody* vb = m_world.getBody(vIt->second.bodyId)) {
                    vb->wakeUp();
                    vb->applyImpulse(dir * 520.0f + up * 120.0f);
                }
            }
        } else {
            damageObject(hit.bodyId, 75.0f, shooter.id);
            if (RigidBody* body = m_world.getBody(hit.bodyId); body && body->isDynamic()) {
                body->wakeUp();
                body->applyImpulseAtPoint(dir * 55.0f + up * 8.0f, hit.point);
            }
        }
    } else {
        m_events.push_back({SimEventType::Laser, eye - up * 0.08f, ray.pointAt(180.0f), 0.0f, beamCol, shooter.id, false, {}});
    }
}

void GameSimulation::fireRocketLauncher(PlayerRecord& shooter) {
    const float cdScale = (shooter.weaponUpgraded || shooter.overdriveTimer > 0.0f) ? 0.78f : 1.0f;
    shooter.shootCooldown = ROCKET_COOLDOWN * cdScale;
    shooter.shootCooldownMax = shooter.shootCooldown;
    applyRecoil(shooter, 450.0f); // Strong recoil impulse jumping!

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);

    RigidBodyDesc b;
    b.type = BodyType::Dynamic;
    b.position = eye + dir * 1.4f;
    b.linearVelocity = dir * 28.0f;
    b.collider = Collider::makeSphere(0.28f);
    b.mass = 2.0f;
    b.gravityScale = 0.25f; // Curved strongly when passing through Gravity Well Singularities!
    b.linearDamping = 0.0f;
    b.material = Material{0.1f, 0.2f, 0.1f};
    b.filter = {LAYER_DYNAMIC, LAYER_ALL};

    const BodyId bid = m_world.createBody(b);
    DynamicRecord dr;
    dr.netId = m_nextNetId++;
    dr.bodyId = bid;
    dr.shape = ShapeType::Sphere;
    dr.radius = 0.28f;
    dr.baseColor = {1.0f, 0.45f, 0.12f, 1.0f};
    dr.color = dr.baseColor;
    dr.isProjectile = true;
    dr.isExplosiveRocket = true;
    dr.ownerId = shooter.id;
    dr.lifetime = 8.0f;
    m_dynamics[bid] = dr;
    m_projectiles.push_back(bid);

    if (m_projectiles.size() > 45) {
        const BodyId oldId = m_projectiles.front();
        m_projectiles.erase(m_projectiles.begin());
        m_dynamics.erase(oldId);
        m_world.destroyBody(oldId);
    }
}

void GameSimulation::fireGravityDisruptor(PlayerRecord& shooter) {
    if (shooter.gravityGunCooldown > 0.0f) return;
    shooter.gravityGunCooldown = GRAVITY_GUN_COOLDOWN;
    shooter.shootCooldown = 0.35f;
    shooter.shootCooldownMax = 0.35f;
    applyRecoil(shooter, 300.0f);

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();

    RaycastHit hit;
    const Ray ray(eye, dir, 75.0f);
    if (m_world.raycast(ray, hit, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false, shooter.bodyId)) {
        m_events.push_back({SimEventType::Laser, eye - up * 0.12f, hit.point, 0.0f, {0.78f, 0.25f, 1.0f, 1.0f}, shooter.id, false, {}});

        auto pIt = m_bodyToPlayer.find(hit.bodyId);
        if (pIt != m_bodyToPlayer.end()) {
            auto vIt = m_players.find(pIt->second);
            if (vIt != m_players.end() && vIt->second.id != shooter.id) {
                PlayerRecord& victim = vIt->second;
                if (RigidBody* vb = m_world.getBody(victim.bodyId)) {
                    const Vec3 curG = m_gravity.computeGravityFor(victim.bodyId, vb->position());
                    const Vec3 flippedG = (curG.lengthSq() > 0.25f) ? (-curG) : Vec3{0.0f, 9.81f, 0.0f};
                    m_gravity.setPersonalGravity(victim.bodyId, flippedG, &m_world);
                    victim.fallDamageImmuneTimer = 3.5f;
                    victim.peakFallSpeed = 0.0f;
                    vb->wakeUp();
                    vb->applyImpulse(flippedG.normalized() * 380.0f + dir * 180.0f);
                }
                damagePlayer(victim, 15.0f, shooter.id, "GravityGun", true);
            }
        } else {
            // If hitting a heavy dynamic prop, invert its gravity (environmental crush weapon!)
            if (auto dIt = m_dynamics.find(hit.bodyId); dIt != m_dynamics.end() && !dIt->second.isDestructible) {
                if (RigidBody* ob = m_world.getBody(hit.bodyId); ob && ob->isDynamic()) {
                    const Vec3 curG = m_gravity.computeGravityFor(hit.bodyId, ob->position());
                    const Vec3 flippedG = (curG.lengthSq() > 0.25f) ? (-curG) : Vec3{0.0f, 9.81f, 0.0f};
                    m_gravity.setPersonalGravity(hit.bodyId, flippedG, &m_world);
                    dIt->second.lastManipulator = shooter.id;
                    ob->wakeUp();
                    ob->applyImpulse(flippedG.normalized() * (ob->mass() * 5.0f));
                }
            }
            // Spawn a 3s Gravity Well Singularity that bends projectiles & sucks objects/players!
            spawnGravityWell(hit.point + hit.normal * 2.0f, 3.0f);
        }
    } else {
        m_events.push_back({SimEventType::Laser, eye - up * 0.12f, ray.pointAt(50.0f), 0.0f, {0.78f, 0.25f, 1.0f, 1.0f}, shooter.id, false, {}});
    }
}

void GameSimulation::detonateAt(const Vec3& center, float radius, float maxDmg, PlayerId attacker, const char* cause) {
    std::vector<BodyId> affected;
    m_world.overlapSphere(center, radius, affected, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false);

    for (BodyId id : affected) {
        const RigidBody* bodyRO = m_world.getBody(id);
        if (!bodyRO) continue;

        Vec3 diff = bodyRO->position() - center;
        float dist = diff.length();
        Vec3 pushDir = (dist > 0.05f) ? (diff / dist) : Vec3::unitY();
        float falloff = clamp(1.0f - dist / radius, 0.18f, 1.0f);

        // Damage destructible walls & chain-detonate explosive barrels!
        auto dIt = m_dynamics.find(id);
        if (dIt != m_dynamics.end() && (dIt->second.isDestructible || dIt->second.isExplosiveBarrel)) {
            damageObject(id, maxDmg * falloff * 1.15f, attacker);
        }

        RigidBody* body = m_world.getBody(id);
        if (!body || !body->isDynamic()) continue;

        body->wakeUp();
        auto pIt = m_bodyToPlayer.find(id);
        if (pIt != m_bodyToPlayer.end()) {
            body->applyImpulse((pushDir + Vec3{0.0f, 0.35f, 0.0f}).normalized() * (700.0f * falloff));
            auto vIt = m_players.find(pIt->second);
            if (vIt != m_players.end()) {
                const float selfScale = (vIt->second.id == attacker) ? 0.35f : 1.0f;
                damagePlayer(vIt->second, maxDmg * falloff * selfScale, attacker, cause, true);
            }
        } else {
            body->applyImpulse((pushDir + Vec3{0.0f, 0.5f, 0.0f}).normalized() * (32.0f * falloff));
            if (dIt != m_dynamics.end()) {
                dIt->second.lastManipulator = attacker;
            }
        }
    }

    m_events.push_back({SimEventType::Explosion, center, center, radius, {1.0f, 0.45f, 0.1f, 1.0f}, attacker, false, {}});
}

void GameSimulation::triggerExplosion(PlayerRecord& shooter) {
    if (shooter.pushCooldown > 0.0f || m_matchOver) return;
    shooter.pushCooldown = 0.65f;

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);

    RaycastHit hit;
    Vec3 center = eye + dir * 7.0f;
    if (m_world.raycast(Ray(eye, dir, 18.0f), hit, LAYER_WORLD | LAYER_DYNAMIC | LAYER_PLAYER, false, shooter.bodyId)) {
        center = hit.point + hit.normal * 0.4f;
    }
    detonateAt(center, 6.0f, 38.0f, shooter.id, "Explosion");
}

void GameSimulation::doGravityShift(PlayerRecord& shooter) {
    if (shooter.gravityShiftCooldown > 0.0f || m_matchOver) return;

    const Vec3 eye = playerEyePos(shooter);
    const Vec3 dir = playerAimDir(shooter);
    const Vec3 up = shooter.gravityBasis.rotate(Vec3::unitY()).normalized();

    RaycastHit hit;
    if (!m_world.raycast(Ray(eye, dir, 60.0f), hit, LAYER_WORLD, false, shooter.bodyId)) return;
    if (!shooter.vitals.consumeStamina(m_playerCfg.gravityShiftStaminaCost)) return;

    shooter.gravityShiftCooldown = GRAVITY_SHIFT_COOLDOWN;
    shooter.fallDamageImmuneTimer = 3.5f;
    shooter.peakFallSpeed = 0.0f;
    const float mag = (m_lowGravity || m_activeMutator == RoundMutator::MoonGravity) ? 3.5f : 9.81f;
    const Vec3 newG = (-hit.normal.normalized()) * mag;
    m_gravity.setPersonalGravity(shooter.bodyId, newG, &m_world);
    m_events.push_back({SimEventType::Laser, eye - up * 0.12f, hit.point, 0.0f, {0.65f, 0.30f, 1.0f, 1.0f}, shooter.id, false, {}});
}

void GameSimulation::spawnGravityWell(const Vec3& center, float duration) {
    GravityZone singularity;
    singularity.isSphere = true;
    singularity.transform = Transform(center);
    singularity.radius = 7.5f;
    singularity.mode = GravityZoneMode::Radial;
    singularity.radialStrength = 38.0f; // Strong enough to curve incoming rockets & suck players!
    singularity.priority = 30;
    singularity.lifetime = duration;
    singularity.maxLifetime = duration;
    const std::uint32_t zid = m_gravity.addZone(singularity, &m_world);
    m_gravityZoneColors[zid] = {0.38f, 0.14f, 0.92f, 0.24f};
}

PowerupType GameSimulation::rollPowerupType(PowerupType configured) {
    if (configured != PowerupType::Random) return configured;
    std::uniform_int_distribution<int> dist(1, 3);
    return static_cast<PowerupType>(dist(m_rng));
}

void GameSimulation::updatePowerups(float simDt) {
    if (m_matchOver) return;
    for (PowerupRecord& pu : m_powerups) {
        if (!pu.available) {
            pu.respawnTimer -= simDt;
            if (pu.respawnTimer <= 0.0f) {
                pu.available = true;
                pu.respawnTimer = 0.0f;
                pu.activeType = rollPowerupType(pu.configuredType);
            }
            continue;
        }

        for (auto& [pid, p] : m_players) {
            if (!p.vitals.isAlive()) continue;
            const RigidBody* pb = m_world.getBody(p.bodyId);
            if (!pb) continue;
            if (distanceSq(pb->position(), pu.position) > 1.75f * 1.75f) continue;

            // Consume power-up and apply server-authoritative buff!
            pu.available = false;
            pu.respawnTimer = pu.respawnDuration;

            SimEvent kf;
            kf.type = SimEventType::KillFeed;
            if (pu.activeType == PowerupType::Heal) {
                p.vitals.heal(55.0f);
                kf.color = {0.20f, 0.95f, 0.45f, 1.0f};
                kf.text = p.name + " recupere +55 PV !";
            } else if (pu.activeType == PowerupType::SpeedBoost) {
                p.speedBoostTimer = 8.0f;
                kf.color = {0.20f, 0.90f, 1.0f, 1.0f};
                kf.text = p.name + " active Boost Vitesse (8s) !";
            } else {
                p.staminaBoostTimer = 8.0f;
                p.vitals.restoreStamina(100.0f);
                kf.color = {1.0f, 0.86f, 0.20f, 1.0f};
                kf.text = p.name + " active Stamina Max (8s) !";
            }
            m_events.push_back(std::move(kf));
            break;
        }
    }
}

void GameSimulation::updateTeleporters(float simDt) {
    // Decrement per-body anti-loop cooldowns
    for (auto it = m_teleportCooldowns.begin(); it != m_teleportCooldowns.end(); ) {
        it->second -= simDt;
        if (it->second <= 0.0f) it = m_teleportCooldowns.erase(it);
        else ++it;
    }

    if (m_map.teleporters.empty()) return;

    auto findTarget = [&](std::uint32_t targetId) -> const MapTeleporter* {
        for (const auto& t : m_map.teleporters) {
            if (t.id == targetId) return &t;
        }
        return nullptr;
    };

    auto computeRedirectedVel = [](const MapTeleporter& src, const MapTeleporter& dst, const Vec3& vIn) -> Vec3 {
        const Quat qSrc = eulerDegToQuat(src.rotationDeg);
        const Quat qDst = eulerDegToQuat(dst.rotationDeg);
        const Vec3 exitDir = qDst.rotate({0.0f, 0.0f, 1.0f}).normalized();
        const float inSpeed = vIn.length();
        const float outSpeed = std::max(inSpeed * src.exitBoost, src.minExitSpeed);

        if (inSpeed < 0.25f) {
            return exitDir * outSpeed;
        }
        // Preserve lateral/vertical deflection relative to entry portal, always projecting outward along +Z of exit!
        Vec3 localV = qSrc.conjugate().rotate(vIn);
        localV.z = std::max(std::abs(localV.z), inSpeed * 0.72f);
        Vec3 outDir = qDst.rotate(localV).normalized();
        if (dot(outDir, exitDir) < 0.5f) {
            outDir = exitDir;
        }
        return outDir * outSpeed;
    };

    for (const MapTeleporter& src : m_map.teleporters) {
        const MapTeleporter* dst = findTarget(src.targetId);
        if (!dst || dst->id == src.id) continue;

        const Quat qDst = eulerDegToQuat(dst->rotationDeg);
        const Vec3 exitDir = qDst.rotate({0.0f, 0.0f, 1.0f}).normalized();
        const Vec3 exitPos = dst->position + exitDir * (dst->radius + 0.55f);
        const float triggerR2 = src.radius * src.radius;

        // 1. Teleport alive players (preserving speed & redirecting aim yaw along exit portal!)
        for (auto& [pid, p] : m_players) {
            if (!p.vitals.isAlive()) continue;
            if (m_teleportCooldowns.find(p.bodyId) != m_teleportCooldowns.end()) continue;
            RigidBody* body = m_world.getBody(p.bodyId);
            if (!body) continue;
            if (distanceSq(body->position(), src.position) > triggerR2) continue;

            const Vec3 vOut = computeRedirectedVel(src, *dst, body->linearVelocity());
            RigidBodyMotionState st = body->motionState();
            st.transform.position = exitPos;
            st.linearVelocity = vOut;
            st.isSleeping = false;
            body->setMotionState(st, true);

            p.grappleActive = false;
            p.grappleTargetBody = INVALID_BODY_ID;
            p.peakFallSpeed = 0.0f;
            p.lastGroundVel = Vec3::zero();

            const Vec3 localExit = p.gravityBasis.conjugate().rotate(exitDir);
            float newYaw = p.yaw;
            if (localExit.x * localExit.x + localExit.z * localExit.z > 1e-4f) {
                newYaw = std::atan2(localExit.x, -localExit.z);
                p.yaw = newYaw;
            }
            m_teleportCooldowns[p.bodyId] = 0.35f;

            SimEvent ev;
            ev.type = SimEventType::Teleport;
            ev.start = src.position;
            ev.end = exitPos;
            ev.radius = newYaw;
            ev.color = dst->color;
            ev.actorId = p.id;
            ev.flag = true;
            m_events.push_back(ev);
        }

        // 2. Teleport dynamic props & projectiles (rockets, bouncy bullets, barrels, crates, oddball!)
        for (auto& [bid, dr] : m_dynamics) {
            if (dr.isDestructible) continue; // Static destructible walls never teleport
            if (m_teleportCooldowns.find(bid) != m_teleportCooldowns.end()) continue;
            RigidBody* body = m_world.getBody(bid);
            if (!body || !body->isDynamic()) continue;
            if (distanceSq(body->position(), src.position) > triggerR2) continue;

            const Vec3 vOut = computeRedirectedVel(src, *dst, body->linearVelocity());
            RigidBodyMotionState st = body->motionState();
            st.transform.position = exitPos;
            st.linearVelocity = vOut;
            st.isSleeping = false;
            body->setMotionState(st, true);
            m_teleportCooldowns[bid] = 0.30f;

            m_events.push_back({SimEventType::Laser, src.position, exitPos, 0.0f, dst->color, dr.ownerId, false, {}});
        }
    }
}

void GameSimulation::stepTick(float fixedDt) {
    // Final-kill 3-second cinematic slow-motion!
    float simDt = fixedDt;
    if (m_matchOver) {
        if (m_slowMoTimer > 0.0f) {
            m_slowMoTimer = std::max(0.0f, m_slowMoTimer - fixedDt);
            simDt = fixedDt * 0.22f; // 22% bullet-time!
        }
        m_matchRestartTimer -= fixedDt;
        if (m_matchRestartTimer <= 0.0f) {
            startNewRound();
            return;
        }
    }

    // Global gravity change cooldown (shared across all players to prevent B/G spam)
    m_globalGravityCooldown = std::max(0.0f, m_globalGravityCooldown - simDt);

    // Periodic Gravity Inversion Mutator (flips global gravity every 15 seconds!)
    if (!m_matchOver && m_activeMutator == RoundMutator::PeriodicInvert) {
        m_mutatorCountdown -= simDt;
        if (m_mutatorCountdown <= 0.0f) {
            m_mutatorCountdown = 15.0f;
            m_invertedGravity = !m_invertedGravity;
            m_lastGravityChanger = INVALID_PLAYER_ID;
            updateGlobalGravity();
            for (auto& [pid, pr] : m_players) {
                pr.fallDamageImmuneTimer = 4.0f;
                pr.peakFallSpeed = 0.0f;
            }
            SimEvent ev;
            ev.type = SimEventType::KillFeed;
            ev.color = {0.75f, 0.45f, 1.0f, 1.0f};
            ev.text = m_invertedGravity ? "GRAVITE INVERSEE (+Y) !" : "GRAVITE NORMALE (-Y) !";
            m_events.push_back(std::move(ev));
        }
    }

    // Step GravitySystem + amplify singularity pull on projectiles (curves enemy rockets & bouncy bullets!)
    m_gravity.step(m_world, simDt);
    for (BodyId projId : m_projectiles) {
        if (RigidBody* pb = m_world.getBody(projId)) {
            for (const GravityZone& z : m_gravity.zones()) {
                if (z.mode == GravityZoneMode::Radial && z.containsPoint(pb->position())) {
                    // Full singularity pull on projectiles so rockets curve dramatically around gravity wells!
                    pb->setGravityOverride(z.evaluate(pb->position(), m_gravity.defaultGravity()) * 2.2f);
                    break;
                }
            }
        }
    }

    // Update Oddball hot-potato logic
    updateOddball(simDt);

    // Update moving kinematic platforms FIRST so players standing on them read exact tick velocity!
    const float nextSimTime = m_simTime + simDt;
    for (const KinematicRecord& k : m_kinematics) {
        if (RigidBody* plat = m_world.getBody(k.bodyId)) {
            const float vx = (k.velFreq.x != 0.0f) ? std::cos(nextSimTime * k.velFreq.x) * k.velAmp.x : 0.0f;
            const float vy = (k.velFreq.y != 0.0f) ? std::sin(nextSimTime * k.velFreq.y) * k.velAmp.y : 0.0f;
            const float vz = (k.velFreq.z != 0.0f) ? std::cos(nextSimTime * k.velFreq.z) * k.velAmp.z : 0.0f;
            plat->setLinearVelocity({vx, vy, vz});
        }
    }

    // Update all players & AI bots
    for (auto& [pid, p] : m_players) {
        if (p.isBot && !m_matchOver) {
            updateBotAI(p, simDt);
        }

        const std::uint16_t btns = p.latchedButtons | p.latestInput.buttons;
        p.latchedButtons = 0;
        p.lastProcessedInputTick = p.latestInput.tick;
        p.weapon = p.latestInput.weapon;

        p.vitals.update(simDt);
        p.speedBoostTimer = std::max(0.0f, p.speedBoostTimer - simDt);
        p.staminaBoostTimer = std::max(0.0f, p.staminaBoostTimer - simDt);
        p.overdriveTimer = std::max(0.0f, p.overdriveTimer - simDt);
        if (m_activeMutator == RoundMutator::InfiniteGrapple) {
            p.vitals.restoreStamina(22.0f * simDt);
        }
        if (p.currentStreak >= 3) {
            p.vitals.restoreStamina(15.0f * simDt);
        }
        if (p.staminaBoostTimer > 0.0f || p.overdriveTimer > 0.0f) {
            p.vitals.restoreStamina(65.0f * simDt);
        }
        p.shootCooldown = std::max(0.0f, p.shootCooldown - simDt * (p.overdriveTimer > 0.0f ? 1.35f : 1.0f));
        p.pushCooldown = std::max(0.0f, p.pushCooldown - simDt);
        p.dashCooldown = std::max(0.0f, p.dashCooldown - simDt * ((p.staminaBoostTimer > 0.0f || p.overdriveTimer > 0.0f) ? 2.0f : 1.0f));
        p.meleeCooldown = std::max(0.0f, p.meleeCooldown - simDt);
        p.glideCooldown = std::max(0.0f, p.glideCooldown - simDt * ((p.staminaBoostTimer > 0.0f || p.overdriveTimer > 0.0f) ? 2.0f : 1.0f));
        p.gravityShiftCooldown = std::max(0.0f, p.gravityShiftCooldown - simDt);
        p.gravityGunCooldown = std::max(0.0f, p.gravityGunCooldown - simDt);
        p.fallDamageImmuneTimer = std::max(0.0f, p.fallDamageImmuneTimer - simDt);
        if (p.pulseReloadTimer > 0.0f) {
            p.pulseReloadTimer -= simDt * (p.overdriveTimer > 0.0f ? 1.5f : 1.0f);
            if (p.pulseReloadTimer <= 0.0f) {
                p.pulseReloadTimer = 0.0f;
                p.pulseAmmo = primaryMagSize();
            }
        }

        p.yaw = p.latestInput.yaw;
        p.pitch = clamp(p.latestInput.pitch, -1.45f, 1.45f);

        RigidBody* body = m_world.getBody(p.bodyId);
        if (!body) continue;

        const Vec3 oldUp = p.gravityBasis.rotate(Vec3::unitY()).normalized();
        const Vec3 effG = m_gravity.computeGravityFor(p.bodyId, body->position());
        if (effG.lengthSq() > 0.25f) {
            p.gravityBasis = alignUpQuaternion(p.gravityBasis, (-effG).normalized());
        }
        const Vec3 newUp = p.gravityBasis.rotate(Vec3::unitY()).normalized();
        if (dot(oldUp, newUp) < 0.85f) {
            p.fallDamageImmuneTimer = std::max(p.fallDamageImmuneTimer, 3.0f);
            p.peakFallSpeed = 0.0f;
        }
        body->setOrientation(Quat::slerp(body->orientation(), p.gravityBasis, clamp(12.0f * simDt, 0.0f, 1.0f)));

        const Vec3 up = p.gravityBasis.rotate(Vec3::unitY()).normalized();

        if (!p.vitals.isAlive()) {
            p.grappleActive = false;
            p.gliding = false;
            Vec3 vel = body->linearVelocity();
            const Vec3 vN = up * dot(vel, up);
            Vec3 vT = vel - vN;
            vT *= (1.0f - clamp(8.0f * simDt, 0.0f, 1.0f));
            body->setLinearVelocity(vT + vN);
            if (!m_matchOver && p.vitals.readyToRespawn()) {
                respawnPlayer(p);
            }
            continue;
        }

        if ((btns & BTN_TOGGLE_LOW_G) && m_globalGravityCooldown <= 0.0f && !m_matchOver) {
            m_lowGravity = !m_lowGravity;
            m_globalGravityCooldown = GLOBAL_GRAVITY_COOLDOWN;
            updateGlobalGravity();
            for (auto& [opid, op] : m_players) {
                op.fallDamageImmuneTimer = 4.0f;
                op.peakFallSpeed = 0.0f;
            }
            SimEvent ev;
            ev.type = SimEventType::KillFeed;
            ev.color = {0.35f, 0.88f, 1.0f, 1.0f};
            ev.text = p.name + (m_lowGravity ? " active la Gravite Lunaire !" : " retablit la Gravite Normale !");
            m_events.push_back(std::move(ev));
        }
        if ((btns & BTN_INVERT_GLOBAL) && m_globalGravityCooldown <= 0.0f && !m_matchOver) {
            m_invertedGravity = !m_invertedGravity;
            m_lastGravityChanger = p.id;
            m_globalGravityCooldown = GLOBAL_GRAVITY_COOLDOWN;
            updateGlobalGravity();
            for (auto& [opid, op] : m_players) {
                op.fallDamageImmuneTimer = 4.0f;
                op.peakFallSpeed = 0.0f;
            }
            SimEvent ev;
            ev.type = SimEventType::KillFeed;
            ev.color = {0.78f, 0.42f, 1.0f, 1.0f};
            ev.text = p.name + (m_invertedGravity ? " INVERSE la gravite globale !" : " remet la gravite au sol !");
            m_events.push_back(std::move(ev));
        }

        Vec3 vel = body->linearVelocity();
        Vec3 groundVel = Vec3::zero();
        const bool grounded = samplePlayerGround(p, groundVel);
        const Vec3 gN = up * dot(groundVel, up);
        const Vec3 gT = groundVel - gN;
        const float normalSpeed = dot(vel - groundVel, up);

        if (!grounded) {
            if (normalSpeed < 0.0f) p.peakFallSpeed = std::max(p.peakFallSpeed, -normalSpeed);
            p.lastGroundVel = Vec3::zero();
        } else if (!p.wasGrounded) {
            // Reduced & capped fall damage, and ZERO fall damage after any gravity change!
            if (p.fallDamageImmuneTimer <= 0.0f && p.peakFallSpeed > m_playerCfg.fallDamageThreshold) {
                const float dmg = std::min(35.0f, (p.peakFallSpeed - m_playerCfg.fallDamageThreshold) * m_playerCfg.fallDamageScale);
                damagePlayer(p, dmg, INVALID_PLAYER_ID, "Chute", true);
            }
            p.peakFallSpeed = 0.0f;
            p.lastGroundVel = gT;
        }
        p.wasGrounded = grounded;
        if (!p.vitals.isAlive()) continue;

        const Quat qYaw = Quat::fromAxisAngle(Vec3::unitY(), -p.yaw);
        const Vec3 hFwd = (p.gravityBasis * qYaw).rotate({0.0f, 0.0f, -1.0f});
        const Vec3 hRight = (p.gravityBasis * qYaw).rotate({1.0f, 0.0f, 0.0f});

        Vec3 moveDir = hFwd * clamp(p.latestInput.moveForward, -1.0f, 1.0f)
                     + hRight * clamp(p.latestInput.moveRight, -1.0f, 1.0f);
        const bool isMoving = moveDir.lengthSq() > 0.001f;
        if (isMoving) moveDir.normalize();

        const bool wantSprint = (btns & BTN_SPRINT) != 0;
        const bool sprinting = wantSprint && isMoving && p.vitals.consumeSprint(simDt);
        float speedMult = (p.speedBoostTimer > 0.0f) ? 1.45f : 1.0f;
        if (p.isBot) speedMult *= 0.82f;
        if (p.overdriveTimer > 0.0f) speedMult *= 1.20f;
        else if (p.currentStreak >= 3) speedMult *= 1.15f;
        const float speed = (sprinting ? m_playerCfg.sprintSpeed : m_playerCfg.walkSpeed) * speedMult;
        const float accelRate = grounded ? m_playerCfg.groundAccel : (p.grappleActive ? 2.2f : m_playerCfg.airAccel);

        Vec3 vN = up * dot(vel, up);
        Vec3 vT = vel - vN;
        if (grounded) {
            // Move in the moving platform's reference frame so standing/walking on platforms has zero slip!
            Vec3 relVT = vT - p.lastGroundVel;
            if (!p.grappleActive || isMoving) {
                relVT += (moveDir * speed - relVT) * clamp(accelRate * simDt, 0.0f, 1.0f);
            }
            vT = relVT + gT;
            p.lastGroundVel = gT;

            // Keep player smoothly seated on downward-moving vertical platforms
            if (!p.grappleActive && dot(gN, up) < -0.05f && dot(vN - gN, up) > 0.0f && dot(vN - gN, up) < 2.5f) {
                vN = gN;
            }
        } else if (!p.grappleActive || isMoving) {
            vT += (moveDir * speed - vT) * clamp(accelRate * simDt, 0.0f, 1.0f);
        }

        if ((btns & BTN_JUMP) && !p.grappleActive && grounded && p.vitals.consumeJump()) {
            const bool moon = m_lowGravity || (m_activeMutator == RoundMutator::MoonGravity);
            vN = gN + up * (moon ? m_playerCfg.lowGravityJumpSpeed : m_playerCfg.jumpSpeed);
            p.lastGroundVel = Vec3::zero();
        }

        // Glider (Planeur): hold SPACE in mid-air while descending to deploy wings & soar across the arena!
        const bool wantGlide = (btns & BTN_GLIDE) != 0;
        const float vertSpeed = dot(vN, up);
        const bool glideAllowed = p.gliding || (p.glideCooldown <= 0.0f);
        const bool canGlide = wantGlide && glideAllowed && !grounded && !p.grappleActive && (vertSpeed < 0.8f) && !p.vitals.isExhausted() && p.vitals.stamina() > 1.0f;
        if (canGlide) {
            p.gliding = true;
            if (m_activeMutator != RoundMutator::InfiniteGrapple && p.staminaBoostTimer <= 0.0f && p.overdriveTimer <= 0.0f) {
                p.vitals.consumeStamina(7.5f * simDt);
            }
            // Gentle lift capping fall speed + zero fall damage while gliding
            const float targetSink = -2.2f;
            const float newVert = vertSpeed + (targetSink - vertSpeed) * clamp(10.0f * simDt, 0.0f, 1.0f);
            vN = up * newVert;
            p.peakFallSpeed = 0.0f;

            // Smooth aerodynamic gliding: steer toward moveDir (or forward look) while preserving fast launch momentum!
            const Vec3 glideDir = isMoving ? moveDir : hFwd.normalized();
            const float baseGlideSpeed = 12.2f * speedMult;
            const float curHorizSpeed = vT.length();
            const float desiredSpeed = std::max(baseGlideSpeed, curHorizSpeed * (1.0f - 0.15f * simDt));
            const Vec3 targetGlideVT = glideDir * desiredSpeed;
            vT += (targetGlideVT - vT) * clamp(5.2f * simDt, 0.0f, 1.0f);
        } else {
            if (p.gliding) {
                p.glideCooldown = GLIDE_COOLDOWN;
            }
            p.gliding = false;
        }
        body->setLinearVelocity(vT + vN);

        // Grappling Hook physics (swing + pull + slingshot jump!)
        updateGrapple(p, *body, (btns & BTN_GRAPPLE) != 0, (btns & BTN_JUMP) != 0, simDt);

        // Air Dash (directional burst in local gravity frame, consumes stamina)
        if (btns & BTN_AIR_DASH) {
            doAirDash(p, *body, moveDir, isMoving, grounded);
        }

        // Weapons, Manual Reload / Killstreak Overdrive [R], Melee Knife & Gravity Abilities
        if (btns & BTN_KILLSTREAK) {
            if (p.killstreakReady) {
                activateKillstreak(p);
            } else if (p.pulseReloadTimer <= 0.0f && p.pulseAmmo < primaryMagSize()) {
                p.pulseReloadTimer = primaryReloadTime();
            }
        }
        if (btns & BTN_MELEE)                                        doMeleeAttack(p);
        if (btns & BTN_SHOOT)                                        fireActiveWeapon(p);
        if ((btns & BTN_GRAVITY_SHIFT) || (btns & BTN_RAYCAST_PUSH)) doGravityShift(p);
        if (btns & BTN_GRAVITY_RESET) {
            m_gravity.clearPersonalGravity(p.bodyId, &m_world);
            p.fallDamageImmuneTimer = 3.5f;
            p.peakFallSpeed = 0.0f;
        }
        if (btns & BTN_EXPLODE)                                      triggerExplosion(p);
        if (btns & BTN_GRAVITY_VORTEX) {
            if (p.vitals.consumeStamina(20.0f)) {
                const Vec3 eye = playerEyePos(p);
                const Vec3 dir = playerAimDir(p);
                RaycastHit hit;
                Vec3 center = eye + dir * 8.0f;
                if (m_world.raycast(Ray(eye, dir, 22.0f), hit, LAYER_WORLD | LAYER_DYNAMIC, false, p.bodyId)) {
                    center = hit.point + hit.normal * 2.2f;
                }
                spawnGravityWell(center, 3.0f);
                m_events.push_back({SimEventType::Laser, eye - up * 0.12f, center, 0.0f, {0.55f, 0.35f, 1.0f, 1.0f}, p.id, false, {}});
            }
        }
    }

    m_simTime = nextSimTime;
    ++m_tick;

    m_world.fixedStep(simDt);

    // Momentum-preserving Teleporters & Server-Managed Power-up Pickups
    updateTeleporters(simDt);
    updatePowerups(simDt);

    // Process rocket & barrel chain detonations (loop so barrel-to-barrel chain reactions resolve!)
    int chainGuard = 0;
    while (!m_pendingDetonations.empty() && chainGuard++ < 4) {
        std::vector<PendingDetonation> batch;
        batch.swap(m_pendingDetonations);
        std::unordered_set<BodyId> done;
        for (const auto& det : batch) {
            if (!done.insert(det.bodyId).second) continue;
            if (m_dynamics.erase(det.bodyId) > 0) {
                m_world.destroyBody(det.bodyId);
                m_projectiles.erase(std::remove(m_projectiles.begin(), m_projectiles.end(), det.bodyId), m_projectiles.end());
                detonateAt(det.position, det.radius, det.maxDmg, det.ownerId, det.cause);
            }
        }
    }

    for (const PendingJump& pj : m_pendingJumps) {
        if (RigidBody* b = m_world.getBody(pj.bodyId)) {
            if (b->isDynamic()) {
                b->wakeUp();
                Vec3 v = b->linearVelocity();
                const float scale = (m_lowGravity || m_activeMutator == RoundMutator::MoonGravity) ? 0.65f : 1.0f;
                if (std::abs(pj.impulse.x) > EPSILON) v.x = pj.impulse.x * scale;
                if (std::abs(pj.impulse.y) > EPSILON) v.y = pj.impulse.y * scale;
                if (std::abs(pj.impulse.z) > EPSILON) v.z = pj.impulse.z * scale;
                b->setLinearVelocity(v);
            }
        }
    }
    m_pendingJumps.clear();

    for (auto& [pid, p] : m_players) {
        if (p.pendingImpactDamage > 0.0f) {
            const char* cause = p.lastDamageCause.empty() ? "Impact" : p.lastDamageCause.c_str();
            damagePlayer(p, p.pendingImpactDamage, p.lastAttacker, cause, false);
            p.pendingImpactDamage = 0.0f;
            p.lastAttacker = INVALID_PLAYER_ID;
            p.lastDamageCause.clear();
        }
        if (p.vitals.isAlive()) {
            for (BodyId hid : p.activeHazards) {
                auto it = m_utilityZones.find(hid);
                const float rate = (it != m_utilityZones.end()) ? it->second.rate : 28.0f;
                damagePlayer(p, rate * simDt, INVALID_PLAYER_ID, "Danger", true);
            }
            for (BodyId hid : p.activeHeals) {
                auto it = m_utilityZones.find(hid);
                const float rate = (it != m_utilityZones.end()) ? it->second.rate : 35.0f;
                p.vitals.heal(rate * simDt);
                p.vitals.restoreStamina(rate * 1.3f * simDt);
            }
        }
    }

    for (auto it = m_projectiles.begin(); it != m_projectiles.end(); ) {
        auto dIt = m_dynamics.find(*it);
        if (dIt == m_dynamics.end()) {
            it = m_projectiles.erase(it);
            continue;
        }
        if (dIt->second.lifetime > 0.0f) {
            dIt->second.lifetime -= simDt;
            if (dIt->second.lifetime <= 0.0f) {
                m_world.destroyBody(*it);
                m_dynamics.erase(dIt);
                it = m_projectiles.erase(it);
                continue;
            }
        }
        ++it;
    }
}

WorldSnapshot GameSimulation::buildSnapshot() const {
    WorldSnapshot snap;
    snap.tick = m_tick;
    snap.roundId = m_roundId;
    snap.simTime = m_simTime;
    snap.lowGravity = m_lowGravity || (m_activeMutator == RoundMutator::MoonGravity);
    snap.invertedGravity = m_invertedGravity;
    snap.globalGravityCooldown = m_globalGravityCooldown;
    snap.gameMode = m_settings.gameMode;
    snap.activeMutator = m_activeMutator;
    snap.mutatorCountdown = m_mutatorCountdown;
    snap.oddballCarrierId = m_oddballCarrierId;
    snap.oddballHeavyPhase = m_oddballHeavyPhase;
    snap.fragLimit = m_settings.scoreLimit;
    snap.matchOver = m_matchOver;
    snap.slowMoActive = m_matchOver && m_slowMoTimer > 0.0f;
    snap.winnerId = m_winnerId;
    snap.winnerName = m_winnerName;
    snap.matchRestartTimer = m_matchRestartTimer;

    snap.players.reserve(m_players.size());
    for (const auto& [pid, p] : m_players) {
        const RigidBody* b = m_world.getBody(p.bodyId);
        PlayerNetState ps;
        ps.id = p.id;
        ps.name = p.name;
        ps.isBot = p.isBot;
        ps.lastInputTick = p.lastProcessedInputTick;
        if (b) {
            ps.position = b->position();
            ps.velocity = b->linearVelocity();
        }
        ps.gravityBasis = p.gravityBasis;
        ps.yaw = p.yaw;
        ps.pitch = p.pitch;
        ps.health = p.vitals.health();
        ps.maxHealth = p.vitals.maxHealth();
        ps.stamina = p.vitals.stamina();
        ps.maxStamina = p.vitals.maxStamina();
        ps.damageFlash = p.vitals.damageFlash();
        ps.healFlash = p.vitals.healFlash();
        ps.alive = p.vitals.isAlive();
        ps.exhausted = p.vitals.isExhausted();
        ps.grappleActive = p.grappleActive;
        ps.gliding = p.gliding;
        ps.grappleAnchor = p.grappleAnchor;
        ps.weapon = p.weapon;
        ps.weaponCooldownRatio = (p.shootCooldownMax > EPSILON) ? clamp(p.shootCooldown / p.shootCooldownMax, 0.0f, 1.0f) : 0.0f;
        ps.dashCooldownRatio = clamp(p.dashCooldown / AIR_DASH_COOLDOWN, 0.0f, 1.0f);
        ps.meleeCooldownRatio = clamp(p.meleeCooldown / MELEE_COOLDOWN, 0.0f, 1.0f);
        ps.glideCooldownRatio = clamp(p.glideCooldown / GLIDE_COOLDOWN, 0.0f, 1.0f);
        ps.gravityShiftCooldownRatio = clamp(p.gravityShiftCooldown / GRAVITY_SHIFT_COOLDOWN, 0.0f, 1.0f);
        ps.gravityGunCooldownRatio = clamp(p.gravityGunCooldown / GRAVITY_GUN_COOLDOWN, 0.0f, 1.0f);
        ps.pulseAmmo = static_cast<std::uint8_t>(std::clamp(p.pulseAmmo, 0, primaryMagSize()));
        ps.pulseReloadRatio = clamp(p.pulseReloadTimer / primaryReloadTime(), 0.0f, 1.0f);
        ps.speedBoostTimer = p.speedBoostTimer;
        ps.staminaBoostTimer = p.staminaBoostTimer;
        ps.overdriveTimer = p.overdriveTimer;
        ps.kills = p.kills;
        ps.deaths = p.deaths;
        ps.currentStreak = p.currentStreak;
        ps.bestStreak = p.bestStreak;
        ps.pingMs = p.pingMs;
        ps.weaponUpgraded = p.weaponUpgraded;
        ps.killstreakReady = p.killstreakReady;
        ps.color = p.color;
        snap.players.push_back(std::move(ps));
    }

    snap.bodies.reserve(m_dynamics.size());
    for (const auto& [bid, dr] : m_dynamics) {
        const RigidBody* b = m_world.getBody(bid);
        if (!b) continue;
        DynamicBodyNetState bs;
        bs.netId = dr.netId;
        bs.shape = dr.shape;
        bs.transform = b->transform();
        bs.halfExtents = dr.halfExtents;
        bs.radius = dr.radius;
        bs.halfHeight = dr.halfHeight;
        bs.color = dr.color;
        bs.isSleeping = b->isSleeping();
        snap.bodies.push_back(bs);
    }

    snap.gravityZones.reserve(m_gravity.zones().size());
    for (const GravityZone& z : m_gravity.zones()) {
        GravityZoneNetState gz;
        gz.id = z.id;
        gz.isSphere = z.isSphere;
        gz.transform = z.transform;
        gz.halfExtents = z.halfExtents;
        gz.radius = z.radius;
        gz.mode = z.mode;
        gz.gravity = z.gravity;
        gz.lifetime = z.lifetime;
        gz.maxLifetime = z.maxLifetime;
        auto cIt = m_gravityZoneColors.find(z.id);
        if (cIt != m_gravityZoneColors.end()) gz.color = cIt->second;
        snap.gravityZones.push_back(gz);
    }

    snap.powerups.reserve(m_powerups.size());
    for (const PowerupRecord& pr : m_powerups) {
        PowerupNetState ps;
        ps.id = pr.id;
        ps.position = pr.position;
        ps.activeType = pr.activeType;
        ps.available = pr.available;
        ps.respawnTimer = pr.respawnTimer;
        snap.powerups.push_back(ps);
    }

    return snap;
}

std::vector<SimEvent> GameSimulation::drainEvents() {
    std::vector<SimEvent> out;
    out.swap(m_events);
    return out;
}

const PlayerNetState* GameSimulation::findPlayerState(PlayerId id) const {
    auto it = m_players.find(id);
    if (it == m_players.end()) return nullptr;
    const PlayerRecord& p = it->second;
    const RigidBody* b = m_world.getBody(p.bodyId);

    m_scratchPlayerState = PlayerNetState{};
    m_scratchPlayerState.id = p.id;
    m_scratchPlayerState.name = p.name;
    m_scratchPlayerState.isBot = p.isBot;
    m_scratchPlayerState.lastInputTick = p.lastProcessedInputTick;
    if (b) {
        m_scratchPlayerState.position = b->position();
        m_scratchPlayerState.velocity = b->linearVelocity();
    }
    m_scratchPlayerState.gravityBasis = p.gravityBasis;
    m_scratchPlayerState.yaw = p.yaw;
    m_scratchPlayerState.pitch = p.pitch;
    m_scratchPlayerState.health = p.vitals.health();
    m_scratchPlayerState.maxHealth = p.vitals.maxHealth();
    m_scratchPlayerState.stamina = p.vitals.stamina();
    m_scratchPlayerState.maxStamina = p.vitals.maxStamina();
    m_scratchPlayerState.damageFlash = p.vitals.damageFlash();
    m_scratchPlayerState.healFlash = p.vitals.healFlash();
    m_scratchPlayerState.alive = p.vitals.isAlive();
    m_scratchPlayerState.exhausted = p.vitals.isExhausted();
    m_scratchPlayerState.grappleActive = p.grappleActive;
    m_scratchPlayerState.gliding = p.gliding;
    m_scratchPlayerState.grappleAnchor = p.grappleAnchor;
    m_scratchPlayerState.weapon = p.weapon;
    m_scratchPlayerState.weaponCooldownRatio = (p.shootCooldownMax > EPSILON) ? clamp(p.shootCooldown / p.shootCooldownMax, 0.0f, 1.0f) : 0.0f;
    m_scratchPlayerState.dashCooldownRatio = clamp(p.dashCooldown / AIR_DASH_COOLDOWN, 0.0f, 1.0f);
    m_scratchPlayerState.meleeCooldownRatio = clamp(p.meleeCooldown / MELEE_COOLDOWN, 0.0f, 1.0f);
    m_scratchPlayerState.glideCooldownRatio = clamp(p.glideCooldown / GLIDE_COOLDOWN, 0.0f, 1.0f);
    m_scratchPlayerState.gravityShiftCooldownRatio = clamp(p.gravityShiftCooldown / GRAVITY_SHIFT_COOLDOWN, 0.0f, 1.0f);
    m_scratchPlayerState.gravityGunCooldownRatio = clamp(p.gravityGunCooldown / GRAVITY_GUN_COOLDOWN, 0.0f, 1.0f);
    m_scratchPlayerState.pulseAmmo = static_cast<std::uint8_t>(std::clamp(p.pulseAmmo, 0, primaryMagSize()));
    m_scratchPlayerState.pulseReloadRatio = clamp(p.pulseReloadTimer / primaryReloadTime(), 0.0f, 1.0f);
    m_scratchPlayerState.speedBoostTimer = p.speedBoostTimer;
    m_scratchPlayerState.staminaBoostTimer = p.staminaBoostTimer;
    m_scratchPlayerState.overdriveTimer = p.overdriveTimer;
    m_scratchPlayerState.kills = p.kills;
    m_scratchPlayerState.deaths = p.deaths;
    m_scratchPlayerState.currentStreak = p.currentStreak;
    m_scratchPlayerState.bestStreak = p.bestStreak;
    m_scratchPlayerState.pingMs = p.pingMs;
    m_scratchPlayerState.weaponUpgraded = p.weaponUpgraded;
    m_scratchPlayerState.killstreakReady = p.killstreakReady;
    m_scratchPlayerState.color = p.color;
    return &m_scratchPlayerState;
}

} // namespace game
