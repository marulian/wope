#include "wope/ecs/systems/collider_debug_render_system.hpp"

#include <cmath>
#include <entt/entity/registry.hpp>

#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/renderer/renderer.hpp"

namespace wope::systems {

namespace {

[[nodiscard]] RectF to_canvas_rect(const components::BoxBounds& bounds, const Vec3& pos,
                                   const Vec2& world_origin, f32 pixels_per_unit) noexcept {
    const RectF world = bounds.world_rect(pos);
    const Vec2 snapped =
        components::snap_to_canvas_grid(Vec2{world.x * pixels_per_unit, world.y * pixels_per_unit},
                                        world_origin);
    return RectF{
        snapped.x,
        snapped.y,
        std::round(world.w * pixels_per_unit),
        std::round(world.h * pixels_per_unit),
    };
}

}  // namespace

ColliderDebugRenderSystem::ColliderDebugRenderSystem(Renderer& renderer, Vec2 viewport_size,
                                                     f32 pixels_per_unit)
    : renderer_(renderer),
      viewport_size_(viewport_size),
      pixels_per_unit_(pixels_per_unit > 0.0F ? pixels_per_unit : 1.0F) {}

void ColliderDebugRenderSystem::update(entt::registry& registry, [[maybe_unused]] f32 dt) {
    if (!enabled_) {
        return;
    }

    const auto cam = components::resolve_primary_camera(registry);
    const f32 ppu = pixels_per_unit_;
    const auto frame =
        components::compute_world_canvas_frame(cam.position * ppu, viewport_size_ * ppu, cam.zoom);

    // Wall colliders: Cyan
    auto wall_view =
        registry.view<components::WallColliderComponent, components::TransformComponent>();
    for (auto entity : wall_view) {
        const auto& wall = wall_view.get<components::WallColliderComponent>(entity);
        if (!wall.active) {
            continue;
        }
        const auto& tf = wall_view.get<components::TransformComponent>(entity);
        renderer_.draw_rect_outline(
            to_canvas_rect(wall.bounds, tf.position, frame.world_origin, ppu),
            Color{0, 220, 255, 255});
    }

    // Hurtboxes: Green
    auto hurt_view = registry.view<components::HurtboxComponent, components::TransformComponent>();
    for (auto entity : hurt_view) {
        const auto& hurt = hurt_view.get<components::HurtboxComponent>(entity);
        if (!hurt.active) {
            continue;
        }
        const auto& tf = hurt_view.get<components::TransformComponent>(entity);
        renderer_.draw_rect_outline(
            to_canvas_rect(hurt.bounds, tf.position, frame.world_origin, ppu),
            Color{40, 240, 80, 255});
    }

    // Hitboxes: Red
    auto hit_view = registry.view<components::HitboxComponent, components::TransformComponent>();
    for (auto entity : hit_view) {
        const auto& hit = hit_view.get<components::HitboxComponent>(entity);
        if (!hit.active) {
            continue;
        }
        const auto& tf = hit_view.get<components::TransformComponent>(entity);
        renderer_.draw_rect_outline(
            to_canvas_rect(hit.bounds, tf.position, frame.world_origin, ppu),
            Color{255, 50, 50, 255});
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
        renderer_.draw_rect_outline(
            to_canvas_rect(trig.bounds, tf.position, frame.world_origin, ppu),
            Color{255, 220, 40, 255});
    }
}

}  // namespace wope::systems
