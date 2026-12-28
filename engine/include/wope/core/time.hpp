#pragma once

/**
 * @file time.hpp
 * @brief Frame timing and fixed-timestep accumulator data.
 *
 * TODO(Phase 1): Integrate high-resolution timing via SDL_GetTicksNS() inside Application::run().
 */

#include "wope/core/types.hpp"

namespace wope {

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
};

}  // namespace wope
