#pragma once

#include "camera/Camera.hpp"
#include "input/InputManager.hpp"
#include "map/MapData.hpp"
#include "renderer/Renderer.hpp"
#include "sim/GameSimulation.hpp"

#include <vector>

namespace game {

/// Converts local FrameInput + Camera orientation into a network-ready PlayerInputCmd.
[[nodiscard]] PlayerInputCmd makePlayerInputCmd(
    const FrameInput& input,
    const Camera& camera,
    std::uint32_t tick
) noexcept;

/// Client-side visual renderer for a multiplayer match (both Listen Server Host and Remote Clients).
class MultiplayerView {
public:
    void setMap(const MapData& map);
    void pushEvents(const std::vector<SimEvent>& events);
    void resetCameraState() noexcept { m_camInitialized = false; m_wasAlive = true; }

    /// Smoothly syncs local camera position & gravity basis to the local player's authoritative state.
    void syncLocalCamera(
        Camera& camera,
        const WorldSnapshot& prevSnap,
        const WorldSnapshot& currSnap,
        float alpha,
        PlayerId localPlayerId,
        float frameDt
    );

    /// Syncs local camera directly to zero-latency client-side predicted state.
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
        int height
    );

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
    float m_time{0.0f};
    bool m_camInitialized{false};
    bool m_wasAlive{true};
    phys3d::Vec3 m_smoothedPos{0.0f, 1.8f, 10.0f};
};

} // namespace game

