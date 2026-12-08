#include "wope/core/application.hpp"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <utility>

#include "wope/core/log.hpp"
#include "wope/platform/input.hpp"
#include "wope/platform/window.hpp"
#include "wope/renderer/renderer.hpp"

namespace wope {

Application::Application(ApplicationConfig config) : config_(std::move(config)) {}

Application::~Application() = default;

void Application::quit() noexcept {
    if (window_ != nullptr) {
        window_->close();
    }
}

int Application::run() {
    window_ = std::make_unique<Window>(WindowConfig{
        .title = config_.title,
        .width = config_.width,
        .height = config_.height,
        .resizable = config_.resizable,
        .vsync = config_.vsync,
    });
    if (!window_->is_open()) {
        Log::write(LogLevel::Critical, "Application", "Failed to open application window");
        window_.reset();
        return 1;
    }

    input_ = std::make_unique<Input>();
    renderer_ = std::make_unique<Renderer>(RendererConfig{
        .vsync = config_.vsync,
        .debug_mode = false,
        .logical_width = config_.logical_width,
        .logical_height = config_.logical_height,
        .integer_scale = config_.integer_scale,
    });

    if (!renderer_->initialize(*window_)) {
        Log::write(LogLevel::Critical, "Application", "Failed to initialize renderer");
        renderer_.reset();
        input_.reset();
        window_.reset();
        return 1;
    }

    time_ = TimeStep{};
    time_.fixed_delta_seconds = config_.fixed_timestep;

    on_init();

    u64 prev_ns = SDL_GetTicksNS();
    f32 accumulator = 0.0F;

    while (window_->is_open()) {
        const u64 now_ns = SDL_GetTicksNS();
        const u64 elapsed_ns = now_ns >= prev_ns ? (now_ns - prev_ns) : 0ULL;
        prev_ns = now_ns;

        const f32 raw_dt = static_cast<f32>(static_cast<f64>(elapsed_ns) / 1'000'000'000.0);
        const f32 dt = std::min(raw_dt, 0.1F);

        time_.delta_seconds = dt;
        time_.elapsed_seconds += static_cast<f64>(dt);
        ++time_.frame_count;

        input_->begin_frame();
        window_->poll_events(*input_);
        if (!window_->is_open()) {
            break;
        }

        if (config_.fixed_timestep > 0.0F) {
            accumulator += dt;
            while (accumulator >= config_.fixed_timestep) {
                on_fixed_update(config_.fixed_timestep);
                accumulator -= config_.fixed_timestep;
            }
        }

        on_update(dt);
        events_.flush();

        renderer_->begin_frame();
        on_render();
        renderer_->end_frame();
    }

    on_shutdown();

    renderer_->shutdown();
    renderer_.reset();
    input_.reset();
    window_.reset();
    return 0;
}

}  // namespace wope
