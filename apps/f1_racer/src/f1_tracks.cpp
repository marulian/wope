#include "f1_tracks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "wope/core/rng.hpp"
#include "wope/math/spline2d.hpp"

namespace f1_racer {

namespace {

void copy_spline_samples(TrackData& track, const wope::ClosedSpline2D& spline) {
    const auto& src = spline.samples();
    track.samples.clear();
    track.samples.reserve(src.size());
    for (const auto& s : src) {
        track.samples.push_back(SplineSample{
            .pos = s.pos,
            .tangent = s.tangent,
            .normal = s.normal,
            .arc_s = s.arc_s,
            .curvature = s.curvature,
            .half_width = track.road_half_width,
        });
    }
    track.total_length = spline.total_length();
}

void build_spline_samples(TrackData& track, const std::vector<wope::Vec2>& ctrl_pts) {
    wope::ClosedSpline2D spline = wope::ClosedSpline2D::from_catmull_rom(ctrl_pts, kSplineSamples);
    const auto& initial = spline.samples();

    // Align index 0 onto the middle of the top straight heading East.
    wope::usize best_idx = 0U;
    wope::f32 best_score = std::numeric_limits<wope::f32>::max();
    for (wope::usize i = 0U; i < initial.size(); ++i) {
        const auto& smp = initial[i];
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
        spline.rotate_start_index(best_idx);
    }

    copy_spline_samples(track, spline);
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
            cell.surface = track.palette.is_ice_track ? SurfaceType::Ice : SurfaceType::Asphalt;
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

void build_destructible_props(TrackData& track) {
    track.destructibles.clear();
    if (track.samples.empty() || track.total_length <= 100.0F) {
        return;
    }

    wope::DeterministicRng rng{0xD357B001ULL + static_cast<wope::u64>(track.id) * 911ULL};
    const wope::u32 num_spots = 26U;
    for (wope::u32 i = 0U; i < num_spots; ++i) {
        // Skip the start/finish straight grid area so spawning cars never hit props immediately.
        const wope::f32 frac = 0.08F + (static_cast<wope::f32>(i) / static_cast<wope::f32>(num_spots)) * 0.84F;
        const wope::f32 s = frac * track.total_length;
        const SplineSample smp = track.sample_at_distance(s);
        const wope::f32 side = (i % 2U == 0U) ? 1.0F : -1.0F;
        const wope::f32 edge_band = track.road_half_width + 1.5F + rng.next_unit_f32() * 9.5F;
        const wope::f32 max_safe = std::max(track.road_half_width + 2.0F, track.corridor_half_width - 6.0F);
        const wope::f32 off = std::min(edge_band, max_safe) * side;
        const wope::Vec2 pos = smp.pos + smp.normal * off;

        wope::u8 kind = static_cast<wope::u8>(i % 4U);
        if (edge_band < track.road_half_width + 4.5F) {
            // Keep tight kerb edge to light cones and foam bollards.
            kind = (i % 2U == 0U) ? 0U : 1U;
        }
        if (track.palette.has_water_backdrop && kind == 2U) {
            kind = 1U;
        }

        const wope::f32 radius = (kind == 2U) ? 6.0F : ((kind == 3U) ? 6.5F : 4.5F);
        track.destructibles.push_back(DestructiblePropDef{
            .pos = pos,
            .heading = std::atan2(smp.tangent.y, smp.tangent.x),
            .radius = radius,
            .kind = kind,
        });
    }
}

void build_goal_spectators(TrackData& track) {
    track.goal_spectators.clear();
    track.goal_fences.clear();
    if (track.samples.empty() || track.total_length <= 160.0F) {
        return;
    }

    wope::DeterministicRng rng{0x59EC7A70ULL + static_cast<wope::u64>(track.id) * 733ULL};

    const std::array<wope::Color, 6> summer_shirts = {{
        {220U, 42U, 46U, 255U},
        {42U, 118U, 224U, 255U},
        {246U, 198U, 46U, 255U},
        {46U, 176U, 92U, 255U},
        {242U, 126U, 36U, 255U},
        {236U, 240U, 246U, 255U},
    }};
    const std::array<wope::Color, 6> winter_parkas = {{
        {34U, 96U, 184U, 255U},
        {194U, 42U, 54U, 255U},
        {46U, 134U, 128U, 255U},
        {222U, 126U, 42U, 255U},
        {102U, 72U, 152U, 255U},
        {228U, 236U, 244U, 255U},
    }};
    const std::array<wope::Color, 4> skin_tones = {{
        {238U, 196U, 158U, 255U},
        {214U, 166U, 126U, 255U},
        {168U, 116U, 78U, 255U},
        {244U, 212U, 182U, 255U},
    }};
    const std::array<wope::Color, 6> accents = {{
        {250U, 206U, 52U, 255U},
        {232U, 52U, 56U, 255U},
        {54U, 206U, 240U, 255U},
        {242U, 246U, 250U, 255U},
        {56U, 58U, 66U, 255U},
        {68U, 216U, 118U, 255U},
    }};

    const bool is_winter = track.palette.is_ice_track;
    const auto& outfits = is_winter ? winter_parkas : summer_shirts;
    const wope::f32 max_x = static_cast<wope::f32>(kTrackWidth) - 16.0F;
    const wope::f32 max_y = static_cast<wope::f32>(kTrackHeight) - 16.0F;

    constexpr wope::f32 kFenceStart = -78.0F;
    constexpr wope::f32 kFenceEnd = 58.0F;
    constexpr wope::f32 kFenceStep = 17.0F;
    constexpr wope::u32 kFenceCount = 8U;

    const std::array<wope::f32, 2> sides = {-1.0F, 1.0F};
    for (wope::f32 side : sides) {
        const wope::f32 fence_off = side * (track.corridor_half_width + 8.5F);
        for (wope::u32 fi = 0U; fi < kFenceCount; ++fi) {
            const wope::f32 s0 = kFenceStart + static_cast<wope::f32>(fi) * kFenceStep;
            const wope::f32 s1 = std::min(kFenceEnd, s0 + kFenceStep);
            const SplineSample a = track.sample_at_distance(s0);
            const SplineSample b = track.sample_at_distance(s1);
            const wope::Vec2 p0 = a.pos + a.normal * fence_off;
            const wope::Vec2 p1 = b.pos + b.normal * fence_off;
            if (p0.x < 16.0F || p0.x > max_x || p0.y < 16.0F || p0.y > max_y ||
                p1.x < 16.0F || p1.x > max_x || p1.y < 16.0F || p1.y > max_y) {
                continue;
            }
            track.goal_fences.push_back(GoalFenceSegment{
                .start = p0,
                .end = p1,
                .side = side,
            });
        }

        wope::u32 idx = 0U;
        for (wope::f32 along = -74.0F; along <= 54.0F; along += 8.5F, ++idx) {
            const wope::f32 jitter_s = (rng.next_unit_f32() - 0.5F) * 2.2F;
            const wope::f32 dist = track.corridor_half_width + 12.5F + rng.next_unit_f32() * 2.5F;
            const SplineSample smp = track.sample_at_distance(along + jitter_s);
            const wope::Vec2 pos = smp.pos + smp.normal * (side * dist);
            if (pos.x < 16.0F || pos.x > max_x || pos.y < 16.0F || pos.y > max_y) {
                continue;
            }
            track.goal_spectators.push_back(GoalSpectator{
                .pos = pos,
                .side = side,
                .shirt_color = outfits[rng.next_range(static_cast<wope::u32>(outfits.size()))],
                .head_color = skin_tones[rng.next_range(static_cast<wope::u32>(skin_tones.size()))],
                .accent_color = accents[rng.next_range(static_cast<wope::u32>(accents.size()))],
                .phase = rng.next_unit_f32() * kTwoPi,
                .has_flag = (idx % 5U == 0U),
                .winter_gear = static_cast<wope::u8>(is_winter ? 1U : 0U),
            });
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
                .is_ice_track = false,
            };
            control_points = {
                {280.0F, 130.0F}, {510.0F, 130.0F}, {770.0F, 130.0F}, {895.0F, 195.0F},
                {825.0F, 295.0F}, {890.0F, 395.0F}, {795.0F, 495.0F}, {865.0F, 610.0F},
                {700.0F, 660.0F}, {555.0F, 565.0F}, {440.0F, 655.0F}, {225.0F, 650.0F},
                {130.0F, 540.0F}, {145.0F, 385.0F}, {285.0F, 325.0F}, {155.0F, 235.0F},
            };
            break;

        case CircuitId::Arctic:
            track.name = "ARCTIC GLACIER";
            track.short_name = "ARCTIC";
            track.subtitle = "FROZEN ICE LAKE AND SLIPPERY BENDS";
            track.road_half_width = 35.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 10.0F;
            track.corridor_half_width = 54.0F;
            track.palette = TrackPalette{
                .turf_a = {224U, 236U, 246U, 255U},
                .turf_b = {206U, 224U, 238U, 255U},
                .gravel_a = {184U, 206U, 226U, 255U},
                .gravel_b = {166U, 190U, 214U, 255U},
                .asphalt_a = {148U, 204U, 236U, 255U},
                .asphalt_b = {132U, 190U, 226U, 255U},
                .groove = {112U, 174U, 214U, 255U},
                .line_white = {244U, 250U, 255U, 255U},
                .kerb_a = {38U, 118U, 206U, 255U},
                .kerb_b = {242U, 248U, 255U, 255U},
                .barrier_a = {32U, 128U, 214U, 255U},
                .barrier_b = {238U, 246U, 255U, 255U},
                .water_a = {46U, 108U, 152U, 255U},
                .water_b = {58U, 126U, 172U, 255U},
                .has_water_backdrop = false,
                .is_ice_track = true,
            };
            control_points = {
                {270.0F, 132.0F}, {520.0F, 132.0F}, {770.0F, 132.0F},
                {890.0F, 190.0F}, {885.0F, 330.0F}, {735.0F, 375.0F},
                {865.0F, 485.0F}, {850.0F, 635.0F}, {655.0F, 655.0F},
                {515.0F, 535.0F}, {365.0F, 645.0F}, {175.0F, 615.0F},
                {130.0F, 470.0F}, {255.0F, 365.0F}, {140.0F, 245.0F},
            };
            break;

        case CircuitId::Count:
        default:
            return build_track(CircuitId::Monza);
    }

    build_spline_samples(track, control_points);
    build_grid_slots(track);
    bake_track_grid(track);
    build_track_props(track);
    build_destructible_props(track);
    build_goal_spectators(track);
    return track;
}

}  // namespace f1_racer
