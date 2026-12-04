#pragma once

#include "gravity/GravitySystem.hpp"
#include "map/MapData.hpp"
#include "player/PlayerController.hpp"
#include "sim/GameSimulation.hpp"

#include <cstdint>
#include <deque>
#include <phys3d/phys3d.hpp>
#include <unordered_map>
#include <vector>

namespace game::net {

struct PredictionStats {
    std::size_t pendingInputs{0};
    float lastErrorMeters{0.0f};
    std::uint64_t reconciliations{0};
    std::uint32_t lastAckTick{0};
};

/// Client-side local player movement prediction & server-authoritative rewind reconciliation.
class ClientPredictor {
public:
    static constexpr float FIXED_DT = GameSimulation::FIXED_DT;

    void init(const MapData& map);
    void reset();

    /// Predicts a single fixed 60 Hz local player tick and stores cmd in the replay buffer.
    void predictTick(const PlayerInputCmd& cmd, float fixedDt = FIXED_DT);

    /// Reconciles local predicted state against an authoritative server snapshot and replays unacked inputs.
    void reconcile(const WorldSnapshot& serverSnap, PlayerId localPlayerId);

    /// Decays the visual smoothing offset once per render frame so minor corrections never pop.
    void decayVisualError(float frameDt) noexcept;

    [[nodiscard]] bool isInitialized() const noexcept { return m_initialized; }
    [[nodiscard]] phys3d::Vec3 predictedPosition(float alpha = 1.0f) const noexcept;
    [[nodiscard]] const phys3d::Quat& predictedGravityBasis() const noexcept { return m_gravityBasis; }
    [[nodiscard]] bool isAlive() const noexcept { return m_alive; }
    [[nodiscard]] const PredictionStats& stats() const noexcept { return m_stats; }

private:
    bool sampleGround(phys3d::Vec3& outGroundVel) const;
    void syncKinematicsToTime(float simTime);
    void simulateStep(const PlayerInputCmd& cmd, float fixedDt);
    void syncGravityFromSnapshot(const WorldSnapshot& snap);

    MapData m_map;
    phys3d::PhysicsWorld m_world;
    GravitySystem m_gravity;
    PlayerConfig m_cfg{};

    phys3d::BodyId m_playerBodyId{phys3d::INVALID_BODY_ID};
    std::unordered_map<phys3d::BodyId, phys3d::Vec3> m_jumpPads;
    std::vector<phys3d::Vec3> m_pendingJumpImpulses;
    struct DestructibleProxy {
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        std::size_t mapBlockIndex{0};
        phys3d::Vec3 position{0.0f, 0.0f, 0.0f};
    };
    struct KinematicProxy {
        phys3d::BodyId bodyId{phys3d::INVALID_BODY_ID};
        phys3d::Vec3 basePos{0.0f, 0.0f, 0.0f};
        phys3d::Vec3 velAmp{0.0f, 0.0f, 0.0f};
        phys3d::Vec3 velFreq{0.0f, 0.0f, 0.0f};
    };
    std::vector<DestructibleProxy> m_destructibleProxies;
    std::vector<KinematicProxy> m_kinematics;
    float m_simTime{0.0f};
    bool m_wasGrounded{true};
    phys3d::Vec3 m_lastGroundVel{0.0f, 0.0f, 0.0f};
    bool m_prevMatchOver{false};

    phys3d::Quat m_gravityBasis{phys3d::Quat::identity()};
    phys3d::Vec3 m_visualErrorOffset{0.0f, 0.0f, 0.0f};
    float m_stamina{100.0f};
    float m_timeSinceStaminaUse{999.0f};
    bool m_exhausted{false};
    bool m_alive{true};
    bool m_lowGravity{false};
    bool m_invertedGravity{false};
    RoundMutator m_activeMutator{RoundMutator::None};
    bool m_grappleActive{false};
    bool m_gliding{false};
    phys3d::Vec3 m_grappleAnchor{0.0f, 0.0f, 0.0f};
    float m_grappleCooldown{0.0f};
    float m_dashCooldown{0.0f};
    float m_glideCooldown{0.0f};
    float m_gravityShiftCooldown{0.0f};
    float m_speedBoostTimer{0.0f};
    float m_staminaBoostTimer{0.0f};
    float m_overdriveTimer{0.0f};
    int m_currentStreak{0};
    float m_teleportCooldown{0.0f};
    bool m_initialized{false};
    bool m_hasSyncedOnce{false};

    std::deque<PlayerInputCmd> m_pendingInputs;
    PredictionStats m_stats{};
};

} // namespace game::net

