#include "wope/core/application.hpp"

#include <SDL3/SDL_timer.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include <algorithm>
#include <cmath>
#include <utility>

#include "wope/core/log.hpp"
#include "wope/platform/input.hpp"
#include "wope/platform/window.hpp"
#include "wope/renderer/renderer.hpp"

namespace wope {

namespace {

constexpr f64 kNanosecondsPerSecond = 1'000'000'000.0;

/// Converts an `f32` fixed timestep to high-precision nanoseconds.
/// Snaps common reciprocal integer tick rates (e.g. `1.0F / 60.0F`) to exact `1e9 / hz`
/// so float32 rounding (`0.0166666675s`) cannot drift against exact display clocks.
[[nodiscard]] f64 compute_fixed_step_ns(f32 fixed_dt) noexcept {
    if (!std::isfinite(fixed_dt) || fixed_dt <= 0.0F) {
        return 0.0;
    }
    const f64 approx_hz = 1.0 / static_cast<f64>(fixed_dt);
    const f64 rounded_hz = std::round(approx_hz);
    if (rounded_hz >= 1.0 &&
        std::abs(fixed_dt - static_cast<f32>(1.0 / rounded_hz)) <= 1.0e-7F) {
        return kNanosecondsPerSecond / rounded_hz;
    }
    return static_cast<f64>(fixed_dt) * kNanosecondsPerSecond;
}

[[nodiscard]] FramePacingPreset infer_frame_pacing_preset(VSyncMode vsync,
                                                          u32 target_fps) noexcept {
    if (vsync == VSyncMode::Adaptive) {
        return FramePacingPreset::Adaptive;
    }
    if (vsync == VSyncMode::Enabled) {
        return FramePacingPreset::VSync;
    }
    if (target_fps == 120U) {
        return FramePacingPreset::Fps120;
    }
    if (target_fps == 240U) {
        return FramePacingPreset::Fps240;
    }
    return FramePacingPreset::Uncapped;
}

}  // namespace

Application::Application(ApplicationConfig config)
    : config_(std::move(config)),
      pacing_preset_(infer_frame_pacing_preset(
          config_.adaptive_vsync
              ? VSyncMode::Adaptive
              : (config_.vsync ? VSyncMode::Enabled : VSyncMode::Disabled),
          config_.target_fps)) {}

Application::~Application() = default;

void Application::quit() noexcept {
    if (window_ != nullptr) {
        window_->close();
    }
}

void Application::set_target_fps(u32 fps) noexcept {
    config_.target_fps = fps;
    next_frame_deadline_ns_ = 0ULL;
    pacing_preset_ = infer_frame_pacing_preset(vsync_mode(), config_.target_fps);
}

bool Application::set_vsync(VSyncMode mode) noexcept {
    next_frame_deadline_ns_ = 0ULL;
    config_.vsync = (mode != VSyncMode::Disabled);
    config_.adaptive_vsync = (mode == VSyncMode::Adaptive);
    if (renderer_ == nullptr) {
        pacing_preset_ = infer_frame_pacing_preset(mode, config_.target_fps);
        return true;
    }
    const bool ok = renderer_->set_vsync(mode);
    const VSyncMode applied = renderer_->vsync_mode();
    config_.vsync = (applied != VSyncMode::Disabled);
    config_.adaptive_vsync = (applied == VSyncMode::Adaptive);
    pacing_preset_ = infer_frame_pacing_preset(applied, config_.target_fps);
    return ok;
}

VSyncMode Application::vsync_mode() const noexcept {
    if (renderer_ != nullptr) {
        return renderer_->vsync_mode();
    }
    if (config_.adaptive_vsync) {
        return VSyncMode::Adaptive;
    }
    return config_.vsync ? VSyncMode::Enabled : VSyncMode::Disabled;
}

void Application::set_frame_pacing_preset(FramePacingPreset preset) noexcept {
    FramePacingPreset resolved = preset;
    switch (preset) {
        case FramePacingPreset::VSync:
            (void)set_vsync(VSyncMode::Enabled);
            set_target_fps(0U);
            break;
        case FramePacingPreset::Adaptive:
            (void)set_vsync(VSyncMode::Adaptive);
            set_target_fps(0U);
            break;
        case FramePacingPreset::Fps120:
            (void)set_vsync(VSyncMode::Disabled);
            set_target_fps(120U);
            break;
        case FramePacingPreset::Fps240:
            (void)set_vsync(VSyncMode::Disabled);
            set_target_fps(240U);
            break;
        case FramePacingPreset::Uncapped:
            (void)set_vsync(VSyncMode::Disabled);
            set_target_fps(0U);
            break;
        case FramePacingPreset::Count:
        default:
            resolved = FramePacingPreset::VSync;
            (void)set_vsync(VSyncMode::Enabled);
            set_target_fps(0U);
            break;
    }
    pacing_preset_ = resolved;
}

FramePacingPreset Application::cycle_frame_pacing_preset() noexcept {
    const auto next = static_cast<FramePacingPreset>(
        (static_cast<u32>(pacing_preset_) + 1U) % static_cast<u32>(FramePacingPreset::Count));
    set_frame_pacing_preset(next);
    return pacing_preset_;
}

void Application::set_fixed_timestep(f32 dt) noexcept {
    const f32 safe_dt = (std::isfinite(dt) && dt > 0.0F) ? dt : 0.0F;
    config_.fixed_timestep = safe_dt;
    time_.fixed_delta_seconds = safe_dt;
    const f64 fixed_step_ns = compute_fixed_step_ns(safe_dt);
    if (fixed_step_ns <= 0.0) {
        accumulator_ns_ = 0.0;
        time_.accumulator_seconds = 0.0;
        time_.interpolation_alpha = 1.0F;
    } else {
        if (accumulator_ns_ >= fixed_step_ns) {
            accumulator_ns_ = std::fmod(accumulator_ns_, fixed_step_ns);
        }
        if (accumulator_ns_ < 0.0) {
            accumulator_ns_ = 0.0;
        }
        time_.accumulator_seconds = accumulator_ns_ / kNanosecondsPerSecond;
        time_.interpolation_alpha =
            static_cast<f32>(std::clamp(accumulator_ns_ / fixed_step_ns, 0.0, 1.0));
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
        .adaptive_vsync = config_.adaptive_vsync,
    });

    if (!renderer_->initialize(*window_)) {
        Log::write(LogLevel::Critical, "Application", "Failed to initialize renderer");
        renderer_.reset();
        input_.reset();
        window_.reset();
        return 1;
    }

    const VSyncMode applied_vsync = renderer_->vsync_mode();
    config_.vsync = (applied_vsync != VSyncMode::Disabled);
    config_.adaptive_vsync = (applied_vsync == VSyncMode::Adaptive);
    pacing_preset_ = infer_frame_pacing_preset(applied_vsync, config_.target_fps);

    time_ = TimeStep{};
    time_.fixed_delta_seconds =
        (std::isfinite(config_.fixed_timestep) && config_.fixed_timestep > 0.0F)
            ? config_.fixed_timestep
            : 0.0F;
    config_.fixed_timestep = time_.fixed_delta_seconds;
    fps_counter_.reset();

    on_init();

    prev_ns_ = SDL_GetTicksNS();
    accumulator_ns_ = 0.0;
    next_frame_deadline_ns_ = 0ULL;

#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop_arg(
        +[](void* user_data) {
            auto* app = static_cast<Application*>(user_data);
            if (!app->step_frame()) {
                emscripten_cancel_main_loop();
                app->shutdown_runtime();
            }
        },
        this, 0, 1);
    return 0;
#else
    while (window_->is_open()) {
        if (!step_frame()) {
            break;
        }
    }

    shutdown_runtime();
    return 0;
#endif
}

bool Application::step_frame() {
    if (window_ == nullptr || !window_->is_open()) {
        return false;
    }

    const u64 now_ns = SDL_GetTicksNS();
    const u64 elapsed_ns = now_ns >= prev_ns_ ? (now_ns - prev_ns_) : 0ULL;
    prev_ns_ = now_ns;

    const f32 raw_dt = static_cast<f32>(static_cast<f64>(elapsed_ns) / kNanosecondsPerSecond);
    const f32 max_dt = (std::isfinite(config_.max_frame_delta) && config_.max_frame_delta > 0.0F)
                           ? config_.max_frame_delta
                           : 0.1F;
    const f64 max_dt_ns = static_cast<f64>(max_dt) * kNanosecondsPerSecond;
    const f64 clamped_ns = std::min(static_cast<f64>(elapsed_ns), max_dt_ns);
    const f32 dt = static_cast<f32>(clamped_ns / kNanosecondsPerSecond);

    time_.raw_delta_seconds = raw_dt;
    time_.delta_seconds = dt;
    time_.elapsed_seconds += static_cast<f64>(dt);
    ++time_.frame_count;
    time_.fps = fps_counter_.sample(raw_dt);

    input_->begin_frame();
    window_->poll_events(*input_, &events_);
    if (!window_->is_open()) {
        return false;
    }

    const f64 fixed_step_ns = compute_fixed_step_ns(config_.fixed_timestep);
    u32 steps = 0U;
    if (fixed_step_ns > 0.0) {
        const u32 max_steps =
            config_.max_fixed_steps_per_frame > 0U ? config_.max_fixed_steps_per_frame : 1U;
        accumulator_ns_ += clamped_ns;
        while (accumulator_ns_ >= fixed_step_ns && steps < max_steps) {
            on_pre_fixed_update();
            on_fixed_update(config_.fixed_timestep);
            input_->consume_fixed_tick();
            accumulator_ns_ -= fixed_step_ns;
            ++steps;
            ++time_.fixed_tick_count;
        }
        if (accumulator_ns_ >= fixed_step_ns) {
            accumulator_ns_ = std::fmod(accumulator_ns_, fixed_step_ns);
        }
        if (accumulator_ns_ < 0.0) {
            accumulator_ns_ = 0.0;
        }
        time_.fixed_steps_this_frame = steps;
        time_.accumulator_seconds = accumulator_ns_ / kNanosecondsPerSecond;
        time_.interpolation_alpha =
            static_cast<f32>(std::clamp(accumulator_ns_ / fixed_step_ns, 0.0, 1.0));
    } else {
        input_->consume_fixed_tick();
        accumulator_ns_ = 0.0;
        time_.fixed_steps_this_frame = 0U;
        time_.accumulator_seconds = 0.0;
        time_.interpolation_alpha = 1.0F;
    }

    on_update(dt);
    events_.flush();

    renderer_->begin_frame();
    on_render();
    renderer_->end_frame();

#ifndef __EMSCRIPTEN__
    const bool allow_software_pace =
        (config_.target_fps > 0U && window_->is_open()) &&
        (vsync_mode() == VSyncMode::Disabled ||
         static_cast<f32>(config_.target_fps) < window_->display_refresh_rate() - 2.0F);
    if (allow_software_pace) {
        const u64 frame_budget_ns = std::max<u64>(
            1ULL, static_cast<u64>(
                      std::llround(kNanosecondsPerSecond / static_cast<f64>(config_.target_fps))));
        const u64 now_after_present = SDL_GetTicksNS();
        if (next_frame_deadline_ns_ == 0ULL) {
            next_frame_deadline_ns_ = now_ns + frame_budget_ns;
        } else {
            next_frame_deadline_ns_ += frame_budget_ns;
        }
        if (now_after_present > next_frame_deadline_ns_ + frame_budget_ns) {
            next_frame_deadline_ns_ = now_after_present;
        }
        if (next_frame_deadline_ns_ > now_after_present) {
            SDL_DelayPrecise(next_frame_deadline_ns_ - now_after_present);
        }
    } else {
        next_frame_deadline_ns_ = 0ULL;
    }
#endif

    return window_->is_open();
}

void Application::shutdown_runtime() {
    if (renderer_ == nullptr && window_ == nullptr && input_ == nullptr) {
        return;
    }

    on_shutdown();

    if (renderer_ != nullptr) {
        renderer_->shutdown();
        renderer_.reset();
    }
    input_.reset();
    window_.reset();
}

}  // namespace wope
