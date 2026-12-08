#include "wope/ecs/systems/collider_debug_render_system.hpp"

#include <algorithm>
#include <entt/entity/registry.hpp>

#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/renderer/renderer.hpp"

namespace wope::systems {

ColliderDebugRenderSystem::ColliderDebugRenderSystem(Renderer& renderer, Vec2 viewport_size)
    : renderer_(renderer), viewport_size_(viewport_size) {}

void ColliderDebugRenderSystem::update(entt::registry& registry, [[maybe_unused]] f32 dt) {
    if (!enabled_) {
        return;
    }

    Vec2 cam_pos{0.0F, 0.0F};
    f32 cam_zoom = 1.0F;
    auto cam_view = registry.view<components::CameraComponent, components::TransformComponent>();
    for (auto entity : cam_view) {
        const auto& cam = cam_view.get<components::CameraComponent>(entity);
        if (cam.is_primary) {
            const auto& tf = cam_view.get<components::TransformComponent>(entity);
            cam_pos.x = tf.position.x;
            cam_pos.y = tf.position.y;
            cam_zoom = std::max(0.05F, cam.zoom);
            break;
        }
    }

    // Wall colliders: Cyan
    auto wall_view =
        registry.view<components::WallColliderComponent, components::TransformComponent>();
    for (auto entity : wall_view) {
        const auto& wall = wall_view.get<components::WallColliderComponent>(entity);
        if (!wall.active) {
            continue;
        }
        const auto& tf = wall_view.get<components::TransformComponent>(entity);
        const RectF dst = components::project_world_to_screen(
            wall.bounds.world_rect(tf.position), cam_pos, viewport_size_, cam_zoom);
        renderer_.draw_rect_outline(dst, Color{0, 220, 255, 255});
    }

    // Hurtboxes: Green
    auto hurt_view = registry.view<components::HurtboxComponent, components::TransformComponent>();
    for (auto entity : hurt_view) {
        const auto& hurt = hurt_view.get<components::HurtboxComponent>(entity);
        if (!hurt.active) {
            continue;
        }
        const auto& tf = hurt_view.get<components::TransformComponent>(entity);
        const RectF dst = components::project_world_to_screen(
            hurt.bounds.world_rect(tf.position), cam_pos, viewport_size_, cam_zoom);
        renderer_.draw_rect_outline(dst, Color{40, 240, 80, 255});
    }

    // Hitboxes: Red
    auto hit_view = registry.view<components::HitboxComponent, components::TransformComponent>();
    for (auto entity : hit_view) {
        const auto& hit = hit_view.get<components::HitboxComponent>(entity);
        if (!hit.active) {
            continue;
        }
        const auto& tf = hit_view.get<components::TransformComponent>(entity);
        const RectF dst = components::project_world_to_screen(
            hit.bounds.world_rect(tf.position), cam_pos, viewport_size_, cam_zoom);
        renderer_.draw_rect_outline(dst, Color{255, 50, 50, 255});
    }

    // Triggers: Yellow
    auto trig_view =
        registry.view<components::TriggerColliderComponent, components::TransformComponent>();
    for (auto entity : trig_view) {
        const auto& trig = trig_view.get<components::TriggerColliderComponent>(entity);
        if (!trig.active) {
            continue;
        }
        const auto& tf = trig_view.get<components::TransformComponent>(entity);
        const RectF dst = components::project_world_to_screen(
            trig.bounds.world_rect(tf.position), cam_pos, viewport_size_, cam_zoom);
        renderer_.draw_rect_outline(dst, Color{255, 220, 40, 255});
    }
}

}  // namespace wope::systems
