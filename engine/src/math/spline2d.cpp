#include "wope/math/spline2d.hpp"

#include <algorithm>
#include <cmath>

namespace wope {

namespace {

[[nodiscard]] Vec2 eval_catmull_rom(const Vec2& p0, const Vec2& p1, const Vec2& p2, const Vec2& p3,
                                    f32 t) noexcept {
    const f32 t2 = t * t;
    const f32 t3 = t2 * t;
    const f32 x = 0.5F * ((2.0F * p1.x) + (-p0.x + p2.x) * t +
                          (2.0F * p0.x - 5.0F * p1.x + 4.0F * p2.x - p3.x) * t2 +
                          (-p0.x + 3.0F * p1.x - 3.0F * p2.x + p3.x) * t3);
    const f32 y = 0.5F * ((2.0F * p1.y) + (-p0.y + p2.y) * t +
                          (2.0F * p0.y - 5.0F * p1.y + 4.0F * p2.y - p3.y) * t2 +
                          (-p0.y + 3.0F * p1.y - 3.0F * p2.y + p3.y) * t3);
    return Vec2{x, y};
}

}  // namespace

ClosedSpline2D ClosedSpline2D::from_catmull_rom(std::span<const Vec2> control_points,
                                                u32 sample_count,
                                                std::span<const u8> control_layers,
                                                u32 ramp_samples) {
    ClosedSpline2D result{};
    const usize m = control_points.size();
    if (m < 3U || sample_count < 3U) {
        return result;
    }

    const bool has_layer_input = (control_layers.size() == m);
    constexpr usize kDensePerSeg = 64U;
    std::vector<Vec2> dense{};
    dense.reserve(m * kDensePerSeg);
    std::vector<f32> dense_layer{};
    if (has_layer_input) {
        dense_layer.reserve(m * kDensePerSeg);
    }

    for (usize i = 0U; i < m; ++i) {
        const Vec2& p0 = control_points[(i + m - 1U) % m];
        const Vec2& p1 = control_points[i];
        const Vec2& p2 = control_points[(i + 1U) % m];
        const Vec2& p3 = control_points[(i + 2U) % m];
        const f32 l1 = has_layer_input ? static_cast<f32>(control_layers[i]) : 0.0F;
        const f32 l2 = has_layer_input ? static_cast<f32>(control_layers[(i + 1U) % m]) : 0.0F;
        for (usize step = 0U; step < kDensePerSeg; ++step) {
            const f32 t = static_cast<f32>(step) / static_cast<f32>(kDensePerSeg);
            dense.push_back(eval_catmull_rom(p0, p1, p2, p3, t));
            if (has_layer_input) {
                dense_layer.push_back(l1 + (l2 - l1) * t);
            }
        }
    }

    std::vector<f32> cum_len(dense.size() + 1U, 0.0F);
    for (usize i = 0U; i < dense.size(); ++i) {
        const Vec2& a = dense[i];
        const Vec2& b = dense[(i + 1U) % dense.size()];
        cum_len[i + 1U] = cum_len[i] + distance(a, b);
    }
    const f32 total_len = cum_len.back();

    result.samples_.resize(sample_count);
    usize cursor = 0U;
    for (u32 i = 0U; i < sample_count; ++i) {
        const f32 target_s =
            (static_cast<f32>(i) / static_cast<f32>(sample_count)) * total_len;
        while (cursor + 1U < dense.size() && cum_len[cursor + 1U] < target_s) {
            ++cursor;
        }
        const f32 seg_start = cum_len[cursor];
        const f32 seg_end = cum_len[cursor + 1U];
        const f32 seg_span = std::max(0.0001F, seg_end - seg_start);
        const f32 local_t = std::clamp((target_s - seg_start) / seg_span, 0.0F, 1.0F);
        const usize next_cursor = (cursor + 1U) % dense.size();
        result.samples_[i].pos = lerp(dense[cursor], dense[next_cursor], local_t);
        if (has_layer_input) {
            const f32 lf =
                dense_layer[cursor] + (dense_layer[next_cursor] - dense_layer[cursor]) * local_t;
            const long rounded = std::lround(std::max(0.0F, lf));
            result.samples_[i].layer = static_cast<u8>(std::clamp<long>(rounded, 0L, 255L));
        }
    }

    if (has_layer_input && !result.samples_.empty()) {
        const u8 first_layer = result.samples_.front().layer;
        for (const auto& smp : result.samples_) {
            if (smp.layer != first_layer) {
                result.has_multiple_layers_ = true;
                break;
            }
        }
        const usize n = result.samples_.size();
        if (result.has_multiple_layers_) {
            const usize ramp = std::min<usize>(std::max<u32>(1U, ramp_samples), n);
            for (usize i = 0U; i < n; ++i) {
                if (result.samples_[i].layer == 0U) {
                    result.samples_[i].elevation = 0.0F;
                    continue;
                }
                usize dist_to_transition = ramp;
                for (usize step = 1U; step < ramp; ++step) {
                    const usize prev = (i + n - step) % n;
                    const usize next = (i + step) % n;
                    if (result.samples_[prev].layer != result.samples_[i].layer ||
                        result.samples_[next].layer != result.samples_[i].layer) {
                        dist_to_transition = step;
                        break;
                    }
                }
                result.samples_[i].elevation = std::clamp(
                    static_cast<f32>(dist_to_transition) / static_cast<f32>(ramp), 0.0F, 1.0F);
            }
        } else if (first_layer > 0U) {
            for (auto& smp : result.samples_) {
                smp.elevation = 1.0F;
            }
        }
    }

    result.recompute_derivatives();
    return result;
}

void ClosedSpline2D::recompute_derivatives() noexcept {
    const usize n = samples_.size();
    if (n < 3U) {
        total_length_ = 0.0F;
        return;
    }

    f32 accum = 0.0F;
    samples_[0].arc_s = 0.0F;
    for (usize i = 1U; i < n; ++i) {
        accum += distance(samples_[i - 1U].pos, samples_[i].pos);
        samples_[i].arc_s = accum;
    }
    const f32 total_len = accum + distance(samples_[n - 1U].pos, samples_[0].pos);
    const f32 seg_len = std::max(0.001F, total_len / static_cast<f32>(n));

    for (usize i = 0U; i < n; ++i) {
        const usize prev_i = (i + n - 1U) % n;
        const usize next_i = (i + 1U) % n;
        const Vec2 d = samples_[next_i].pos - samples_[prev_i].pos;
        const Vec2 t = normalized(d);
        samples_[i].tangent = length_sq(t) > 0.0F ? t : Vec2{1.0F, 0.0F};
        samples_[i].normal = Vec2{-samples_[i].tangent.y, samples_[i].tangent.x};
    }

    for (usize i = 0U; i < n; ++i) {
        const usize back_i = (i + n - 2U) % n;
        const usize fwd_i = (i + 2U) % n;
        const Vec2 dt = samples_[fwd_i].tangent - samples_[back_i].tangent;
        const f32 ds = seg_len * 4.0F;
        samples_[i].curvature = dot(dt, samples_[i].normal) / ds;
    }

    total_length_ = total_len;
}

void ClosedSpline2D::rotate_start_index(usize new_start) {
    if (samples_.empty()) {
        return;
    }
    const usize idx = new_start % samples_.size();
    if (idx == 0U) {
        return;
    }
    std::rotate(samples_.begin(), samples_.begin() + static_cast<std::ptrdiff_t>(idx),
                samples_.end());
    recompute_derivatives();
}

SplineSample2D ClosedSpline2D::sample_at_distance(f32 arc_s) const noexcept {
    if (samples_.empty() || total_length_ <= 0.0F) {
        return SplineSample2D{};
    }
    if (!std::isfinite(arc_s)) {
        return samples_.front();
    }

    f32 wrapped = std::fmod(arc_s, total_length_);
    if (wrapped < 0.0F) {
        wrapped += total_length_;
    }
    if (wrapped >= total_length_ || wrapped == 0.0F) {
        wrapped = 0.0F;
    }

    const usize n = samples_.size();
    usize lo = 0U;
    usize hi = n - 1U;
    while (lo < hi) {
        const usize mid = (lo + hi + 1U) / 2U;
        if (samples_[mid].arc_s <= wrapped) {
            lo = mid;
        } else {
            hi = mid - 1U;
        }
    }

    const usize next_idx = (lo + 1U) % n;
    const SplineSample2D& a = samples_[lo];
    const SplineSample2D& b = samples_[next_idx];
    const f32 seg_end = (next_idx == 0U) ? total_length_ : b.arc_s;
    const f32 span = std::max(0.0001F, seg_end - a.arc_s);
    const f32 t = std::clamp((wrapped - a.arc_s) / span, 0.0F, 1.0F);

    SplineSample2D out{};
    out.pos = lerp(a.pos, b.pos, t);
    out.tangent = normalized(lerp(a.tangent, b.tangent, t));
    if (length_sq(out.tangent) <= 0.0F) {
        out.tangent = a.tangent;
    }
    out.normal = Vec2{-out.tangent.y, out.tangent.x};
    out.arc_s = wrapped;
    out.curvature = a.curvature + (b.curvature - a.curvature) * t;
    out.layer = (t < 0.5F) ? a.layer : b.layer;
    out.elevation = a.elevation + (b.elevation - a.elevation) * t;
    return out;
}

namespace {

[[nodiscard]] SplineProjection2D finalize_spline_projection(
    const std::vector<SplineSample2D>& samples, f32 total_length, usize best_i, f32 best_t,
    f32 best_d_sq, Vec2 best_ab, f32 best_ab_len_sq, Vec2 best_diff) noexcept {
    const usize n = samples.size();
    const usize next_i = (best_i + 1U) % n;
    const SplineSample2D& a = samples[best_i];
    const SplineSample2D& b = samples[next_i];

    const f32 seg_len = std::sqrt(best_ab_len_sq);
    const Vec2 seg_tan = (seg_len > 1.0e-4F) ? (best_ab * (1.0F / seg_len)) : a.tangent;
    const Vec2 seg_norm{-seg_tan.y, seg_tan.x};
    const f32 sign = (dot(best_diff, seg_norm) >= 0.0F) ? 1.0F : -1.0F;
    const f32 signed_off = sign * std::sqrt(best_d_sq);

    f32 arc_s = a.arc_s + best_t * seg_len;
    if (total_length > 0.0F && arc_s >= total_length) {
        arc_s = std::fmod(arc_s, total_length);
        if (arc_s < 0.0F || arc_s >= total_length) {
            arc_s = 0.0F;
        }
    }

    SplineSample2D smp{};
    smp.pos = a.pos + best_ab * best_t;
    smp.tangent = normalized(lerp(a.tangent, b.tangent, best_t));
    if (length_sq(smp.tangent) <= 0.0F) {
        smp.tangent = a.tangent;
    }
    smp.normal = Vec2{-smp.tangent.y, smp.tangent.x};
    smp.arc_s = arc_s;
    smp.curvature = a.curvature + (b.curvature - a.curvature) * best_t;
    smp.layer = (best_t < 0.5F) ? a.layer : b.layer;
    smp.elevation = a.elevation + (b.elevation - a.elevation) * best_t;

    return SplineProjection2D{
        .segment_index = best_i,
        .nearest_sample = (best_t >= 0.5F) ? next_i : best_i,
        .segment_t = best_t,
        .signed_offset = signed_off,
        .distance_sq = best_d_sq,
        .sample = smp,
    };
}

}  // namespace

SplineProjection2D ClosedSpline2D::project_point(Vec2 point) const noexcept {
    const usize n = samples_.size();
    if (n == 0U) {
        return SplineProjection2D{};
    }
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
        return SplineProjection2D{.sample = samples_.front()};
    }

    f32 best_d_sq = 1.0e30F;
    usize best_i = 0U;
    f32 best_t = 0.0F;
    Vec2 best_ab{1.0F, 0.0F};
    f32 best_ab_len_sq = 1.0F;
    Vec2 best_diff{0.0F, 0.0F};

    for (usize i = 0U; i < n; ++i) {
        const auto& a = samples_[i];
        const auto& b = samples_[(i + 1U) % n];
        const Vec2 ab = b.pos - a.pos;
        const f32 ab_len_sq = std::max(0.0001F, length_sq(ab));
        const f32 t = std::clamp(dot(point - a.pos, ab) / ab_len_sq, 0.0F, 1.0F);
        const Vec2 proj = a.pos + ab * t;
        const Vec2 diff = point - proj;
        const f32 d_sq = length_sq(diff);
        if (d_sq < best_d_sq) {
            best_d_sq = d_sq;
            best_i = i;
            best_t = t;
            best_ab = ab;
            best_ab_len_sq = ab_len_sq;
            best_diff = diff;
        }
    }

    return finalize_spline_projection(samples_, total_length_, best_i, best_t, best_d_sq, best_ab,
                                      best_ab_len_sq, best_diff);
}

SplineProjection2D ClosedSpline2D::project_point_near(Vec2 point, usize center_sample,
                                                      usize window_radius) const noexcept {
    const usize n = samples_.size();
    if (n == 0U) {
        return SplineProjection2D{};
    }
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
        return SplineProjection2D{.sample = samples_.front()};
    }
    if (window_radius >= (n - 1U) / 2U) {
        return project_point(point);
    }

    const usize center = center_sample % n;
    const usize start = (center + n - window_radius) % n;
    const usize count = window_radius * 2U + 1U;

    f32 best_d_sq = 1.0e30F;
    usize best_i = center;
    f32 best_t = 0.0F;
    Vec2 best_ab{1.0F, 0.0F};
    f32 best_ab_len_sq = 1.0F;
    Vec2 best_diff{0.0F, 0.0F};

    for (usize step = 0U; step < count; ++step) {
        const usize i = (start + step) % n;
        const auto& a = samples_[i];
        const auto& b = samples_[(i + 1U) % n];
        const Vec2 ab = b.pos - a.pos;
        const f32 ab_len_sq = std::max(0.0001F, length_sq(ab));
        const f32 t = std::clamp(dot(point - a.pos, ab) / ab_len_sq, 0.0F, 1.0F);
        const Vec2 proj = a.pos + ab * t;
        const Vec2 diff = point - proj;
        const f32 d_sq = length_sq(diff);
        if (d_sq < best_d_sq) {
            best_d_sq = d_sq;
            best_i = i;
            best_t = t;
            best_ab = ab;
            best_ab_len_sq = ab_len_sq;
            best_diff = diff;
        }
    }

    return finalize_spline_projection(samples_, total_length_, best_i, best_t, best_d_sq, best_ab,
                                      best_ab_len_sq, best_diff);
}

std::vector<bool> ClosedSpline2D::build_layer_segment_mask(u8 target_layer,
                                                           usize ramp_overlap_samples,
                                                           f32 crossing_clearance,
                                                           usize min_crossing_sample_gap) const {
    const usize n = samples_.size();
    if (n == 0U) {
        return {};
    }
    if (!has_multiple_layers_) {
        return std::vector<bool>(n, samples_.front().layer == target_layer);
    }

    std::vector<bool> native(n, false);
    for (usize i = 0U; i < n; ++i) {
        const usize next = (i + 1U) % n;
        if (samples_[i].layer == target_layer || samples_[next].layer == target_layer) {
            native[i] = true;
        }
    }

    std::vector<bool> mask = native;
    const usize max_overlap = std::min(ramp_overlap_samples, n);
    if (max_overlap == 0U) {
        return mask;
    }

    const usize gap = (min_crossing_sample_gap > 0U)
                          ? min_crossing_sample_gap
                          : std::min(n / 4U, std::max<usize>(max_overlap * 2U + 2U, n / 14U));
    const f32 clear_sq = (crossing_clearance > 0.0F) ? (crossing_clearance * crossing_clearance)
                                                     : 0.0F;
    auto is_safe_ramp_ext = [&](usize seg_idx) -> bool {
        if (clear_sq <= 0.0F) {
            return true;
        }
        const Vec2 mid = lerp(samples_[seg_idx].pos, samples_[(seg_idx + 1U) % n].pos, 0.5F);
        for (usize k = 0U; k < n; ++k) {
            if (!native[k]) {
                continue;
            }
            const usize diff = (seg_idx > k) ? (seg_idx - k) : (k - seg_idx);
            const usize wrap_d = std::min(diff, n - diff);
            if (wrap_d <= gap) {
                continue;
            }
            if (distance_sq(mid, samples_[k].pos) < clear_sq) {
                return false;
            }
        }
        return true;
    };

    for (usize i = 0U; i < n; ++i) {
        const usize next = (i + 1U) % n;
        if (samples_[i].layer == samples_[next].layer) {
            continue;
        }
        if (samples_[i].layer == target_layer) {
            for (usize step = 1U; step <= max_overlap; ++step) {
                const usize ext = (i + step) % n;
                if (!is_safe_ramp_ext(ext)) {
                    break;
                }
                mask[ext] = true;
            }
        } else if (samples_[next].layer == target_layer) {
            for (usize step = 1U; step <= max_overlap; ++step) {
                const usize ext = (i + n - step) % n;
                if (!is_safe_ramp_ext(ext)) {
                    break;
                }
                mask[ext] = true;
            }
        }
    }
    return mask;
}

}  // namespace wope
