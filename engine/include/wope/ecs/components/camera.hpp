#pragma once

/**
 * @file camera.hpp
 * @brief Camera projection component, primary camera lookup, and unified 1:1 pixel-grid canvas frame math.
 */

#include <algorithm>
#include <cmath>
#include <entt/entity/entity.hpp>

#include "wope/core/types.hpp"
#include "wope/ecs/components/transform.hpp"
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

struct CameraFollow2DComponent {
    entt::entity target{entt::null};
    Vec2 target_center_offset{8.0F, 8.0F};
    Vec2 viewport_size{160.0F, 128.0F};
    RectF world_bounds{0.0F, 0.0F, 0.0F, 0.0F};
    Vec2 target_look_offset{0.0F, 0.0F};
    Vec2 current_look_offset{0.0F, 0.0F};
    Vec2 base_position{0.0F, 0.0F};
    f32 follow_smoothing{10.0F};
    f32 look_smoothing{8.0F};
    f32 shake_timer{0.0F};
    f32 shake_max_duration{0.0F};
    f32 shake_intensity{0.0F};
    bool clamp_to_bounds{true};
    bool snap_next_frame{true};
    bool active{true};
};

struct PrimaryCameraView {
    Vec2 position{0.0F, 0.0F};
    f32 zoom{1.0F};
};

struct WorldCanvasFrame {
    Vec2 world_origin{0.0F, 0.0F};
    RectF canvas_src{};
    Vec2 visible_size{0.0F, 0.0F};
};

[[nodiscard]] inline f32 clamp_camera_zoom(const CameraComponent& cam) noexcept {
    const f32 min_z = std::max(0.05F, cam.min_zoom);
    const f32 max_z = std::max(min_z, cam.max_zoom);
    return std::clamp(cam.zoom, min_z, max_z);
}

template <typename Registry>
inline void trigger_camera_shake(Registry& registry, f32 duration, f32 intensity) {
    if (duration <= 0.0F || intensity <= 0.0F) {
        return;
    }
    auto view = registry.template view<CameraFollow2DComponent>();
    for (auto entity : view) {
        auto& follow = view.template get<CameraFollow2DComponent>(entity);
        const f32 current_amp =
            (follow.shake_timer > 0.0F && follow.shake_intensity > 0.0F)
                ? follow.shake_intensity *
                      (follow.shake_max_duration > 0.0F
                           ? std::clamp(follow.shake_timer / follow.shake_max_duration, 0.0F, 1.0F)
                           : 1.0F)
                : 0.0F;
        if (intensity >= current_amp) {
            follow.shake_intensity = intensity;
            follow.shake_timer = std::max(follow.shake_timer, duration);
            follow.shake_max_duration = follow.shake_timer;
        }
    }
}

template <typename Registry>
[[nodiscard]] inline PrimaryCameraView resolve_primary_camera(const Registry& registry,
                                                              f32 alpha = 1.0F) {
    PrimaryCameraView result{};
    bool found = false;
    auto view = registry.template view<const CameraComponent, const TransformComponent>();
    for (auto entity : view) {
        if (!found) {
            const auto& cam = view.template get<const CameraComponent>(entity);
            if (cam.is_primary) {
                const auto& tf = view.template get<const TransformComponent>(entity);
                Vec3 pos = tf.position;
                if (const auto* prev =
                        registry.template try_get<PreviousTransformComponent>(entity);
                    prev != nullptr) {
                    pos = interpolate_position(*prev, tf, alpha);
                }
                result.position = Vec2{pos.x, pos.y};
                result.zoom = clamp_camera_zoom(cam);
                found = true;
            }
        }
    }
    return result;
}

/// Computes the 1:1 native-pixel canvas origin and final blit crop for a zoomed viewport.
/// All tiles and sprites render onto the canvas at integer offsets from world_origin, keeping
/// every object locked to the same pixel grid while canvas_src carries any sub-pixel remainder.
[[nodiscard]] inline WorldCanvasFrame compute_world_canvas_frame(const Vec2& camera_top_left,
                                                                   const Vec2& base_viewport,
                                                                   f32 zoom) noexcept {
    const f32 safe_zoom = zoom > 0.05F ? zoom : 0.05F;
    const f32 view_cx = camera_top_left.x + base_viewport.x * 0.5F;
    const f32 view_cy = camera_top_left.y + base_viewport.y * 0.5F;
    const f32 vis_w = base_viewport.x / safe_zoom;
    const f32 vis_h = base_viewport.y / safe_zoom;

    const f32 world_left = view_cx - vis_w * 0.5F;
    const f32 world_top = view_cy - vis_h * 0.5F;
    const f32 origin_x = std::floor(world_left);
    const f32 origin_y = std::floor(world_top);
    const f32 frac_x = world_left - origin_x;
    const f32 frac_y = world_top - origin_y;

    return WorldCanvasFrame{
        .world_origin = Vec2{origin_x, origin_y},
        .canvas_src = RectF{frac_x, frac_y, vis_w, vis_h},
        .visible_size = Vec2{vis_w, vis_h},
    };
}

/// Maps a world-space position onto the 1:1 integer pixel grid of the offscreen world canvas.
[[nodiscard]] inline Vec2 snap_to_canvas_grid(const Vec2& world_pos,
                                                const Vec2& world_origin) noexcept {
    return Vec2{
        std::round(world_pos.x) - world_origin.x,
        std::round(world_pos.y) - world_origin.y,
    };
}

/// Checks whether a canvas-space box intersects [0, canvas_size] expanded by margin.
[[nodiscard]] constexpr bool is_visible_on_canvas(const Vec2& canvas_pos, const Vec2& size,
                                                  const Vec2& canvas_size,
                                                  f32 margin = 0.0F) noexcept {
    return (canvas_pos.x + size.x >= -margin) && (canvas_pos.y + size.y >= -margin) &&
           (canvas_pos.x <= canvas_size.x + margin) && (canvas_pos.y <= canvas_size.y + margin);
}

}  // namespace wope::components
