#pragma once

/**
 * @file spatial_query.hpp
 * @brief 2D tilemap flag overlap checks, Amanatides & Woo DDA raycasts, LOS, and vision cone queries.
 */

#include <algorithm>
#include <cmath>
#include <entt/fwd.hpp>
#include <vector>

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

/// Resolves a circular actor against tiles matching `flag_mask` in `map`, sliding smoothly around corners.
[[nodiscard]] Vec2 resolve_circle_tilemap(const components::TilemapComponent& map,
                                          Vec2 center,
                                          f32 radius,
                                          u8 flag_mask = tile_flag::kSolid,
                                          bool clamp_to_map = true,
                                          Vec2 map_origin = Vec2{0.0F, 0.0F}) noexcept;

/// Result of a 2D circle-circle overlap test. `normal` points from circle A toward circle B.
struct CircleOverlap2D {
    bool overlapping{false};
    Vec2 normal{1.0F, 0.0F};
    f32 penetration{0.0F};
};

/// Tests whether two 2D circles `(a, ra)` and `(b, rb)` overlap.
/// Returns `overlapping = false` for non-finite inputs or negative/zero combined radii.
/// Coincident centers resolve along fallback normal `(1, 0)`.
[[nodiscard]] inline CircleOverlap2D test_circle_overlap_2d(Vec2 a, f32 ra, Vec2 b,
                                                            f32 rb) noexcept {
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y) ||
        !std::isfinite(ra) || !std::isfinite(rb) || ra < 0.0F || rb < 0.0F) {
        return CircleOverlap2D{};
    }
    const f32 min_dist = ra + rb;
    if (!std::isfinite(min_dist) || min_dist <= 0.0F) {
        return CircleOverlap2D{};
    }
    const Vec2 delta = b - a;
    const f32 dist_sq = length_sq(delta);
    if (!std::isfinite(dist_sq) || dist_sq >= min_dist * min_dist) {
        return CircleOverlap2D{};
    }
    if (dist_sq <= 1.0e-8F) {
        return CircleOverlap2D{
            .overlapping = true,
            .normal = Vec2{1.0F, 0.0F},
            .penetration = min_dist,
        };
    }
    const f32 dist = std::sqrt(dist_sq);
    return CircleOverlap2D{
        .overlapping = true,
        .normal = delta / dist,
        .penetration = min_dist - dist,
    };
}

/// Pushes apart two overlapping 2D circles by `penetration * clamp(stiffness, 0, 1)`.
/// Splits correction 50/50 when both are unlocked; applies the full correction to the movable
/// circle when one side is locked. Returns `true` if either position was adjusted.
inline bool separate_circle_pair_2d(Vec2& a, f32 ra, Vec2& b, f32 rb, f32 stiffness = 0.5F,
                                    bool lock_a = false, bool lock_b = false) noexcept {
    if ((lock_a && lock_b) || !std::isfinite(stiffness) || stiffness <= 0.0F) {
        return false;
    }
    const CircleOverlap2D hit = test_circle_overlap_2d(a, ra, b, rb);
    if (!hit.overlapping || hit.penetration <= 0.0F) {
        return false;
    }
    const f32 corr = hit.penetration * std::clamp(stiffness, 0.0F, 1.0F);
    if (!lock_a && !lock_b) {
        const Vec2 half_push = hit.normal * (corr * 0.5F);
        a -= half_push;
        b += half_push;
    } else if (!lock_a) {
        a -= hit.normal * corr;
    } else {
        b += hit.normal * corr;
    }
    return true;
}

/// Lightweight fixed-cell 2D uniform spatial hash grid for fast neighborhood & crowd queries.
/// Spans [origin, origin + size]; out-of-bounds inserts clamp to border cells, while queries
/// strictly outside [origin, origin + size] return no results.
/// Reuses internal cell storage across frames via clear() to avoid per-tick heap churn.
class UniformGrid2D {
public:
    UniformGrid2D() = default;
    UniformGrid2D(f32 world_width, f32 world_height, f32 cell_size,
                  Vec2 world_origin = Vec2{0.0F, 0.0F});

    void configure(f32 world_width, f32 world_height, f32 cell_size,
                   Vec2 world_origin = Vec2{0.0F, 0.0F});
    void clear() noexcept;
    void insert(u32 item_id, Vec2 pos);

    [[nodiscard]] u32 cols() const noexcept { return cols_; }
    [[nodiscard]] u32 rows() const noexcept { return rows_; }
    [[nodiscard]] f32 cell_size() const noexcept { return cell_size_; }
    [[nodiscard]] Vec2 origin() const noexcept { return origin_; }
    [[nodiscard]] bool empty() const noexcept { return cols_ == 0U || rows_ == 0U; }

    template <typename Fn>
    void query_aabb(Vec2 min_pt, Vec2 max_pt, Fn&& fn) const {
        if (empty() || !std::isfinite(min_pt.x) || !std::isfinite(min_pt.y) ||
            !std::isfinite(max_pt.x) || !std::isfinite(max_pt.y)) {
            return;
        }
        const f32 lo_x = std::min(min_pt.x, max_pt.x) - origin_.x;
        const f32 hi_x = std::max(min_pt.x, max_pt.x) - origin_.x;
        const f32 lo_y = std::min(min_pt.y, max_pt.y) - origin_.y;
        const f32 hi_y = std::max(min_pt.y, max_pt.y) - origin_.y;

        const f32 grid_w = static_cast<f32>(cols_) * cell_size_;
        const f32 grid_h = static_cast<f32>(rows_) * cell_size_;
        if (hi_x < 0.0F || lo_x > grid_w || hi_y < 0.0F || lo_y > grid_h) {
            return;
        }

        const f32 max_col_f = static_cast<f32>(cols_ - 1U);
        const f32 max_row_f = static_cast<f32>(rows_ - 1U);
        const i32 min_cx = static_cast<i32>(std::clamp(std::floor(lo_x * inv_cell_size_), 0.0F, max_col_f));
        const i32 max_cx = static_cast<i32>(std::clamp(std::floor(hi_x * inv_cell_size_), 0.0F, max_col_f));
        const i32 min_cy = static_cast<i32>(std::clamp(std::floor(lo_y * inv_cell_size_), 0.0F, max_row_f));
        const i32 max_cy = static_cast<i32>(std::clamp(std::floor(hi_y * inv_cell_size_), 0.0F, max_row_f));

        for (i32 cy = min_cy; cy <= max_cy; ++cy) {
            const usize row_off = static_cast<usize>(cy) * static_cast<usize>(cols_);
            for (i32 cx = min_cx; cx <= max_cx; ++cx) {
                const auto& bucket = cells_[row_off + static_cast<usize>(cx)];
                for (u32 id : bucket) {
                    fn(id);
                }
            }
        }
    }

    template <typename Fn>
    void query_radius(Vec2 center, f32 radius, Fn&& fn) const {
        if (radius < 0.0F || !std::isfinite(radius)) {
            return;
        }
        query_aabb(Vec2{center.x - radius, center.y - radius},
                   Vec2{center.x + radius, center.y + radius}, std::forward<Fn>(fn));
    }

private:
    u32 cols_{0U};
    u32 rows_{0U};
    f32 cell_size_{32.0F};
    f32 inv_cell_size_{1.0F / 32.0F};
    Vec2 origin_{0.0F, 0.0F};
    std::vector<std::vector<u32>> cells_{};
    std::vector<usize> dirty_cells_{};
};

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
