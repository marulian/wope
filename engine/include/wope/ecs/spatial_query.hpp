#pragma once

/**
 * @file spatial_query.hpp
 * @brief 2D tilemap flag overlap checks, Amanatides & Woo DDA raycasts, LOS, and vision cone queries.
 */

#include <entt/fwd.hpp>

#include "wope/core/types.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/math/math.hpp"

namespace wope::spatial {

struct RaycastHit2D {
    bool hit{false};
    Vec2 point{0.0F, 0.0F};
    Vec2 normal{0.0F, 0.0F};
    f32 distance{0.0F};
    i32 tile_x{0};
    i32 tile_y{0};
    u8 tile_flags{0U};
};

[[nodiscard]] bool overlaps_tile_flags(const entt::registry& registry,
                                       const components::BoxBounds& bounds,
                                       const Vec3& pos,
                                       u8 flag_mask = tile_flag::kSolid);

[[nodiscard]] u8 sample_tile_flags_at_point(const entt::registry& registry, Vec2 world_point);

[[nodiscard]] RaycastHit2D raycast_tilemap(
    const components::TilemapComponent& map,
    Vec2 map_origin,
    Vec2 origin,
    Vec2 direction,
    f32 max_distance,
    u8 blocking_mask = static_cast<u8>(tile_flag::kSolid | tile_flag::kBlocksVision));

[[nodiscard]] RaycastHit2D raycast_tilemap(
    const entt::registry& registry,
    Vec2 origin,
    Vec2 direction,
    f32 max_distance,
    u8 blocking_mask = static_cast<u8>(tile_flag::kSolid | tile_flag::kBlocksVision));

[[nodiscard]] bool has_line_of_sight(
    const entt::registry& registry,
    Vec2 from,
    Vec2 to,
    u8 blocking_mask = static_cast<u8>(tile_flag::kSolid | tile_flag::kBlocksVision));

[[nodiscard]] bool is_point_in_vision_cone(
    const entt::registry& registry,
    Vec2 origin,
    Vec2 forward,
    f32 half_angle_rad,
    f32 range,
    Vec2 target,
    u8 blocking_mask = static_cast<u8>(tile_flag::kSolid | tile_flag::kBlocksVision));

}  // namespace wope::spatial
