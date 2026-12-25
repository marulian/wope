#include "f1_art.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "wope/renderer/render_types.hpp"

namespace f1_racer {

namespace {

[[nodiscard]] inline wope::u32 hash_xy(wope::u32 x, wope::u32 y) noexcept {
    wope::u32 h = x * 374761393U + y * 668265263U;
    h = (h ^ (h >> 13U)) * 1274126177U;
    return h ^ (h >> 16U);
}

inline void set_px(std::vector<wope::u8>& buf, wope::u32 w, wope::u32 h, wope::i32 x, wope::i32 y,
                   wope::Color c) noexcept {
    if (x < 0 || y < 0 || x >= static_cast<wope::i32>(w) || y >= static_cast<wope::i32>(h)) {
        return;
    }
    const wope::usize idx =
        (static_cast<wope::usize>(y) * static_cast<wope::usize>(w) + static_cast<wope::usize>(x)) *
        4U;
    buf[idx + 0U] = c.r;
    buf[idx + 1U] = c.g;
    buf[idx + 2U] = c.b;
    buf[idx + 3U] = c.a;
}

inline void fill_rect(std::vector<wope::u8>& buf, wope::u32 w, wope::u32 h, wope::i32 x0,
                      wope::i32 y0, wope::i32 rw, wope::i32 rh, wope::Color c) noexcept {
    for (wope::i32 y = y0; y < y0 + rh; ++y) {
        for (wope::i32 x = x0; x < x0 + rw; ++x) {
            set_px(buf, w, h, x, y, c);
        }
    }
}

void stamp_line_segment(std::vector<wope::u8>& buf, wope::Vec2 a, wope::Vec2 b,
                        wope::Color c, wope::i32 thickness = 1) noexcept {
    const wope::Vec2 ap = a * kWorldArtScaleF;
    const wope::Vec2 bp = b * kWorldArtScaleF;
    const wope::f32 len = wope::distance(ap, bp);
    const wope::i32 steps = std::max(1, static_cast<wope::i32>(std::ceil(len)));
    const wope::i32 half_lo = -(thickness / 2);
    const wope::i32 half_hi = half_lo + thickness - 1;
    for (wope::i32 i = 0; i <= steps; ++i) {
        const wope::f32 t = static_cast<wope::f32>(i) / static_cast<wope::f32>(steps);
        const wope::Vec2 p = wope::lerp(ap, bp, t);
        const wope::i32 px = static_cast<wope::i32>(std::lround(p.x));
        const wope::i32 py = static_cast<wope::i32>(std::lround(p.y));
        for (wope::i32 dy = half_lo; dy <= half_hi; ++dy) {
            for (wope::i32 dx = half_lo; dx <= half_hi; ++dx) {
                set_px(buf, kTrackTexWidth, kTrackTexHeight, px + dx, py + dy, c);
            }
        }
    }
}

void draw_start_line_and_sectors(std::vector<wope::u8>& buf, const TrackData& track) noexcept {
    if (track.samples.empty()) {
        return;
    }

    // Crisp high-res checkered start/finish line across the road at s = 0.
    const SplineSample s0 = track.sample_at_distance(0.0F);
    const wope::i32 half_w =
        static_cast<wope::i32>(std::round(track.road_half_width * kWorldArtScaleF));
    const wope::i32 band_half = 3 * static_cast<wope::i32>(kWorldArtScale);
    const wope::Color black{18U, 20U, 24U, 255U};
    const wope::Color white{242U, 244U, 246U, 255U};

    for (wope::i32 along = -band_half; along < band_half; ++along) {
        const wope::f32 along_w = static_cast<wope::f32>(along) / kWorldArtScaleF;
        for (wope::i32 lat = -half_w; lat <= half_w; ++lat) {
            const wope::f32 lat_w = static_cast<wope::f32>(lat) / kWorldArtScaleF;
            const wope::Vec2 p =
                (s0.pos + s0.tangent * along_w + s0.normal * lat_w) * kWorldArtScaleF;
            const wope::i32 gx = (along + band_half) / 4;
            const wope::i32 gy = (lat + half_w) / 4;
            set_px(buf, kTrackTexWidth, kTrackTexHeight, static_cast<wope::i32>(std::lround(p.x)),
                   static_cast<wope::i32>(std::lround(p.y)),
                   ((gx + gy) & 1) == 0 ? white : black);
        }
    }

    // Faint dashed sector lines at 1/3 and 2/3 distance.
    const wope::Color sec_col{196U, 206U, 214U, 255U};
    for (wope::u32 sec = 1U; sec <= 2U; ++sec) {
        const SplineSample ss =
            track.sample_at_distance(track.total_length * (static_cast<wope::f32>(sec) / 3.0F));
        for (wope::i32 lat = -half_w + 4; lat <= half_w - 4; ++lat) {
            if (((lat + 200) / 8) % 2 != 0) {
                continue;
            }
            const wope::f32 lat_w = static_cast<wope::f32>(lat) / kWorldArtScaleF;
            const wope::Vec2 p = (ss.pos + ss.normal * lat_w) * kWorldArtScaleF;
            const wope::i32 px = static_cast<wope::i32>(std::lround(p.x));
            const wope::i32 py = static_cast<wope::i32>(std::lround(p.y));
            set_px(buf, kTrackTexWidth, kTrackTexHeight, px, py, sec_col);
            set_px(buf, kTrackTexWidth, kTrackTexHeight, px, py + 1, sec_col);
        }
    }

    // Painted white U-shaped starting grid boxes at each grid slot.
    const wope::Color grid_col{232U, 236U, 240U, 255U};
    for (const auto& slot : track.grid_slots) {
        const wope::Vec2 fwd = wope::angle_to_vec2(slot.heading);
        const wope::Vec2 right{-fwd.y, fwd.x};
        const wope::Vec2 front_l = slot.pos + fwd * 9.0F - right * 6.0F;
        const wope::Vec2 front_r = slot.pos + fwd * 9.0F + right * 6.0F;
        const wope::Vec2 back_l = slot.pos - fwd * 3.0F - right * 6.0F;
        const wope::Vec2 back_r = slot.pos - fwd * 3.0F + right * 6.0F;
        stamp_line_segment(buf, front_l, front_r, grid_col, 2);
        stamp_line_segment(buf, front_l, back_l, grid_col, 2);
        stamp_line_segment(buf, front_r, back_r, grid_col, 2);
    }
}

wope::Color tint_pixel_for_weather(wope::Color c, WeatherType weather, SurfaceType surface,
                                   bool is_ice_track, wope::u32 x, wope::u32 y, wope::u32 h,
                                   bool allow_puddles = true) noexcept {
    auto clamp_u8 = [](wope::i32 v) noexcept -> wope::u8 {
        return static_cast<wope::u8>(std::clamp(v, 0, 255));
    };

    if (weather == WeatherType::Sunshine) {
        // Warm golden sunlit boost.
        const wope::i32 dr = is_ice_track ? 4 : 7;
        const wope::i32 dg = is_ice_track ? 4 : 5;
        const wope::i32 db = is_ice_track ? 2 : -3;
        return {clamp_u8(static_cast<wope::i32>(c.r) + dr),
                clamp_u8(static_cast<wope::i32>(c.g) + dg),
                clamp_u8(static_cast<wope::i32>(c.b) + db), 255U};
    }

    if (weather == WeatherType::Cloudy) {
        // Cooler, subdued overcast atmosphere.
        const wope::i32 r = (static_cast<wope::i32>(c.r) * 86) / 100;
        const wope::i32 g = (static_cast<wope::i32>(c.g) * 89) / 100;
        const wope::i32 b = (static_cast<wope::i32>(c.b) * 95) / 100 + 4;
        return {clamp_u8(r), clamp_u8(g), clamp_u8(b), 255U};
    }

    // WeatherType::Rain: rain-soaked dark surfaces + glossy wet asphalt puddles.
    if (surface == SurfaceType::Asphalt) {
        if (allow_puddles) {
            constexpr wope::u32 kPuddleCell = 12U * kWorldArtScale;
            constexpr wope::i32 kPuddleHalf = static_cast<wope::i32>(kPuddleCell / 2U);
            constexpr wope::i32 kPuddleR2 =
                22 * static_cast<wope::i32>(kWorldArtScale * kWorldArtScale);
            const wope::u32 px = x / kPuddleCell;
            const wope::u32 py = y / kPuddleCell;
            const wope::u32 ph = hash_xy(px + 131U, py + 977U);
            const wope::i32 lx = static_cast<wope::i32>(x % kPuddleCell) - kPuddleHalf;
            const wope::i32 ly = static_cast<wope::i32>(y % kPuddleCell) - kPuddleHalf;
            const bool in_puddle = ((ph & 15U) == 0U) && (lx * lx + ly * ly <= kPuddleR2);
            if (in_puddle) {
                // Reflective standing rainwater patch on wet asphalt.
                const bool glint = ((x + y) & 3U) == 0U && (h & 3U) == 0U;
                return glint ? wope::Color{116U, 146U, 174U, 255U}
                             : wope::Color{44U, 58U, 74U, 255U};
            }
        }
        const wope::i32 r = (static_cast<wope::i32>(c.r) * 66) / 100;
        const wope::i32 g = (static_cast<wope::i32>(c.g) * 72) / 100;
        const wope::i32 b = (static_cast<wope::i32>(c.b) * 84) / 100 + 6;
        return {clamp_u8(r), clamp_u8(g), clamp_u8(b), 255U};
    }

    if (surface == SurfaceType::Ice) {
        const wope::i32 r = (static_cast<wope::i32>(c.r) * 74) / 100;
        const wope::i32 g = (static_cast<wope::i32>(c.g) * 82) / 100;
        const wope::i32 b = (static_cast<wope::i32>(c.b) * 92) / 100;
        return {clamp_u8(r), clamp_u8(g), clamp_u8(b), 255U};
    }

    const wope::i32 r = (static_cast<wope::i32>(c.r) * 70) / 100;
    const wope::i32 g = (static_cast<wope::i32>(c.g) * 76) / 100;
    const wope::i32 b = (static_cast<wope::i32>(c.b) * 86) / 100 + 4;
    return {clamp_u8(r), clamp_u8(g), clamp_u8(b), 255U};
}

void draw_props(std::vector<wope::u8>& buf, const TrackData& track, WeatherType weather) noexcept {
    constexpr wope::i32 kS = static_cast<wope::i32>(kWorldArtScale);
    auto tint = [&](wope::Color c) noexcept {
        return tint_pixel_for_weather(c, weather, SurfaceType::Grass, track.palette.is_ice_track,
                                      0U, 0U, 0U, false);
    };
    auto prop_rect = [&](wope::i32 x0, wope::i32 y0, wope::i32 rw, wope::i32 rh,
                         wope::Color c) noexcept {
        fill_rect(buf, kTrackTexWidth, kTrackTexHeight, x0, y0, rw, rh, tint(c));
    };
    auto prop_px = [&](wope::i32 x, wope::i32 y, wope::Color c) noexcept {
        set_px(buf, kTrackTexWidth, kTrackTexHeight, x, y, tint(c));
    };

    for (const auto& prop : track.props) {
        const wope::i32 cx = static_cast<wope::i32>(std::lround(prop.pos.x * kWorldArtScaleF));
        const wope::i32 cy = static_cast<wope::i32>(std::lround(prop.pos.y * kWorldArtScaleF));
        const wope::i32 hw = static_cast<wope::i32>(std::lround(prop.size.x * 0.5F * kWorldArtScaleF));
        const wope::i32 hh = static_cast<wope::i32>(std::lround(prop.size.y * 0.5F * kWorldArtScaleF));

        if (prop.kind == 2U) {
            // High-res pit garage complex with bay dividers, skylight vents, and red trim.
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2, hh * 2, {20U, 24U, 28U, 255U});
            prop_rect(cx - hw, cy - hh, hw * 2, hh * 2, {184U, 190U, 198U, 255U});
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2 - 4 * kS, hh * 2 - 6 * kS,
                      {64U, 72U, 82U, 255U});
            // Crisp white + red pit lane roof fascia strip.
            prop_rect(cx - hw + 2 * kS, cy + hh - 4 * kS, hw * 2 - 4 * kS, 2 * kS,
                      {214U, 30U, 34U, 255U});
            prop_rect(cx - hw + 2 * kS, cy + hh - 2 * kS, hw * 2 - 4 * kS, kS,
                      {236U, 240U, 244U, 255U});
            for (wope::i32 x = cx - hw + 6 * kS; x < cx + hw - 6 * kS; x += 14 * kS) {
                prop_rect(x, cy - hh + 4 * kS, 10 * kS, hh * 2 - 10 * kS, {86U, 94U, 106U, 255U});
                prop_rect(x + 2 * kS, cy - hh + 6 * kS, 6 * kS, 3 * kS, {146U, 156U, 168U, 255U});
                prop_rect(x + 3 * kS, cy - hh + 7 * kS, 4 * kS, kS, {194U, 206U, 218U, 255U});
            }
        } else if (prop.kind == 0U) {
            // High-res spectator grandstand with bleacher steps and denser crowd dots.
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2, hh * 2, {18U, 22U, 26U, 255U});
            prop_rect(cx - hw, cy - hh, hw * 2, hh * 2, {216U, 220U, 226U, 255U});
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2 - 4 * kS, hh * 2 - 4 * kS,
                      {68U, 72U, 80U, 255U});
            // Subtle bleacher tier shading.
            for (wope::i32 y = cy - hh + 4 * kS; y < cy + hh - 4 * kS; y += 4 * kS) {
                prop_rect(cx - hw + 2 * kS, y, hw * 2 - 4 * kS, kS, {54U, 58U, 66U, 255U});
            }
            const std::array<wope::Color, 5> crowd = {{
                {226U, 52U, 48U, 255U},
                {246U, 206U, 56U, 255U},
                {52U, 180U, 232U, 255U},
                {242U, 242U, 246U, 255U},
                {78U, 212U, 112U, 255U},
            }};
            for (wope::i32 y = cy - hh + 3 * kS; y < cy + hh - 3 * kS; y += 3) {
                for (wope::i32 x = cx - hw + 3 * kS; x < cx + hw - 3 * kS; x += 3) {
                    const wope::u32 h = hash_xy(static_cast<wope::u32>(std::max(0, x)),
                                                static_cast<wope::u32>(std::max(0, y)));
                    if ((h & 3U) != 0U) {
                        const wope::Color c = crowd[h % crowd.size()];
                        prop_rect(x, y, 2, 2, c);
                    }
                }
            }
        } else {
            // High-res tree with smooth rounded drop shadow and multi-tone foliage canopy.
            const wope::i32 r = std::max(4 * kS, hw);
            const wope::i32 sh_off = 2 * kS;
            const wope::Color shadow_col = track.palette.is_ice_track
                                               ? wope::Color{142U, 168U, 192U, 255U}
                                               : wope::Color{22U, 48U, 24U, 255U};
            for (wope::i32 dy = -r; dy <= r + sh_off; ++dy) {
                for (wope::i32 dx = -r; dx <= r + sh_off; ++dx) {
                    const wope::i32 s_d2 = (dx - sh_off) * (dx - sh_off) +
                                           (dy - sh_off) * (dy - sh_off);
                    if (s_d2 <= r * r) {
                        prop_px(cx + dx, cy + dy, shadow_col);
                    }
                }
            }
            for (wope::i32 dy = -r; dy <= r; ++dy) {
                for (wope::i32 dx = -r; dx <= r; ++dx) {
                    const wope::i32 d2 = dx * dx + dy * dy;
                    if (d2 > r * r) {
                        continue;
                    }
                    const wope::u32 h = hash_xy(static_cast<wope::u32>(std::max(0, cx + dx)),
                                                static_cast<wope::u32>(std::max(0, cy + dy)));
                    wope::Color col{};
                    if (track.palette.is_ice_track) {
                        col = {26U, 72U, 78U, 255U};
                        if (dx + dy < -r / 4) {
                            col = (h & 1U) == 0U ? wope::Color{226U, 242U, 252U, 255U}
                                                 : wope::Color{198U, 224U, 244U, 255U};
                        } else if (dx + dy < r / 3) {
                            col = (h & 1U) == 0U ? wope::Color{38U, 96U, 98U, 255U}
                                                 : wope::Color{26U, 72U, 78U, 255U};
                        }
                    } else {
                        col = {28U, 88U, 36U, 255U};
                        if (dx + dy < -r / 3) {
                            col = (h & 1U) == 0U ? wope::Color{64U, 146U, 58U, 255U}
                                                 : wope::Color{50U, 128U, 48U, 255U};
                        } else if (dx + dy < r / 3) {
                            col = (h & 1U) == 0U ? wope::Color{38U, 108U, 44U, 255U}
                                                 : wope::Color{32U, 96U, 38U, 255U};
                        }
                    }
                    prop_px(cx + dx, cy + dy, col);
                }
            }
        }
    }
}

void draw_f1_car_frame(std::vector<wope::u8>& sheet, wope::u32 col, wope::u32 row,
                       const DriverProfile& driver, wope::u32 tire_phase) noexcept {
    const wope::f32 angle =
        (static_cast<wope::f32>(col) / static_cast<wope::f32>(kCarAngleCount)) * kTwoPi;
    const wope::f32 ca = std::cos(angle);
    const wope::f32 sa = std::sin(angle);
    constexpr wope::f32 kCenter = (static_cast<wope::f32>(kCarSpriteSize) - 1.0F) * 0.5F;

    std::array<wope::Color, kCarSpriteSize * kCarSpriteSize> cell{};
    std::array<bool, kCarSpriteSize * kCarSpriteSize> solid{};

    const wope::Color tire{20U, 22U, 26U, 255U};
    const wope::Color tire_hi{68U, 74U, 86U, 255U};
    const wope::Color carbon{34U, 36U, 42U, 255U};
    const wope::Color cockpit{16U, 18U, 22U, 255U};
    const wope::Color outline{10U, 12U, 16U, 255U};

    for (wope::u32 py = 0U; py < kCarSpriteSize; ++py) {
        for (wope::u32 px = 0U; px < kCarSpriteSize; ++px) {
            const wope::f32 dx = (static_cast<wope::f32>(px) - kCenter) / kWorldArtScaleF;
            const wope::f32 dy = (static_cast<wope::f32>(py) - kCenter) / kWorldArtScaleF;
            // Local coordinates: +lx forward (nose), ly lateral.
            const wope::f32 lx = dx * ca + dy * sa;
            const wope::f32 ly = -dx * sa + dy * ca;
            const wope::f32 aly = std::abs(ly);

            bool hit = false;
            wope::Color c{};

            // Wide front wing + endplates.
            if (lx >= 7.1F && lx <= 9.2F && aly <= 4.7F) {
                hit = true;
                c = aly >= 3.8F ? driver.secondary_color : driver.primary_color;
                if (lx >= 8.4F && aly <= 3.6F) {
                    c = driver.accent_color;
                }
            }
            // Front suspension wishbones.
            else if (lx >= 4.0F && lx <= 5.4F && aly >= 1.2F && aly <= 3.5F) {
                hit = true;
                c = carbon;
            }
            // Front slick tires with alternating tread shimmer between frames 0 and 1.
            else if (lx >= 3.1F && lx <= 6.2F && aly >= 2.8F && aly <= 5.0F) {
                hit = true;
                const bool tread_hi = (tire_phase == 0U)
                                          ? ((lx >= 3.5F && lx <= 4.35F) || lx >= 5.45F)
                                          : (lx >= 4.35F && lx <= 5.45F);
                c = (tread_hi && aly <= 4.6F) ? tire_hi : tire;
            }
            // Rear slick tires with alternating tread shimmer between frames 0 and 1.
            else if (lx >= -7.4F && lx <= -3.7F && aly >= 2.9F && aly <= 5.3F) {
                hit = true;
                const bool tread_hi = (tire_phase == 0U)
                                          ? ((lx >= -6.9F && lx <= -5.85F) || lx >= -4.75F)
                                          : (lx >= -5.85F && lx <= -4.75F);
                c = (tread_hi && aly <= 4.9F) ? tire_hi : tire;
            }
            // Rear wing + endplates.
            else if (lx >= -9.3F && lx <= -7.1F && aly <= 4.4F) {
                hit = true;
                c = aly >= 3.6F ? driver.accent_color : driver.secondary_color;
            }
            // Tapered nose cone.
            else if (lx > 1.8F && lx <= 8.5F) {
                const wope::f32 half_nose = 1.65F - (lx - 1.8F) * 0.14F;
                if (aly <= half_nose) {
                    hit = true;
                    c = (aly < 0.55F && lx > 4.2F) ? driver.secondary_color : driver.primary_color;
                }
            }
            // Mid chassis, sidepods, cockpit, engine cover.
            if (!hit && lx >= -7.2F && lx <= 2.2F) {
                wope::f32 body_hw = 1.9F;
                if (lx >= -4.8F && lx <= 1.2F) {
                    body_hw = 3.1F - std::max(0.0F, (lx - 0.1F) * 0.85F);
                } else if (lx < -4.8F) {
                    body_hw = 2.6F - (-4.8F - lx) * 0.35F;
                }
                if (aly <= body_hw) {
                    hit = true;
                    c = driver.primary_color;
                    if (aly >= 2.0F && lx >= -4.5F && lx <= 0.6F) {
                        c = driver.secondary_color;
                    }
                    if (lx >= -2.5F && lx <= -0.1F && aly <= 1.05F) {
                        c = driver.helmet_color;
                    } else if (lx >= -3.1F && lx <= 1.1F && aly <= 1.35F) {
                        c = cockpit;
                    } else if (lx >= -6.6F && lx <= -3.0F && aly <= 0.75F) {
                        c = driver.accent_color;
                    }
                }
            }

            if (hit) {
                const wope::usize idx =
                    static_cast<wope::usize>(py) * static_cast<wope::usize>(kCarSpriteSize) +
                    static_cast<wope::usize>(px);
                solid[idx] = true;
                cell[idx] = c;
            }
        }
    }

    const wope::i32 base_x = static_cast<wope::i32>(col * kCarSpriteSize);
    const wope::i32 base_y = static_cast<wope::i32>(row * kCarSpriteSize);
    for (wope::u32 py = 0U; py < kCarSpriteSize; ++py) {
        for (wope::u32 px = 0U; px < kCarSpriteSize; ++px) {
            const wope::usize idx =
                static_cast<wope::usize>(py) * static_cast<wope::usize>(kCarSpriteSize) +
                static_cast<wope::usize>(px);
            if (solid[idx]) {
                set_px(sheet, kCarSheetWidth, kCarSheetHeight, base_x + static_cast<wope::i32>(px),
                       base_y + static_cast<wope::i32>(py), cell[idx]);
                continue;
            }
            bool adj = false;
            const std::array<std::pair<wope::i32, wope::i32>, 4> offs = {{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
            for (const auto& [ox, oy] : offs) {
                const wope::i32 nx = static_cast<wope::i32>(px) + ox;
                const wope::i32 ny = static_cast<wope::i32>(py) + oy;
                if (nx >= 0 && ny >= 0 && nx < static_cast<wope::i32>(kCarSpriteSize) &&
                    ny < static_cast<wope::i32>(kCarSpriteSize)) {
                    const wope::usize nidx =
                        static_cast<wope::usize>(ny) * static_cast<wope::usize>(kCarSpriteSize) +
                        static_cast<wope::usize>(nx);
                    if (solid[nidx]) {
                        adj = true;
                        break;
                    }
                }
            }
            if (adj) {
                set_px(sheet, kCarSheetWidth, kCarSheetHeight, base_x + static_cast<wope::i32>(px),
                       base_y + static_cast<wope::i32>(py), outline);
            }
        }
    }
}

}  // namespace

wope::Color weather_clear_color(const TrackPalette& palette, WeatherType weather) noexcept {
    const wope::Color base = palette.has_water_backdrop ? palette.water_a : palette.turf_a;
    return tint_pixel_for_weather(base, weather, SurfaceType::Grass, palette.is_ice_track, 0U, 0U,
                                  0U, false);
}

namespace {

struct RefinedTrackSample {
    SurfaceType surface{SurfaceType::Grass};
    wope::f32 signed_off{1000.0F};
    wope::f32 arc_s{0.0F};
};

[[nodiscard]] inline RefinedTrackSample refine_track_surface(const TrackData& track,
                                                             const TrackCell& coarse_cell,
                                                             wope::Vec2 world_pos) noexcept {
    const wope::f32 coarse_signed = static_cast<wope::f32>(coarse_cell.signed_offset_q) / 16.0F;
    const wope::usize n = track.samples.size();
    if (n == 0U || std::abs(coarse_signed) > track.corridor_half_width + 32.0F) {
        return RefinedTrackSample{
            .surface = coarse_cell.surface,
            .signed_off = coarse_signed,
            .arc_s = n > 0U ? track.samples[coarse_cell.nearest_sample].arc_s : 0.0F,
        };
    }

    const wope::usize center = static_cast<wope::usize>(coarse_cell.nearest_sample) % n;
    wope::f32 best_d_sq = 1e30F;
    wope::usize best_i = center;
    wope::f32 best_t = 0.0F;
    wope::Vec2 best_ab{1.0F, 0.0F};
    wope::f32 best_ab_len_sq = 1.0F;
    wope::Vec2 best_diff{0.0F, 0.0F};

    for (wope::i32 delta = -3; delta <= 3; ++delta) {
        const wope::usize i =
            static_cast<wope::usize>(static_cast<wope::i32>(center + n) + delta) % n;
        const auto& a = track.samples[i];
        const auto& b = track.samples[(i + 1U) % n];
        const wope::Vec2 ab = b.pos - a.pos;
        const wope::f32 ab_len_sq = std::max(0.0001F, wope::length_sq(ab));
        const wope::f32 t = std::clamp(wope::dot(world_pos - a.pos, ab) / ab_len_sq, 0.0F, 1.0F);
        const wope::Vec2 proj = a.pos + ab * t;
        const wope::Vec2 diff = world_pos - proj;
        const wope::f32 d_sq = wope::length_sq(diff);
        if (d_sq < best_d_sq) {
            best_d_sq = d_sq;
            best_i = i;
            best_t = t;
            best_ab = ab;
            best_ab_len_sq = ab_len_sq;
            best_diff = diff;
        }
    }

    const wope::f32 seg_len = std::sqrt(best_ab_len_sq);
    const wope::Vec2 seg_tan = best_ab * (1.0F / seg_len);
    const wope::Vec2 seg_norm{-seg_tan.y, seg_tan.x};
    const wope::f32 sign = wope::dot(best_diff, seg_norm) >= 0.0F ? 1.0F : -1.0F;
    const wope::f32 signed_off = sign * std::sqrt(best_d_sq);
    const wope::f32 abs_off = std::abs(signed_off);

    const auto& a = track.samples[best_i];
    const auto& b = track.samples[(best_i + 1U) % n];
    const wope::f32 arc_s = a.arc_s + best_t * seg_len;
    const wope::f32 curvature = a.curvature + best_t * (b.curvature - a.curvature);
    const wope::f32 abs_curv = std::abs(curvature);
    const bool outside_turn = (signed_off * curvature) < 0.0F;

    SurfaceType surface = SurfaceType::Grass;
    if (abs_off <= track.road_half_width) {
        surface = track.palette.is_ice_track ? SurfaceType::Ice : SurfaceType::Asphalt;
    } else if (abs_off <= track.road_half_width + track.kerb_width && abs_curv > 0.0045F) {
        surface = SurfaceType::Kerb;
    } else if (abs_off < track.corridor_half_width) {
        if (abs_curv > 0.0050F &&
            (outside_turn || abs_off <= track.road_half_width + track.gravel_margin)) {
            surface = SurfaceType::Gravel;
        } else {
            surface = SurfaceType::Grass;
        }
    } else if (abs_off < track.corridor_half_width + 8.0F) {
        surface = SurfaceType::Barrier;
    }

    return RefinedTrackSample{
        .surface = surface,
        .signed_off = signed_off,
        .arc_s = arc_s,
    };
}

}  // namespace

std::vector<wope::u8> build_track_texture_rgba(const TrackData& track, WeatherType weather) {
    std::vector<wope::u8> buf(static_cast<wope::usize>(kTrackTexWidth) *
                                  static_cast<wope::usize>(kTrackTexHeight) * 4U,
                              0U);
    const auto& pal = track.palette;
    constexpr wope::u32 kTexPerGrid = kGridCellSize * kWorldArtScale;

    for (wope::u32 y = 0U; y < kTrackTexHeight; ++y) {
        const wope::u32 gy = y / kTexPerGrid;
        const wope::f32 wy = (static_cast<wope::f32>(y) + 0.5F) / kWorldArtScaleF;
        const wope::usize row_off =
            static_cast<wope::usize>(gy) * static_cast<wope::usize>(kGridWidth);
        for (wope::u32 x = 0U; x < kTrackTexWidth; ++x) {
            const wope::u32 gx = x / kTexPerGrid;
            const wope::f32 wx = (static_cast<wope::f32>(x) + 0.5F) / kWorldArtScaleF;
            const TrackCell& cell = track.grid[row_off + static_cast<wope::usize>(gx)];
            const RefinedTrackSample sample = refine_track_surface(track, cell, {wx, wy});
            const wope::f32 abs_off = std::abs(sample.signed_off);
            const wope::u32 h = hash_xy(x, y);

            wope::Color col = pal.turf_a;
            bool is_limit_line = false;
            switch (sample.surface) {
                case SurfaceType::Asphalt: {
                    col = ((h & 7U) == 0U) ? pal.asphalt_b : pal.asphalt_a;
                    // Subtle rubbered racing groove near the centerline.
                    if (abs_off < track.road_half_width * 0.42F) {
                        if ((h & 3U) != 0U) {
                            col = pal.groove;
                        }
                    } else if (abs_off < track.road_half_width * 0.52F && (h & 7U) == 1U) {
                        col = pal.groove;
                    }
                    // Crisp white track limit lines along edges.
                    if (abs_off >= track.road_half_width - 1.25F) {
                        col = pal.line_white;
                        is_limit_line = true;
                    }
                    break;
                }
                case SurfaceType::Ice: {
                    const wope::u32 sheen = ((x * 2U + y) / (18U * kWorldArtScale)) & 1U;
                    col = sheen == 0U ? pal.asphalt_a : pal.asphalt_b;
                    // Polished icy racing groove near the centerline.
                    if (abs_off < track.road_half_width * 0.42F && (h & 3U) != 0U) {
                        col = pal.groove;
                    }
                    // Specular ice flecks and subtle surface frost cracks.
                    if ((h & 31U) == 0U) {
                        col = {214U, 240U, 255U, 255U};
                    } else if ((h & 127U) == 7U) {
                        col = {184U, 224U, 246U, 255U};
                    }
                    // Crisp white track limit lines along edges.
                    if (abs_off >= track.road_half_width - 1.25F) {
                        col = pal.line_white;
                        is_limit_line = true;
                    }
                    break;
                }
                case SurfaceType::Kerb: {
                    const wope::i32 stripe = static_cast<wope::i32>(std::floor(sample.arc_s / 8.0F));
                    if (abs_off < track.road_half_width + 0.55F) {
                        col = {32U, 36U, 42U, 255U};
                    } else {
                        col = (stripe & 1) == 0 ? pal.kerb_a : pal.kerb_b;
                    }
                    break;
                }
                case SurfaceType::Gravel: {
                    const bool rake = (static_cast<wope::i32>(std::floor(abs_off * 1.4F)) & 1) == 0;
                    col = (((h & 1U) == 0U) != rake) ? pal.gravel_a : pal.gravel_b;
                    if ((h & 15U) == 0U) {
                        col = pal.is_ice_track ? wope::Color{152U, 182U, 208U, 255U}
                                               : wope::Color{138U, 122U, 88U, 255U};
                    }
                    break;
                }
                case SurfaceType::Barrier: {
                    const wope::i32 seg = static_cast<wope::i32>(std::floor(sample.arc_s / 14.0F));
                    if (abs_off < track.corridor_half_width + 1.25F ||
                        abs_off > track.corridor_half_width + 6.75F) {
                        col = {22U, 24U, 28U, 255U};
                    } else {
                        col = (seg & 1) == 0 ? pal.barrier_a : pal.barrier_b;
                    }
                    break;
                }
                case SurfaceType::Grass:
                default: {
                    if (pal.has_water_backdrop && abs_off > track.corridor_half_width + 26.0F) {
                        // Sparkling harbor water outside Monaco quay.
                        const bool wave = (((x + y * 2U) / (14U * kWorldArtScale)) & 1U) == 0U;
                        col = wave ? pal.water_a : pal.water_b;
                        if ((h & 63U) == 0U) {
                            col = {144U, 214U, 232U, 255U};
                        }
                    } else if (pal.has_water_backdrop &&
                               abs_off > track.corridor_half_width + 23.0F) {
                        // Harbor stone seawall edge with subtle masonry joints.
                        const bool joint =
                            (static_cast<wope::i32>(std::floor(sample.arc_s / 6.0F)) & 1) == 0 &&
                            std::fmod(sample.arc_s, 6.0F) < 0.45F;
                        col = joint ? wope::Color{156U, 164U, 174U, 255U}
                                    : wope::Color{206U, 212U, 218U, 255U};
                    } else {
                        // Mowed diagonal grass stripes (or concrete quay tiles on Monaco).
                        const wope::u32 stripe = ((x + y) / (16U * kWorldArtScale)) & 1U;
                        col = stripe == 0U ? pal.turf_a : pal.turf_b;
                        if ((h & 15U) == 0U) {
                            col = pal.turf_b;
                        }
                    }
                    break;
                }
            }

            col = tint_pixel_for_weather(col, weather, sample.surface, pal.is_ice_track, x, y, h,
                                         !is_limit_line);
            set_px(buf, kTrackTexWidth, kTrackTexHeight, static_cast<wope::i32>(x),
                   static_cast<wope::i32>(y), col);
        }
    }

    draw_start_line_and_sectors(buf, track);
    draw_props(buf, track, weather);

    return wope::sanitize_texture_alpha_rgba(kTrackTexWidth, kTrackTexHeight, buf.data(),
                                             wope::TextureAlphaMode::Opaque);
}

std::vector<wope::u8> build_car_sheet_rgba() {
    std::vector<wope::u8> sheet(static_cast<wope::usize>(kCarSheetWidth) *
                                    static_cast<wope::usize>(kCarSheetHeight) * 4U,
                                0U);
    const auto& roster = get_driver_roster();
    for (wope::u32 car = 0U; car < kCarCount; ++car) {
        for (wope::u32 frame = 0U; frame < kCarTireAnimFrames; ++frame) {
            const wope::u32 row = car * kCarTireAnimFrames + frame;
            for (wope::u32 col = 0U; col < kCarAngleCount; ++col) {
                draw_f1_car_frame(sheet, col, row, roster[car], frame);
            }
        }
    }
    return wope::sanitize_texture_alpha_rgba(kCarSheetWidth, kCarSheetHeight, sheet.data(),
                                             wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_cloud_shadow_rgba() {
    std::vector<wope::u8> buf(static_cast<wope::usize>(kCloudShadowWidth) *
                                  static_cast<wope::usize>(kCloudShadowHeight) * 4U,
                              0U);
    struct Lobe {
        wope::f32 cx;
        wope::f32 cy;
        wope::f32 rx;
        wope::f32 ry;
    };
    constexpr std::array<Lobe, 5> kLobes = {{
        {32.0F, 40.0F, 28.0F, 18.0F},
        {54.0F, 28.0F, 32.0F, 22.0F},
        {82.0F, 32.0F, 30.0F, 21.0F},
        {98.0F, 44.0F, 24.0F, 16.0F},
        {64.0F, 44.0F, 36.0F, 19.0F},
    }};
    constexpr wope::Color kShadowCol{18U, 24U, 34U, 255U};

    for (wope::u32 y = 0U; y < kCloudShadowHeight; ++y) {
        const wope::f32 fy = (static_cast<wope::f32>(y) + 0.5F) / kWorldArtScaleF;
        for (wope::u32 x = 0U; x < kCloudShadowWidth; ++x) {
            const wope::f32 fx = (static_cast<wope::f32>(x) + 0.5F) / kWorldArtScaleF;
            wope::f32 min_norm_d2 = 9.0F;
            for (const auto& lobe : kLobes) {
                const wope::f32 dx = (fx - lobe.cx) / lobe.rx;
                const wope::f32 dy = (fy - lobe.cy) / lobe.ry;
                min_norm_d2 = std::min(min_norm_d2, dx * dx + dy * dy);
            }
            if (min_norm_d2 > 1.0F) {
                continue;
            }
            // Cutout-only 2-tier ordered dither: 25% density core + 12.5% feathered halo.
            const bool emit = (min_norm_d2 <= 0.72F)
                                  ? (((x & 1U) == 0U) && ((y & 1U) == 0U))
                                  : ((((x + y) & 3U) == 0U) && ((y & 1U) == 0U));
            if (emit) {
                set_px(buf, kCloudShadowWidth, kCloudShadowHeight, static_cast<wope::i32>(x),
                       static_cast<wope::i32>(y), kShadowCol);
            }
        }
    }

    return wope::sanitize_texture_alpha_rgba(kCloudShadowWidth, kCloudShadowHeight, buf.data(),
                                             wope::TextureAlphaMode::Cutout);
}

}  // namespace f1_racer
