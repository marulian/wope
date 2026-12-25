#include "f1_tracks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "wope/core/rng.hpp"
#include "wope/math/spline2d.hpp"

namespace f1_racer {

namespace {

[[nodiscard]] wope::f32 evaluate_zones_sdf(const std::vector<IslandZone>& zones,
                                           wope::Vec2 world_pos) noexcept {
    if (zones.empty()) {
        return 1000.0F;
    }
    wope::f32 best = 1000.0F;
    for (const auto& z : zones) {
        const wope::Vec2 d = world_pos - z.center;
        const wope::f32 theta = std::atan2(d.y, d.x);
        const wope::f32 wobble = 1.0F + 0.06F * std::sin(3.0F * theta + z.wobble_phase) +
                                 0.035F * std::cos(5.0F * theta - z.wobble_phase * 0.7F);
        const wope::f32 rx = std::max(8.0F, z.radius_x * wobble);
        const wope::f32 ry = std::max(8.0F, z.radius_y * wobble);
        const wope::f32 nx = d.x / rx;
        const wope::f32 ny = d.y / ry;
        const wope::f32 norm_r = std::sqrt(nx * nx + ny * ny);
        const wope::f32 avg_r = 0.5F * (rx + ry);
        const wope::f32 sdf = (norm_r - 1.0F) * avg_r;
        best = std::min(best, sdf);
    }
    return best;
}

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
            .is_bridge = false,
        });
    }
    track.total_length = spline.total_length();
}

void build_spline_samples(TrackData& track, const std::vector<wope::Vec2>& ctrl_pts) {
    wope::ClosedSpline2D spline = wope::ClosedSpline2D::from_catmull_rom(ctrl_pts, kSplineSamples);
    const auto& initial = spline.samples();
    const wope::usize n = initial.size();
    const wope::f32 total_len = spline.total_length();
    const wope::f32 ds = (n > 0U) ? (total_len / static_cast<wope::f32>(n)) : 10.0F;
    const wope::usize grid_lookback =
        std::max<wope::usize>(1U, static_cast<wope::usize>(std::ceil(115.0F / std::max(1.0F, ds))));

    auto runway_score = [&](wope::usize idx, wope::f32 max_allowed_curv, bool& valid_out) -> wope::f32 {
        valid_out = true;
        wope::f32 max_curv = 0.0F;
        wope::f32 curv_sum = 0.0F;
        for (wope::usize step = 0U; step <= grid_lookback; ++step) {
            const wope::usize k = (idx + n - step) % n;
            const auto& s = initial[k];
            const wope::f32 ac = std::abs(s.curvature);
            max_curv = std::max(max_curv, ac);
            curv_sum += ac;
            if (track.palette.theme == TrackTheme::Islands && !track.land_zones.empty() &&
                track.land_signed_distance(s.pos) > -4.0F) {
                valid_out = false;
                return std::numeric_limits<wope::f32>::max();
            }
        }
        if (max_curv > max_allowed_curv) {
            valid_out = false;
            return std::numeric_limits<wope::f32>::max();
        }
        return curv_sum * 3500.0F + max_curv * 14000.0F;
    };

    // Pass 1: Prefer a clean top straight heading East (preserves Classic Cup start positions).
    wope::usize best_idx = 0U;
    wope::f32 best_score = std::numeric_limits<wope::f32>::max();
    for (wope::usize i = 0U; i < n; ++i) {
        const auto& smp = initial[i];
        if (smp.tangent.x < 0.90F || smp.pos.y > 240.0F) {
            continue;
        }
        bool ok = false;
        const wope::f32 rscore = runway_score(i, 0.0048F, ok);
        if (!ok) {
            continue;
        }
        const wope::f32 score = std::abs(smp.pos.x - 530.0F) + std::abs(smp.curvature) * 18000.0F +
                                (1.0F - smp.tangent.x) * 4000.0F + rscore * 0.25F;
        if (score < best_score) {
            best_score = score;
            best_idx = i;
        }
    }

    // Pass 2: Fallback for tracks whose main straight sits at the bottom/middle (East or West).
    if (best_score == std::numeric_limits<wope::f32>::max()) {
        for (wope::usize i = 0U; i < n; ++i) {
            const auto& smp = initial[i];
            if (std::abs(smp.tangent.x) < 0.90F) {
                continue;
            }
            bool ok = false;
            const wope::f32 rscore = runway_score(i, 0.0085F, ok);
            if (!ok) {
                continue;
            }
            const wope::f32 score = std::abs(smp.pos.x - 512.0F) +
                                    (1.0F - std::abs(smp.tangent.x)) * 4000.0F + rscore;
            if (score < best_score) {
                best_score = score;
                best_idx = i;
            }
        }
    }

    if (best_idx > 0U) {
        spline.rotate_start_index(best_idx);
    }

    copy_spline_samples(track, spline);

    if (track.palette.theme == TrackTheme::Islands && !track.land_zones.empty()) {
        for (auto& smp : track.samples) {
            smp.is_bridge = (track.land_signed_distance(smp.pos) > -2.0F);
        }
    }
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
                                       .flags = 0U,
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
                    const wope::Vec2 interp_norm = wope::normalized(wope::lerp(a.normal, b.normal, t));
                    const wope::f32 sign = wope::dot(diff, interp_norm) >= 0.0F ? 1.0F : -1.0F;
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
        if (smp.is_bridge) {
            cell.flags = kTrackCellBridge;
        }

        if (abs_off <= track.road_half_width) {
            cell.surface = track.palette.is_ice_track ? SurfaceType::Ice : SurfaceType::Asphalt;
        } else if (abs_off <= track.road_half_width + track.kerb_width && abs_curv > 0.0045F) {
            cell.surface = SurfaceType::Kerb;
        } else if (abs_off < track.corridor_half_width) {
            if (!smp.is_bridge && abs_curv > 0.0050F &&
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

    // Bake exact 2D Signed Euclidean Distance Field to the visible barrier boundary
    // (abs_off == corridor_half_width) using the two-pass Felzenszwalb-Huttenlocher EDT.
    // This guarantees wall collisions match visible barriers on razor-sharp concave corners
    // without invisible V-tip cushions or flipped normals.
    constexpr wope::f32 kEdtInf = 1.0e12F;
    constexpr wope::f32 kZInf = 1.0e20F;
    constexpr wope::i32 kW = static_cast<wope::i32>(kGridWidth);
    constexpr wope::i32 kH = static_cast<wope::i32>(kGridHeight);

    std::vector<wope::i32> edt_v(static_cast<wope::usize>(std::max(kW, kH)), 0);
    std::vector<wope::f32> edt_z(static_cast<wope::usize>(std::max(kW, kH) + 1), 0.0F);
    std::vector<wope::f32> col_in(static_cast<wope::usize>(kH), 0.0F);
    std::vector<wope::f32> col_out(static_cast<wope::usize>(kH), 0.0F);
    std::vector<wope::f32> tmp(total_cells, 0.0F);

    auto edt_1d = [&](const wope::f32* f, wope::f32* out, wope::i32 len) noexcept {
        wope::i32 k = 0;
        edt_v[0] = 0;
        edt_z[0] = -kZInf;
        edt_z[1] = kZInf;
        for (wope::i32 q = 1; q < len; ++q) {
            const wope::f32 fq = f[q] + static_cast<wope::f32>(q * q);
            while (true) {
                const wope::i32 vk = edt_v[static_cast<wope::usize>(k)];
                const wope::f32 fvk = f[vk] + static_cast<wope::f32>(vk * vk);
                const wope::f32 s = (fq - fvk) / static_cast<wope::f32>(2 * (q - vk));
                if (s <= edt_z[static_cast<wope::usize>(k)]) {
                    --k;
                    if (k < 0) {
                        k = 0;
                        edt_v[0] = q;
                        edt_z[0] = -kZInf;
                        edt_z[1] = kZInf;
                        break;
                    }
                } else {
                    ++k;
                    edt_v[static_cast<wope::usize>(k)] = q;
                    edt_z[static_cast<wope::usize>(k)] = s;
                    edt_z[static_cast<wope::usize>(k + 1)] = kZInf;
                    break;
                }
            }
        }
        k = 0;
        for (wope::i32 q = 0; q < len; ++q) {
            const wope::f32 qf = static_cast<wope::f32>(q);
            while (edt_z[static_cast<wope::usize>(k + 1)] < qf) {
                ++k;
            }
            const wope::i32 vk = edt_v[static_cast<wope::usize>(k)];
            const wope::f32 dq = qf - static_cast<wope::f32>(vk);
            out[q] = dq * dq + f[vk];
        }
    };

    auto compute_edt_2d = [&](std::vector<wope::f32>& field) {
        for (wope::i32 x = 0; x < kW; ++x) {
            for (wope::i32 y = 0; y < kH; ++y) {
                col_in[static_cast<wope::usize>(y)] =
                    field[static_cast<wope::usize>(y) * kGridWidth + static_cast<wope::usize>(x)];
            }
            edt_1d(col_in.data(), col_out.data(), kH);
            for (wope::i32 y = 0; y < kH; ++y) {
                tmp[static_cast<wope::usize>(y) * kGridWidth + static_cast<wope::usize>(x)] =
                    col_out[static_cast<wope::usize>(y)];
            }
        }
        for (wope::i32 y = 0; y < kH; ++y) {
            const wope::usize row = static_cast<wope::usize>(y) * kGridWidth;
            edt_1d(&tmp[row], &field[row], kW);
        }
    };

    std::vector<wope::f32> dist_in_sq(total_cells, kEdtInf);
    std::vector<wope::f32> dist_out_sq(total_cells, kEdtInf);
    for (wope::usize idx = 0U; idx < total_cells; ++idx) {
        if (std::abs(best_signed[idx]) < track.corridor_half_width) {
            dist_out_sq[idx] = 0.0F;
        } else {
            dist_in_sq[idx] = 0.0F;
        }
    }
    compute_edt_2d(dist_in_sq);
    compute_edt_2d(dist_out_sq);

    track.barrier_sdf_q.resize(total_cells);
    for (wope::usize idx = 0U; idx < total_cells; ++idx) {
        const bool inside = std::abs(best_signed[idx]) < track.corridor_half_width;
        const wope::f32 sdf = inside ? ((std::sqrt(dist_in_sq[idx]) - 0.5F) * cell_f)
                                     : -((std::sqrt(dist_out_sq[idx]) - 0.5F) * cell_f);
        const wope::f32 clamped_q =
            std::clamp(sdf * 16.0F, static_cast<wope::f32>(INT16_MIN),
                       static_cast<wope::f32>(INT16_MAX));
        track.barrier_sdf_q[idx] = static_cast<wope::i16>(std::lround(clamped_q));
    }
}

void build_track_props(TrackData& track) {
    track.props.clear();
    const wope::f32 safe_clear = track.corridor_half_width + 20.0F;
    const TrackTheme theme = track.palette.theme;

    auto is_clear = [&](wope::Vec2 center, wope::f32 radius, bool allow_off_land = false) -> bool {
        if (center.x - radius < 12.0F ||
            center.x + radius > static_cast<wope::f32>(kTrackWidth) - 12.0F ||
            center.y - radius < 12.0F ||
            center.y + radius > static_cast<wope::f32>(kTrackHeight) - 12.0F) {
            return false;
        }
        if (theme == TrackTheme::Islands && !allow_off_land &&
            track.land_signed_distance(center) > -radius - 6.0F) {
            return false;
        }
        if (theme == TrackTheme::Beach && !allow_off_land &&
            track.land_signed_distance(center) > -radius - 4.0F) {
            return false;
        }
        if ((theme == TrackTheme::Volcano || theme == TrackTheme::Park ||
             theme == TrackTheme::Desert || theme == TrackTheme::Forest) &&
            !allow_off_land && !track.feature_zones.empty() &&
            track.feature_signed_distance(center) < radius + 6.0F) {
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
    const wope::Vec2 pit_pos = s0.pos - s0.normal * (track.corridor_half_width + 34.0F);
    if (is_clear(pit_pos, 12.0F, theme == TrackTheme::Clouds || theme == TrackTheme::Galaxy)) {
        track.props.push_back(TrackProp{
            .pos = pit_pos,
            .size = {96.0F, 24.0F},
            .kind = kPropPitGarage,
            .variant = 0U,
        });
    }

    const SplineSample sg = track.sample_at_distance(16.0F);
    const wope::Vec2 stand_pos = sg.pos + sg.normal * (track.corridor_half_width + 34.0F);
    if (is_clear(stand_pos, 12.0F, theme == TrackTheme::Clouds || theme == TrackTheme::Galaxy)) {
        track.props.push_back(TrackProp{
            .pos = stand_pos,
            .size = {84.0F, 24.0F},
            .kind = kPropGrandstand,
            .variant = 0U,
        });
    }

    // Secondary grandstands along scenic sections.
    for (wope::u32 idx = 0U; idx < 3U; ++idx) {
        const wope::f32 dist = track.total_length * (0.30F + 0.24F * static_cast<wope::f32>(idx));
        const SplineSample smp = track.sample_at_distance(dist);
        if (smp.is_bridge) {
            continue;
        }
        const wope::f32 side = (idx % 2U == 0U) ? 1.0F : -1.0F;
        const wope::Vec2 p = smp.pos + smp.normal * (side * (track.corridor_half_width + 34.0F));
        if (is_clear(p, 12.0F, theme == TrackTheme::Clouds || theme == TrackTheme::Galaxy)) {
            track.props.push_back(TrackProp{
                .pos = p,
                .size = {52.0F, 22.0F},
                .kind = kPropGrandstand,
                .variant = static_cast<wope::u8>(idx),
            });
        }
    }

    // Bridge entrance/exit tower pylons on Bridge Islands.
    if (theme == TrackTheme::Islands && !track.samples.empty()) {
        const wope::usize n = track.samples.size();
        for (wope::usize i = 0U; i < n; ++i) {
            const auto& a = track.samples[i];
            const auto& b = track.samples[(i + 1U) % n];
            if (a.is_bridge != b.is_bridge) {
                const wope::Vec2 mid = wope::lerp(a.pos, b.pos, 0.5F);
                const wope::f32 off = track.corridor_half_width + 11.0F;
                for (wope::f32 side : {-1.0F, 1.0F}) {
                    const wope::Vec2 pp = mid + a.normal * (side * off);
                    if (pp.x > 14.0F && pp.x < static_cast<wope::f32>(kTrackWidth) - 14.0F &&
                        pp.y > 14.0F && pp.y < static_cast<wope::f32>(kTrackHeight) - 14.0F) {
                        track.props.push_back(TrackProp{
                            .pos = pp,
                            .size = {14.0F, 14.0F},
                            .kind = kPropBridgePylon,
                            .variant = static_cast<wope::u8>(a.is_bridge ? 1U : 0U),
                        });
                    }
                }
            }
        }
    }

    wope::DeterministicRng rng{0x9E3779B9ULL + static_cast<wope::u64>(track.id) * 1337ULL};

    // Theme-specific landmark buildings / mesas / towers / peaks / planets.
    if (theme == TrackTheme::City) {
        // Urban skyscrapers & waterfront apartment towers on Monaco City quay.
        for (wope::u32 i = 0U; i < 65U; ++i) {
            const wope::f32 px = 36.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 72.0F);
            const wope::f32 py = 36.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 72.0F);
            const TrackQueryResult q = track.sample_at({px, py});
            if (std::abs(q.signed_offset) > track.corridor_half_width + 20.0F) {
                continue;  // Keep skyscrapers on the stone quay, not in open harbor water.
            }
            const wope::f32 w = 22.0F + rng.next_unit_f32() * 18.0F;
            const wope::f32 h = 18.0F + rng.next_unit_f32() * 16.0F;
            if (is_clear({px, py}, std::max(w, h) * 0.55F, true)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {w, h},
                    .kind = kPropBuilding,
                    .variant = static_cast<wope::u8>(i % 4U),
                });
            }
        }
        // Plus inner city-block skyscrapers inside the circuit loop!
        for (wope::u32 i = 0U; i < 45U; ++i) {
            const wope::f32 px = 220.0F + rng.next_unit_f32() * 560.0F;
            const wope::f32 py = 200.0F + rng.next_unit_f32() * 340.0F;
            const wope::f32 w = 26.0F + rng.next_unit_f32() * 20.0F;
            const wope::f32 h = 20.0F + rng.next_unit_f32() * 18.0F;
            if (is_clear({px, py}, std::max(w, h) * 0.6F, true)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {w, h},
                    .kind = kPropBuilding,
                    .variant = static_cast<wope::u8>(i % 4U),
                });
            }
        }
    } else if (theme == TrackTheme::Village) {
        // Charming cottages, barns, and windmills.
        for (wope::u32 i = 0U; i < 48U; ++i) {
            const wope::f32 px = 38.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 76.0F);
            const wope::f32 py = 38.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 76.0F);
            const bool is_mill = (i % 7U == 0U);
            const wope::f32 w = is_mill ? 22.0F : (20.0F + rng.next_unit_f32() * 14.0F);
            const wope::f32 h = is_mill ? 22.0F : (14.0F + rng.next_unit_f32() * 10.0F);
            if (is_clear({px, py}, std::max(w, h) * 0.65F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {w, h},
                    .kind = is_mill ? kPropScenic : kPropBuilding,
                    .variant = static_cast<wope::u8>(i % 3U),
                });
            }
        }
    } else if (theme == TrackTheme::Beach) {
        // Colorful striped beach umbrellas, beach huts, and surfboards.
        for (wope::u32 i = 0U; i < 110U; ++i) {
            const wope::f32 px = 36.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 72.0F);
            const wope::f32 py = 36.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 72.0F);
            const bool is_hut = (i % 6U == 0U);
            const wope::f32 sz = is_hut ? 24.0F : (12.0F + rng.next_unit_f32() * 6.0F);
            if (is_clear({px, py}, sz * 0.65F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = is_hut ? kPropBuilding : kPropScenic,
                    .variant = static_cast<wope::u8>(i % 4U),
                });
            }
        }
    } else if (theme == TrackTheme::Desert) {
        // Red sandstone mesas & rock outcrops.
        for (wope::u32 i = 0U; i < 40U; ++i) {
            const wope::f32 px = 42.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 84.0F);
            const wope::f32 py = 42.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 84.0F);
            const wope::f32 w = 24.0F + rng.next_unit_f32() * 22.0F;
            const wope::f32 h = 18.0F + rng.next_unit_f32() * 18.0F;
            if (is_clear({px, py}, std::max(w, h) * 0.6F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {w, h},
                    .kind = (i % 3U == 0U) ? kPropScenic : kPropBuilding,
                    .variant = static_cast<wope::u8>(i % 3U),
                });
            }
        }
    } else if (theme == TrackTheme::Islands) {
        // Central lagoon scenic islet lighthouse + tiki huts on the 4 islands!
        if (is_clear({505.0F, 390.0F}, 16.0F, true)) {
            track.props.push_back(TrackProp{
                .pos = {505.0F, 390.0F},
                .size = {20.0F, 20.0F},
                .kind = kPropScenic,
                .variant = 0U,
            });
        }
        for (wope::u32 i = 0U; i < 64U; ++i) {
            const wope::f32 px = 28.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 56.0F);
            const wope::f32 py = 28.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 56.0F);
            const wope::f32 sz = 14.0F;
            if (is_clear({px, py}, sz * 0.55F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = (i % 3U == 0U) ? kPropBuilding : kPropTree,
                    .variant = static_cast<wope::u8>(i % 3U),
                });
            }
        }
    } else if (theme == TrackTheme::Mountains) {
        // Jagged snow-capped mountain crags & alpine chalets.
        for (wope::u32 i = 0U; i < 46U; ++i) {
            const wope::f32 px = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 80.0F);
            const wope::f32 py = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 80.0F);
            const wope::f32 sz = 22.0F + rng.next_unit_f32() * 18.0F;
            if (is_clear({px, py}, sz * 0.62F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = (i % 5U == 0U) ? kPropScenic : kPropBuilding,
                    .variant = static_cast<wope::u8>(i % 3U),
                });
            }
        }
    } else if (theme == TrackTheme::Volcano) {
        // Obsidian rock spires & glowing volcanic magma vents.
        for (wope::u32 i = 0U; i < 90U; ++i) {
            const wope::f32 px = 34.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 68.0F);
            const wope::f32 py = 34.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 68.0F);
            const wope::f32 sz = 16.0F + rng.next_unit_f32() * 14.0F;
            if (is_clear({px, py}, sz * 0.55F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = (i % 2U == 0U) ? kPropScenic : kPropBuilding,
                    .variant = static_cast<wope::u8>(i % 3U),
                });
            }
        }
    } else if (theme == TrackTheme::Clouds) {
        // Fluffy sunlit cumulus cloud puffs & golden sky-temple pillars.
        for (wope::u32 i = 0U; i < 96U; ++i) {
            const wope::f32 px = 38.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 76.0F);
            const wope::f32 py = 38.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 76.0F);
            const bool is_temple = (i % 4U == 0U);
            const wope::f32 w = is_temple ? 18.0F : (28.0F + rng.next_unit_f32() * 20.0F);
            const wope::f32 h = is_temple ? 18.0F : (20.0F + rng.next_unit_f32() * 14.0F);
            if (is_clear({px, py}, std::max(w, h) * 0.50F, true)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {w, h},
                    .kind = is_temple ? kPropScenic : kPropBuilding,
                    .variant = static_cast<wope::u8>(i % 4U),
                });
            }
        }
    } else if (theme == TrackTheme::Galaxy) {
        // Guaranteed showcase ringed planets in the open NE void, SE orbital bowl, & inner clearing!
        const std::array<std::pair<wope::Vec2, wope::u8>, 5> showcase_planets = {{
            {{860.0F, 125.0F}, 0U},
            {{720.0F, 485.0F}, 2U},
            {{740.0F, 90.0F}, 1U},
            {{435.0F, 535.0F}, 4U},
            {{285.0F, 265.0F}, 3U},
        }};
        for (const auto& [ppos, pvar] : showcase_planets) {
            const wope::f32 sz = (pvar % 2U == 0U) ? 38.0F : 28.0F;
            if (is_clear(ppos, sz * 0.45F, true)) {
                track.props.push_back(TrackProp{
                    .pos = ppos,
                    .size = {sz, sz},
                    .kind = kPropBuilding,
                    .variant = pvar,
                });
            }
        }
        for (wope::u32 i = 0U; i < 84U; ++i) {
            const wope::f32 px = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 80.0F);
            const wope::f32 py = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 80.0F);
            const bool is_planet = (i < 18U);
            const wope::f32 sz = is_planet ? (26.0F + rng.next_unit_f32() * 14.0F)
                                           : (12.0F + rng.next_unit_f32() * 9.0F);
            if (is_clear({px, py}, sz * 0.55F, true)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = is_planet ? kPropBuilding : kPropScenic,
                    .variant = static_cast<wope::u8>(i % 5U),
                });
            }
        }
    } else if (theme == TrackTheme::Park) {
        // Ornate park fountains & flowerbeds scattered around Monza Park.
        for (wope::u32 i = 0U; i < 20U; ++i) {
            const wope::f32 px = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 80.0F);
            const wope::f32 py = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 80.0F);
            const wope::f32 sz = 16.0F + rng.next_unit_f32() * 8.0F;
            if (is_clear({px, py}, sz * 0.65F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = kPropScenic,
                    .variant = static_cast<wope::u8>(i % 3U),
                });
            }
        }
    } else if (theme == TrackTheme::Forest) {
        // Mossy forest boulders & fallen logs.
        for (wope::u32 i = 0U; i < 24U; ++i) {
            const wope::f32 px = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 80.0F);
            const wope::f32 py = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 80.0F);
            const wope::f32 sz = 13.0F + rng.next_unit_f32() * 8.0F;
            if (is_clear({px, py}, sz * 0.65F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = kPropScenic,
                    .variant = static_cast<wope::u8>(i % 3U),
                });
            }
        }
    } else if (theme == TrackTheme::Arctic) {
        // Glacial ice-crystal formations & snow igloos.
        for (wope::u32 i = 0U; i < 18U; ++i) {
            const wope::f32 px = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 80.0F);
            const wope::f32 py = 40.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 80.0F);
            const wope::f32 sz = 15.0F + rng.next_unit_f32() * 8.0F;
            if (is_clear({px, py}, sz * 0.65F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = kPropScenic,
                    .variant = static_cast<wope::u8>(i % 2U),
                });
            }
        }
    }

    // Scatter deterministic trees / palms / cacti / alpine pines on vegetated themes.
    const bool has_trees = (theme == TrackTheme::Park || theme == TrackTheme::Forest ||
                            theme == TrackTheme::Arctic || theme == TrackTheme::Beach ||
                            theme == TrackTheme::Village || theme == TrackTheme::Desert ||
                            theme == TrackTheme::Islands || theme == TrackTheme::Mountains);
    if (has_trees) {
        const wope::u32 tree_attempts =
            (theme == TrackTheme::Forest)
                ? 260U
                : ((theme == TrackTheme::Desert || theme == TrackTheme::Beach) ? 110U : 160U);
        for (wope::u32 i = 0U; i < tree_attempts; ++i) {
            const wope::f32 px = 28.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackWidth) - 56.0F);
            const wope::f32 py = 28.0F + rng.next_unit_f32() * (static_cast<wope::f32>(kTrackHeight) - 56.0F);
            const wope::f32 sz = (theme == TrackTheme::Desert)
                                     ? (10.0F + rng.next_unit_f32() * 6.0F)
                                     : (12.0F + rng.next_unit_f32() * 8.0F);
            if (is_clear(wope::Vec2{px, py}, sz * 0.65F)) {
                track.props.push_back(TrackProp{
                    .pos = {px, py},
                    .size = {sz, sz},
                    .kind = kPropTree,
                    .variant = static_cast<wope::u8>(i % 3U),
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
        const wope::f32 frac =
            0.08F + (static_cast<wope::f32>(i) / static_cast<wope::f32>(num_spots)) * 0.84F;
        const wope::f32 s = frac * track.total_length;
        const SplineSample smp = track.sample_at_distance(s);
        const wope::f32 side = (i % 2U == 0U) ? 1.0F : -1.0F;
        const wope::f32 edge_band = track.road_half_width + 1.5F + rng.next_unit_f32() * 9.5F;
        const wope::f32 max_safe =
            std::max(track.road_half_width + 2.0F, track.corridor_half_width - 6.0F);
        const wope::f32 off = std::min(edge_band, max_safe) * side;
        const wope::Vec2 pos = smp.pos + smp.normal * off;

        wope::u8 kind = static_cast<wope::u8>(i % 4U);
        if (edge_band < track.road_half_width + 4.5F || smp.is_bridge) {
            // Keep tight kerb edge and bridge shoulders to light cones and foam bollards.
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
    const std::array<wope::Color, 6> space_suits = {{
        {232U, 238U, 248U, 255U},
        {76U, 214U, 246U, 255U},
        {214U, 102U, 248U, 255U},
        {248U, 188U, 54U, 255U},
        {94U, 236U, 156U, 255U},
        {244U, 92U, 136U, 255U},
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

    const bool is_winter =
        track.palette.is_ice_track || track.palette.theme == TrackTheme::Mountains;
    const bool is_space = (track.palette.theme == TrackTheme::Galaxy);
    const auto& outfits = is_space ? space_suits : (is_winter ? winter_parkas : summer_shirts);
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
            if (p0.x < 16.0F || p0.x > max_x || p0.y < 16.0F || p0.y > max_y || p1.x < 16.0F ||
                p1.x > max_x || p1.y < 16.0F || p1.y > max_y) {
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
                .head_color = is_space
                                  ? wope::Color{174U, 232U, 255U, 255U}
                                  : skin_tones[rng.next_range(static_cast<wope::u32>(skin_tones.size()))],
                .accent_color = accents[rng.next_range(static_cast<wope::u32>(accents.size()))],
                .phase = rng.next_unit_f32() * kTwoPi,
                .has_flag = (idx % 5U == 0U),
                .winter_gear = static_cast<wope::u8>(is_winter ? 1U : 0U),
            });
        }
    }
}

}  // namespace

wope::f32 TrackData::land_signed_distance(wope::Vec2 world_pos) const noexcept {
    return evaluate_zones_sdf(land_zones, world_pos);
}

wope::f32 TrackData::feature_signed_distance(wope::Vec2 world_pos) const noexcept {
    return evaluate_zones_sdf(feature_zones, world_pos);
}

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
        .on_bridge = (cell.flags & kTrackCellBridge) != 0U,
    };
}

BarrierQueryResult TrackData::sample_barrier(wope::Vec2 world_pos) const noexcept {
    if (barrier_sdf_q.size() != static_cast<wope::usize>(kGridWidth) * kGridHeight) {
        const TrackQueryResult q = sample_at(world_pos);
        const wope::f32 sign = q.signed_offset >= 0.0F ? 1.0F : -1.0F;
        return BarrierQueryResult{
            .signed_distance = q.corridor_half_width - std::abs(q.signed_offset),
            .inward_normal = q.normal * (-sign),
        };
    }

    constexpr wope::f32 kCellF = static_cast<wope::f32>(kGridCellSize);
    constexpr wope::f32 kMaxX = static_cast<wope::f32>(kGridWidth - 2U);
    constexpr wope::f32 kMaxY = static_cast<wope::f32>(kGridHeight - 2U);

    auto eval_sdf = [&](wope::Vec2 p) noexcept -> wope::f32 {
        const wope::f32 fx = std::clamp(p.x / kCellF - 0.5F, 0.0F, kMaxX);
        const wope::f32 fy = std::clamp(p.y / kCellF - 0.5F, 0.0F, kMaxY);
        const wope::usize x0 = static_cast<wope::usize>(fx);
        const wope::usize y0 = static_cast<wope::usize>(fy);
        const wope::f32 tx = fx - static_cast<wope::f32>(x0);
        const wope::f32 ty = fy - static_cast<wope::f32>(y0);

        const wope::usize row0 = y0 * static_cast<wope::usize>(kGridWidth);
        const wope::usize row1 = (y0 + 1U) * static_cast<wope::usize>(kGridWidth);
        const wope::f32 s00 = static_cast<wope::f32>(barrier_sdf_q[row0 + x0]) / 16.0F;
        const wope::f32 s10 = static_cast<wope::f32>(barrier_sdf_q[row0 + x0 + 1U]) / 16.0F;
        const wope::f32 s01 = static_cast<wope::f32>(barrier_sdf_q[row1 + x0]) / 16.0F;
        const wope::f32 s11 = static_cast<wope::f32>(barrier_sdf_q[row1 + x0 + 1U]) / 16.0F;

        const wope::f32 top = s00 + tx * (s10 - s00);
        const wope::f32 bot = s01 + tx * (s11 - s01);
        return top + ty * (bot - top);
    };

    const wope::f32 sdf = eval_sdf(world_pos);
    const wope::f32 gx = eval_sdf({world_pos.x + kCellF, world_pos.y}) -
                         eval_sdf({world_pos.x - kCellF, world_pos.y});
    const wope::f32 gy = eval_sdf({world_pos.x, world_pos.y + kCellF}) -
                         eval_sdf({world_pos.x, world_pos.y - kCellF});
    const wope::f32 glen = std::sqrt(gx * gx + gy * gy);

    wope::Vec2 inward_n{0.0F, 0.0F};
    if (glen > 1.0e-4F) {
        inward_n = {gx / glen, gy / glen};
    } else {
        const TrackQueryResult q = sample_at(world_pos);
        const wope::f32 sign = q.signed_offset >= 0.0F ? 1.0F : -1.0F;
        inward_n = q.normal * (-sign);
    }

    return BarrierQueryResult{
        .signed_distance = sdf,
        .inward_normal = inward_n,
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
        .is_bridge = (t < 0.5F) ? a.is_bridge : b.is_bridge,
    };
}

TrackData build_track(CircuitId id) {
    TrackData track{};
    track.id = id;
    track.cup = cup_of_circuit(id);
    std::vector<wope::Vec2> control_points{};

    switch (id) {
        // =========================================================================
        // CUP 1: CLASSIC CUP (Park, City, Forest, Arctic)
        // =========================================================================
        case CircuitId::Monza:
            track.name = "MONZA ROYAL PARK";
            track.short_name = "MONZA";
            track.subtitle = "LUSH PARK STRAIGHTS AND PARABOLICA";
            track.road_half_width = 34.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 10.0F;
            track.corridor_half_width = 52.0F;
            track.palette = TrackPalette{
                .turf_a = {58U, 132U, 60U, 255U},
                .turf_b = {48U, 114U, 50U, 255U},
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
                .water_a = {40U, 146U, 184U, 255U},
                .water_b = {56U, 166U, 202U, 255U},
                .accent_a = {214U, 198U, 158U, 255U},
                .accent_b = {184U, 168U, 132U, 255U},
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Park,
            };
            // Ornamental royal park ponds in the lush infield.
            track.feature_zones = {
                {{410.0F, 365.0F}, 76.0F, 52.0F, 0.4F},
                {{615.0F, 480.0F}, 58.0F, 42.0F, 2.1F},
            };
            control_points = {
                {300.0F, 135.0F}, {520.0F, 135.0F}, {760.0F, 135.0F}, {885.0F, 190.0F},
                {870.0F, 325.0F}, {745.0F, 390.0F}, {850.0F, 495.0F}, {845.0F, 625.0F},
                {660.0F, 665.0F}, {420.0F, 645.0F}, {215.0F, 620.0F}, {130.0F, 500.0F},
                {165.0F, 360.0F}, {145.0F, 225.0F},
            };
            break;

        case CircuitId::Monaco:
            track.name = "MONACO HARBOR CITY";
            track.short_name = "MONACO";
            track.subtitle = "TIGHT CITY STREETS AND HARBOR QUAY";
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
                .accent_a = {196U, 206U, 218U, 255U},
                .accent_b = {84U, 96U, 112U, 255U},
                .has_water_backdrop = true,
                .is_ice_track = false,
                .theme = TrackTheme::City,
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
            track.name = "SUZUKA DEEP FOREST";
            track.short_name = "SUZUKA";
            track.subtitle = "WOODLAND ESSES AND PINE CANOPY";
            track.road_half_width = 32.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 9.0F;
            track.corridor_half_width = 49.0F;
            track.palette = TrackPalette{
                .turf_a = {34U, 96U, 58U, 255U},
                .turf_b = {26U, 78U, 46U, 255U},
                .gravel_a = {174U, 146U, 102U, 255U},
                .gravel_b = {152U, 124U, 82U, 255U},
                .asphalt_a = {54U, 58U, 64U, 255U},
                .asphalt_b = {46U, 50U, 56U, 255U},
                .groove = {38U, 41U, 46U, 255U},
                .line_white = {234U, 238U, 240U, 255U},
                .kerb_a = {206U, 42U, 36U, 255U},
                .kerb_b = {236U, 238U, 232U, 255U},
                .barrier_a = {154U, 104U, 56U, 255U},
                .barrier_b = {228U, 198U, 124U, 255U},
                .water_a = {26U, 114U, 134U, 255U},
                .water_b = {40U, 136U, 156U, 255U},
                .accent_a = {196U, 124U, 44U, 255U},
                .accent_b = {74U, 138U, 58U, 255U},
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Forest,
            };
            // Quiet woodland stream pond inside the forest clearing.
            track.feature_zones = {
                {{520.0F, 355.0F}, 72.0F, 44.0F, 1.3F},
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
                .accent_a = {244U, 252U, 255U, 255U},
                .accent_b = {142U, 198U, 236U, 255U},
                .has_water_backdrop = false,
                .is_ice_track = true,
                .theme = TrackTheme::Arctic,
            };
            control_points = {
                {270.0F, 132.0F}, {520.0F, 132.0F}, {770.0F, 132.0F},
                {890.0F, 190.0F}, {885.0F, 330.0F}, {735.0F, 375.0F},
                {865.0F, 485.0F}, {850.0F, 635.0F}, {655.0F, 655.0F},
                {515.0F, 535.0F}, {365.0F, 645.0F}, {175.0F, 615.0F},
                {130.0F, 470.0F}, {255.0F, 365.0F}, {140.0F, 245.0F},
            };
            break;

        // =========================================================================
        // CUP 2: HORIZON CUP (Beach, Village, Desert, Islands with Bridges)
        // =========================================================================
        case CircuitId::Beach:
            track.name = "CORAL BAY BEACH";
            track.short_name = "CORAL";
            track.subtitle = "GOLDEN SAND DUNES AND TURQUOISE SURF";
            track.road_half_width = 33.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 10.0F;
            track.corridor_half_width = 50.0F;
            track.palette = TrackPalette{
                .turf_a = {236U, 210U, 146U, 255U},
                .turf_b = {222U, 192U, 126U, 255U},
                .gravel_a = {244U, 224U, 166U, 255U},
                .gravel_b = {216U, 186U, 124U, 255U},
                .asphalt_a = {70U, 74U, 82U, 255U},
                .asphalt_b = {62U, 66U, 74U, 255U},
                .groove = {52U, 56U, 62U, 255U},
                .line_white = {246U, 248U, 244U, 255U},
                .kerb_a = {244U, 102U, 78U, 255U},
                .kerb_b = {252U, 244U, 222U, 255U},
                .barrier_a = {42U, 188U, 194U, 255U},
                .barrier_b = {252U, 244U, 226U, 255U},
                .water_a = {28U, 168U, 198U, 255U},
                .water_b = {44U, 196U, 218U, 255U},
                .accent_a = {234U, 248U, 250U, 255U},
                .accent_b = {68U, 212U, 214U, 255U},
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Beach,
            };
            // Sweeping C-crescent sandy peninsula curving around a wide open turquoise bay in the SE.
            track.land_zones = {
                {{520.0F, 210.0F}, 435.0F, 155.0F, 0.5F},  // Northern sandspit cape
                {{270.0F, 420.0F}, 220.0F, 290.0F, 1.9F},  // Western sandy beach spine
                {{360.0F, 595.0F}, 255.0F, 125.0F, 3.4F},  // Southern headland cape
            };
            control_points = {
                {220.0F, 132.0F}, {445.0F, 132.0F}, {680.0F, 128.0F}, {865.0F, 145.0F},
                {900.0F, 245.0F}, {755.0F, 295.0F}, {565.0F, 320.0F}, {420.0F, 415.0F},
                {415.0F, 535.0F}, {535.0F, 625.0F}, {415.0F, 670.0F}, {215.0F, 652.0F},
                {128.0F, 545.0F}, {132.0F, 360.0F}, {138.0F, 210.0F},
            };
            break;

        case CircuitId::Village:
            track.name = "VALLEY VILLAGE";
            track.short_name = "VALLEY";
            track.subtitle = "COTTAGES, WHEAT FIELDS AND COBBLES";
            track.road_half_width = 32.5F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 9.0F;
            track.corridor_half_width = 49.5F;
            track.palette = TrackPalette{
                .turf_a = {86U, 142U, 64U, 255U},
                .turf_b = {72U, 124U, 52U, 255U},
                .gravel_a = {182U, 168U, 144U, 255U},
                .gravel_b = {156U, 142U, 120U, 255U},
                .asphalt_a = {84U, 82U, 80U, 255U},
                .asphalt_b = {72U, 70U, 68U, 255U},
                .groove = {62U, 60U, 58U, 255U},
                .line_white = {240U, 236U, 224U, 255U},
                .kerb_a = {196U, 76U, 52U, 255U},
                .kerb_b = {238U, 228U, 206U, 255U},
                .barrier_a = {166U, 114U, 64U, 255U},
                .barrier_b = {236U, 228U, 210U, 255U},
                .water_a = {48U, 136U, 168U, 255U},
                .water_b = {62U, 154U, 186U, 255U},
                .accent_a = {216U, 182U, 84U, 255U},
                .accent_b = {192U, 156U, 64U, 255U},
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Village,
            };
            // Asymmetric L-boot countryside circuit with a westbound bottom straight and open NE farmland.
            control_points = {
                {765.0F, 646.0F}, {520.0F, 646.0F}, {265.0F, 646.0F}, {135.0F, 570.0F},
                {128.0F, 390.0F}, {132.0F, 210.0F}, {215.0F, 122.0F}, {380.0F, 135.0F},
                {445.0F, 245.0F}, {365.0F, 355.0F}, {485.0F, 425.0F}, {680.0F, 395.0F},
                {860.0F, 435.0F}, {895.0F, 555.0F},
            };
            break;

        case CircuitId::Desert:
            track.name = "SAHARA CANYON DESERT";
            track.short_name = "SAHARA";
            track.subtitle = "RED SANDSTONE MESAS AND OASIS HAIRPIN";
            track.road_half_width = 34.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 10.0F;
            track.corridor_half_width = 52.0F;
            track.palette = TrackPalette{
                .turf_a = {220U, 166U, 96U, 255U},
                .turf_b = {198U, 142U, 76U, 255U},
                .gravel_a = {232U, 184U, 114U, 255U},
                .gravel_b = {206U, 154U, 88U, 255U},
                .asphalt_a = {76U, 68U, 64U, 255U},
                .asphalt_b = {66U, 58U, 54U, 255U},
                .groove = {56U, 49U, 46U, 255U},
                .line_white = {248U, 236U, 206U, 255U},
                .kerb_a = {202U, 78U, 42U, 255U},
                .kerb_b = {246U, 228U, 188U, 255U},
                .barrier_a = {196U, 86U, 46U, 255U},
                .barrier_b = {244U, 222U, 178U, 255U},
                .water_a = {32U, 158U, 178U, 255U},
                .water_b = {48U, 184U, 200U, 255U},
                .accent_a = {172U, 88U, 52U, 255U},
                .accent_b = {136U, 64U, 38U, 255U},
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Desert,
            };
            // Shimmering desert oases inside the pyramid triangle and outer SE dunes.
            track.feature_zones = {
                {{512.0F, 315.0F}, 76.0F, 48.0F, 1.1F},
                {{840.0F, 585.0F}, 64.0F, 44.0F, 2.8F},
            };
            // Crisp inverted triangle / pyramid desert speedway meeting at a southern oasis hairpin.
            control_points = {
                {215.0F, 132.0F}, {515.0F, 132.0F}, {805.0F, 132.0F}, {898.0F, 205.0F},
                {805.0F, 330.0F}, {665.0F, 430.0F}, {610.0F, 565.0F}, {512.0F, 660.0F},
                {395.0F, 575.0F}, {350.0F, 435.0F}, {205.0F, 365.0F}, {128.0F, 240.0F},
            };
            break;

        case CircuitId::Islands:
            track.name = "ARCHIPELAGO ISLANDS";
            track.short_name = "ISLANDS";
            track.subtitle = "FOUR TROPICAL ISLANDS LINKED BY BRIDGES";
            track.road_half_width = 33.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 9.0F;
            track.corridor_half_width = 50.0F;
            track.palette = TrackPalette{
                .turf_a = {62U, 148U, 74U, 255U},
                .turf_b = {50U, 128U, 62U, 255U},
                .gravel_a = {234U, 210U, 148U, 255U},
                .gravel_b = {212U, 186U, 124U, 255U},
                .asphalt_a = {62U, 66U, 74U, 255U},
                .asphalt_b = {54U, 58U, 66U, 255U},
                .groove = {44U, 48U, 56U, 255U},
                .line_white = {244U, 246U, 242U, 255U},
                .kerb_a = {242U, 166U, 42U, 255U},
                .kerb_b = {246U, 246U, 242U, 255U},
                .barrier_a = {206U, 56U, 44U, 255U},
                .barrier_b = {242U, 244U, 246U, 255U},
                .water_a = {20U, 126U, 174U, 255U},
                .water_b = {32U, 152U, 198U, 255U},
                .accent_a = {164U, 114U, 68U, 255U},  // Timber bridge deck planks
                .accent_b = {128U, 86U, 48U, 255U},   // Bridge plank seam/shadow
                .has_water_backdrop = true,
                .is_ice_track = false,
                .theme = TrackTheme::Islands,
            };
            // Four asymmetric diagonal islands separated by long open-ocean bridge crossings.
            track.land_zones = {
                {{310.0F, 148.0F}, 205.0F, 82.0F, 0.3F},   // NW Start Island
                {{825.0F, 245.0F}, 135.0F, 128.0F, 1.7F},  // NE Cliff Atoll
                {{725.0F, 595.0F}, 178.0F, 92.0F, 3.1F},   // SE Coral Reef
                {{205.0F, 535.0F}, 145.0F, 138.0F, 4.6F},  // SW Cove Island
            };
            // Central coral islet in the open heart of the lagoon for the lighthouse.
            track.feature_zones = {
                {{505.0F, 390.0F}, 48.0F, 36.0F, 2.5F},
            };
            control_points = {
                {185.0F, 136.0F}, {345.0F, 136.0F}, {485.0F, 136.0F}, {680.0F, 145.0F},
                {860.0F, 175.0F}, {895.0F, 285.0F}, {780.0F, 345.0F}, {845.0F, 495.0F},
                {825.0F, 635.0F}, {660.0F, 645.0F}, {515.0F, 565.0F}, {345.0F, 645.0F},
                {155.0F, 610.0F}, {132.0F, 470.0F}, {245.0F, 405.0F}, {140.0F, 255.0F},
            };
            break;

        // =========================================================================
        // CUP 3: EXTREME CUP (Mountains, Volcano, Clouds, Galaxy)
        // =========================================================================
        case CircuitId::Mountains:
            track.name = "ALPINE MOUNTAINS";
            track.short_name = "ALPINE";
            track.subtitle = "HIGH GRANITE SWITCHBACKS AND PEAKS";
            track.road_half_width = 32.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 8.0F;
            track.corridor_half_width = 48.0F;
            track.palette = TrackPalette{
                .turf_a = {104U, 110U, 118U, 255U},
                .turf_b = {86U, 92U, 102U, 255U},
                .gravel_a = {144U, 148U, 154U, 255U},
                .gravel_b = {122U, 126U, 134U, 255U},
                .asphalt_a = {52U, 56U, 64U, 255U},
                .asphalt_b = {44U, 48U, 56U, 255U},
                .groove = {36U, 40U, 46U, 255U},
                .line_white = {246U, 224U, 94U, 255U},
                .kerb_a = {220U, 46U, 42U, 255U},
                .kerb_b = {242U, 246U, 250U, 255U},
                .barrier_a = {234U, 174U, 42U, 255U},
                .barrier_b = {48U, 54U, 64U, 255U},
                .water_a = {54U, 118U, 156U, 255U},
                .water_b = {68U, 136U, 174U, 255U},
                .accent_a = {232U, 240U, 248U, 255U},
                .accent_b = {146U, 156U, 170U, 255U},
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Mountains,
            };
            // Dramatic 4-tier E-switchback alpine pass with a sweeping west gorge climb.
            control_points = {
                {215.0F, 122.0F}, {515.0F, 122.0F}, {810.0F, 128.0F}, {900.0F, 198.0F},
                {825.0F, 286.0F}, {605.0F, 286.0F}, {395.0F, 294.0F}, {315.0F, 385.0F},
                {405.0F, 472.0F}, {625.0F, 468.0F}, {840.0F, 478.0F}, {900.0F, 570.0F},
                {805.0F, 658.0F}, {525.0F, 660.0F}, {235.0F, 656.0F}, {126.0F, 575.0F},
                {126.0F, 385.0F}, {132.0F, 200.0F},
            };
            break;

        case CircuitId::Volcano:
            track.name = "MAGMA VOLCANO";
            track.short_name = "MAGMA";
            track.subtitle = "BASALT CALDERA AND MOLTEN LAVA RIVERS";
            track.road_half_width = 32.5F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 9.0F;
            track.corridor_half_width = 49.0F;
            track.palette = TrackPalette{
                .turf_a = {54U, 42U, 42U, 255U},
                .turf_b = {40U, 30U, 32U, 255U},
                .gravel_a = {86U, 66U, 58U, 255U},
                .gravel_b = {68U, 50U, 44U, 255U},
                .asphalt_a = {46U, 44U, 48U, 255U},
                .asphalt_b = {38U, 36U, 40U, 255U},
                .groove = {30U, 28U, 32U, 255U},
                .line_white = {252U, 198U, 98U, 255U},
                .kerb_a = {252U, 112U, 28U, 255U},
                .kerb_b = {36U, 32U, 34U, 255U},
                .barrier_a = {232U, 66U, 26U, 255U},
                .barrier_b = {52U, 46U, 48U, 255U},
                .water_a = {216U, 52U, 18U, 255U},
                .water_b = {252U, 128U, 26U, 255U},
                .accent_a = {255U, 224U, 72U, 255U},  // Molten lava core
                .accent_b = {168U, 32U, 18U, 255U},   // Cooled magma crust
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Volcano,
            };
            // Huge central magma caldera lake + blazing NE and SE outer lava pools.
            track.feature_zones = {
                {{435.0F, 395.0F}, 168.0F, 128.0F, 0.9F},
                {{890.0F, 115.0F}, 105.0F, 76.0F, 2.2F},
                {{915.0F, 675.0F}, 110.0F, 78.0F, 4.1F},
            };
            // Asymmetric volcanic teardrop / comet rim pointing east toward a glowing vent hairpin.
            control_points = {
                {215.0F, 134.0F}, {440.0F, 134.0F}, {640.0F, 185.0F}, {805.0F, 275.0F},
                {902.0F, 390.0F}, {845.0F, 505.0F}, {700.0F, 520.0F}, {620.0F, 642.0F},
                {430.0F, 662.0F}, {220.0F, 635.0F}, {132.0F, 505.0F}, {128.0F, 335.0F},
                {145.0F, 195.0F},
            };
            break;

        case CircuitId::Clouds:
            track.name = "SKYWAY CLOUDS";
            track.short_name = "SKYWAY";
            track.subtitle = "FLOATING SKY TRACK ABOVE SUNLIT CLOUDS";
            track.road_half_width = 33.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 9.0F;
            track.corridor_half_width = 48.0F;
            track.palette = TrackPalette{
                .turf_a = {112U, 182U, 242U, 255U},
                .turf_b = {96U, 168U, 234U, 255U},
                .gravel_a = {228U, 236U, 250U, 255U},
                .gravel_b = {206U, 220U, 242U, 255U},
                .asphalt_a = {216U, 224U, 238U, 255U},
                .asphalt_b = {200U, 210U, 228U, 255U},
                .groove = {184U, 196U, 218U, 255U},
                .line_white = {252U, 212U, 78U, 255U},
                .kerb_a = {250U, 198U, 54U, 255U},
                .kerb_b = {252U, 252U, 255U, 255U},
                .barrier_a = {250U, 206U, 72U, 255U},
                .barrier_b = {244U, 248U, 255U, 255U},
                .water_a = {92U, 162U, 232U, 255U},
                .water_b = {118U, 188U, 246U, 255U},
                .accent_a = {252U, 252U, 255U, 255U},  // Sunlit cumulus cloud top
                .accent_b = {196U, 212U, 238U, 255U},  // Soft cloud underside
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Clouds,
            };
            // Giant Omega / rainbow cloud arch framing a deep central sky-canyon.
            control_points = {
                {325.0F, 126.0F}, {512.0F, 126.0F}, {700.0F, 126.0F}, {855.0F, 200.0F},
                {896.0F, 385.0F}, {875.0F, 585.0F}, {740.0F, 662.0F}, {625.0F, 570.0F},
                {640.0F, 415.0F}, {512.0F, 325.0F}, {384.0F, 415.0F}, {398.0F, 570.0F},
                {285.0F, 662.0F}, {148.0F, 585.0F}, {128.0F, 385.0F}, {170.0F, 200.0F},
            };
            break;

        case CircuitId::Galaxy:
            track.name = "NEBULA GALAXY";
            track.short_name = "NEBULA";
            track.subtitle = "COSMIC STARWAY AND NEON ENERGY RAILS";
            track.road_half_width = 33.0F;
            track.kerb_width = 4.0F;
            track.gravel_margin = 9.0F;
            track.corridor_half_width = 49.0F;
            track.palette = TrackPalette{
                .turf_a = {14U, 14U, 30U, 255U},
                .turf_b = {20U, 16U, 42U, 255U},
                .gravel_a = {46U, 36U, 78U, 255U},
                .gravel_b = {34U, 26U, 62U, 255U},
                .asphalt_a = {34U, 38U, 58U, 255U},
                .asphalt_b = {28U, 32U, 50U, 255U},
                .groove = {44U, 58U, 88U, 255U},
                .line_white = {68U, 232U, 255U, 255U},
                .kerb_a = {218U, 76U, 252U, 255U},
                .kerb_b = {58U, 224U, 252U, 255U},
                .barrier_a = {62U, 228U, 255U, 255U},
                .barrier_b = {196U, 64U, 248U, 255U},
                .water_a = {16U, 14U, 36U, 255U},
                .water_b = {32U, 22U, 64U, 255U},
                .accent_a = {166U, 66U, 228U, 255U},  // Nebula violet glow
                .accent_b = {44U, 178U, 236U, 255U},  // Nebula cyan glow
                .has_water_backdrop = false,
                .is_ice_track = false,
                .theme = TrackTheme::Galaxy,
            };
            // Diagonal hyper-straight slicing into a deep inner planet-field hook & twin orbital loops.
            control_points = {
                {195.0F, 126.0F}, {380.0F, 126.0F}, {550.0F, 126.0F}, {715.0F, 205.0F},
                {868.0F, 320.0F}, {900.0F, 470.0F}, {845.0F, 622.0F}, {670.0F, 660.0F},
                {555.0F, 555.0F}, {545.0F, 405.0F}, {425.0F, 330.0F}, {330.0F, 465.0F},
                {330.0F, 625.0F}, {178.0F, 650.0F}, {128.0F, 525.0F}, {128.0F, 340.0F},
                {135.0F, 195.0F},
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
