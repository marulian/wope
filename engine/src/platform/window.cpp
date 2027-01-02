#include "wope/platform/window.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "wope/core/events.hpp"
#include "wope/core/log.hpp"
#include "wope/platform/input.hpp"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace wope {

namespace {

#ifdef __EMSCRIPTEN__
EM_JS(double, wope_touch_stick_x, (), {
    return (window.__wopeTouchStick && window.__wopeTouchStick.active &&
            Number.isFinite(window.__wopeTouchStick.x))
               ? window.__wopeTouchStick.x
               : 0;
});

EM_JS(double, wope_touch_stick_y, (), {
    return (window.__wopeTouchStick && window.__wopeTouchStick.active &&
            Number.isFinite(window.__wopeTouchStick.y))
               ? window.__wopeTouchStick.y
               : 0;
});
#endif

[[nodiscard]] KeyCode translate_scancode(SDL_Scancode scancode) noexcept {
    switch (scancode) {
        case SDL_SCANCODE_UP:
            return KeyCode::Up;
        case SDL_SCANCODE_DOWN:
            return KeyCode::Down;
        case SDL_SCANCODE_LEFT:
            return KeyCode::Left;
        case SDL_SCANCODE_RIGHT:
            return KeyCode::Right;
        case SDL_SCANCODE_W:
            return KeyCode::W;
        case SDL_SCANCODE_A:
            return KeyCode::A;
        case SDL_SCANCODE_S:
            return KeyCode::S;
        case SDL_SCANCODE_D:
            return KeyCode::D;
        case SDL_SCANCODE_SPACE:
            return KeyCode::Space;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
            return KeyCode::Enter;
        case SDL_SCANCODE_ESCAPE:
            return KeyCode::Escape;
        case SDL_SCANCODE_Z:
            return KeyCode::Z;
        case SDL_SCANCODE_X:
            return KeyCode::X;
        case SDL_SCANCODE_P:
            return KeyCode::P;
        case SDL_SCANCODE_B:
            return KeyCode::B;
        case SDL_SCANCODE_F1:
            return KeyCode::F1;
        case SDL_SCANCODE_F7:
            return KeyCode::F7;
        case SDL_SCANCODE_R:
            return KeyCode::R;
        case SDL_SCANCODE_EQUALS:
            return KeyCode::Equals;
        case SDL_SCANCODE_MINUS:
            return KeyCode::Minus;
        case SDL_SCANCODE_0:
        case SDL_SCANCODE_KP_0:
            return KeyCode::Num0;
        case SDL_SCANCODE_KP_PLUS:
            return KeyCode::KpPlus;
        case SDL_SCANCODE_KP_MINUS:
            return KeyCode::KpMinus;
        case SDL_SCANCODE_C:
            return KeyCode::C;
        case SDL_SCANCODE_E:
            return KeyCode::E;
        case SDL_SCANCODE_Q:
            return KeyCode::Q;
        case SDL_SCANCODE_G:
            return KeyCode::G;
        case SDL_SCANCODE_F:
            return KeyCode::F;
        case SDL_SCANCODE_K:
            return KeyCode::K;
        case SDL_SCANCODE_M:
            return KeyCode::M;
        case SDL_SCANCODE_TAB:
            return KeyCode::Tab;
        case SDL_SCANCODE_LSHIFT:
            return KeyCode::LeftShift;
        case SDL_SCANCODE_RSHIFT:
            return KeyCode::RightShift;
        case SDL_SCANCODE_LCTRL:
            return KeyCode::LeftCtrl;
        case SDL_SCANCODE_1:
        case SDL_SCANCODE_KP_1:
            return KeyCode::Num1;
        case SDL_SCANCODE_2:
        case SDL_SCANCODE_KP_2:
            return KeyCode::Num2;
        case SDL_SCANCODE_3:
        case SDL_SCANCODE_KP_3:
            return KeyCode::Num3;
        case SDL_SCANCODE_4:
        case SDL_SCANCODE_KP_4:
            return KeyCode::Num4;
        default:
            return KeyCode::Unknown;
    }
}

[[nodiscard]] bool translate_mouse_button(Uint8 sdl_button, MouseButton& out_button) noexcept {
    switch (sdl_button) {
        case SDL_BUTTON_LEFT:
            out_button = MouseButton::Left;
            return true;
        case SDL_BUTTON_MIDDLE:
            out_button = MouseButton::Middle;
            return true;
        case SDL_BUTTON_RIGHT:
            out_button = MouseButton::Right;
            return true;
        default:
            return false;
    }
}

[[nodiscard]] GamepadButton translate_gamepad_button(Uint8 button) noexcept {
    switch (static_cast<SDL_GamepadButton>(button)) {
        case SDL_GAMEPAD_BUTTON_SOUTH:
            return GamepadButton::South;
        case SDL_GAMEPAD_BUTTON_EAST:
            return GamepadButton::East;
        case SDL_GAMEPAD_BUTTON_WEST:
            return GamepadButton::West;
        case SDL_GAMEPAD_BUTTON_NORTH:
            return GamepadButton::North;
        case SDL_GAMEPAD_BUTTON_BACK:
            return GamepadButton::Back;
        case SDL_GAMEPAD_BUTTON_GUIDE:
            return GamepadButton::Guide;
        case SDL_GAMEPAD_BUTTON_START:
            return GamepadButton::Start;
        case SDL_GAMEPAD_BUTTON_LEFT_STICK:
            return GamepadButton::LeftStick;
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
            return GamepadButton::RightStick;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
            return GamepadButton::LeftShoulder;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
            return GamepadButton::RightShoulder;
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
            return GamepadButton::DPadUp;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
            return GamepadButton::DPadDown;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
            return GamepadButton::DPadLeft;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
            return GamepadButton::DPadRight;
        default:
            return GamepadButton::Unknown;
    }
}

[[nodiscard]] bool translate_gamepad_axis(Uint8 sdl_axis, GamepadAxis& out_axis) noexcept {
    switch (static_cast<SDL_GamepadAxis>(sdl_axis)) {
        case SDL_GAMEPAD_AXIS_LEFTX:
            out_axis = GamepadAxis::LeftX;
            return true;
        case SDL_GAMEPAD_AXIS_LEFTY:
            out_axis = GamepadAxis::LeftY;
            return true;
        case SDL_GAMEPAD_AXIS_RIGHTX:
            out_axis = GamepadAxis::RightX;
            return true;
        case SDL_GAMEPAD_AXIS_RIGHTY:
            out_axis = GamepadAxis::RightY;
            return true;
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
            out_axis = GamepadAxis::LeftTrigger;
            return true;
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
            out_axis = GamepadAxis::RightTrigger;
            return true;
        default:
            return false;
    }
}

[[nodiscard]] f32 normalize_sdl_axis(Sint16 raw) noexcept {
    return raw < 0 ? (static_cast<f32>(raw) / 32768.0F) : (static_cast<f32>(raw) / 32767.0F);
}

}  // namespace

struct Window::Impl {
    SDL_Window* window{nullptr};
    bool sdl_initialized{false};
    bool gamepad_enabled{false};
    std::array<SDL_Gamepad*, kMaxGamepads> gamepads{};
    std::array<SDL_JoystickID, kMaxGamepads> gamepad_ids{};

    [[nodiscard]] u32 find_gamepad_slot(SDL_JoystickID id) const noexcept {
        for (u32 slot = 0U; slot < kMaxGamepads; ++slot) {
            if (gamepads[slot] != nullptr && gamepad_ids[slot] == id) {
                return slot;
            }
        }
        return kMaxGamepads;
    }

    u32 open_gamepad(SDL_JoystickID id) {
        const u32 existing = find_gamepad_slot(id);
        if (existing < kMaxGamepads) {
            return existing;
        }
        for (u32 slot = 0U; slot < kMaxGamepads; ++slot) {
            if (gamepads[slot] == nullptr) {
                SDL_Gamepad* pad = SDL_OpenGamepad(id);
                if (pad != nullptr) {
                    gamepads[slot] = pad;
                    gamepad_ids[slot] = id;
                    return slot;
                }
                Log::write(LogLevel::Warn, "Window", SDL_GetError());
                return kMaxGamepads;
            }
        }
        return kMaxGamepads;
    }

    u32 close_gamepad(SDL_JoystickID id) {
        const u32 slot = find_gamepad_slot(id);
        if (slot < kMaxGamepads) {
            SDL_CloseGamepad(gamepads[slot]);
            gamepads[slot] = nullptr;
            gamepad_ids[slot] = 0;
        }
        return slot;
    }

    [[nodiscard]] Vec2 window_to_pixel_coords(f32 x, f32 y) const noexcept {
        if (window == nullptr) {
            return Vec2{x, y};
        }
        int win_w = 0;
        int win_h = 0;
        int pix_w = 0;
        int pix_h = 0;
        if (SDL_GetWindowSize(window, &win_w, &win_h) &&
            SDL_GetWindowSizeInPixels(window, &pix_w, &pix_h) &&
            win_w > 0 && win_h > 0 && pix_w > 0 && pix_h > 0) {
            const f32 sx = static_cast<f32>(pix_w) / static_cast<f32>(win_w);
            const f32 sy = static_cast<f32>(pix_h) / static_cast<f32>(win_h);
            return Vec2{x * sx, y * sy};
        }
        return Vec2{x, y};
    }
};

Window::Window(WindowConfig config)
    : impl_(std::make_unique<Impl>()), config_(std::move(config)) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        impl_->sdl_initialized = true;
        impl_->gamepad_enabled = true;
    } else {
        Log::write(LogLevel::Warn, "Window",
                   "SDL_INIT_GAMEPAD failed; retrying with SDL_INIT_VIDEO only");
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            Log::write(LogLevel::Critical, "Window", SDL_GetError());
            return;
        }
        impl_->sdl_initialized = true;
    }

    SDL_WindowFlags flags = 0;
    if (config_.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }

    impl_->window = SDL_CreateWindow(config_.title.c_str(), static_cast<int>(config_.width),
                                     static_cast<int>(config_.height), flags);
    if (impl_->window == nullptr) {
        Log::write(LogLevel::Critical, "Window", SDL_GetError());
        return;
    }

    if (impl_->gamepad_enabled) {
        int count = 0;
        SDL_JoystickID* ids = SDL_GetGamepads(&count);
        if (ids != nullptr) {
            for (int i = 0; i < count; ++i) {
                impl_->open_gamepad(ids[i]);
            }
            SDL_free(ids);
        }
    }

    open_ = true;
}

Window::~Window() {
    if (impl_ != nullptr) {
        for (u32 slot = 0U; slot < kMaxGamepads; ++slot) {
            if (impl_->gamepads[slot] != nullptr) {
                SDL_CloseGamepad(impl_->gamepads[slot]);
                impl_->gamepads[slot] = nullptr;
                impl_->gamepad_ids[slot] = 0;
            }
        }
        if (impl_->window != nullptr) {
            SDL_DestroyWindow(impl_->window);
            impl_->window = nullptr;
        }
        if (impl_->sdl_initialized) {
            SDL_Quit();
            impl_->sdl_initialized = false;
        }
    }
}

f32 Window::display_refresh_rate() const noexcept {
    if (impl_ == nullptr || impl_->window == nullptr) {
        return 60.0F;
    }
    const SDL_DisplayID display_id = SDL_GetDisplayForWindow(impl_->window);
    if (display_id == 0U) {
        return 60.0F;
    }
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(display_id);
    if (mode == nullptr || !std::isfinite(mode->refresh_rate) || mode->refresh_rate <= 0.0F) {
        return 60.0F;
    }
    return mode->refresh_rate;
}

void* Window::native_handle() const noexcept {
    return impl_ != nullptr ? impl_->window : nullptr;
}

void Window::poll_events() {
    Input unused{};
    poll_events(unused, nullptr);
}

void Window::poll_events(Input& input) {
    poll_events(input, nullptr);
}

void Window::poll_events(Input& input, EventBus* events) {
    if (impl_ != nullptr && impl_->gamepad_enabled) {
        // Ensure pre-opened gamepads are marked connected in Input.
        for (u32 slot = 0U; slot < kMaxGamepads; ++slot) {
            if (impl_->gamepads[slot] != nullptr && !input.is_gamepad_connected(slot)) {
                input.set_gamepad_connected(slot, true);
                if (events != nullptr) {
                    events->enqueue<GamepadConnectedEvent>(GamepadConnectedEvent{slot});
                }
            }
        }
    }

    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                open_ = false;
                break;

            case SDL_EVENT_WINDOW_RESIZED:
                if (event.window.data1 > 0) {
                    config_.width = static_cast<u32>(event.window.data1);
                }
                if (event.window.data2 > 0) {
                    config_.height = static_cast<u32>(event.window.data2);
                }
                break;

            case SDL_EVENT_WINDOW_FOCUS_LOST:
                input.clear();
                break;

            case SDL_EVENT_KEY_DOWN:
                if (!event.key.repeat) {
                    input.set_key_state(translate_scancode(event.key.scancode), true);
                }
                break;

            case SDL_EVENT_KEY_UP:
                input.set_key_state(translate_scancode(event.key.scancode), false);
                break;

            case SDL_EVENT_MOUSE_MOTION: {
                const Vec2 pos = impl_ != nullptr
                                     ? impl_->window_to_pixel_coords(event.motion.x, event.motion.y)
                                     : Vec2{event.motion.x, event.motion.y};
                input.set_mouse_position(pos);
                break;
            }

            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP: {
                const Vec2 pos = impl_ != nullptr
                                     ? impl_->window_to_pixel_coords(event.button.x, event.button.y)
                                     : Vec2{event.button.x, event.button.y};
                input.set_mouse_position(pos);
                MouseButton button{};
                if (translate_mouse_button(event.button.button, button)) {
                    input.set_mouse_button(button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                }
                break;
            }

            case SDL_EVENT_MOUSE_WHEEL: {
                const f32 wheel_y = (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
                                        ? -event.wheel.y
                                        : event.wheel.y;
                input.add_scroll_delta(wheel_y);
                break;
            }

            case SDL_EVENT_GAMEPAD_ADDED:
                if (impl_ != nullptr && impl_->gamepad_enabled) {
                    const u32 slot = impl_->open_gamepad(event.gdevice.which);
                    if (slot < kMaxGamepads) {
                        const bool was_connected = input.is_gamepad_connected(slot);
                        input.set_gamepad_connected(slot, true);
                        if (!was_connected && events != nullptr) {
                            events->enqueue<GamepadConnectedEvent>(GamepadConnectedEvent{slot});
                        }
                    }
                }
                break;

            case SDL_EVENT_GAMEPAD_REMOVED:
                if (impl_ != nullptr && impl_->gamepad_enabled) {
                    const u32 slot = impl_->close_gamepad(event.gdevice.which);
                    if (slot < kMaxGamepads) {
                        input.set_gamepad_connected(slot, false);
                        if (events != nullptr) {
                            events->enqueue<GamepadDisconnectedEvent>(
                                GamepadDisconnectedEvent{slot});
                        }
                    }
                }
                break;

            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP:
                if (impl_ != nullptr && impl_->gamepad_enabled) {
                    const u32 slot = impl_->find_gamepad_slot(event.gbutton.which);
                    if (slot < kMaxGamepads) {
                        input.set_gamepad_button(slot,
                                                 translate_gamepad_button(event.gbutton.button),
                                                 event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
                    }
                }
                break;

            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                if (impl_ != nullptr && impl_->gamepad_enabled) {
                    const u32 slot = impl_->find_gamepad_slot(event.gaxis.which);
                    GamepadAxis axis{};
                    if (slot < kMaxGamepads && translate_gamepad_axis(event.gaxis.axis, axis)) {
                        input.set_gamepad_axis(slot, axis, normalize_sdl_axis(event.gaxis.value));
                    }
                }
                break;

            default:
                break;
        }
    }

#ifdef __EMSCRIPTEN__
    input.set_virtual_left_stick(Vec2{static_cast<f32>(wope_touch_stick_x()),
                                      static_cast<f32>(wope_touch_stick_y())});
#endif
}

bool Window::rumble_gamepad(u32 slot, f32 low_frequency, f32 high_frequency, u32 duration_ms) {
    if (impl_ == nullptr || slot >= kMaxGamepads || impl_->gamepads[slot] == nullptr) {
        return false;
    }
    const auto low =
        static_cast<Uint16>(std::clamp(low_frequency, 0.0F, 1.0F) * 65535.0F);
    const auto high =
        static_cast<Uint16>(std::clamp(high_frequency, 0.0F, 1.0F) * 65535.0F);
    return SDL_RumbleGamepad(impl_->gamepads[slot], low, high, duration_ms);
}

}  // namespace wope
