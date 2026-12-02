#pragma once

#include "gravity/GravitySystem.hpp"
#include "map/MapData.hpp"
#include "player/PlayerController.hpp"
#include "vitals/Vitals.hpp"

#include <cstdint>
#include <phys3d/phys3d.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace game {

using PlayerId = std::uint32_t;
using NetEntityId = std::uint32_t;

inline constexpr PlayerId INVALID_PLAYER_ID = 0;
inline constexpr NetEntityId INVALID_NET_ID = 0;

// Bitmask for PlayerInputCmd::buttons
enum InputButtons : std::uint16_t {
    BTN_SPRINT         = 1u << 0,
    BTN_JUMP           = 1u << 1,
    BTN_SHOOT          = 1u << 2,
    BTN_RAYCAST_PUSH   = 1u << 3,
    BTN_EXPLODE        = 1u << 4,
    BTN_GRAVITY_SHIFT  = 1u << 5,
    BTN_GRAVITY_RESET  = 1u << 6,
    BTN_GRAVITY_VORTEX = 1u << 7,
    BTN_INVERT_GLOBAL  = 1u << 8,
    BTN_TOGGLE_LOW_G   = 1u << 9
};

struct PlayerInputCmd {
    std::uint32_t tick{0};
    float moveForward{0.0f};
    float moveRight{0.0f};
    float yaw{0.0f};
    float pitch{0.0f};
    std::uint16_t buttons{0};
};

struct PlayerNetState {
    PlayerId id{INVALID_PLAYER_ID};
    std::string name;
    std::uint32_t lastInputTick{0};
    phys3d::Vec3 position{0.0f, 1.8f, 0.0f};
    phys3d::Vec3 velocity{0.0f, 0.0f, 0.0f};
    phys3d::Quat gravityBasis{phys3d::Quat::identity()};
    float yaw{0.0f};
    float pitch{0.0f};
    float health{100.0f};
    float maxHealth{100.0f};
    float stamina{100.0f};
    float maxStamina{100.0f};
    float damageFlash{0.0f};
    float healFlash{0.0f};
    bool alive{true};
    bool exhausted{false};
    int kills{0};
    int deaths{0};
    MapColor color{0.2f, 0.6f, 0.95f, 1.0f};
};

struct DynamicBodyNetState {
    NetEntityId netId{INVALID_NET_ID};
    phys3d::ShapeType shape{phys3d::ShapeType::Box};
    phys3d::Transform transform{phys3d::Transform::identity()};
    phys3d::Vec3 halfExtents{0.5f, 0.5f, 0.5f};
    float radius{0.5f};
    float halfHeight{0.5f};
    MapColor color{0.8f, 0.8f, 0.8f, 1.0f};
    bool isSleeping{false};
};

struct GravityZoneNetState {
    std::uint32_t id{0};
    bool isSphere{false};
    phys3d::Transform transform{phys3d::Transform::identity()};
    phys3d::Vec3 halfExtents{3.0f, 3.0f, 3.0f};
    float radius{5.0f};
    GravityZoneMode mode{GravityZoneMode::Directional};
    phys3d::Vec3 gravity{0.0f, -9.81f, 0.0f};
    float lifetime{-1.0f};
    float maxLifetime{-1.0f};
    MapColor color{0.62f, 0.24f, 0.95f, 0.18f};
};

enum class SimEventType : std::uint8_t {
    Laser = 0,
    Explosion = 1
};

struct SimEvent {
    SimEventType type{SimEventType::Laser};
    phys3d::Vec3 start{0.0f, 0.0f, 0.0f};
    phys3d::Vec3 end{0.0f, 0.0f, 0.0f};
    float radius{0.0f};
    MapColor color{1.0f, 0.92f, 0.2f, 1.0f};
};

struct WorldSnapshot {
    std::uint32_t tick{0};
    float simTime{0.0f};
    bool lowGravity{false};
    bool invertedGravity{false};
    std::vector<PlayerNetState> players;
    std::vector<DynamicBodyNetState> bodies;
    std::vector<GravityZoneNetState> gravityZones;
};

/// Headless authoritative multi-player physics & gameplay simulation (zero OpenGL/SDL/ENet dependency).
class GameSimulation {
public:
    static constexpr float FIXED_DT = 1.0f / 60.0f;

    void loadMap(const MapData& map);
    void reset();

    PlayerId addPlayer(const std::string& name);
    bool removePlayer(PlayerId id);
    void submitInput(PlayerId id, const PlayerInputCmd& cmd);

    void stepTick(float fixedDt = FIXED_DT);

    [[nodiscard]] WorldSnapshot buildSnapshot() const;
    [[nodiscard]] std::vector<SimEvent> drainEvents();

    [[nodiscard]] const MapData& currentMap() const noexcept { return m_map; }
    [[nodiscard]] std::uint32_t tick() const noexcept { return m_tick; }
    [[nodiscard]] std::size_t playerCount() const noexcept { return m_players.size(); }
    [[nodiscard]] const phys3d::PhysicsWorld& world() const noexcept { return m_world; }
    [[nodiscard]] const PlayerNetState* findPlayerState(PlayerId id) const;

private:
    struct PlayerRecord {
        PlayerId id{INVALID_PLAYER_ID};
        std::string name;
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        Vitals vitals{};
        phys3d::Quat gravityBasis{phys3d::Quat::identity()};
        float yaw{0.0f};
        float pitch{0.0f};
        MapColor color{0.2f, 0.6f, 0.95f, 1.0f};
        int kills{0};
        int deaths{0};

        bool wasGrounded{true};
        float peakFallSpeed{0.0f};
        float shootCooldown{0.0f};
        float pushCooldown{0.0f};
        std::uint32_t lastProcessedInputTick{0};
        PlayerInputCmd latestInput{};
        std::uint16_t latchedButtons{0};

        std::unordered_set<phys3d::BodyId> activeHazards;
        std::unordered_set<phys3d::BodyId> activeHeals;
        float pendingImpactDamage{0.0f};
        PlayerId lastAttacker{INVALID_PLAYER_ID};
    };

    struct DynamicRecord {
        NetEntityId netId{INVALID_NET_ID};
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        phys3d::ShapeType shape{phys3d::ShapeType::Box};
        phys3d::Vec3 halfExtents{0.5f, 0.5f, 0.5f};
        float radius{0.5f};
        float halfHeight{0.5f};
        MapColor color{0.8f, 0.8f, 0.8f, 1.0f};
        bool isProjectile{false};
        PlayerId ownerId{INVALID_PLAYER_ID};
        float lifetime{-1.0f};
    };

    struct KinematicRecord {
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        phys3d::Vec3 velAmp{0.0f, 0.0f, 0.0f};
        phys3d::Vec3 velFreq{0.0f, 0.0f, 0.0f};
    };

    struct UtilityRecord {
        UtilityZoneType type{UtilityZoneType::JumpPad};
        phys3d::Vec3 impulse{0.0f, 14.5f, 0.0f};
        float rate{30.0f};
    };

    struct PendingJump {
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        phys3d::Vec3 impulse{0.0f, 14.5f, 0.0f};
    };

    void setupCallbacks();
    void updateGlobalGravity();
    void respawnPlayer(PlayerRecord& p);
    bool isPlayerGrounded(const PlayerRecord& p) const;
    phys3d::Vec3 playerEyePos(const PlayerRecord& p) const;
    phys3d::Vec3 playerAimDir(const PlayerRecord& p) const;
    void damagePlayer(PlayerRecord& victim, float amount, PlayerId attacker, bool bypassCooldown);
    void spawnProjectile(PlayerRecord& shooter);
    void fireRaycastLaser(PlayerRecord& shooter);
    void triggerExplosion(PlayerRecord& shooter);
    void doGravityShift(PlayerRecord& shooter);
    void spawnVortex(PlayerRecord& shooter);

    MapData m_map{MapSerializer::createGravityCubeArena()};
    phys3d::PhysicsWorld m_world;
    GravitySystem m_gravity;
    PlayerConfig m_playerCfg{};

    PlayerId m_nextPlayerId{1};
    NetEntityId m_nextNetId{1};
    std::uint32_t m_tick{0};
    float m_simTime{0.0f};
    bool m_lowGravity{false};
    bool m_invertedGravity{false};
    std::size_t m_spawnCursor{0};

    std::unordered_map<PlayerId, PlayerRecord> m_players;
    std::unordered_map<phys3d::BodyId, PlayerId> m_bodyToPlayer;
    std::unordered_map<phys3d::BodyId, DynamicRecord> m_dynamics;
    std::vector<phys3d::BodyId> m_projectiles;
    std::vector<KinematicRecord> m_kinematics;
    std::unordered_map<phys3d::BodyId, UtilityRecord> m_utilityZones;
    std::unordered_map<std::uint32_t, MapColor> m_gravityZoneColors;

    std::vector<PendingJump> m_pendingJumps;
    std::vector<SimEvent> m_events;
    mutable PlayerNetState m_scratchPlayerState;
};

} // namespace game

