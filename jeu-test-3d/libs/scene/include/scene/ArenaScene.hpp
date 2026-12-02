#pragma once

#include "camera/Camera.hpp"
#include "gravity/GravitySystem.hpp"
#include "input/InputManager.hpp"
#include "map/MapData.hpp"
#include "player/PlayerController.hpp"
#include "renderer/Renderer.hpp"
#include "sim/GameSimulation.hpp"

#include <cstdint>
#include <phys3d/phys3d.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace game {

struct SceneStats {
    std::uint64_t tickCount{0};
    std::string mapName;
    std::size_t scoredTargets{0};
    std::size_t totalTargets{0};
    std::size_t bodyCount{0};
    std::size_t gravityZoneCount{0};
    int sleepingCount{0};
    int activeContacts{0};
    int totalCollisions{0};
    bool lowGravity{false};
    bool invertedGravity{false};
    bool debugMode{false};
    float health{100.0f};
    float maxHealth{100.0f};
    float stamina{100.0f};
    float maxStamina{100.0f};
    bool alive{true};
    bool exhausted{false};
    WeaponType activeWeapon{WeaponType::PulseRifle};
    float weaponCooldownRatio{0.0f};
    phys3d::Vec3 playerUp{0.0f, 1.0f, 0.0f};
};

class ArenaScene {
public:
    static constexpr float FIXED_DT = 1.0f / 60.0f;
    static constexpr int MAX_SUBSTEPS = 8;

    void loadMap(const MapData& map, Camera& camera);
    void reset(Camera& camera);

    void update(const FrameInput& input, Camera& camera, float frameDt);
    void render(Renderer& renderer, const Camera& camera, int width, int height);

    void shootBall(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void fireActiveWeapon(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void firePulseRifle(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void fireRocketLauncher(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void fireGravityDisruptor(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void detonateAt(const phys3d::Vec3& center, float radius);
    void raycastPush(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void spawnShape(phys3d::ShapeType shape, const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void triggerExplosion(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void gravityShift(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void spawnGravityVortex(const phys3d::Vec3& origin, const phys3d::Vec3& dir);
    void invertGlobalGravity();

    /// Executes a single deterministic 60 Hz simulation tick.
    void stepFixed(Camera& camera, const FrameInput& input, float fixedDt = FIXED_DT);

    [[nodiscard]] SceneStats stats() const;
    [[nodiscard]] const MapData& currentMap() const noexcept { return m_currentMap; }
    [[nodiscard]] const phys3d::PhysicsWorld& world() const noexcept { return m_world; }
    [[nodiscard]] const GravitySystem& gravity() const noexcept { return m_gravity; }

private:
    struct EntityVisual {
        Color4 color{0.8f, 0.8f, 0.8f, 1.0f};
    };

    struct KinematicEntry {
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        phys3d::Vec3 velAmp{0.0f, 0.0f, 0.0f};
        phys3d::Vec3 velFreq{0.0f, 0.0f, 0.0f};
    };

    struct UtilityZoneEntry {
        UtilityZoneType type{UtilityZoneType::JumpPad};
        phys3d::Vec3 impulse{0.0f, 14.5f, 0.0f};
        float rate{30.0f};
    };

    struct PendingJump {
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        phys3d::Vec3 impulse{0.0f, 14.5f, 0.0f};
    };

    struct PendingRocketDetonation {
        phys3d::BodyId rocketBodyId{phys3d::INVALID_BODY_ID};
        phys3d::Vec3 position{0.0f, 0.0f, 0.0f};
    };

    struct LaserEffect {
        phys3d::Vec3 start;
        phys3d::Vec3 end;
        Color4 color{1.0f, 0.92f, 0.2f, 1.0f};
        float timeLeft{0.0f};
    };

    struct ExplosionEffect {
        phys3d::Vec3 center;
        float radius{6.0f};
        float timeLeft{0.0f};
    };

    phys3d::BodyId addBody(const phys3d::RigidBodyDesc& desc, const Color4& color);
    void setupCallbacks();
    void updateGlobalGravity();
    void updateKinematicPlatforms();
    void processJumpLaunches();
    void updateEffects(float dt);
    void latchActions(const FrameInput& in);
    FrameInput consumeLatchedActions(const FrameInput& live);

    MapData m_currentMap{MapSerializer::createSandboxArena()};
    phys3d::PhysicsWorld m_world;
    GravitySystem m_gravity;
    PlayerController m_player;

    std::unordered_map<phys3d::BodyId, EntityVisual> m_visuals;
    std::unordered_map<std::uint32_t, Color4> m_gravityZoneColors;
    std::unordered_map<phys3d::BodyId, UtilityZoneEntry> m_utilityZones;
    std::vector<KinematicEntry> m_kinematics;

    std::unordered_set<phys3d::BodyId> m_activeHazards;
    std::unordered_set<phys3d::BodyId> m_activeHeals;
    float m_pendingImpactDamage{0.0f};

    std::unordered_set<phys3d::BodyId> m_targetIds;
    std::unordered_set<phys3d::BodyId> m_scoredTargets;
    std::vector<phys3d::BodyId> m_projectiles;
    std::unordered_set<phys3d::BodyId> m_rockets;
    std::vector<PendingRocketDetonation> m_pendingDetonations;
    std::vector<PendingJump> m_pendingJumpLaunches;

    WeaponType m_activeWeapon{WeaponType::PulseRifle};
    float m_shootCooldown{0.0f};
    float m_shootCooldownMax{0.22f};
    float m_hitmarkerTimer{0.0f};

    std::vector<LaserEffect> m_lasers;
    std::vector<ExplosionEffect> m_explosions;

    float m_accumulator{0.0f};
    float m_renderAlpha{0.0f};
    std::uint64_t m_tickCount{0};
    FrameInput m_latchedActions{};

    float m_simTime{0.0f};
    bool m_lowGravity{false};
    bool m_invertedGravity{false};
    bool m_debugMode{false};
    int m_totalCollisions{0};
};

} // namespace game
