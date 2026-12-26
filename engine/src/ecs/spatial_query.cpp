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

Vec2 resolve_circle_tilemap(const components::TilemapComponent& map,
                            Vec2 center,
                            f32 radius,
                            u8 flag_mask,
                            bool clamp_to_map,
                            Vec2 map_origin) noexcept {
    if (map.tile_size == 0U || map.width == 0U || map.height == 0U ||
        !std::isfinite(center.x) || !std::isfinite(center.y) ||
        !std::isfinite(radius) || !std::isfinite(map_origin.x) || !std::isfinite(map_origin.y)) {
        return center;
    }

    const f32 r = std::max(0.0F, radius);
    const f32 ts = static_cast<f32>(map.tile_size);
    const f32 map_w = static_cast<f32>(map.width) * ts;
    const f32 map_h = static_cast<f32>(map.height) * ts;
    if (!std::isfinite(map_w) || !std::isfinite(map_h)) {
        return center;
    }

    Vec2 local{center.x - map_origin.x, center.y - map_origin.y};

    const f32 clamp_min_x = std::min(r, map_w * 0.5F);
    const f32 clamp_max_x = std::max(clamp_min_x, map_w - r);
    const f32 clamp_min_y = std::min(r, map_h * 0.5F);
    const f32 clamp_max_y = std::max(clamp_min_y, map_h - r);

    auto clamp_local = [&]() {
        if (!clamp_to_map) {
            return;
        }
        local.x = std::clamp(local.x, clamp_min_x, clamp_max_x);
        local.y = std::clamp(local.y, clamp_min_y, clamp_max_y);
    };

    clamp_local();

    if (flag_mask != tile_flag::kNone && !map.solid_tiles.empty() && r > 0.0F) {
        const f32 max_tx_f = static_cast<f32>(map.width - 1U);
        const f32 max_ty_f = static_cast<f32>(map.height - 1U);

        // Two lightweight passes cleanly resolve concave 2-tile L-corners without residual overlap.
        for (i32 pass = 0; pass < 2; ++pass) {
            const f32 min_x_tile = std::floor((local.x - r) / ts);
            const f32 max_x_tile = std::floor((local.x + r) / ts);
            const f32 min_y_tile = std::floor((local.y - r) / ts);
            const f32 max_y_tile = std::floor((local.y + r) / ts);
            if (max_x_tile < 0.0F || min_x_tile > max_tx_f ||
                max_y_tile < 0.0F || min_y_tile > max_ty_f) {
                break;
            }

            const i32 min_tx = static_cast<i32>(std::clamp(min_x_tile, 0.0F, max_tx_f));
            const i32 max_tx = static_cast<i32>(std::clamp(max_x_tile, 0.0F, max_tx_f));
            const i32 min_ty = static_cast<i32>(std::clamp(min_y_tile, 0.0F, max_ty_f));
            const i32 max_ty = static_cast<i32>(std::clamp(max_y_tile, 0.0F, max_ty_f));

            bool resolved_any = false;
            for (i32 ty = min_ty; ty <= max_ty; ++ty) {
                for (i32 tx = min_tx; tx <= max_tx; ++tx) {
                    if (!map.has_tile_flag(tx, ty, flag_mask)) {
                        continue;
                    }
                    const f32 rx0 = static_cast<f32>(tx) * ts;
                    const f32 ry0 = static_cast<f32>(ty) * ts;
                    const f32 rx1 = rx0 + ts;
                    const f32 ry1 = ry0 + ts;

                    const f32 closest_x = std::clamp(local.x, rx0, rx1);
                    const f32 closest_y = std::clamp(local.y, ry0, ry1);
                    const f32 dx = local.x - closest_x;
                    const f32 dy = local.y - closest_y;
                    const f32 dist_sq = dx * dx + dy * dy;

                    if (dist_sq < r * r) {
                        resolved_any = true;
                        if (dist_sq > 1.0e-5F) {
                            const f32 dist = std::sqrt(dist_sq);
                            const f32 push = r - dist;
                            local.x += (dx / dist) * push;
                            local.y += (dy / dist) * push;
                        } else {
                            // Prefer pushing toward an in-bounds, non-blocking neighbor so circles
                            // inside perimeter walls escape inward rather than getting re-clamped.
                            struct EscapeCandidate {
                                Vec2 pos;
                                f32 overlap;
                                i32 tier;
                            };
                            auto make_candidate = [&](Vec2 pos, f32 overlap, i32 ntx,
                                                      i32 nty) -> EscapeCandidate {
                                const bool in_clamp =
                                    !clamp_to_map ||
                                    (pos.x >= clamp_min_x && pos.x <= clamp_max_x &&
                                     pos.y >= clamp_min_y && pos.y <= clamp_max_y);
                                const bool neighbor_open =
                                    map.in_bounds(ntx, nty) &&
                                    !map.has_tile_flag(ntx, nty, flag_mask);
                                const i32 tier = in_clamp ? (neighbor_open ? 0 : 1) : 2;
                                return EscapeCandidate{pos, overlap, tier};
                            };
                            const EscapeCandidate candidates[4] = {
                                make_candidate({rx0 - r, local.y}, local.x - rx0, tx - 1, ty),
                                make_candidate({rx1 + r, local.y}, rx1 - local.x, tx + 1, ty),
                                make_candidate({local.x, ry0 - r}, local.y - ry0, tx, ty - 1),
                                make_candidate({local.x, ry1 + r}, ry1 - local.y, tx, ty + 1),
                            };
                            const EscapeCandidate* best = &candidates[0];
                            for (i32 ci = 1; ci < 4; ++ci) {
                                if (candidates[ci].tier < best->tier ||
                                    (candidates[ci].tier == best->tier &&
                                     candidates[ci].overlap < best->overlap)) {
                                    best = &candidates[ci];
                                }
                            }
                            local = best->pos;
                        }
                    }
                }
            }
            if (!resolved_any) {
                break;
            }
        }
    }

    clamp_local();
    return Vec2{local.x + map_origin.x, local.y + map_origin.y};
}

UniformGrid2D::UniformGrid2D(f32 world_width, f32 world_height, f32 cell_size, Vec2 world_origin) {
    configure(world_width, world_height, cell_size, world_origin);
}

void UniformGrid2D::configure(f32 world_width, f32 world_height, f32 cell_size, Vec2 world_origin) {
    dirty_cells_.clear();
    if (!std::isfinite(world_width) || !std::isfinite(world_height) || !std::isfinite(cell_size) ||
        !std::isfinite(world_origin.x) || !std::isfinite(world_origin.y) ||
        world_width <= 0.0F || world_height <= 0.0F || cell_size <= 0.0F) {
        cols_ = 0U;
        rows_ = 0U;
        cell_size_ = 0.0F;
        inv_cell_size_ = 0.0F;
        origin_ = Vec2{0.0F, 0.0F};
        cells_.clear();
        return;
    }

    const f64 c_d = std::max(1.0, std::ceil(static_cast<f64>(world_width) / static_cast<f64>(cell_size)));
    const f64 r_d = std::max(1.0, std::ceil(static_cast<f64>(world_height) / static_cast<f64>(cell_size)));
    constexpr f64 kMaxGridCells = 262144.0;
    if (!std::isfinite(c_d) || !std::isfinite(r_d) || c_d > kMaxGridCells || r_d > kMaxGridCells ||
        c_d * r_d > kMaxGridCells) {
        cols_ = 0U;
        rows_ = 0U;
        cell_size_ = 0.0F;
        inv_cell_size_ = 0.0F;
        origin_ = Vec2{0.0F, 0.0F};
        cells_.clear();
        return;
    }

    cols_ = static_cast<u32>(c_d);
    rows_ = static_cast<u32>(r_d);
    cell_size_ = cell_size;
    inv_cell_size_ = 1.0F / cell_size;
    origin_ = world_origin;
    cells_.assign(static_cast<usize>(cols_) * static_cast<usize>(rows_), {});
}

void UniformGrid2D::clear() noexcept {
    for (usize idx : dirty_cells_) {
        if (idx < cells_.size()) {
            cells_[idx].clear();
        }
    }
    dirty_cells_.clear();
}

void UniformGrid2D::insert(u32 item_id, Vec2 pos) {
    if (empty() || !std::isfinite(pos.x) || !std::isfinite(pos.y)) {
        return;
    }
    const f32 lx = pos.x - origin_.x;
    const f32 ly = pos.y - origin_.y;
    const f32 max_col_f = static_cast<f32>(cols_ - 1U);
    const f32 max_row_f = static_cast<f32>(rows_ - 1U);
    const i32 cx = static_cast<i32>(std::clamp(std::floor(lx * inv_cell_size_), 0.0F, max_col_f));
    const i32 cy = static_cast<i32>(std::clamp(std::floor(ly * inv_cell_size_), 0.0F, max_row_f));
    const usize idx = static_cast<usize>(cy) * static_cast<usize>(cols_) + static_cast<usize>(cx);
    if (cells_[idx].empty()) {
        dirty_cells_.push_back(idx);
    }
    cells_[idx].push_back(item_id);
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
