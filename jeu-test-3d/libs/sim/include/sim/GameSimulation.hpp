#pragma once

#include "gravity/GravitySystem.hpp"
#include "map/MapData.hpp"
#include "player/PlayerController.hpp"
#include "vitals/Vitals.hpp"

#include <cstdint>
#include <phys3d/phys3d.hpp>
#include <random>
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
    BTN_TOGGLE_LOW_G   = 1u << 9,
    BTN_GRAPPLE        = 1u << 10,
    BTN_AIR_DASH       = 1u << 11,
    BTN_MELEE          = 1u << 12,
    BTN_KILLSTREAK     = 1u << 13,
    BTN_GLIDE          = 1u << 14
};

enum class WeaponType : std::uint8_t {
    PulseRifle       = 0, // Fast hitscan laser (or Instant-Kill Scope Sniper under SniperMode mutator!)
    RocketLauncher   = 1, // Explosive physics rocket + recoil/rocket jumping
    GravityDisruptor = 2  // Flips enemy gravity on hit, or spawns 3s Gravity Well Singularity!
};

enum class GameModeType : std::uint8_t {
    Deathmatch = 0, // Classic FFA frags
    Oddball    = 1  // Gravitational Hot Potato (hold unstable gravity orb to score!)
};

enum class RoundMutator : std::uint8_t {
    None            = 0,
    MoonGravity     = 1,
    PeriodicInvert  = 2,
    SniperMode      = 3,
    Recoil3x        = 4,
    InfiniteGrapple = 5
};

[[nodiscard]] const char* mutatorDisplayName(RoundMutator m) noexcept;
[[nodiscard]] const char* gameModeDisplayName(GameModeType m) noexcept;

struct MatchSettings {
    GameModeType gameMode{GameModeType::Deathmatch};
    int scoreLimit{10}; // Frags for Deathmatch, or seconds held (e.g. 45) for Oddball
    bool randomMutators{true};
    RoundMutator initialMutator{RoundMutator::None};
    int botCount{0};
};

struct PlayerInputCmd {
    std::uint32_t tick{0};
    float moveForward{0.0f};
    float moveRight{0.0f};
    float yaw{0.0f};
    float pitch{0.0f};
    std::uint16_t buttons{0};
    WeaponType weapon{WeaponType::PulseRifle};
};

struct PlayerNetState {
    PlayerId id{INVALID_PLAYER_ID};
    std::string name;
    bool isBot{false};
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
    bool grappleActive{false};
    bool gliding{false};
    phys3d::Vec3 grappleAnchor{0.0f, 0.0f, 0.0f};
    WeaponType weapon{WeaponType::PulseRifle};
    float weaponCooldownRatio{0.0f};
    float dashCooldownRatio{0.0f};
    float meleeCooldownRatio{0.0f};
    float glideCooldownRatio{0.0f};
    float gravityShiftCooldownRatio{0.0f};
    float gravityGunCooldownRatio{0.0f};
    std::uint8_t pulseAmmo{25};
    float pulseReloadRatio{0.0f};
    float speedBoostTimer{0.0f};
    float staminaBoostTimer{0.0f};
    float overdriveTimer{0.0f};
    int kills{0}; // Frags in Deathmatch, or Oddball points in Oddball mode
    int deaths{0};
    int currentStreak{0};
    int bestStreak{0};
    std::uint16_t pingMs{0};
    bool weaponUpgraded{false};
    bool killstreakReady{false};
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

struct PowerupNetState {
    std::uint32_t id{0};
    phys3d::Vec3 position{0.0f, 1.4f, 0.0f};
    PowerupType activeType{PowerupType::Heal};
    bool available{true};
    float respawnTimer{0.0f};
};

enum class SimEventType : std::uint8_t {
    Laser      = 0,
    Explosion  = 1,
    HitConfirm = 2,
    KillFeed   = 3,
    Teleport   = 4
};

struct SimEvent {
    SimEventType type{SimEventType::Laser};
    phys3d::Vec3 start{0.0f, 0.0f, 0.0f};
    phys3d::Vec3 end{0.0f, 0.0f, 0.0f};
    float radius{0.0f};
    MapColor color{1.0f, 0.92f, 0.2f, 1.0f};
    PlayerId actorId{INVALID_PLAYER_ID};
    bool flag{false};
    std::string text;
};

struct WorldSnapshot {
    std::uint32_t tick{0};
    std::uint16_t roundId{1};
    float simTime{0.0f};
    bool lowGravity{false};
    bool invertedGravity{false};
    float globalGravityCooldown{0.0f};

    GameModeType gameMode{GameModeType::Deathmatch};
    RoundMutator activeMutator{RoundMutator::None};
    float mutatorCountdown{0.0f};

    PlayerId oddballCarrierId{INVALID_PLAYER_ID};
    bool oddballHeavyPhase{false};

    int fragLimit{10};
    bool matchOver{false};
    bool slowMoActive{false};
    PlayerId winnerId{INVALID_PLAYER_ID};
    std::string winnerName;
    float matchRestartTimer{0.0f};

    std::vector<PlayerNetState> players;
    std::vector<DynamicBodyNetState> bodies;
    std::vector<GravityZoneNetState> gravityZones;
    std::vector<PowerupNetState> powerups;
};

/// Headless authoritative multi-player physics & gameplay simulation (zero OpenGL/SDL/ENet dependency).
class GameSimulation {
public:
    static constexpr float FIXED_DT = 1.0f / 60.0f;
    static constexpr float GLOBAL_GRAVITY_COOLDOWN = 8.0f;
    static constexpr float GRAVITY_SHIFT_COOLDOWN = 6.0f;
    static constexpr float AIR_DASH_COOLDOWN = 0.90f;
    static constexpr float AIR_DASH_STAMINA_COST = 25.0f;
    static constexpr float MELEE_COOLDOWN = 0.45f;
    static constexpr float GLIDE_COOLDOWN = 4.0f;
    static constexpr float ROCKET_COOLDOWN = 1.85f;
    static constexpr float GRAVITY_GUN_COOLDOWN = 30.0f;
    static constexpr int PULSE_MAG_SIZE = 25;
    static constexpr int SNIPER_MAG_SIZE = 5;
    static constexpr float PULSE_RELOAD_TIME = 1.65f;
    static constexpr float SNIPER_RELOAD_TIME = 1.80f;

    void setMatchSettings(const MatchSettings& settings);
    [[nodiscard]] const MatchSettings& matchSettings() const noexcept { return m_settings; }

    void loadMap(const MapData& map);
    void reset(bool keepClock = false);
    [[nodiscard]] int primaryMagSize() const noexcept {
        return (m_activeMutator == RoundMutator::SniperMode) ? SNIPER_MAG_SIZE : PULSE_MAG_SIZE;
    }
    [[nodiscard]] float primaryReloadTime() const noexcept {
        return (m_activeMutator == RoundMutator::SniperMode) ? SNIPER_RELOAD_TIME : PULSE_RELOAD_TIME;
    }
    void setFragLimit(int limit) noexcept { m_settings.scoreLimit = limit > 0 ? limit : 10; }
    [[nodiscard]] int fragLimit() const noexcept { return m_settings.scoreLimit; }

    PlayerId addPlayer(const std::string& name, bool isBot = false);
    bool removePlayer(PlayerId id);
    PlayerId addBot();
    bool removeOneBot();
    [[nodiscard]] int botCount() const noexcept;

    void submitInput(PlayerId id, const PlayerInputCmd& cmd);
    void setPlayerPing(PlayerId id, std::uint16_t pingMs) noexcept;
    void spawnSandboxProp(PlayerId requester, phys3d::ShapeType shape);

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
        bool isBot{false};
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        Vitals vitals{};
        phys3d::Quat gravityBasis{phys3d::Quat::identity()};
        float yaw{0.0f};
        float pitch{0.0f};
        MapColor color{0.2f, 0.6f, 0.95f, 1.0f};
        int kills{0};
        int deaths{0};
        int currentStreak{0};
        int bestStreak{0};
        std::uint16_t pingMs{0};
        bool weaponUpgraded{false};
        bool killstreakReady{false};
        float overdriveTimer{0.0f};
        float oddballScoreAccum{0.0f};

        bool wasGrounded{true};
        phys3d::Vec3 lastGroundVel{0.0f, 0.0f, 0.0f};
        float peakFallSpeed{0.0f};
        float fallDamageImmuneTimer{0.0f};
        WeaponType weapon{WeaponType::PulseRifle};
        float shootCooldown{0.0f};
        float shootCooldownMax{0.22f};
        float pushCooldown{0.0f};
        float dashCooldown{0.0f};
        float meleeCooldown{0.0f};
        float glideCooldown{0.0f};
        float gravityShiftCooldown{0.0f};
        float gravityGunCooldown{0.0f};
        int pulseAmmo{PULSE_MAG_SIZE};
        float pulseReloadTimer{0.0f};
        float speedBoostTimer{0.0f};
        float staminaBoostTimer{0.0f};

        // Grappling Hook & Glider (Planeur) state
        bool grappleActive{false};
        bool gliding{false};
        phys3d::Vec3 grappleAnchor{0.0f, 0.0f, 0.0f};
        phys3d::BodyId grappleTargetBody{phys3d::INVALID_BODY_ID};
        phys3d::Vec3 grappleLocalOffset{0.0f, 0.0f, 0.0f};
        float grappleCooldown{0.0f};

        // Bot AI state
        float botDecisionTimer{0.0f};
        float botStrafeDir{1.0f};
        float botReactionTimer{0.75f};
        float botFireDelay{0.5f};
        float botAimOffsetYaw{0.0f};
        float botAimOffsetPitch{0.0f};

        std::uint32_t lastProcessedInputTick{0};
        PlayerInputCmd latestInput{};
        std::uint16_t latchedButtons{0};

        std::unordered_set<phys3d::BodyId> activeHazards;
        std::unordered_set<phys3d::BodyId> activeHeals;
        float pendingImpactDamage{0.0f};
        PlayerId lastAttacker{INVALID_PLAYER_ID};
        std::string lastDamageCause;
    };

    struct DynamicRecord {
        NetEntityId netId{INVALID_NET_ID};
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        phys3d::ShapeType shape{phys3d::ShapeType::Box};
        phys3d::Vec3 halfExtents{0.5f, 0.5f, 0.5f};
        float radius{0.5f};
        float halfHeight{0.5f};
        MapColor baseColor{0.8f, 0.8f, 0.8f, 1.0f};
        MapColor color{0.8f, 0.8f, 0.8f, 1.0f};
        bool isProjectile{false};
        bool isExplosiveRocket{false};
        bool isExplosiveBarrel{false};
        bool isDestructible{false};
        bool isOddball{false};
        float hp{55.0f};
        float maxHp{55.0f};
        PlayerId ownerId{INVALID_PLAYER_ID};
        PlayerId lastManipulator{INVALID_PLAYER_ID};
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

    struct PendingDetonation {
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        phys3d::Vec3 position{0.0f, 0.0f, 0.0f};
        PlayerId ownerId{INVALID_PLAYER_ID};
        float radius{5.5f};
        float maxDmg{55.0f};
        const char* cause{"Rocket"};
    };

    struct PowerupRecord {
        std::uint32_t id{0};
        phys3d::Vec3 position{0.0f, 1.4f, 0.0f};
        PowerupType configuredType{PowerupType::Random};
        PowerupType activeType{PowerupType::Heal};
        float respawnDuration{14.0f};
        float respawnTimer{0.0f};
        bool available{true};
    };

    void setupCallbacks();
    void updateGlobalGravity();
    void pickRoundMutator(bool isNewRound);
    PowerupType rollPowerupType(PowerupType configured);
    void updatePowerups(float simDt);
    void updateTeleporters(float simDt);
    void spawnOddballOrb(const phys3d::Vec3& pos, const phys3d::Vec3& vel = phys3d::Vec3::zero());
    void dropOddballFrom(PlayerRecord& carrier);
    void updateOddball(float simDt);
    void updateBotAI(PlayerRecord& bot, float dt);
    void respawnPlayer(PlayerRecord& p);
    bool samplePlayerGround(const PlayerRecord& p, phys3d::Vec3& outGroundVel) const;
    phys3d::Vec3 playerEyePos(const PlayerRecord& p) const;
    phys3d::Vec3 playerAimDir(const PlayerRecord& p) const;
    void applyRecoil(PlayerRecord& shooter, float baseImpulse);
    void doAirDash(PlayerRecord& p, phys3d::RigidBody& body, const phys3d::Vec3& moveDir, bool isMoving, bool grounded);
    void doMeleeAttack(PlayerRecord& shooter);
    void activateKillstreak(PlayerRecord& shooter);
    void updateGrapple(PlayerRecord& p, phys3d::RigidBody& body, bool grappleHeld, bool jumpPressed, float simDt);
    void damageObject(phys3d::BodyId bodyId, float amount, PlayerId attacker);
    void damagePlayer(PlayerRecord& victim, float amount, PlayerId attacker, const char* cause, bool bypassCooldown, bool isHeadshot = false);
    void triggerVictory(PlayerId winnerId, const std::string& winnerName);
    void fireActiveWeapon(PlayerRecord& shooter);
    void firePulseRifle(PlayerRecord& shooter);
    void fireSniperRifle(PlayerRecord& shooter);
    void fireRocketLauncher(PlayerRecord& shooter);
    void fireGravityDisruptor(PlayerRecord& shooter);
    void detonateAt(const phys3d::Vec3& center, float radius, float maxDmg, PlayerId attacker, const char* cause);
    void triggerExplosion(PlayerRecord& shooter);
    void doGravityShift(PlayerRecord& shooter);
    void spawnGravityWell(const phys3d::Vec3& center, float duration = 3.0f);
    void startNewRound();

    MapData m_map{MapSerializer::createGravityCubeArena()};
    MatchSettings m_settings{};
    phys3d::PhysicsWorld m_world;
    GravitySystem m_gravity;
    PlayerConfig m_playerCfg{};
    std::mt19937 m_rng{42u};

    PlayerId m_nextPlayerId{1};
    NetEntityId m_nextNetId{1};
    std::uint32_t m_tick{0};
    std::uint16_t m_roundId{1};
    float m_simTime{0.0f};
    bool m_lowGravity{false};
    bool m_invertedGravity{false};
    float m_globalGravityCooldown{0.0f};
    PlayerId m_lastGravityChanger{INVALID_PLAYER_ID};

    RoundMutator m_activeMutator{RoundMutator::None};
    float m_mutatorCountdown{15.0f};

    // Oddball (Patate Chaude) state
    phys3d::BodyId m_oddballBodyId{phys3d::INVALID_BODY_ID};
    PlayerId m_oddballCarrierId{INVALID_PLAYER_ID};
    float m_oddballPhaseTimer{0.0f};
    bool m_oddballHeavyPhase{false};

    // Match & 3s Final Kill Slow-Mo state
    bool m_matchOver{false};
    float m_slowMoTimer{0.0f};
    PlayerId m_winnerId{INVALID_PLAYER_ID};
    std::string m_winnerName;
    float m_matchRestartTimer{0.0f};
    std::size_t m_spawnCursor{0};

    std::unordered_map<PlayerId, PlayerRecord> m_players;
    std::unordered_map<phys3d::BodyId, PlayerId> m_bodyToPlayer;
    std::unordered_map<phys3d::BodyId, DynamicRecord> m_dynamics;
    std::vector<phys3d::BodyId> m_projectiles;
    std::vector<KinematicRecord> m_kinematics;
    std::unordered_map<phys3d::BodyId, UtilityRecord> m_utilityZones;
    std::unordered_map<std::uint32_t, MapColor> m_gravityZoneColors;
    std::vector<PowerupRecord> m_powerups;
    std::unordered_map<phys3d::BodyId, float> m_teleportCooldowns;

    std::vector<PendingJump> m_pendingJumps;
    std::vector<PendingDetonation> m_pendingDetonations;
    std::vector<SimEvent> m_events;
    mutable PlayerNetState m_scratchPlayerState;
};

} // namespace game
