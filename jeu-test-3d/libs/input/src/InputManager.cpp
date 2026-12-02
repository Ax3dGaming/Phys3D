#include "input/InputManager.hpp"

#include <cmath>

namespace game {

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

FrameInput InputManager::poll(bool ignoreGameplayMouse, bool ignoreGameplayKeyboard) {
    FrameInput out{};
    out.windowWidth = m_width;
    out.windowHeight = m_height;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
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
            } else if (ev.button.button == SDL_BUTTON_LEFT) {
                out.shootPressed = true;
            } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                out.raycastPushPressed = true;
            } else if (ev.button.button == SDL_BUTTON_MIDDLE) {
                out.meleePressed = true;
            }
        } else if (ev.type == SDL_MOUSEWHEEL && m_mouseCaptured && !ignoreGameplayMouse) {
            out.weaponWheelDelta += ev.wheel.y;
        } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
            if (ev.key.keysym.scancode == SDL_SCANCODE_F2) {
                out.toggleEditorPressed = true;
                continue;
            }
            if (ev.key.keysym.scancode == SDL_SCANCODE_F3) {
                out.toggleNetDebugPressed = true;
                continue;
            }
            if (ignoreGameplayKeyboard) {
                continue;
            }
            switch (ev.key.keysym.scancode) {
                case SDL_SCANCODE_ESCAPE: setMouseCaptured(!m_mouseCaptured); break;
                case SDL_SCANCODE_SPACE:  out.jumpPressed = true; break;
                case SDL_SCANCODE_LCTRL:
                case SDL_SCANCODE_RCTRL:  out.dashPressed = true; break;
                case SDL_SCANCODE_F:      out.meleePressed = true; break;
                case SDL_SCANCODE_R:      out.killstreakPressed = true; out.resetPressed = true; break;
                case SDL_SCANCODE_G:      out.toggleGravityPressed = true; break;
                case SDL_SCANCODE_1:
                case SDL_SCANCODE_KP_1:   out.weaponSelect = 1; break;
                case SDL_SCANCODE_2:
                case SDL_SCANCODE_KP_2:   out.weaponSelect = 2; break;
                case SDL_SCANCODE_3:
                case SDL_SCANCODE_KP_3:   out.weaponSelect = 3; break;
                case SDL_SCANCODE_4:
                case SDL_SCANCODE_KP_4:   out.spawnBoxPressed = true; break;
                case SDL_SCANCODE_5:
                case SDL_SCANCODE_KP_5:   out.spawnSpherePressed = true; break;
                case SDL_SCANCODE_6:
                case SDL_SCANCODE_KP_6:   out.spawnCapsulePressed = true; break;
                case SDL_SCANCODE_E:      out.explodePressed = true; break;
                case SDL_SCANCODE_V:      out.gravityShiftPressed = true; break;
                case SDL_SCANCODE_X:      out.gravityResetPressed = true; break;
                case SDL_SCANCODE_C:      out.gravityVortexPressed = true; break;
                case SDL_SCANCODE_B:      out.invertGlobalGravityPressed = true; break;
                default: break;
            }
        }
    }

    if (!ignoreGameplayMouse && m_mouseCaptured) {
        out.shootHeld = (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON(SDL_BUTTON_LEFT)) != 0;
    }

    if (!ignoreGameplayKeyboard) {
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP])    out.moveForward += 1.0f;
        if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN])  out.moveForward -= 1.0f;
        if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) out.moveRight   += 1.0f;
        if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT])  out.moveRight   -= 1.0f;
        out.sprint = (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) != 0;
        out.jumpHeld = (keys[SDL_SCANCODE_SPACE]) != 0;
        out.grappleHeld = (keys[SDL_SCANCODE_Q]) != 0; // 'A' on AZERTY, 'Q' on QWERTY!
        out.scoreboardHeld = (keys[SDL_SCANCODE_TAB]) != 0;
    }

    return out;
}

} // namespace game
