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

/// Optional visibility filter restricting a sprite to a camera zoom range [min_zoom, max_zoom],
/// with an optional fade_margin band outside that range for graceful dissolve transitions.
struct ZoomVisibilityComponent {
    f32 min_zoom{0.0F};
    f32 max_zoom{100.0F};
    f32 fade_margin{0.0F};

    /// Returns 1.0 inside [min_zoom, max_zoom], smoothly ramping down to 0.0 across fade_margin.
    [[nodiscard]] constexpr f32 visibility_factor(f32 zoom) const noexcept {
        if (zoom < min_zoom) {
            if (fade_margin <= 0.0F) {
                return 0.0F;
            }
            const f32 t = (zoom - (min_zoom - fade_margin)) / fade_margin;
            return t <= 0.0F ? 0.0F : (t >= 1.0F ? 1.0F : t);
        }
        if (zoom > max_zoom) {
            if (fade_margin <= 0.0F) {
                return 0.0F;
            }
            const f32 t = ((max_zoom + fade_margin) - zoom) / fade_margin;
            return t <= 0.0F ? 0.0F : (t >= 1.0F ? 1.0F : t);
        }
        return 1.0F;
    }

    [[nodiscard]] constexpr bool is_visible_at(f32 zoom) const noexcept {
        return visibility_factor(zoom) > 0.0F;
    }
};

/// Computes the source rectangle for cell `index` in a regular spritesheet grid.
[[nodiscard]] constexpr RectF sprite_grid_rect(u32 index, u32 columns, u32 cell_width,
                                               u32 cell_height) noexcept {
    if (columns == 0U || cell_width == 0U || cell_height == 0U) {
        return RectF{0.0F, 0.0F, 0.0F, 0.0F};
    }
    const u64 col = static_cast<u64>(index % columns);
    const u64 row = static_cast<u64>(index / columns);
    return RectF{
        static_cast<f32>(col * static_cast<u64>(cell_width)),
        static_cast<f32>(row * static_cast<u64>(cell_height)),
        static_cast<f32>(cell_width),
        static_cast<f32>(cell_height),
    };
}

}  // namespace wope::components
