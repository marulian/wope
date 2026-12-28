#pragma once

/**
 * @file spline2d.hpp
 * @brief Arc-length-parameterized closed Catmull-Rom 2D spline with tangent, normal, and curvature.
 */

#include <span>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace wope {

struct SplineSample2D {
    Vec2 pos{0.0F, 0.0F};
    Vec2 tangent{1.0F, 0.0F};
    Vec2 normal{0.0F, 1.0F};
    f32 arc_s{0.0F};
    f32 curvature{0.0F};
    u8 layer{0U};
    f32 elevation{0.0F};
};

struct SplineProjection2D {
    usize segment_index{0U};
    usize nearest_sample{0U};
    f32 segment_t{0.0F};
    f32 signed_offset{0.0F};
    f32 distance_sq{0.0F};
    SplineSample2D sample{};
};

class ClosedSpline2D {
public:
    ClosedSpline2D() = default;

    /// Samples a closed Catmull-Rom spline uniformly by arc length. When `control_layers` matches
    /// `control_points.size()`, per-sample elevation layers and smooth `[0..1]` ramp elevation
    /// profiles (across `ramp_samples` samples at layer transitions) are computed in a single pass.
    [[nodiscard]] static ClosedSpline2D from_catmull_rom(
        std::span<const Vec2> control_points, u32 sample_count = 256U,
        std::span<const u8> control_layers = {}, u32 ramp_samples = 4U);

    void rotate_start_index(usize new_start);

    [[nodiscard]] SplineSample2D sample_at_distance(f32 arc_s) const noexcept;
    /// Projects `point` onto segments within `[center_sample - window_radius, center_sample + window_radius]`
    /// (wrapping around the closed loop) and returns the closest point, signed lateral offset,
    /// and interpolated sample metadata.
    [[nodiscard]] SplineProjection2D project_point_near(Vec2 point, usize center_sample,
                                                        usize window_radius = 3U) const noexcept;
    /// Projects `point` onto the entire closed spline.
    [[nodiscard]] SplineProjection2D project_point(Vec2 point) const noexcept;

    [[nodiscard]] f32 total_length() const noexcept { return total_length_; }
    [[nodiscard]] bool has_multiple_layers() const noexcept { return has_multiple_layers_; }
    [[nodiscard]] const std::vector<SplineSample2D>& samples() const noexcept { return samples_; }

    /// Builds a per-segment inclusion mask for `target_layer`, extending up to
    /// `ramp_overlap_samples` segments across each layer transition seam while stopping before
    /// approaching non-adjacent native segments within `crossing_clearance`.
    /// When `min_crossing_sample_gap == 0`, the non-adjacent sample gap scales automatically
    /// with the spline's sample count and `ramp_overlap_samples`.
    [[nodiscard]] std::vector<bool> build_layer_segment_mask(
        u8 target_layer, usize ramp_overlap_samples = 5U,
        f32 crossing_clearance = 0.0F, usize min_crossing_sample_gap = 0U) const;

private:
    void recompute_derivatives() noexcept;

    std::vector<SplineSample2D> samples_{};
    f32 total_length_{0.0F};
    bool has_multiple_layers_{false};
};

}  // namespace wope
