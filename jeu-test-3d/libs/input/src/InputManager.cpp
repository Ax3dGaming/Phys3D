#include "input/InputManager.hpp"

#include <cmath>
#include <fstream>
#include <sstream>

namespace game {

InputManager::InputManager() {
    resetDefaultBindings();
    m_bindingsDirty = false;
}

void InputManager::resetDefaultBindings() noexcept {
    using B = InputBinding;
    m_bindings[static_cast<std::size_t>(BindAction::MoveForward)]      = B::key(SDL_SCANCODE_W); // Z on AZERTY
    m_bindings[static_cast<std::size_t>(BindAction::MoveBackward)]     = B::key(SDL_SCANCODE_S);
    m_bindings[static_cast<std::size_t>(BindAction::MoveLeft)]         = B::key(SDL_SCANCODE_A); // Q on AZERTY
    m_bindings[static_cast<std::size_t>(BindAction::MoveRight)]        = B::key(SDL_SCANCODE_D);
    m_bindings[static_cast<std::size_t>(BindAction::JumpGlide)]        = B::key(SDL_SCANCODE_SPACE);
    m_bindings[static_cast<std::size_t>(BindAction::Sprint)]           = B::key(SDL_SCANCODE_LSHIFT);
    m_bindings[static_cast<std::size_t>(BindAction::AirDash)]          = B::key(SDL_SCANCODE_LCTRL);
    m_bindings[static_cast<std::size_t>(BindAction::Grapple)]          = B::key(SDL_SCANCODE_Q); // A on AZERTY
    m_bindings[static_cast<std::size_t>(BindAction::Shoot)]            = B::mouse(SDL_BUTTON_LEFT);
    m_bindings[static_cast<std::size_t>(BindAction::Aim)]              = B::mouse(SDL_BUTTON_RIGHT);
    m_bindings[static_cast<std::size_t>(BindAction::Melee)]            = B::key(SDL_SCANCODE_F);
    m_bindings[static_cast<std::size_t>(BindAction::ReloadKillstreak)] = B::key(SDL_SCANCODE_R);
    m_bindings[static_cast<std::size_t>(BindAction::GravityShift)]     = B::mouse(SDL_BUTTON_MIDDLE);
    m_bindings[static_cast<std::size_t>(BindAction::GravityWell)]      = B::key(SDL_SCANCODE_C);
    m_bindings[static_cast<std::size_t>(BindAction::GravityReset)]     = B::key(SDL_SCANCODE_X);
    m_bindings[static_cast<std::size_t>(BindAction::InvertGlobal)]     = B::key(SDL_SCANCODE_B);
    m_bindings[static_cast<std::size_t>(BindAction::ToggleMoon)]       = B::key(SDL_SCANCODE_G);
    m_bindings[static_cast<std::size_t>(BindAction::Explode)]          = B::key(SDL_SCANCODE_E);
    m_bindings[static_cast<std::size_t>(BindAction::Scoreboard)]       = B::key(SDL_SCANCODE_TAB);
    m_bindingsDirty = true;
}

void InputManager::applyGamingMousePreset() noexcept {
    resetDefaultBindings();
    // Side thumb buttons (X1/X2) for Dash/Grapple, Middle Click for Gravity Shift, Right Click for Aim/Scope!
    m_bindings[static_cast<std::size_t>(BindAction::AirDash)]      = InputBinding::mouse(SDL_BUTTON_X1);
    m_bindings[static_cast<std::size_t>(BindAction::Grapple)]      = InputBinding::mouse(SDL_BUTTON_X2);
    m_bindings[static_cast<std::size_t>(BindAction::GravityShift)] = InputBinding::mouse(SDL_BUTTON_MIDDLE);
    m_bindings[static_cast<std::size_t>(BindAction::Aim)]          = InputBinding::mouse(SDL_BUTTON_RIGHT);
    m_bindings[static_cast<std::size_t>(BindAction::Melee)]        = InputBinding::key(SDL_SCANCODE_F);
    m_bindings[static_cast<std::size_t>(BindAction::GravityWell)]  = InputBinding::key(SDL_SCANCODE_E);
    m_bindings[static_cast<std::size_t>(BindAction::Explode)]      = InputBinding::key(SDL_SCANCODE_C);
    m_bindingsDirty = true;
}

const InputBinding& InputManager::binding(BindAction action) const noexcept {
    return m_bindings[static_cast<std::size_t>(action)];
}

void InputManager::setBinding(BindAction action, InputBinding b) noexcept {
    m_bindings[static_cast<std::size_t>(action)] = b;
    m_bindingsDirty = true;
}

std::string InputManager::bindingLabel(BindAction action) const {
    return bindingDisplayName(binding(action));
}

void InputManager::beginRebind(BindAction action) noexcept {
    m_rebinding = true;
    m_rebindTarget = action;
}

void InputManager::cancelRebind() noexcept {
    m_rebinding = false;
}

bool InputManager::consumeBindingsDirty() noexcept {
    const bool d = m_bindingsDirty;
    m_bindingsDirty = false;
    return d;
}

std::string InputManager::bindingDisplayName(const InputBinding& b) {
    if (b.isMouse) {
        switch (b.mouseButton) {
            case SDL_BUTTON_LEFT:   return "Clic G";
            case SDL_BUTTON_RIGHT:  return "Clic D";
            case SDL_BUTTON_MIDDLE: return "Clic M";
            case SDL_BUTTON_X1:     return "Souris 4";
            case SDL_BUTTON_X2:     return "Souris 5";
            default:                return "Souris " + std::to_string(b.mouseButton);
        }
    }
    switch (b.scancode) {
        case SDL_SCANCODE_SPACE:  return "Espace";
        case SDL_SCANCODE_LSHIFT: return "Shift G";
        case SDL_SCANCODE_RSHIFT: return "Shift D";
        case SDL_SCANCODE_LCTRL:  return "Ctrl G";
        case SDL_SCANCODE_RCTRL:  return "Ctrl D";
        case SDL_SCANCODE_LALT:   return "Alt G";
        case SDL_SCANCODE_RALT:   return "AltGr";
        case SDL_SCANCODE_TAB:    return "Tab";
        case SDL_SCANCODE_RETURN: return "Entree";
        case SDL_SCANCODE_UP:     return "Fleche Haut";
        case SDL_SCANCODE_DOWN:   return "Fleche Bas";
        case SDL_SCANCODE_LEFT:   return "Fleche G";
        case SDL_SCANCODE_RIGHT:  return "Fleche D";
        default: break;
    }
    // Use SDL_GetKeyFromScancode so AZERTY keyboards automatically display Z/Q/S/D/A!
    const SDL_Keycode kc = SDL_GetKeyFromScancode(b.scancode);
    const char* name = SDL_GetKeyName(kc);
    if (name && name[0] != '\0') {
        return std::string(name);
    }
    const char* scName = SDL_GetScancodeName(b.scancode);
    return (scName && scName[0] != '\0') ? std::string(scName) : "?";
}

const char* InputManager::actionLabel(BindAction action) noexcept {
    switch (action) {
        case BindAction::MoveForward:      return "Avancer";
        case BindAction::MoveBackward:     return "Reculer";
        case BindAction::MoveLeft:         return "Gauche";
        case BindAction::MoveRight:        return "Droite";
        case BindAction::JumpGlide:        return "Sauter / Planeur";
        case BindAction::Sprint:           return "Courir (Sprint)";
        case BindAction::AirDash:          return "Air Dash";
        case BindAction::Grapple:          return "Grappin Physique";
        case BindAction::Shoot:            return "Tirer";
        case BindAction::Aim:              return "Viser / Lunette (ADS)";
        case BindAction::Melee:            return "Couteau (Corps a corps)";
        case BindAction::ReloadKillstreak: return "Recharger / Overdrive";
        case BindAction::GravityShift:     return "Gravity Shift (Murs)";
        case BindAction::GravityWell:      return "Puits de Gravite (3s)";
        case BindAction::GravityReset:     return "Reset Gravite Perso";
        case BindAction::InvertGlobal:     return "Inverser Gravite Globale";
        case BindAction::ToggleMoon:       return "Gravite Lunaire";
        case BindAction::Explode:          return "Explosion Radiale";
        case BindAction::Scoreboard:       return "Tableau des Scores";
        case BindAction::Count:            return "";
    }
    return "";
}

const char* InputManager::actionConfigKey(BindAction action) noexcept {
    switch (action) {
        case BindAction::MoveForward:      return "move_forward";
        case BindAction::MoveBackward:     return "move_backward";
        case BindAction::MoveLeft:         return "move_left";
        case BindAction::MoveRight:        return "move_right";
        case BindAction::JumpGlide:        return "jump_glide";
        case BindAction::Sprint:           return "sprint";
        case BindAction::AirDash:          return "air_dash";
        case BindAction::Grapple:          return "grapple";
        case BindAction::Shoot:            return "shoot";
        case BindAction::Aim:              return "aim";
        case BindAction::Melee:            return "melee";
        case BindAction::ReloadKillstreak: return "reload_killstreak";
        case BindAction::GravityShift:     return "gravity_shift";
        case BindAction::GravityWell:      return "gravity_well";
        case BindAction::GravityReset:     return "gravity_reset";
        case BindAction::InvertGlobal:     return "invert_global";
        case BindAction::ToggleMoon:       return "toggle_moon";
        case BindAction::Explode:          return "explode";
        case BindAction::Scoreboard:       return "scoreboard";
        case BindAction::Count:            return "";
    }
    return "";
}

bool InputManager::saveBindingsToFile(const std::string& path) const {
    std::ofstream ofs(path);
    if (!ofs) return false;
    ofs << "# Phys3D Arena Keybinds\n";
    for (std::size_t i = 0; i < static_cast<std::size_t>(BindAction::Count); ++i) {
        const auto act = static_cast<BindAction>(i);
        const InputBinding& b = m_bindings[i];
        ofs << actionConfigKey(act) << "=";
        if (b.isMouse) {
            ofs << "mouse:" << static_cast<int>(b.mouseButton) << "\n";
        } else {
            ofs << "key:" << static_cast<int>(b.scancode) << "\n";
        }
    }
    return true;
}

bool InputManager::loadBindingsFromFile(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs) return false;

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq);
        const std::string v = line.substr(eq + 1);

        for (std::size_t i = 0; i < static_cast<std::size_t>(BindAction::Count); ++i) {
            const auto act = static_cast<BindAction>(i);
            if (k != actionConfigKey(act)) continue;

            try {
                if (v.rfind("mouse:", 0) == 0) {
                    const int btn = std::stoi(v.substr(6));
                    if (btn >= 1 && btn <= 16) {
                        m_bindings[i] = InputBinding::mouse(static_cast<std::uint8_t>(btn));
                    }
                } else if (v.rfind("key:", 0) == 0) {
                    const int sc = std::stoi(v.substr(4));
                    if (sc > 0 && sc < SDL_NUM_SCANCODES) {
                        m_bindings[i] = InputBinding::key(static_cast<SDL_Scancode>(sc));
                    }
                }
            } catch (...) {
                // Ignore malformed config entries gracefully
            }
            break;
        }
    }
    m_bindingsDirty = false;
    return true;
}

void InputManager::init(SDL_Window* window) {
    m_window = window;
    if (m_window) {
        SDL_GetWindowSize(m_window, &m_width, &m_height);
    }
    setMouseCaptured(true);
    SDL_PumpEvents();
    SDL_FlushEvent(SDL_MOUSEMOTION);
}

void InputManager::setMouseCaptured(bool captured) {
    m_mouseCaptured = captured;
    m_ignoreMouseEvents = 2;
    if (m_window) {
        SDL_SetWindowGrab(m_window, captured ? SDL_TRUE : SDL_FALSE);
    }
    SDL_SetRelativeMouseMode(captured ? SDL_TRUE : SDL_FALSE);
    SDL_FlushEvent(SDL_MOUSEMOTION);
}

bool InputManager::matchesKeyDown(BindAction action, SDL_Scancode sc) const noexcept {
    const InputBinding& b = m_bindings[static_cast<std::size_t>(action)];
    return !b.isMouse && b.scancode == sc;
}

bool InputManager::matchesMouseDown(BindAction action, std::uint8_t button) const noexcept {
    const InputBinding& b = m_bindings[static_cast<std::size_t>(action)];
    return b.isMouse && b.mouseButton == button;
}

bool InputManager::isBindingHeld(BindAction action, const Uint8* keys, Uint32 mouseMask) const noexcept {
    const InputBinding& b = m_bindings[static_cast<std::size_t>(action)];
    if (b.isMouse) {
        return (mouseMask & SDL_BUTTON(b.mouseButton)) != 0;
    }
    return (b.scancode > 0 && b.scancode < SDL_NUM_SCANCODES) ? (keys[b.scancode] != 0) : false;
}

FrameInput InputManager::poll(bool ignoreGameplayMouse, bool ignoreGameplayKeyboard) {
    FrameInput out{};
    out.windowWidth = m_width;
    out.windowHeight = m_height;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        // Intercept next key or mouse press cleanly when waiting for a new keybind!
        if (m_rebinding) {
            if (ev.type == SDL_QUIT) {
                out.quit = true;
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                const SDL_Scancode sc = ev.key.keysym.scancode;
                if (sc == SDL_SCANCODE_ESCAPE) {
                    m_rebinding = false; // Cancel cleanly
                } else if (sc != SDL_SCANCODE_F2 && sc != SDL_SCANCODE_F3) {
                    setBinding(m_rebindTarget, InputBinding::key(sc));
                    m_rebinding = false;
                }
                continue;
            } else if (ev.type == SDL_MOUSEBUTTONDOWN) {
                setBinding(m_rebindTarget, InputBinding::mouse(ev.button.button));
                m_rebinding = false;
                continue;
            }
        }

        if (m_eventHook) {
            m_eventHook(ev);
        }

        if (ev.type == SDL_QUIT) {
            out.quit = true;
        } else if (ev.type == SDL_WINDOWEVENT) {
            if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                m_width = ev.window.data1;
                m_height = ev.window.data2;
                out.resized = true;
                out.windowWidth = m_width;
                out.windowHeight = m_height;
            } else if (ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                m_ignoreMouseEvents = 2;
                SDL_FlushEvent(SDL_MOUSEMOTION);
            } else if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                setMouseCaptured(false);
            }
        } else if (ev.type == SDL_MOUSEMOTION && m_mouseCaptured && !ignoreGameplayMouse) {
            if (m_ignoreMouseEvents > 0) {
                --m_ignoreMouseEvents;
            } else if (std::abs(ev.motion.xrel) < 180 && std::abs(ev.motion.yrel) < 180) {
                out.mouseDeltaX += ev.motion.xrel;
                out.mouseDeltaY += ev.motion.yrel;
            }
        } else if (ev.type == SDL_MOUSEBUTTONDOWN && !ignoreGameplayMouse) {
            if (!m_mouseCaptured) {
                setMouseCaptured(true);
            } else {
                const std::uint8_t btn = ev.button.button;
                if (matchesMouseDown(BindAction::Shoot, btn))            out.shootPressed = true;
                if (matchesMouseDown(BindAction::GravityShift, btn))     out.gravityShiftPressed = true;
                if (matchesMouseDown(BindAction::Melee, btn))            out.meleePressed = true;
                if (matchesMouseDown(BindAction::AirDash, btn))          out.dashPressed = true;
                if (matchesMouseDown(BindAction::JumpGlide, btn))        out.jumpPressed = true;
                if (matchesMouseDown(BindAction::ReloadKillstreak, btn)) out.killstreakPressed = true;
                if (matchesMouseDown(BindAction::GravityWell, btn))      out.gravityVortexPressed = true;
                if (matchesMouseDown(BindAction::GravityReset, btn))     out.gravityResetPressed = true;
                if (matchesMouseDown(BindAction::InvertGlobal, btn))     out.invertGlobalGravityPressed = true;
                if (matchesMouseDown(BindAction::ToggleMoon, btn))       out.toggleGravityPressed = true;
                if (matchesMouseDown(BindAction::Explode, btn))          out.explodePressed = true;
            }
        } else if (ev.type == SDL_MOUSEWHEEL && m_mouseCaptured && !ignoreGameplayMouse) {
            out.weaponWheelDelta += ev.wheel.y;
        } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
            const SDL_Scancode sc = ev.key.keysym.scancode;
            if (sc == SDL_SCANCODE_F2) {
                out.toggleEditorPressed = true;
                continue;
            }
            if (sc == SDL_SCANCODE_F3) {
                out.toggleNetDebugPressed = true;
                continue;
            }
            if (ignoreGameplayKeyboard) {
                continue;
            }
            if (sc == SDL_SCANCODE_ESCAPE) {
                setMouseCaptured(!m_mouseCaptured);
                continue;
            }

            // Fixed utility slots (weapons 1-3 & sandbox prop spawners 4-6)
            switch (sc) {
                case SDL_SCANCODE_1:
                case SDL_SCANCODE_KP_1: out.weaponSelect = 1; break;
                case SDL_SCANCODE_2:
                case SDL_SCANCODE_KP_2: out.weaponSelect = 2; break;
                case SDL_SCANCODE_3:
                case SDL_SCANCODE_KP_3: out.weaponSelect = 3; break;
                case SDL_SCANCODE_4:
                case SDL_SCANCODE_KP_4: out.spawnBoxPressed = true; break;
                case SDL_SCANCODE_5:
                case SDL_SCANCODE_KP_5: out.spawnSpherePressed = true; break;
                case SDL_SCANCODE_6:
                case SDL_SCANCODE_KP_6: out.spawnCapsulePressed = true; break;
                default: break;
            }

            // Customizable one-shot gameplay actions
            if (matchesKeyDown(BindAction::JumpGlide, sc))        out.jumpPressed = true;
            if (matchesKeyDown(BindAction::AirDash, sc))          out.dashPressed = true;
            if (matchesKeyDown(BindAction::Shoot, sc))            out.shootPressed = true;
            if (matchesKeyDown(BindAction::Melee, sc))            out.meleePressed = true;
            if (matchesKeyDown(BindAction::ReloadKillstreak, sc)) { out.killstreakPressed = true; out.resetPressed = true; }
            if (matchesKeyDown(BindAction::GravityShift, sc) || (sc == SDL_SCANCODE_V && binding(BindAction::GravityShift).isMouse)) out.gravityShiftPressed = true;
            if (matchesKeyDown(BindAction::GravityWell, sc))      out.gravityVortexPressed = true;
            if (matchesKeyDown(BindAction::GravityReset, sc))     out.gravityResetPressed = true;
            if (matchesKeyDown(BindAction::InvertGlobal, sc))     out.invertGlobalGravityPressed = true;
            if (matchesKeyDown(BindAction::ToggleMoon, sc))       out.toggleGravityPressed = true;
            if (matchesKeyDown(BindAction::Explode, sc))          out.explodePressed = true;
        }
    }

    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    const Uint32 mouseMask = (!ignoreGameplayMouse && m_mouseCaptured) ? SDL_GetMouseState(nullptr, nullptr) : 0u;

    if (!ignoreGameplayMouse && m_mouseCaptured) {
        out.shootHeld = isBindingHeld(BindAction::Shoot, keys, mouseMask);
        out.aimHeld   = isBindingHeld(BindAction::Aim, keys, mouseMask);
    }

    if (!ignoreGameplayKeyboard) {
        if (isBindingHeld(BindAction::MoveForward, keys, mouseMask) || keys[SDL_SCANCODE_UP])    out.moveForward += 1.0f;
        if (isBindingHeld(BindAction::MoveBackward, keys, mouseMask) || keys[SDL_SCANCODE_DOWN]) out.moveForward -= 1.0f;
        if (isBindingHeld(BindAction::MoveRight, keys, mouseMask) || keys[SDL_SCANCODE_RIGHT])   out.moveRight   += 1.0f;
        if (isBindingHeld(BindAction::MoveLeft, keys, mouseMask) || keys[SDL_SCANCODE_LEFT])     out.moveRight   -= 1.0f;
        out.sprint         = isBindingHeld(BindAction::Sprint, keys, mouseMask);
        out.jumpHeld       = isBindingHeld(BindAction::JumpGlide, keys, mouseMask);
        out.grappleHeld    = isBindingHeld(BindAction::Grapple, keys, mouseMask);
        out.scoreboardHeld = isBindingHeld(BindAction::Scoreboard, keys, mouseMask);
    }

    return out;
}

} // namespace game
