#pragma once

#include "gravity/GravitySystem.hpp"

#include <phys3d/phys3d.hpp>
#include <string>
#include <vector>

namespace game {

struct MapColor {
    float r{0.8f};
    float g{0.8f};
    float b{0.8f};
    float a{1.0f};
};

enum class UtilityZoneType : std::uint8_t {
    JumpPad = 0,
    Hazard,
    Heal,
    Goal
};

struct MapSpawnPoint {
    std::string name{"Spawn"};
    phys3d::Vec3 position{0.0f, 1.8f, 10.0f};
    float yawDeg{0.0f};
    phys3d::Vec3 gravityDir{0.0f, -1.0f, 0.0f};
    int team{0};
};

struct MapBlock {
    std::string name{"Block"};
    phys3d::ShapeType shape{phys3d::ShapeType::Box};
    phys3d::BodyType bodyType{phys3d::BodyType::Static};

    phys3d::Vec3 position{0.0f, 1.0f, 0.0f};
    phys3d::Vec3 rotationDeg{0.0f, 0.0f, 0.0f};
    phys3d::Vec3 halfExtents{1.0f, 1.0f, 1.0f};
    float radius{0.5f};
    float halfHeight{0.6f};

    float mass{2.0f};
    phys3d::Material material{0.25f, 0.65f, 0.45f};
    MapColor color{0.75f, 0.78f, 0.82f, 1.0f};
    bool isTarget{false};
    bool isExplosive{false};
    bool isDestructible{false};
    float blockHealth{55.0f};

    // Optional sinusoidal velocity for Kinematic moving platforms
    phys3d::Vec3 kinematicVelAmp{0.0f, 0.0f, 0.0f};
    phys3d::Vec3 kinematicVelFreq{0.0f, 0.0f, 0.0f};
};

struct MapGravityZone {
    std::string name{"GravityZone"};
    bool isSphere{false};
    phys3d::Vec3 position{0.0f, 5.0f, 0.0f};
    phys3d::Vec3 rotationDeg{0.0f, 0.0f, 0.0f};
    phys3d::Vec3 halfExtents{4.0f, 4.0f, 4.0f};
    float radius{5.0f};

    GravityZoneMode mode{GravityZoneMode::Directional};
    phys3d::Vec3 gravity{0.0f, 9.81f, 0.0f};
    float scale{0.3f};
    float radialStrength{18.0f};
    int priority{10};
    MapColor color{0.62f, 0.24f, 0.95f, 0.18f};
};

struct MapUtilityZone {
    std::string name{"UtilityZone"};
    UtilityZoneType type{UtilityZoneType::JumpPad};
    phys3d::Vec3 position{0.0f, 0.25f, 0.0f};
    phys3d::Vec3 halfExtents{1.6f, 0.25f, 1.6f};
    phys3d::Vec3 impulse{0.0f, 14.5f, 0.0f};
    float rate{30.0f};
    MapColor color{1.0f, 0.52f, 0.10f, 0.52f};
};

enum class PowerupType : std::uint8_t {
    Random     = 0, // Tire au sort Soin / Vitesse / Stamina a chaque respawn
    Heal       = 1, // +55 PV instantane
    SpeedBoost = 2, // +45% vitesse pendant 8s
    MaxStamina = 3  // Stamina 100% + regen rapide & dash accelere pendant 8s
};

struct MapTeleporter {
    std::string name{"Portail"};
    std::uint32_t id{1};
    std::uint32_t targetId{2};
    phys3d::Vec3 position{0.0f, 1.8f, 0.0f};
    phys3d::Vec3 rotationDeg{0.0f, 0.0f, 0.0f}; // Local +Z = exit vector direction!
    float radius{1.45f};
    float exitBoost{1.08f};
    float minExitSpeed{9.0f};
    MapColor color{0.15f, 0.85f, 1.0f, 0.88f};
};

struct MapPowerupSpawner {
    std::string name{"Bonus"};
    phys3d::Vec3 position{0.0f, 1.4f, 0.0f};
    PowerupType type{PowerupType::Random};
    float respawnTime{14.0f};
};

struct MapData {
    int version{1};
    std::string name{"Untitled Arena"};
    phys3d::Vec3 defaultGravity{0.0f, -9.81f, 0.0f};

    bool hasGroundPlane{true};
    float groundY{0.0f};
    MapColor groundColor{0.42f, 0.48f, 0.52f, 1.0f};

    std::vector<MapSpawnPoint> spawnPoints;
    std::vector<MapBlock> blocks;
    std::vector<MapGravityZone> gravityZones;
    std::vector<MapUtilityZone> utilityZones;
    std::vector<MapTeleporter> teleporters;
    std::vector<MapPowerupSpawner> powerups;
};

[[nodiscard]] inline phys3d::Quat eulerDegToQuat(const phys3d::Vec3& deg) noexcept {
    return phys3d::Quat::fromEulerXYZ(
        deg.x * phys3d::DEG_TO_RAD,
        deg.y * phys3d::DEG_TO_RAD,
        deg.z * phys3d::DEG_TO_RAD
    );
}

class MapSerializer {
public:
    static std::string toJsonString(const MapData& map, int indent = 2);
    static bool fromJsonString(const std::string& jsonStr, MapData& outMap, std::string* outError = nullptr);

    static bool saveToFile(const MapData& map, const std::string& path, std::string* outError = nullptr);
    static bool loadFromFile(const std::string& path, MapData& outMap, std::string* outError = nullptr);

    static std::vector<std::string> listMapFiles(const std::string& directory);

    /// Built-in preset arenas
    static MapData createEmptyArena(const std::string& name = "Nouvelle Arene");
    static MapData createSandboxArena();
    static MapData createGravityCubeArena();
    static MapData createTitanArena();
    static MapData createTutorialArena();
};

} // namespace game

