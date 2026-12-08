#pragma once

/**
 * @file sprite.hpp
 * @brief 2D sprite rendering and frame-based sprite animation components.
 */

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope::components {

struct SpriteComponent {
    TextureHandle texture{};
    RectF source_rect{};
    Vec2 size{16.0F, 16.0F};
    Vec2 origin{0.0F, 0.0F};
    FlipMode flip{FlipMode::None};
    i32 sort_layer{0};
    bool visible{true};
};

struct SpriteAnimationComponent {
    u32 current_frame{0};
    u32 frame_count{1};
    f32 frame_duration{0.15F};
    f32 timer{0.0F};
    bool playing{false};
    bool loop{true};
    i32 frame_width{16};
    i32 frame_height{16};
    i32 row{0};
};

}  // namespace wope::components
