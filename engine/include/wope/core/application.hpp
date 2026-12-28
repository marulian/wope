#pragma once

/**
 * @file application.hpp
 * @brief Base Application lifecycle and fixed-timestep main loop entry point.
 */

#include <memory>
#include <string>

#include "wope/core/events.hpp"
#include "wope/core/time.hpp"
#include "wope/core/types.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {

class Input;
class Renderer;
class Window;

struct ApplicationConfig {
    std::string title{"WOPE Engine"};
    u32 width{1280};
    u32 height{720};
    u32 logical_width{0};
    u32 logical_height{0};
    bool integer_scale{true};
    bool vsync{true};
    bool resizable{true};
    f32 fixed_timestep{1.0F / 60.0F};
    u32 target_fps{0U};
    bool adaptive_vsync{false};
    f32 max_frame_delta{0.1F};
    u32 max_fixed_steps_per_frame{6U};
};

class Application : NonCopyable {
public:
    explicit Application(ApplicationConfig config = {});
    virtual ~Application();

    int run();
    void quit() noexcept;

    void set_target_fps(u32 fps) noexcept;
    [[nodiscard]] u32 target_fps() const noexcept { return config_.target_fps; }
    bool set_vsync(VSyncMode mode) noexcept;
    [[nodiscard]] VSyncMode vsync_mode() const noexcept;
    void set_frame_pacing_preset(FramePacingPreset preset) noexcept;
    FramePacingPreset cycle_frame_pacing_preset() noexcept;
    [[nodiscard]] FramePacingPreset frame_pacing_preset() const noexcept { return pacing_preset_; }
    void set_fixed_timestep(f32 dt) noexcept;

    [[nodiscard]] const ApplicationConfig& config() const noexcept { return config_; }
    [[nodiscard]] Window& window() noexcept { return *window_; }
    [[nodiscard]] Input& input() noexcept { return *input_; }
    [[nodiscard]] Renderer& renderer() noexcept { return *renderer_; }
    [[nodiscard]] const TimeStep& time() const noexcept { return time_; }
    [[nodiscard]] EventBus& events() noexcept { return events_; }

protected:
    virtual void on_init() {}
    virtual void on_pre_fixed_update() {}
    virtual void on_fixed_update([[maybe_unused]] f32 fixed_dt) {}
    virtual void on_update([[maybe_unused]] f32 dt) {}
    virtual void on_render() {}
    virtual void on_shutdown() {}

private:
    bool step_frame();
    void shutdown_runtime();

    ApplicationConfig config_{};
    std::unique_ptr<Window> window_{};
    std::unique_ptr<Input> input_{};
    std::unique_ptr<Renderer> renderer_{};
    TimeStep time_{};
    EventBus events_{};
    u64 prev_ns_{0ULL};
    f64 accumulator_ns_{0.0};
    u64 next_frame_deadline_ns_{0ULL};
    FramePacingPreset pacing_preset_{FramePacingPreset::VSync};
    FpsCounter fps_counter_{};
};

}  // namespace wope
