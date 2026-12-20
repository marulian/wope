#include "wope/ecs/spatial_query.hpp"

#include <cmath>
#include <entt/entity/registry.hpp>
#include <limits>

#include "wope/ecs/components/transform.hpp"

namespace wope::spatial {

bool overlaps_tile_flags(const entt::registry& registry,
                         const components::BoxBounds& bounds,
                         const Vec3& pos,
                         u8 flag_mask) {
    if (flag_mask == tile_flag::kNone) {
        return false;
    }

    const RectF box = bounds.world_rect(pos);
    auto map_view = registry.view<components::TilemapComponent, components::TransformComponent>();
    for (auto map_entity : map_view) {
        const auto& map = map_view.get<components::TilemapComponent>(map_entity);
        if (map.tile_size == 0U || map.width == 0U || map.height == 0U || map.solid_tiles.empty()) {
            continue;
        }
        const auto& map_tf = map_view.get<components::TransformComponent>(map_entity);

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
                if (map.has_tile_flag(tx, ty, flag_mask)) {
                    return true;
                }
            }
        }
    }
    return false;
}

u8 sample_tile_flags_at_point(const entt::registry& registry, Vec2 world_point) {
    u8 combined = tile_flag::kNone;
    auto map_view = registry.view<components::TilemapComponent, components::TransformComponent>();
    for (auto map_entity : map_view) {
        const auto& map = map_view.get<components::TilemapComponent>(map_entity);
        if (map.tile_size == 0U || map.width == 0U || map.height == 0U || map.solid_tiles.empty()) {
            continue;
        }
        const auto& map_tf = map_view.get<components::TransformComponent>(map_entity);

        const f32 tile_sz = static_cast<f32>(map.tile_size);
        const i32 tx = static_cast<i32>(std::floor((world_point.x - map_tf.position.x) / tile_sz));
        const i32 ty = static_cast<i32>(std::floor((world_point.y - map_tf.position.y) / tile_sz));
        if (map.in_bounds(tx, ty)) {
            combined = static_cast<u8>(combined | map.tile_flags_at(tx, ty));
        }
    }
    return combined;
}

RaycastHit2D raycast_tilemap(const components::TilemapComponent& map,
                             Vec2 map_origin,
                             Vec2 origin,
                             Vec2 direction,
                             f32 max_distance,
                             u8 blocking_mask) {
    RaycastHit2D result{};
    result.point = origin;

    if (map.tile_size == 0U || map.width == 0U || map.height == 0U || map.solid_tiles.empty() ||
        max_distance <= 0.0F || blocking_mask == tile_flag::kNone) {
        result.distance = std::max(0.0F, max_distance);
        return result;
    }

    const Vec2 dir = normalized(direction);
    if (length_sq(dir) <= 1.0e-8F) {
        return result;
    }

    const f32 tile_sz = static_cast<f32>(map.tile_size);
    const f32 local_x = origin.x - map_origin.x;
    const f32 local_y = origin.y - map_origin.y;

    i32 tx = static_cast<i32>(std::floor(local_x / tile_sz));
    i32 ty = static_cast<i32>(std::floor(local_y / tile_sz));

    const u8 start_flags = map.tile_flags_at(tx, ty);
    if ((start_flags & blocking_mask) != 0U) {
        result.hit = true;
        result.point = origin;
        result.normal = -dir;
        result.distance = 0.0F;
        result.tile_x = tx;
        result.tile_y = ty;
        result.tile_flags = start_flags;
        return result;
    }

    const i32 step_x = (dir.x > 0.0F) ? 1 : (dir.x < 0.0F ? -1 : 0);
    const i32 step_y = (dir.y > 0.0F) ? 1 : (dir.y < 0.0F ? -1 : 0);

    const f32 inf = std::numeric_limits<f32>::infinity();
    f32 t_delta_x = inf;
    f32 t_max_x = inf;
    if (step_x != 0) {
        t_delta_x = tile_sz / std::abs(dir.x);
        const f32 next_boundary_x = static_cast<f32>(step_x > 0 ? (tx + 1) : tx) * tile_sz;
        t_max_x = (next_boundary_x - local_x) / dir.x;
    }

    f32 t_delta_y = inf;
    f32 t_max_y = inf;
    if (step_y != 0) {
        t_delta_y = tile_sz / std::abs(dir.y);
        const f32 next_boundary_y = static_cast<f32>(step_y > 0 ? (ty + 1) : ty) * tile_sz;
        t_max_y = (next_boundary_y - local_y) / dir.y;
    }

    constexpr i32 kMaxSteps = 512;
    for (i32 step = 0; step < kMaxSteps; ++step) {
        f32 dist = 0.0F;
        Vec2 hit_normal{0.0F, 0.0F};
        if (t_max_x < t_max_y) {
            dist = t_max_x;
            if (dist > max_distance) {
                break;
            }
            t_max_x += t_delta_x;
            tx += step_x;
            hit_normal = Vec2{static_cast<f32>(-step_x), 0.0F};
        } else {
            dist = t_max_y;
            if (dist > max_distance) {
                break;
            }
            t_max_y += t_delta_y;
            ty += step_y;
            hit_normal = Vec2{0.0F, static_cast<f32>(-step_y)};
        }

        const u8 flags = map.tile_flags_at(tx, ty);
        if ((flags & blocking_mask) != 0U) {
            result.hit = true;
            result.distance = dist;
            result.point = origin + dir * dist;
            result.normal = hit_normal;
            result.tile_x = tx;
            result.tile_y = ty;
            result.tile_flags = flags;
            return result;
        }
    }

    result.distance = max_distance;
    result.point = origin + dir * max_distance;
    return result;
}

RaycastHit2D raycast_tilemap(const entt::registry& registry,
                             Vec2 origin,
                             Vec2 direction,
                             f32 max_distance,
                             u8 blocking_mask) {
    RaycastHit2D closest{};
    closest.distance = std::max(0.0F, max_distance);
    const Vec2 dir = normalized(direction);
    closest.point = (length_sq(dir) > 1.0e-8F && max_distance > 0.0F)
                        ? (origin + dir * max_distance)
                        : origin;

    auto map_view = registry.view<components::TilemapComponent, components::TransformComponent>();
    for (auto map_entity : map_view) {
        const auto& map = map_view.get<components::TilemapComponent>(map_entity);
        if (map.tile_size == 0U || map.width == 0U || map.height == 0U || map.solid_tiles.empty()) {
            continue;
        }
        const auto& map_tf = map_view.get<components::TransformComponent>(map_entity);
        const RaycastHit2D hit =
            raycast_tilemap(map, Vec2{map_tf.position.x, map_tf.position.y}, origin, direction,
                            closest.distance, blocking_mask);
        if (hit.hit && (!closest.hit || hit.distance < closest.distance)) {
            closest = hit;
        }
    }
    return closest;
}

bool has_line_of_sight(const entt::registry& registry,
                       Vec2 from,
                       Vec2 to,
                       u8 blocking_mask) {
    const Vec2 delta = to - from;
    const f32 dist = length(delta);
    if (dist <= 0.001F) {
        return true;
    }
    const RaycastHit2D hit = raycast_tilemap(registry, from, delta, dist, blocking_mask);
    return !hit.hit;
}

bool is_point_in_vision_cone(const entt::registry& registry,
                             Vec2 origin,
                             Vec2 forward,
                             f32 half_angle_rad,
                             f32 range,
                             Vec2 target,
                             u8 blocking_mask) {
    if (range <= 0.0F) {
        return false;
    }
    const Vec2 to_target = target - origin;
    const f32 dist_sq = length_sq(to_target);
    if (dist_sq > range * range) {
        return false;
    }
    if (dist_sq <= 1.0e-6F) {
        return true;
    }

    const Vec2 fwd = normalized(forward);
    if (length_sq(fwd) <= 1.0e-8F) {
        return false;
    }
    const Vec2 dir = to_target / std::sqrt(dist_sq);
    const f32 cos_half = std::cos(half_angle_rad);
    if (dot(fwd, dir) < cos_half) {
        return false;
    }

    return has_line_of_sight(registry, origin, target, blocking_mask);
}

}  // namespace wope::spatial
