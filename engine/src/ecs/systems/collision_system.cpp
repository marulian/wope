#include "wope/ecs/systems/collision_system.hpp"

#include <cmath>
#include <entt/entity/registry.hpp>

#include "wope/core/events.hpp"
#include "wope/ecs/collision_events.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"

namespace wope::systems {

namespace {

[[nodiscard]] bool collides_with_any_tilemap(const entt::registry& registry,
                                             const components::BoxBounds& bounds,
                                             const Vec3& candidate_pos) {
    const RectF box = bounds.world_rect(candidate_pos);
    auto map_view = registry.view<components::TilemapComponent, components::TransformComponent>();
    for (auto map_entity : map_view) {
        const auto& map = map_view.get<components::TilemapComponent>(map_entity);
        const auto& map_tf = map_view.get<components::TransformComponent>(map_entity);
        if (map.tile_size == 0U || map.width == 0U || map.height == 0U) {
            continue;
        }

        const f32 tile_sz = static_cast<f32>(map.tile_size);
        const f32 left = box.x - map_tf.position.x;
        const f32 top = box.y - map_tf.position.y;
        const f32 right = left + box.w - 0.01F;
        const f32 bottom = top + box.h - 0.01F;

        const i32 min_tx = static_cast<i32>(std::floor(left / tile_sz));
        const i32 max_tx = static_cast<i32>(std::floor(right / tile_sz));
        const i32 min_ty = static_cast<i32>(std::floor(top / tile_sz));
        const i32 max_ty = static_cast<i32>(std::floor(bottom / tile_sz));

        for (i32 ty = min_ty; ty <= max_ty; ++ty) {
            for (i32 tx = min_tx; tx <= max_tx; ++tx) {
                if (map.is_tile_solid(tx, ty)) {
                    return true;
                }
            }
        }
    }
    return false;
}

}  // namespace

CollisionSystem::CollisionSystem(EventBus& events) : events_(events) {}

void CollisionSystem::update(entt::registry& registry, f32 dt) {
    // 1. Solid wall / tilemap movement with separate-axis sweeps & optional corner nudging.
    auto wall_view = registry.view<components::TransformComponent, components::VelocityComponent,
                                   components::WallColliderComponent>();
    for (auto entity : wall_view) {
        auto& tf = wall_view.get<components::TransformComponent>(entity);
        const auto& vel = wall_view.get<components::VelocityComponent>(entity);
        const auto& wall = wall_view.get<components::WallColliderComponent>(entity);

        if (!wall.active) {
            continue;
        }

        const f32 dx = vel.velocity.x * dt;
        const f32 dy = vel.velocity.y * dt;
        bool hit_x = false;
        bool hit_y = false;

        if (dx != 0.0F) {
            const Vec3 candidate_x{tf.position.x + dx, tf.position.y, tf.position.z};
            if (!collides_with_any_tilemap(registry, wall.bounds, candidate_x)) {
                tf.position.x = candidate_x.x;
            } else {
                hit_x = true;
                if (wall.corner_nudge && dy == 0.0F) {
                    constexpr f32 kNudge = 1.0F;
                    if (!collides_with_any_tilemap(
                            registry, wall.bounds,
                            Vec3{candidate_x.x, tf.position.y - kNudge, tf.position.z})) {
                        tf.position.y -= kNudge;
                    } else if (!collides_with_any_tilemap(
                                   registry, wall.bounds,
                                   Vec3{candidate_x.x, tf.position.y + kNudge, tf.position.z})) {
                        tf.position.y += kNudge;
                    }
                }
            }
        }

        if (dy != 0.0F) {
            const Vec3 candidate_y{tf.position.x, tf.position.y + dy, tf.position.z};
            if (!collides_with_any_tilemap(registry, wall.bounds, candidate_y)) {
                tf.position.y = candidate_y.y;
            } else {
                hit_y = true;
                if (wall.corner_nudge && dx == 0.0F) {
                    constexpr f32 kNudge = 1.0F;
                    if (!collides_with_any_tilemap(
                            registry, wall.bounds,
                            Vec3{tf.position.x - kNudge, candidate_y.y, tf.position.z})) {
                        tf.position.x -= kNudge;
                    } else if (!collides_with_any_tilemap(
                                   registry, wall.bounds,
                                   Vec3{tf.position.x + kNudge, candidate_y.y, tf.position.z})) {
                        tf.position.x += kNudge;
                    }
                }
            }
        }

        if (hit_x || hit_y) {
            events_.enqueue<WallHitEvent>(WallHitEvent{
                .entity = entity,
                .hit_x = hit_x,
                .hit_y = hit_y,
            });
        }
    }

    // 2. Hitbox vs. Hurtbox overlap detection (damage).
    auto hitbox_view = registry.view<components::HitboxComponent, components::TransformComponent>();
    auto hurtbox_view = registry.view<components::HurtboxComponent, components::TransformComponent>();

    for (auto hit_entity : hitbox_view) {
        const auto& hitbox = hitbox_view.get<components::HitboxComponent>(hit_entity);
        if (!hitbox.active) {
            continue;
        }
        const auto& hit_tf = hitbox_view.get<components::TransformComponent>(hit_entity);
        const RectF hit_rect = hitbox.bounds.world_rect(hit_tf.position);

        for (auto hurt_entity : hurtbox_view) {
            if (hit_entity == hurt_entity || hitbox.owner == hurt_entity) {
                continue;
            }
            const auto& hurtbox = hurtbox_view.get<components::HurtboxComponent>(hurt_entity);
            if (!hurtbox.active) {
                continue;
            }
            if ((hitbox.mask & hurtbox.layer) == 0U || (hurtbox.mask & hitbox.layer) == 0U) {
                continue;
            }

            const auto& hurt_tf = hurtbox_view.get<components::TransformComponent>(hurt_entity);
            const RectF hurt_rect = hurtbox.bounds.world_rect(hurt_tf.position);

            if (components::rects_overlap(hit_rect, hurt_rect)) {
                const f32 hit_cx = hit_rect.x + hit_rect.w * 0.5F;
                const f32 hit_cy = hit_rect.y + hit_rect.h * 0.5F;
                const f32 hurt_cx = hurt_rect.x + hurt_rect.w * 0.5F;
                const f32 hurt_cy = hurt_rect.y + hurt_rect.h * 0.5F;

                Vec2 dir{hurt_cx - hit_cx, hurt_cy - hit_cy};
                const f32 len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
                if (len > 0.001F) {
                    dir.x /= len;
                    dir.y /= len;
                } else {
                    dir = Vec2{0.0F, 1.0F};
                }

                events_.enqueue<HitEvent>(HitEvent{
                    .hitbox_entity = hit_entity,
                    .hurtbox_entity = hurt_entity,
                    .attacker = hitbox.owner != entt::null ? hitbox.owner : hit_entity,
                    .damage = hitbox.damage,
                    .knockback_dir = dir,
                    .knockback_speed = hitbox.knockback,
                });
            }
        }
    }

    // 3. Trigger vs. Hurtbox overlap detection (pickups, doors, sensors).
    auto trigger_view =
        registry.view<components::TriggerColliderComponent, components::TransformComponent>();
    for (auto trig_entity : trigger_view) {
        const auto& trigger = trigger_view.get<components::TriggerColliderComponent>(trig_entity);
        if (!trigger.active) {
            continue;
        }
        const auto& trig_tf = trigger_view.get<components::TransformComponent>(trig_entity);
        const RectF trig_rect = trigger.bounds.world_rect(trig_tf.position);

        for (auto other_entity : hurtbox_view) {
            if (trig_entity == other_entity) {
                continue;
            }
            const auto& hurtbox = hurtbox_view.get<components::HurtboxComponent>(other_entity);
            if ((trigger.mask & hurtbox.layer) == 0U) {
                continue;
            }
            const auto& other_tf = hurtbox_view.get<components::TransformComponent>(other_entity);
            const RectF other_rect = hurtbox.bounds.world_rect(other_tf.position);

            if (components::rects_overlap(trig_rect, other_rect)) {
                events_.enqueue<TriggerEvent>(TriggerEvent{
                    .trigger_entity = trig_entity,
                    .other_entity = other_entity,
                });
            }
        }
    }

    // Flush after all registry views complete so listeners can safely destroy entities.
    events_.flush();
}

}  // namespace wope::systems
