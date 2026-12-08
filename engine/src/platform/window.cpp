#include "wope/platform/window.hpp"

#include <SDL3/SDL.h>

#include <utility>

#include "wope/core/log.hpp"
#include "wope/platform/input.hpp"

namespace wope {

namespace {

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
        default:
            return KeyCode::Unknown;
    }
}

}  // namespace

struct Window::Impl {
    SDL_Window* window{nullptr};
    bool sdl_initialized{false};
};

Window::Window(WindowConfig config)
    : impl_(std::make_unique<Impl>()), config_(std::move(config)) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        Log::write(LogLevel::Critical, "Window", SDL_GetError());
        return;
    }
    impl_->sdl_initialized = true;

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

    open_ = true;
}

Window::~Window() {
    if (impl_ != nullptr) {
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

void* Window::native_handle() const noexcept {
    return impl_ != nullptr ? impl_->window : nullptr;
}

void Window::poll_events() {
    Input unused{};
    poll_events(unused);
}

void Window::poll_events(Input& input) {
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

            case SDL_EVENT_KEY_DOWN:
                if (!event.key.repeat) {
                    input.set_key_state(translate_scancode(event.key.scancode), true);
                }
                break;

            case SDL_EVENT_KEY_UP:
                input.set_key_state(translate_scancode(event.key.scancode), false);
                break;

            case SDL_EVENT_MOUSE_WHEEL: {
                const f32 wheel_y = (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
                    ? -event.wheel.y
                    : event.wheel.y;
                input.add_scroll_delta(wheel_y);
                break;
            }

            default:
                break;
        }
    }
}

}  // namespace wope
