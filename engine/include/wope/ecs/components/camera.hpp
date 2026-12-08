#pragma once

/**
 * @file camera.hpp
 * @brief Camera projection component and 2D world-to-screen zoom projection helper.
 */

#include <cmath>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope::components {

enum class ProjectionType {
    Perspective,
    Orthographic
};

struct CameraComponent {
    ProjectionType projection{ProjectionType::Perspective};
    f32 fov_degrees{60.0F};
    f32 ortho_size{10.0F};
    f32 near_plane{0.1F};
    f32 far_plane{1000.0F};
    f32 zoom{1.0F};
    f32 min_zoom{0.5F};
    f32 max_zoom{3.0F};
    bool is_primary{false};
};

/// Projects a world-space rectangle into pixel-snapped screen space centered on the viewport.
/// Rounding both min and max edges independently guarantees zero hairline gaps between adjacent
/// tiles at fractional zoom levels.
[[nodiscard]] inline RectF project_world_to_screen(const RectF& world_rect,
                                                   const Vec2& camera_top_left,
                                                   const Vec2& viewport_size, f32 zoom) noexcept {
    const f32 safe_zoom = zoom > 0.05F ? zoom : 0.05F;
    const f32 half_vw = viewport_size.x * 0.5F;
    const f32 half_vh = viewport_size.y * 0.5F;
    const f32 view_cx = camera_top_left.x + half_vw;
    const f32 view_cy = camera_top_left.y + half_vh;

    const f32 sx0 = (world_rect.x - view_cx) * safe_zoom + half_vw;
    const f32 sy0 = (world_rect.y - view_cy) * safe_zoom + half_vh;
    const f32 sx1 = (world_rect.x + world_rect.w - view_cx) * safe_zoom + half_vw;
    const f32 sy1 = (world_rect.y + world_rect.h - view_cy) * safe_zoom + half_vh;

    const f32 rx0 = std::round(sx0);
    const f32 ry0 = std::round(sy0);
    const f32 rx1 = std::round(sx1);
    const f32 ry1 = std::round(sy1);

    return RectF{rx0, ry0, rx1 - rx0, ry1 - ry0};
}

}  // namespace wope::components
