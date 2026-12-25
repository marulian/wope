#pragma once

/**
 * @file sdf2d.hpp
 * @brief Exact 2D Signed Distance Field (Felzenszwalb-Huttenlocher EDT) and analytic organic zones.
 */

#include <span>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace wope {

struct SdfSample2D {
    f32 signed_distance{0.0F};     ///< > 0 strictly inside, <= 0 on/outside boundary.
    Vec2 inward_normal{0.0F, 0.0F};  ///< Unit vector pointing deeper inside away from boundary.
};

/// Smoothly wobbled elliptic zone used for procedural islands, ponds, oases, or biome masks.
struct OrganicZone2D {
    Vec2 center{0.0F, 0.0F};
    f32 radius_x{100.0F};
    f32 radius_y{100.0F};
    f32 wobble_phase{0.0F};
};

/// Evaluates the union signed distance to a set of organic zones (< 0 inside, > 0 outside).
[[nodiscard]] f32 evaluate_organic_zones_sdf(std::span<const OrganicZone2D> zones,
                                             Vec2 world_pos) noexcept;

/// Compact Q12.4 quantized 2D Euclidean Signed Distance Field baked via the exact O(N)
/// two-pass Felzenszwalb-Huttenlocher distance transform.
class SignedDistanceField2D {
public:
    SignedDistanceField2D() = default;

    /// Builds a signed distance field from a row-major boolean mask (`non-zero` = inside).
    [[nodiscard]] static SignedDistanceField2D build_from_mask(
        u32 width, u32 height, f32 cell_size, std::span<const u8> inside_mask,
        Vec2 origin = {0.0F, 0.0F});

    [[nodiscard]] bool empty() const noexcept {
        return width_ == 0U || height_ == 0U || sdf_q_.empty();
    }
    [[nodiscard]] u32 width() const noexcept { return width_; }
    [[nodiscard]] u32 height() const noexcept { return height_; }
    [[nodiscard]] f32 cell_size() const noexcept { return cell_size_; }
    [[nodiscard]] Vec2 origin() const noexcept { return origin_; }
    [[nodiscard]] const std::vector<i16>& quantized_values() const noexcept { return sdf_q_; }

    /// Bilinearly samples the signed distance at `world_pos` (> 0 inside, <= 0 outside).
    [[nodiscard]] f32 sample_distance(Vec2 world_pos) const noexcept;

    /// Samples signed distance and central-difference unit inward normal at `world_pos`.
    [[nodiscard]] SdfSample2D sample(Vec2 world_pos,
                                     Vec2 fallback_normal = {0.0F, 0.0F}) const noexcept;

private:
    u32 width_{0U};
    u32 height_{0U};
    f32 cell_size_{1.0F};
    Vec2 origin_{0.0F, 0.0F};
    std::vector<i16> sdf_q_{};
};

}  // namespace wope
