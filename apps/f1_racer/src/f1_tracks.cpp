#include "f1_tracks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "wope/core/rng.hpp"

namespace f1_racer {

namespace {

[[nodiscard]] wope::Vec2 eval_catmull_rom(const wope::Vec2& p0, const wope::Vec2& p1,
                                          const wope::Vec2& p2, const wope::Vec2& p3,
                                          wope::f32 t) noexcept {
    const wope::f32 t2 = t * t;
    const wope::f32 t3 = t2 * t;
    const wope::f32 x = 0.5F * ((2.0F * p1.x) + (-p0.x + p2.x) * t +
                                (2.0F * p0.x - 5.0F * p1.x + 4.0F * p2.x - p3.x) * t2 +
                                (-p0.x + 3.0F * p1.x - 3.0F * p2.x + p3.x) * t3);
    const wope::f32 y = 0.5F * ((2.0F * p1.y) + (-p0.y + p2.y) * t +
                                (2.0F * p0.y - 5.0F * p1.y + 4.0F * p2.y - p3.y) * t2 +
                                (-p0.y + 3.0F * p1.y - 3.0F * p2.y + p3.y) * t3);
    return wope::Vec2{x, y};
}

void compute_derivatives(std::vector<SplineSample>& samples, wope::f32 road_half_width) noexcept {
    const wope::usize n = samples.size();
    if (n < 3U) {
        return;
    }

    wope::f32 accum = 0.0F;
    samples[0].arc_s = 0.0F;
    for (wope::usize i = 1U; i < n; ++i) {
        accum += wope::distance(samples[i - 1U].pos, samples[i].pos);
        samples[i].arc_s = accum;
    }
    const wope::f32 seg_len = std::max(0.001F, (accum + wope::distance(samples[n - 1U].pos,
                                                                        samples[0].pos)) /
                                                   static_cast<wope::f32>(n));

    for (wope::usize i = 0U; i < n; ++i) {
        const wope::usize prev_i = (i + n - 1U) % n;
        const wope::usize next_i = (i + 1U) % n;
        const wope::Vec2 d = samples[next_i].pos - samples[prev_i].pos;
        const wope::Vec2 t = wope::normalized(d);
        samples[i].tangent = wope::length_sq(t) > 0.0F ? t : wope::Vec2{1.0F, 0.0F};
        samples[i].normal = wope::Vec2{-samples[i].tangent.y, samples[i].tangent.x};
        samples[i].half_width = road_half_width;
    }

    // Signed curvature smoothed over a small window for crisp kerb & AI braking cues.
    for (wope::usize i = 0U; i < n; ++i) {
        const wope::usize back_i = (i + n - 2U) % n;
        const wope::usize fwd_i = (i + 2U) % n;
        const wope::Vec2 dt = samples[fwd_i].tangent - samples[back_i].tangent;
        const wope::f32 ds = seg_len * 4.0F;
        samples[i].curvature = wope::dot(dt, samples[i].normal) / ds;
    }
}

void build_spline_samples(TrackData& track, const std::vector<wope::Vec2>& ctrl_pts) {
    const wope::usize m = ctrl_pts.size();
    constexpr wope::usize kDensePerSeg = 64U;
    std::vector<wope::Vec2> dense{};
    dense.reserve(m * kDensePerSeg);

    for (wope::usize i = 0U; i < m; ++i) {
        const wope::Vec2& p0 = ctrl_pts[(i + m - 1U) % m];
        const wope::Vec2& p1 = ctrl_pts[i];
        const wope::Vec2& p2 = ctrl_pts[(i + 1U) % m];
        const wope::Vec2& p3 = ctrl_pts[(i + 2U) % m];
        for (wope::usize step = 0U; step < kDensePerSeg; ++step) {
            const wope::f32 t =
                static_cast<wope::f32>(step) / static_cast<wope::f32>(kDensePerSeg);
            dense.push_back(eval_catmull_rom(p0, p1, p2, p3, t));
        }
    }

    std::vector<wope::f32> cum_len(dense.size() + 1U, 0.0F);
    for (wope::usize i = 0U; i < dense.size(); ++i) {
        const wope::Vec2& a = dense[i];
        const wope::Vec2& b = dense[(i + 1U) % dense.size()];
        cum_len[i + 1U] = cum_len[i] + wope::distance(a, b);
    }
    const wope::f32 total_len = cum_len.back();

    track.samples.clear();
    track.samples.resize(kSplineSamples);

    wope::usize cursor = 0U;
    for (wope::u32 i = 0U; i < kSplineSamples; ++i) {
        const wope::f32 target_s =
            (static_cast<wope::f32>(i) / static_cast<wope::f32>(kSplineSamples)) * total_len;
        while (cursor + 1U < dense.size() && cum_len[cursor + 1U] < target_s) {
            ++cursor;
        }
        const wope::f32 seg_start = cum_len[cursor];
        const wope::f32 seg_end = cum_len[cursor + 1U];
        const wope::f32 seg_span = std::max(0.0001F, seg_end - seg_start);
        const wope::f32 local_t = std::clamp((target_s - seg_start) / seg_span, 0.0F, 1.0F);
        track.samples[i].pos =
            wope::lerp(dense[cursor], dense[(cursor + 1U) % dense.size()], local_t);
    }

    compute_derivatives(track.samples, track.road_half_width);

    // Align index 0 onto the middle of the top straight heading East.
    wope::usize best_idx = 0U;
    wope::f32 best_score = std::numeric_limits<wope::f32>::max();
    for (wope::usize i = 0U; i < kSplineSamples; ++i) {
        const auto& smp = track.samples[i];
        if (smp.tangent.x < 0.90F || smp.pos.y > 240.0F) {
            continue;
        }
        const wope::f32 score = std::abs(smp.pos.x - 530.0F) + std::abs(smp.curvature) * 18000.0F +
                                (1.0F - smp.tangent.x) * 4000.0F;
        if (score < best_score) {
            best_score = score;
            best_idx = i;
        }
    }

    if (best_idx > 0U) {
        std::rotate(track.samples.begin(),
                    track.samples.begin() + static_cast<std::ptrdiff_t>(best_idx),
                    track.samples.end());
    }

    compute_derivatives(track.samples, track.road_half_width);
    const auto& last = track.samples.back();
    track.total_length = last.arc_s + wope::distance(last.pos, track.samples.front().pos);
}

void build_grid_slots(TrackData& track) noexcept {
    for (wope::u32 slot = 0U; slot < kCarCount; ++slot) {
        const wope::f32 back_dist = 20.0F + static_cast<wope::f32>(slot) * 16.0F;
        const wope::f32 s = track.total_length - back_dist;
        const SplineSample smp = track.sample_at_distance(s);
        const wope::f32 side = (slot % 2U == 0U) ? -1.0F : 1.0F;
        const wope::f32 lat = side * track.road_half_width * 0.38F;
        track.grid_slots[slot] = GridSlot{
            .pos = smp.pos + smp.normal * lat,
            .heading = std::atan2(smp.tangent.y, smp.tangent.x),
            .spline_s = smp.arc_s,
        };
    }
}

void bake_track_grid(TrackData& track) {
    const wope::usize total_cells =
        static_cast<wope::usize>(kGridWidth) * static_cast<wope::usize>(kGridHeight);
    track.grid.assign(total_cells, TrackCell{
                                       .nearest_sample = 0U,
                                       .signed_offset_q = 0,
                                       .surface = SurfaceType::Grass,
                                   });
    std::vector<wope::f32> best_dist_sq(total_cells, std::numeric_limits<wope::f32>::max());
    std::vector<wope::f32> best_signed(total_cells, 1000.0F);

    const wope::f32 pad = track.corridor_half_width + 18.0F;
    const wope::f32 cell_f = static_cast<wope::f32>(kGridCellSize);
    const wope::usize n = track.samples.size();

    for (wope::usize i = 0U; i < n; ++i) {
        const auto& a = track.samples[i];
        const auto& b = track.samples[(i + 1U) % n];
        const wope::Vec2 ab = b.pos - a.pos;
        const wope::f32 ab_len_sq = std::max(0.0001F, wope::length_sq(ab));

        const wope::i32 min_x =
            std::max(0, static_cast<wope::i32>(std::floor((std::min(a.pos.x, b.pos.x) - pad) /
                                                          cell_f)));
        const wope::i32 max_x = std::min(
            static_cast<wope::i32>(kGridWidth) - 1,
            static_cast<wope::i32>(std::ceil((std::max(a.pos.x, b.pos.x) + pad) / cell_f)));
        const wope::i32 min_y =
            std::max(0, static_cast<wope::i32>(std::floor((std::min(a.pos.y, b.pos.y) - pad) /
                                                          cell_f)));
        const wope::i32 max_y = std::min(
            static_cast<wope::i32>(kGridHeight) - 1,
            static_cast<wope::i32>(std::ceil((std::max(a.pos.y, b.pos.y) + pad) / cell_f)));

        for (wope::i32 gy = min_y; gy <= max_y; ++gy) {
            const wope::f32 py = (static_cast<wope::f32>(gy) + 0.5F) * cell_f;
            const wope::usize row_off =
                static_cast<wope::usize>(gy) * static_cast<wope::usize>(kGridWidth);
            for (wope::i32 gx = min_x; gx <= max_x; ++gx) {
                const wope::f32 px = (static_cast<wope::f32>(gx) + 0.5F) * cell_f;
                const wope::Vec2 p{px, py};
                const wope::f32 t = std::clamp(wope::dot(p - a.pos, ab) / ab_len_sq, 0.0F, 1.0F);
                const wope::Vec2 proj = a.pos + ab * t;
                const wope::Vec2 diff = p - proj;
                const wope::f32 d_sq = wope::length_sq(diff);
                const wope::usize idx = row_off + static_cast<wope::usize>(gx);
                if (d_sq < best_dist_sq[idx]) {
                    best_dist_sq[idx] = d_sq;
                    const wope::Vec2 seg_tan = wope::normalized(ab);
                    const wope::Vec2 seg_norm{-seg_tan.y, seg_tan.x};
                    const wope::f32 sign = wope::dot(diff, seg_norm) >= 0.0F ? 1.0F : -1.0F;
                    best_signed[idx] = sign * std::sqrt(d_sq);
                    track.grid[idx].nearest_sample = static_cast<wope::u16>(i);
                }
            }
        }
    }

    for (wope::usize idx = 0U; idx < total_cells; ++idx) {
        TrackCell& cell = track.grid[idx];
        const wope::f32 signed_off = best_signed[idx];
        const wope::f32 abs_off = std::abs(signed_off);
        const wope::f32 clamped_q =
            std::clamp(signed_off * 16.0F, static_cast<wope::f32>(INT16_MIN),
                       static_cast<wope::f32>(INT16_MAX));
        cell.signed_offset_q = static_cast<wope::i16>(std::lround(clamped_q));

        const SplineSample& smp = track.samples[cell.nearest_sample];
        const wope::f32 abs_curv = std::abs(smp.curvature);
        const bool outside_turn = (signed_off * smp.curvature) < 0.0F;

        if (abs_off <= track.road_half_width) {
            cell.surface = SurfaceType::Asphalt;
        } else if (abs_off <= track.road_half_width + track.kerb_width && abs_curv > 0.0045F) {
            cell.surface = SurfaceType::Kerb;
        } else if (abs_off < track.corridor_half_width) {
            if (abs_curv > 0.0050F &&
                (outside_turn || abs_off <= track.road_half_width + track.gravel_margin)) {
                cell.surface = SurfaceType::Gravel;
            } else {
                cell.surface = SurfaceType::Grass;
            }
        } else if (abs_off < track.corridor_half_width + 8.0F) {
            cell.surface = SurfaceType::Barrier;
        } else {
            cell.surface = SurfaceType::Grass;
        }
    }
}

void build_track_props(TrackData& track) {
    track.props.clear();
    const wope::f32 safe_clear = track.corridor_half_width + 20.0F;

    auto is_clear = [&](wope::Vec2 center, wope::f32 radius) -> bool {
        if (center.x - radius < 12.0F || center.x + radius > static_cast<wope::f32>(kTrackWidth) - 12.0F ||
            center.y - radius < 12.0F ||
            center.y + radius > static_cast<wope::f32>(kTrackHeight) - 12.0F) {
            return false;
        }
        const wope::f32 min_d = safe_clear + radius;
        const wope::f32 min_d_sq = min_d * min_d;
        for (const auto& smp : track.samples) {
            if (wope::distance_sq(center, smp.pos) < min_d_sq) {
                return false;
            }
        }
        for (const auto& existing : track.props) {
            const wope::f32 ex_r = std::max(existing.size.x, existing.size.y) * 0.55F;
            const wope::f32 sep = radius + ex_r + 6.0F;
            if (wope::distance_sq(center, existing.pos) < sep * sep) {
                return false;
            }
        }
        return true;
    };

    // Place pit garage and main grandstand along the start/finish straight.
    const SplineSample s0 = track.sample_at_distance(track.total_length - 26.0F);
    const wope::Vec2 pit_pos = s0.pos - s0.normal * (track.corridor_half_width + 30.0F);
    if (is_clear(pit_pos, 18.0F)) {
        track.props.push_back(TrackProp{
            .pos = pit_pos,
            .size = {96.0F, 24.0F},
            .kind = 2U,
        });
    }

    const SplineSample sg = track.sample_at_distance(16.0F);
    const wope::Vec2 stand_pos = sg.pos + sg.normal * (track.corridor_half_width + 32.0F);
    if (is_clear(stand_pos, 18.0F)) {
        track.props.push_back(TrackProp{
            .pos = stand_pos,
            .size = {84.0F, 24.0F},
            .kind = 0U,
        });
    }

    // Secondary grandstands along scenic sections.
    for (wope::u32 idx = 0U; idx < 3U; ++idx) {
        const wope::f32 dist = track.total_length * (0.30F + 0.24F * static_cast<wope::f32>(idx));
        const SplineSample smp = track.sample_at_distance(dist);
        const wope::f32 side = (idx % 2U == 0U) ? 1.0F : -1.0F;
        const wope::Vec2 p = smp.pos + smp.normal * (side * (track.corridor_half_width + 30.0F));
        if (is_clear(p, 20.0F)) {
            track.props.push_back(TrackProp{
                .pos = p,
                .size = {52.0F, 22.0F},
                .kind = 0U,
            });
        }
    }

    // Scatter deterministic trees (skip open harbor water on Monaco).
    if (!track.palette.has_water_backdrop) {
        wope::DeterministicRng rng{0x9E3779B9ULL + static_cast<wope::u64>(track.id) * 1337ULL};
        for (wope::u32 i = 0U; i < 160U; ++i) {
            const wope::f32 px = 28.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 56.0F);
            const wope::f32 py = 28.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 56.0F);
            const wope::f32 sz = 12.0F + rng.next_unit_f32() * 8.0F;
            if (is_clear(wope::Vec2{px, py}, sz * 0.65F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = 1U,
                });
            }
        }
    }
}

}  // namespace

TrackQueryResult TrackData::sample_at(wope::Vec2 world_pos) const noexcept {
    if (grid.empty() || samples.empty()) {
        return TrackQueryResult{};
    }

    const wope::i32 gx = std::clamp(
        static_cast<wope::i32>(std::floor(world_pos.x / static_cast<wope::f32>(kGridCellSize))), 0,
        static_cast<wope::i32>(kGridWidth) - 1);
    const wope::i32 gy = std::clamp(
        static_cast<wope::i32>(std::floor(world_pos.y / static_cast<wope::f32>(kGridCellSize))), 0,
        static_cast<wope::i32>(kGridHeight) - 1);
    const wope::usize idx =
        static_cast<wope::usize>(gy) * static_cast<wope::usize>(kGridWidth) +
        static_cast<wope::usize>(gx);
    const TrackCell& cell = grid[idx];
    const SplineSample& smp = samples[std::min<wope::usize>(cell.nearest_sample, samples.size() - 1U)];

    // Refine spline arc distance along the local tangent for smooth sub-pixel timing.
    const wope::f32 local_proj = std::clamp(wope::dot(world_pos - smp.pos, smp.tangent), -16.0F, 16.0F);
    wope::f32 refined_s = smp.arc_s + local_proj;
    if (total_length > 0.0F) {
        while (refined_s < 0.0F) {
            refined_s += total_length;
        }
        while (refined_s >= total_length) {
            refined_s -= total_length;
        }
    }

    return TrackQueryResult{
        .surface = cell.surface,
        .nearest_sample = cell.nearest_sample,
        .spline_s = refined_s,
        .signed_offset = static_cast<wope::f32>(cell.signed_offset_q) / 16.0F,
        .tangent = smp.tangent,
        .normal = smp.normal,
        .corridor_half_width = corridor_half_width,
    };
}

SplineSample TrackData::sample_at_distance(wope::f32 s) const noexcept {
    if (samples.empty()) {
        return SplineSample{};
    }
    if (total_length <= 0.001F) {
        return samples.front();
    }

    wope::f32 wrapped = std::fmod(s, total_length);
    if (wrapped < 0.0F) {
        wrapped += total_length;
    }

    const wope::usize n = samples.size();
    wope::usize lo = 0U;
    wope::usize hi = n - 1U;
    while (lo < hi) {
        const wope::usize mid = (lo + hi + 1U) / 2U;
        if (samples[mid].arc_s <= wrapped) {
            lo = mid;
        } else {
            hi = mid - 1U;
        }
    }

    const wope::usize next = (lo + 1U) % n;
    const SplineSample& a = samples[lo];
    const SplineSample& b = samples[next];
    const wope::f32 next_s = (next == 0U) ? total_length : b.arc_s;
    const wope::f32 span = std::max(0.001F, next_s - a.arc_s);
    const wope::f32 t = std::clamp((wrapped - a.arc_s) / span, 0.0F, 1.0F);

    const wope::Vec2 tan = wope::normalized(wope::lerp(a.tangent, b.tangent, t));
    const wope::Vec2 final_tan = wope::length_sq(tan) > 0.0F ? tan : a.tangent;
    return SplineSample{
        .pos = wope::lerp(a.pos, b.pos, t),
        .tangent = final_tan,
        .normal = wope::Vec2{-final_tan.y, final_tan.x},
        .arc_s = wrapped,
        .curvature = a.curvature + (b.curvature - a.curvature) * t,
        .half_width = a.half_width + (b.half_width - a.half_width) * t,
    };
}

TrackData build_track(CircuitId id) {
    TrackData track{};
    track.id = id;
    std::vector<wope::Vec2> control_points{};

    switch (id) {
        case CircuitId::Monza:
            track.name = "MONZA SPEEDWAY";
            track.short_name = "MONZA";
            track.subtitle = "FAST STRAIGHTS AND PARABOLICA";
            track.road_half_width = 34.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 10.0F;
            track.corridor_half_width = 52.0F;
            track.palette = TrackPalette{
                .turf_a = {52U, 118U, 54U, 255U},
                .turf_b = {44U, 102U, 46U, 255U},
                .gravel_a = {196U, 178U, 134U, 255U},
                .gravel_b = {174U, 156U, 114U, 255U},
                .asphalt_a = {58U, 62U, 68U, 255U},
                .asphalt_b = {50U, 54U, 60U, 255U},
                .groove = {42U, 45U, 50U, 255U},
                .line_white = {234U, 238U, 242U, 255U},
                .kerb_a = {214U, 36U, 36U, 255U},
                .kerb_b = {240U, 240U, 236U, 255U},
                .barrier_a = {218U, 44U, 42U, 255U},
                .barrier_b = {234U, 236U, 240U, 255U},
                .water_a = {26U, 112U, 152U, 255U},
                .water_b = {36U, 132U, 174U, 255U},
                .has_water_backdrop = false,
            };
            control_points = {
                {300.0F, 135.0F}, {520.0F, 135.0F}, {760.0F, 135.0F}, {885.0F, 190.0F},
                {870.0F, 325.0F}, {745.0F, 390.0F}, {850.0F, 495.0F}, {845.0F, 625.0F},
                {660.0F, 665.0F}, {420.0F, 645.0F}, {215.0F, 620.0F}, {130.0F, 500.0F},
                {165.0F, 360.0F}, {145.0F, 225.0F},
            };
            break;

        case CircuitId::Monaco:
            track.name = "MONACO HARBOR";
            track.short_name = "MONACO";
            track.subtitle = "TIGHT BARRIERS AND HAIRPINS";
            track.road_half_width = 30.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 7.0F;
            track.corridor_half_width = 44.0F;
            track.palette = TrackPalette{
                .turf_a = {138U, 144U, 152U, 255U},
                .turf_b = {118U, 124U, 132U, 255U},
                .gravel_a = {166U, 168U, 172U, 255U},
                .gravel_b = {144U, 148U, 154U, 255U},
                .asphalt_a = {54U, 58U, 66U, 255U},
                .asphalt_b = {46U, 50U, 58U, 255U},
                .groove = {38U, 41U, 48U, 255U},
                .line_white = {236U, 240U, 244U, 255U},
                .kerb_a = {222U, 32U, 40U, 255U},
                .kerb_b = {244U, 244U, 244U, 255U},
                .barrier_a = {26U, 108U, 186U, 255U},
                .barrier_b = {236U, 240U, 244U, 255U},
                .water_a = {22U, 118U, 156U, 255U},
                .water_b = {34U, 148U, 184U, 255U},
                .has_water_backdrop = true,
            };
            control_points = {
                {250.0F, 125.0F}, {480.0F, 125.0F}, {750.0F, 125.0F}, {890.0F, 175.0F},
                {885.0F, 320.0F}, {740.0F, 345.0F}, {600.0F, 290.0F}, {590.0F, 420.0F},
                {780.0F, 465.0F}, {880.0F, 560.0F}, {780.0F, 660.0F}, {560.0F, 610.0F},
                {380.0F, 665.0F}, {175.0F, 625.0F}, {135.0F, 480.0F}, {265.0F, 400.0F},
                {145.0F, 265.0F},
            };
            break;

        case CircuitId::Suzuka:
        case CircuitId::Count:
        default:
            track.id = CircuitId::Suzuka;
            track.name = "SUZUKA TECHNICAL";
            track.short_name = "SUZUKA";
            track.subtitle = "FLOWING ESSES AND SPOON CURVE";
            track.road_half_width = 32.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 9.0F;
            track.corridor_half_width = 49.0F;
            track.palette = TrackPalette{
                .turf_a = {38U, 114U, 72U, 255U},
                .turf_b = {30U, 96U, 60U, 255U},
                .gravel_a = {198U, 168U, 118U, 255U},
                .gravel_b = {176U, 146U, 98U, 255U},
                .asphalt_a = {56U, 60U, 66U, 255U},
                .asphalt_b = {48U, 52U, 58U, 255U},
                .groove = {40U, 43U, 48U, 255U},
                .line_white = {234U, 238U, 240U, 255U},
                .kerb_a = {206U, 42U, 36U, 255U},
                .kerb_b = {236U, 238U, 232U, 255U},
                .barrier_a = {228U, 178U, 44U, 255U},
                .barrier_b = {40U, 46U, 54U, 255U},
                .water_a = {24U, 108U, 144U, 255U},
                .water_b = {34U, 128U, 166U, 255U},
                .has_water_backdrop = false,
            };
            control_points = {
                {280.0F, 130.0F}, {510.0F, 130.0F}, {770.0F, 130.0F}, {895.0F, 195.0F},
                {825.0F, 295.0F}, {890.0F, 395.0F}, {795.0F, 495.0F}, {865.0F, 610.0F},
                {700.0F, 660.0F}, {555.0F, 565.0F}, {440.0F, 655.0F}, {225.0F, 650.0F},
                {130.0F, 540.0F}, {145.0F, 385.0F}, {285.0F, 325.0F}, {155.0F, 235.0F},
            };
            break;
    }

    build_spline_samples(track, control_points);
    build_grid_slots(track);
    bake_track_grid(track);
    build_track_props(track);
    return track;
}

}  // namespace f1_racer
