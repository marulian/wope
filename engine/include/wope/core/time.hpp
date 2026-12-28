#pragma once

/**
 * @file time.hpp
 * @brief Frame timing and fixed-timestep accumulator data.
 *
 * TODO(Phase 1): Integrate high-resolution timing via SDL_GetTicksNS() inside Application::run().
 */

#include <algorithm>
#include <cmath>

#include "wope/core/types.hpp"

namespace wope {

enum class FramePacingPreset : u8 {
    VSync = 0,
    Adaptive = 1,
    Fps120 = 2,
    Fps240 = 3,
    Uncapped = 4,
    Count = 5,
};

[[nodiscard]] constexpr const char* frame_pacing_label(FramePacingPreset preset) noexcept {
    switch (preset) {
        case FramePacingPreset::VSync:
            return "VSYNC";
        case FramePacingPreset::Adaptive:
            return "ADAPTIVE";
        case FramePacingPreset::Fps120:
            return "120 FPS";
        case FramePacingPreset::Fps240:
            return "240 FPS";
        case FramePacingPreset::Uncapped:
            return "UNCAPPED";
        case FramePacingPreset::Count:
        default:
            return "VSYNC";
    }
}

[[nodiscard]] constexpr const char* frame_pacing_short_label(FramePacingPreset preset) noexcept {
    switch (preset) {
        case FramePacingPreset::VSync:
            return "VSYNC";
        case FramePacingPreset::Adaptive:
            return "ADAPT";
        case FramePacingPreset::Fps120:
            return "120";
        case FramePacingPreset::Fps240:
            return "240";
        case FramePacingPreset::Uncapped:
            return "UNCAP";
        case FramePacingPreset::Count:
        default:
            return "VSYNC";
    }
}

/// Windowed live FPS meter for smooth HUD telemetry without single-frame flicker.
struct FpsCounter {
    f32 accum_seconds{0.0F};
    u32 accum_frames{0U};
    u32 fps{0U};

    void reset() noexcept {
        accum_seconds = 0.0F;
        accum_frames = 0U;
        fps = 0U;
    }

    u32 sample(f32 raw_dt, f32 window_seconds = 0.25F) noexcept {
        if (!std::isfinite(raw_dt) || raw_dt <= 0.0F || raw_dt >= 1.0F) {
            return fps;
        }
        const f32 win = (std::isfinite(window_seconds) && window_seconds > 0.01F) ? window_seconds
                                                                                   : 0.25F;
        accum_seconds += raw_dt;
        ++accum_frames;
        if (accum_seconds >= win) {
            const f32 rate =
                std::clamp(static_cast<f32>(accum_frames) / accum_seconds, 0.0F, 9999.0F);
            const long rounded = std::lround(rate);
            fps = rounded > 0L ? static_cast<u32>(rounded) : 0U;
            accum_seconds = 0.0F;
            accum_frames = 0U;
        } else if (fps == 0U) {
            const f32 rate = std::clamp(1.0F / raw_dt, 0.0F, 9999.0F);
            const long rounded = std::lround(rate);
            fps = rounded > 0L ? static_cast<u32>(rounded) : 0U;
        }
        return fps;
    }
};

struct TimeStep {
    f32 delta_seconds{0.0F};
    f32 fixed_delta_seconds{1.0F / 60.0F};
    f64 elapsed_seconds{0.0};
    u64 frame_count{0};
    f32 raw_delta_seconds{0.0F};
    f32 interpolation_alpha{1.0F};
    f64 accumulator_seconds{0.0};
    u64 fixed_tick_count{0U};
    u32 fixed_steps_this_frame{0U};
    u32 fps{0U};
};

}  // namespace wope
