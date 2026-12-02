#pragma once

#include <SDL2/SDL.h>
#include <functional>

namespace game {

struct FrameInput {
    bool quit{false};
    bool resized{false};
    int windowWidth{1280};
    int windowHeight{720};

    // Movement intent [-1, +1]
    float moveForward{0.0f};
    float moveRight{0.0f};
    bool sprint{false};
    bool jumpPressed{false};
    bool jumpHeld{false};
    bool dashPressed{false};
    bool grappleHeld{false};

    // Mouse look delta (filtered against Wayland/Hyprland warp spikes)
    int mouseDeltaX{0};
    int mouseDeltaY{0};

    // One-shot & held actions
    bool shootPressed{false};
    bool shootHeld{false};
    bool meleePressed{false};
    bool killstreakPressed{false};
    bool scoreboardHeld{false};
    bool raycastPushPressed{false};
    // Weapon selection (1/2/3 + numpad + mouse wheel)
    int weaponSelect{0}; // 0 = no change, 1 = Pulse, 2 = Rocket, 3 = GravityGun
    int weaponWheelDelta{0};

    // Sandbox prop spawning (4/5/6 in Solo mode)
    bool spawnBoxPressed{false};
    bool spawnSpherePressed{false};
    bool spawnCapsulePressed{false};
    bool explodePressed{false};
    bool gravityShiftPressed{false};
    bool gravityResetPressed{false};
    bool gravityVortexPressed{false};
    bool invertGlobalGravityPressed{false};
    bool toggleGravityPressed{false};
    bool toggleDebugPressed{false};
    bool toggleEditorPressed{false};
    bool toggleNetDebugPressed{false};
    bool resetPressed{false};
};

class InputManager {
public:
    void init(SDL_Window* window);
    void setMouseCaptured(bool captured);
    void setEventHook(std::function<void(const SDL_Event&)> hook) { m_eventHook = std::move(hook); }

    [[nodiscard]] bool isMouseCaptured() const noexcept { return m_mouseCaptured; }
    [[nodiscard]] int windowWidth() const noexcept { return m_width; }
    [[nodiscard]] int windowHeight() const noexcept { return m_height; }

    FrameInput poll(bool ignoreGameplayMouse = false, bool ignoreGameplayKeyboard = false);

private:
    SDL_Window* m_window{nullptr};
    std::function<void(const SDL_Event&)> m_eventHook;
    bool m_mouseCaptured{true};
    int m_ignoreMouseEvents{2};
    int m_width{1280};
    int m_height{720};
};

} // namespace game

