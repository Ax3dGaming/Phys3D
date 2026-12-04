#pragma once

#include <SDL2/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace game {

enum class BindAction : std::size_t {
    MoveForward = 0,
    MoveBackward,
    MoveLeft,
    MoveRight,
    JumpGlide,
    Sprint,
    AirDash,
    Grapple,
    Shoot,
    Aim,
    Melee,
    ReloadKillstreak,
    GravityShift,
    GravityWell,
    GravityReset,
    InvertGlobal,
    ToggleMoon,
    Explode,
    Scoreboard,
    Count
};

struct InputBinding {
    bool isMouse{false};
    SDL_Scancode scancode{SDL_SCANCODE_UNKNOWN};
    std::uint8_t mouseButton{0};

    static constexpr InputBinding key(SDL_Scancode sc) noexcept {
        return InputBinding{false, sc, 0};
    }
    static constexpr InputBinding mouse(std::uint8_t btn) noexcept {
        return InputBinding{true, SDL_SCANCODE_UNKNOWN, btn};
    }
};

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
    bool aimHeld{false};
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
    InputManager();

    void init(SDL_Window* window);
    void setMouseCaptured(bool captured);
    void setEventHook(std::function<void(const SDL_Event&)> hook) { m_eventHook = std::move(hook); }

    [[nodiscard]] bool isMouseCaptured() const noexcept { return m_mouseCaptured; }
    [[nodiscard]] int windowWidth() const noexcept { return m_width; }
    [[nodiscard]] int windowHeight() const noexcept { return m_height; }

    // Customizable Keybindings (Keyboard + Mouse buttons, AZERTY-aware labels, file persistence)
    void resetDefaultBindings() noexcept;
    void applyGamingMousePreset() noexcept;
    [[nodiscard]] const InputBinding& binding(BindAction action) const noexcept;
    void setBinding(BindAction action, InputBinding b) noexcept;
    [[nodiscard]] std::string bindingLabel(BindAction action) const;

    void beginRebind(BindAction action) noexcept;
    void cancelRebind() noexcept;
    [[nodiscard]] bool isRebinding() const noexcept { return m_rebinding; }
    [[nodiscard]] BindAction rebindingAction() const noexcept { return m_rebindTarget; }
    [[nodiscard]] bool consumeBindingsDirty() noexcept;

    bool saveBindingsToFile(const std::string& path) const;
    bool loadBindingsFromFile(const std::string& path);

    [[nodiscard]] static std::string bindingDisplayName(const InputBinding& b);
    [[nodiscard]] static const char* actionLabel(BindAction action) noexcept;
    [[nodiscard]] static const char* actionConfigKey(BindAction action) noexcept;

    FrameInput poll(bool ignoreGameplayMouse = false, bool ignoreGameplayKeyboard = false);

private:
    bool matchesKeyDown(BindAction action, SDL_Scancode sc) const noexcept;
    bool matchesMouseDown(BindAction action, std::uint8_t button) const noexcept;
    bool isBindingHeld(BindAction action, const Uint8* keys, Uint32 mouseMask) const noexcept;

    SDL_Window* m_window{nullptr};
    std::function<void(const SDL_Event&)> m_eventHook;
    bool m_mouseCaptured{true};
    int m_ignoreMouseEvents{2};
    int m_width{1280};
    int m_height{720};

    std::array<InputBinding, static_cast<std::size_t>(BindAction::Count)> m_bindings{};
    bool m_rebinding{false};
    BindAction m_rebindTarget{BindAction::MoveForward};
    bool m_bindingsDirty{false};
};

} // namespace game
