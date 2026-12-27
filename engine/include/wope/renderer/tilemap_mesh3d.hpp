#pragma once

/**
 * @file tilemap_mesh3d.hpp
 * @brief Neighbor-culled 2D TilemapComponent to 3D Mesh3D extrusion and recessed basin helpers.
 */

#include <cmath>

#include "wope/core/types.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace wope::tilemap3d {

/// Safely reads a tile ID from `map`, returning `out_of_bounds_tile` outside map bounds.
[[nodiscard]] inline u16 tile_at_safe(const components::TilemapComponent& map, i32 tx, i32 ty,
                                      u16 out_of_bounds_tile = 0U) noexcept {
    if (!map.in_bounds(tx, ty)) {
        return out_of_bounds_tile;
    }
    return map.tile_at(tx, ty);
}

/// Computes a wope::box_face bitmask for an extruded wall block at grid cell (tx, ty),
/// omitting side faces shared with adjacent tiles for which `is_occluder(tile_id)` returns true.
template <typename OccluderPred>
[[nodiscard]] inline u8 compute_wall_face_mask(
    const components::TilemapComponent& map, i32 tx, i32 ty, OccluderPred&& is_occluder,
    bool include_top = true, u16 out_of_bounds_tile = 0U) noexcept(noexcept(is_occluder(u16{}))) {
    u8 mask = include_top ? box_face::kPosY : 0U;
    if (!is_occluder(tile_at_safe(map, tx, ty + 1, out_of_bounds_tile))) {
        mask |= box_face::kPosZ;
    }
    if (!is_occluder(tile_at_safe(map, tx, ty - 1, out_of_bounds_tile))) {
        mask |= box_face::kNegZ;
    }
    if (!is_occluder(tile_at_safe(map, tx + 1, ty, out_of_bounds_tile))) {
        mask |= box_face::kPosX;
    }
    if (!is_occluder(tile_at_safe(map, tx - 1, ty, out_of_bounds_tile))) {
        mask |= box_face::kNegX;
    }
    return mask;
}

/// Appends an upward-facing recessed surface quad (e.g. water/lava/pit floor) for cell (tx, ty).
inline void append_recessed_tile_surface(Mesh3D& out, i32 tx, i32 ty, f32 y_surface,
                                         Color color = Color{255U, 255U, 255U, 255U},
                                         f32 tile_world_size = 1.0F) {
    if (!std::isfinite(y_surface) || !std::isfinite(tile_world_size) || tile_world_size <= 0.0F) {
        return;
    }
    const f32 half = tile_world_size * 0.5F;
    const f32 cx = (static_cast<f32>(tx) + 0.5F) * tile_world_size;
    const f32 cz = (static_cast<f32>(ty) + 0.5F) * tile_world_size;
    out.append_plane_xz({cx, y_surface, cz}, {half, half}, color);
}

/// Appends inward-facing vertical bank walls around a recessed cell (tx, ty) along every edge
/// bordering a tile where `is_recessed(neighbor_tile)` returns false.
template <typename RecessedPred>
inline void append_recessed_tile_banks(Mesh3D& out, const components::TilemapComponent& map,
                                       i32 tx, i32 ty, f32 y_bottom, f32 y_top,
                                       RecessedPred&& is_recessed,
                                       Color color = Color{255U, 255U, 255U, 255U},
                                       f32 tile_world_size = 1.0F,
                                       u16 out_of_bounds_tile = 0U) {
    if (!std::isfinite(y_bottom) || !std::isfinite(y_top) || !std::isfinite(tile_world_size) ||
        tile_world_size <= 0.0F || y_bottom >= y_top) {
        return;
    }
    const f32 x0 = static_cast<f32>(tx) * tile_world_size;
    const f32 x1 = x0 + tile_world_size;
    const f32 z0 = static_cast<f32>(ty) * tile_world_size;
    const f32 z1 = z0 + tile_world_size;

    // North bank (at z0, facing +Z into the recessed cell).
    if (!is_recessed(tile_at_safe(map, tx, ty - 1, out_of_bounds_tile))) {
        const Vec3 n{0.0F, 0.0F, 1.0F};
        out.append_quad({{x0, y_bottom, z0}, n, {0.0F, 1.0F}, color},
                        {{x1, y_bottom, z0}, n, {1.0F, 1.0F}, color},
                        {{x1, y_top, z0}, n, {1.0F, 0.0F}, color},
                        {{x0, y_top, z0}, n, {0.0F, 0.0F}, color});
    }
    // South bank (at z1, facing -Z into the recessed cell).
    if (!is_recessed(tile_at_safe(map, tx, ty + 1, out_of_bounds_tile))) {
        const Vec3 n{0.0F, 0.0F, -1.0F};
        out.append_quad({{x1, y_bottom, z1}, n, {0.0F, 1.0F}, color},
                        {{x0, y_bottom, z1}, n, {1.0F, 1.0F}, color},
                        {{x0, y_top, z1}, n, {1.0F, 0.0F}, color},
                        {{x1, y_top, z1}, n, {0.0F, 0.0F}, color});
    }
    // West bank (at x0, facing +X into the recessed cell).
    if (!is_recessed(tile_at_safe(map, tx - 1, ty, out_of_bounds_tile))) {
        const Vec3 n{1.0F, 0.0F, 0.0F};
        out.append_quad({{x0, y_bottom, z1}, n, {0.0F, 1.0F}, color},
                        {{x0, y_bottom, z0}, n, {1.0F, 1.0F}, color},
                        {{x0, y_top, z0}, n, {1.0F, 0.0F}, color},
                        {{x0, y_top, z1}, n, {0.0F, 0.0F}, color});
    }
    // East bank (at x1, facing -X into the recessed cell).
    if (!is_recessed(tile_at_safe(map, tx + 1, ty, out_of_bounds_tile))) {
        const Vec3 n{-1.0F, 0.0F, 0.0F};
        out.append_quad({{x1, y_bottom, z0}, n, {0.0F, 1.0F}, color},
                        {{x1, y_bottom, z1}, n, {1.0F, 1.0F}, color},
                        {{x1, y_top, z1}, n, {1.0F, 0.0F}, color},
                        {{x1, y_top, z0}, n, {0.0F, 0.0F}, color});
    }
}

}  // namespace wope::tilemap3d
