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
};

class Application : NonCopyable {
public:
    explicit Application(ApplicationConfig config = {});
    virtual ~Application();

    int run();
    void quit() noexcept;

    [[nodiscard]] const ApplicationConfig& config() const noexcept { return config_; }
    [[nodiscard]] Window& window() noexcept { return *window_; }
    [[nodiscard]] Input& input() noexcept { return *input_; }
    [[nodiscard]] Renderer& renderer() noexcept { return *renderer_; }
    [[nodiscard]] const TimeStep& time() const noexcept { return time_; }
    [[nodiscard]] EventBus& events() noexcept { return events_; }

protected:
    virtual void on_init() {}
    virtual void on_fixed_update([[maybe_unused]] f32 fixed_dt) {}
    virtual void on_update([[maybe_unused]] f32 dt) {}
    virtual void on_render() {}
    virtual void on_shutdown() {}

private:
    bool step_frame(u64& prev_ns, f32& accumulator);
    void shutdown_runtime();

    ApplicationConfig config_{};
    std::unique_ptr<Window> window_{};
    std::unique_ptr<Input> input_{};
    std::unique_ptr<Renderer> renderer_{};
    TimeStep time_{};
    EventBus events_{};
};

}  // namespace wope
