#include "wope/ecs/systems/camera2d_system.hpp"

#include <algorithm>
#include <cmath>
#include <entt/entity/registry.hpp>

#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/platform/input.hpp"

namespace wope::systems {

namespace {

[[nodiscard]] f32 clamp_axis(f32 value, f32 min_val, f32 size, f32 view_size) noexcept {
    if (size <= view_size) {
        return min_val + (size - view_size) * 0.5F;
    }
    return std::clamp(value, min_val, min_val + size - view_size);
}

}  // namespace

bool apply_camera_zoom_input(const Input& input, components::CameraComponent& camera,
                             f32 default_zoom, f32 key_step, f32 wheel_step) noexcept {
    const f32 prev_zoom = camera.zoom;
    const f32 min_z = std::max(0.05F, camera.min_zoom);
    const f32 max_z = std::max(min_z, camera.max_zoom);

    if (input.is_key_pressed(KeyCode::Equals) || input.is_key_pressed(KeyCode::KpPlus)) {
        camera.zoom = std::clamp(camera.zoom + key_step, min_z, max_z);
    } else if (input.is_key_pressed(KeyCode::Minus) || input.is_key_pressed(KeyCode::KpMinus)) {
        camera.zoom = std::clamp(camera.zoom - key_step, min_z, max_z);
    } else if (input.is_key_pressed(KeyCode::Num0)) {
        camera.zoom = std::clamp(default_zoom, min_z, max_z);
    }

    const f32 scroll = input.scroll_delta();
    if (std::abs(scroll) > 0.01F) {
        camera.zoom = std::clamp(camera.zoom + scroll * wheel_step, min_z, max_z);
    }

    return camera.zoom != prev_zoom;
}

void Camera2DSystem::update(entt::registry& registry, f32 dt) {
    shake_phase_ += dt * 47.0F;

    auto view = registry.view<components::CameraFollow2DComponent,
                              components::TransformComponent>();
    for (auto entity : view) {
        auto& follow = view.get<components::CameraFollow2DComponent>(entity);
        auto& cam_tf = view.get<components::TransformComponent>(entity);
        if (!follow.active) {
            continue;
        }

        if (follow.snap_next_frame) {
            follow.current_look_offset = follow.target_look_offset;
        } else {
            const f32 look_t = std::min(1.0F, std::max(0.0F, dt) * follow.look_smoothing);
            follow.current_look_offset =
                lerp(follow.current_look_offset, follow.target_look_offset, look_t);
        }

        Vec2 desired = follow.base_position;
        if (follow.target != entt::null && registry.valid(follow.target) &&
            registry.all_of<components::TransformComponent>(follow.target)) {
            const auto& target_tf = registry.get<components::TransformComponent>(follow.target);
            const Vec2 target_center{
                target_tf.position.x + follow.target_center_offset.x,
                target_tf.position.y + follow.target_center_offset.y,
            };
            desired = target_center + follow.current_look_offset - follow.viewport_size * 0.5F;
        }

        if (follow.clamp_to_bounds && follow.world_bounds.w > 0.0F &&
            follow.world_bounds.h > 0.0F) {
            f32 vis_w = follow.viewport_size.x;
            f32 vis_h = follow.viewport_size.y;
            if (const auto* cam = registry.try_get<components::CameraComponent>(entity);
                cam != nullptr) {
                const f32 safe_zoom = components::clamp_camera_zoom(*cam);
                vis_w /= safe_zoom;
                vis_h /= safe_zoom;
                // Keep top-left centered relative to viewport_size when zoomed.
                const f32 cx = desired.x + follow.viewport_size.x * 0.5F;
                const f32 cy = desired.y + follow.viewport_size.y * 0.5F;
                const f32 clamped_cx =
                    clamp_axis(cx - vis_w * 0.5F, follow.world_bounds.x, follow.world_bounds.w,
                               vis_w) +
                    vis_w * 0.5F;
                const f32 clamped_cy =
                    clamp_axis(cy - vis_h * 0.5F, follow.world_bounds.y, follow.world_bounds.h,
                               vis_h) +
                    vis_h * 0.5F;
                desired.x = clamped_cx - follow.viewport_size.x * 0.5F;
                desired.y = clamped_cy - follow.viewport_size.y * 0.5F;
            } else {
                desired.x = clamp_axis(desired.x, follow.world_bounds.x, follow.world_bounds.w,
                                       vis_w);
                desired.y = clamp_axis(desired.y, follow.world_bounds.y, follow.world_bounds.h,
                                       vis_h);
            }
        }

        if (follow.snap_next_frame) {
            follow.base_position = desired;
            follow.snap_next_frame = false;
        } else {
            const f32 follow_t = std::min(1.0F, std::max(0.0F, dt) * follow.follow_smoothing);
            follow.base_position = lerp(follow.base_position, desired, follow_t);
        }

        Vec2 shake_offset{0.0F, 0.0F};
        if (follow.shake_timer > 0.0F) {
            follow.shake_timer = std::max(0.0F, follow.shake_timer - dt);
            if (follow.shake_timer > 0.0F && follow.shake_intensity > 0.0F) {
                const f32 decay = follow.shake_max_duration > 0.0F
                                      ? std::clamp(follow.shake_timer / follow.shake_max_duration,
                                                   0.0F, 1.0F)
                                      : 1.0F;
                const f32 amp = follow.shake_intensity * decay;
                shake_offset.x = std::sin(shake_phase_ * 1.7F) * amp;
                shake_offset.y = std::cos(shake_phase_ * 2.3F) * amp;
            } else {
                follow.shake_max_duration = 0.0F;
                follow.shake_intensity = 0.0F;
            }
        }

        cam_tf.position.x = follow.base_position.x + shake_offset.x;
        cam_tf.position.y = follow.base_position.y + shake_offset.y;
    }
}

}  // namespace wope::systems
