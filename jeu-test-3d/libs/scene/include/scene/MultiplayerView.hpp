#pragma once

#include "camera/Camera.hpp"
#include "input/InputManager.hpp"
#include "map/MapData.hpp"
#include "renderer/Renderer.hpp"
#include "sim/GameSimulation.hpp"

#include <deque>
#include <string>
#include <vector>

namespace game {

struct KillFeedEntry {
    std::string text;
    Color4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float timeLeft{6.0f};
};

/// Converts local FrameInput + Camera orientation + active weapon into a network-ready PlayerInputCmd.
[[nodiscard]] PlayerInputCmd makePlayerInputCmd(
    const FrameInput& input,
    const Camera& camera,
    std::uint32_t tick,
    WeaponType weapon = WeaponType::PulseRifle
) noexcept;

/// Client-side visual renderer for a multiplayer match (both Listen Server Host and Remote Clients).
class MultiplayerView {
public:
    void setMap(const MapData& map);
    void pushEvents(const std::vector<SimEvent>& events, PlayerId localPlayerId);
    void resetCameraState() noexcept { m_camInitialized = false; m_wasAlive = true; }

    void syncLocalCamera(
        Camera& camera,
        const WorldSnapshot& prevSnap,
        const WorldSnapshot& currSnap,
        float alpha,
        PlayerId localPlayerId,
        float frameDt
    );

    void syncPredictedCamera(
        Camera& camera,
        const phys3d::Vec3& predictedPos,
        const phys3d::Quat& predictedBasis,
        const WorldSnapshot& latestSnap,
        PlayerId localPlayerId,
        float frameDt
    );

    void updateEffects(float dt);

    void render(
        Renderer& renderer,
        const Camera& camera,
        const WorldSnapshot& prevSnap,
        const WorldSnapshot& currSnap,
        float alpha,
        PlayerId localPlayerId,
        int width,
        int height,
        bool suppressCrosshair = false
    );

    [[nodiscard]] const std::deque<KillFeedEntry>& killfeed() const noexcept { return m_killfeed; }
    [[nodiscard]] float hitmarkerTimer() const noexcept { return m_hitmarkerTimer; }
    [[nodiscard]] bool hitmarkerIsKill() const noexcept { return m_hitmarkerIsKill; }
    [[nodiscard]] bool hitmarkerIsHeadshot() const noexcept { return m_hitmarkerIsHeadshot; }

private:
    struct ActiveLaser {
        phys3d::Vec3 start;
        phys3d::Vec3 end;
        Color4 color;
        float timeLeft{0.25f};
    };

    struct ActiveExplosion {
        phys3d::Vec3 center;
        float radius{6.0f};
        float timeLeft{0.35f};
    };

    MapData m_map;
    std::vector<ActiveLaser> m_lasers;
    std::vector<ActiveExplosion> m_explosions;
    std::deque<KillFeedEntry> m_killfeed;

    float m_hitmarkerTimer{0.0f};
    bool m_hitmarkerIsKill{false};
    bool m_hitmarkerIsHeadshot{false};

    float m_time{0.0f};
    bool m_camInitialized{false};
    bool m_wasAlive{true};
    bool m_hasPendingTeleportYaw{false};
    float m_pendingTeleportYaw{0.0f};
    phys3d::Vec3 m_smoothedPos{0.0f, 1.8f, 10.0f};
};

} // namespace game
