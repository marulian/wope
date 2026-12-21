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
};

class ClosedSpline2D {
public:
    ClosedSpline2D() = default;

    [[nodiscard]] static ClosedSpline2D from_catmull_rom(std::span<const Vec2> control_points,
                                                         u32 sample_count = 256U);

    void rotate_start_index(usize new_start);

    [[nodiscard]] SplineSample2D sample_at_distance(f32 arc_s) const noexcept;
    [[nodiscard]] f32 total_length() const noexcept { return total_length_; }
    [[nodiscard]] const std::vector<SplineSample2D>& samples() const noexcept { return samples_; }

private:
    void recompute_derivatives() noexcept;

    std::vector<SplineSample2D> samples_{};
    f32 total_length_{0.0F};
};

}  // namespace wope
