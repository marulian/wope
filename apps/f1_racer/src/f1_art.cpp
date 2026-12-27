#include "f1_art.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "wope/core/rng.hpp"
#include "wope/renderer/pixel_buffer.hpp"
#include "wope/renderer/render_types.hpp"
#include "wope/renderer/weather_fx.hpp"

namespace f1_racer {

namespace {

void stamp_line_segment(wope::PixelBuffer& buf, wope::Vec2 a, wope::Vec2 b,
                        wope::Color c, wope::i32 thickness = 1) noexcept {
    buf.draw_line(a * kWorldArtScaleF, b * kWorldArtScaleF, c, thickness);
}

void draw_start_line_and_sectors(wope::PixelBuffer& buf, const TrackData& track) noexcept {
    if (track.samples.empty()) {
        return;
    }

    // Crisp high-res checkered start/finish line across the road at s = 0.
    const SplineSample s0 = track.sample_at_distance(0.0F);
    const wope::i32 half_w =
        static_cast<wope::i32>(std::round(track.road_half_width * kWorldArtScaleF));
    const wope::i32 band_half = 3 * static_cast<wope::i32>(kWorldArtScale);
    const wope::Color black = (track.palette.theme == TrackTheme::Galaxy)
                                  ? wope::Color{24U, 26U, 46U, 255U}
                                  : wope::Color{18U, 20U, 24U, 255U};
    const wope::Color white = (track.palette.theme == TrackTheme::Galaxy)
                                  ? wope::Color{124U, 242U, 255U, 255U}
                                  : wope::Color{242U, 244U, 246U, 255U};

    for (wope::i32 along = -band_half; along < band_half; ++along) {
        const wope::f32 along_w = static_cast<wope::f32>(along) / kWorldArtScaleF;
        for (wope::i32 lat = -half_w; lat <= half_w; ++lat) {
            const wope::f32 lat_w = static_cast<wope::f32>(lat) / kWorldArtScaleF;
            const wope::Vec2 p =
                (s0.pos + s0.tangent * along_w + s0.normal * lat_w) * kWorldArtScaleF;
            const wope::i32 gx = (along + band_half) / 4;
            const wope::i32 gy = (lat + half_w) / 4;
            buf.set_pixel(static_cast<wope::i32>(std::lround(p.x)),
                          static_cast<wope::i32>(std::lround(p.y)),
                          ((gx + gy) & 1) == 0 ? white : black);
        }
    }

    // Faint dashed sector lines at 1/3 and 2/3 distance (Layer 0 only; overpass draws its own).
    const wope::Color sec_col = (track.palette.theme == TrackTheme::Galaxy)
                                    ? wope::Color{216U, 108U, 252U, 255U}
                                    : wope::Color{196U, 206U, 214U, 255U};
    for (wope::u32 sec = 1U; sec <= 2U; ++sec) {
        const SplineSample ss =
            track.sample_at_distance(track.total_length * (static_cast<wope::f32>(sec) / 3.0F));
        if (ss.layer == kTrackLayerOverpass && ss.elevation >= 0.48F) {
            continue;
        }
        for (wope::i32 lat = -half_w + 4; lat <= half_w - 4; ++lat) {
            if (((lat + 200) / 8) % 2 != 0) {
                continue;
            }
            const wope::f32 lat_w = static_cast<wope::f32>(lat) / kWorldArtScaleF;
            const wope::Vec2 p = (ss.pos + ss.normal * lat_w) * kWorldArtScaleF;
            const wope::i32 px = static_cast<wope::i32>(std::lround(p.x));
            const wope::i32 py = static_cast<wope::i32>(std::lround(p.y));
            buf.set_pixel(px, py, sec_col);
            buf.set_pixel(px, py + 1, sec_col);
        }
    }

    // Painted white U-shaped starting grid boxes at each grid slot.
    const wope::Color grid_col = (track.palette.theme == TrackTheme::Clouds)
                                     ? wope::Color{250U, 206U, 64U, 255U}
                                     : track.palette.line_white;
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

    // City crosswalk stripes near key corners on Monaco City.
    if (track.palette.theme == TrackTheme::City) {
        const std::array<wope::f32, 3> xwalk_fracs = {0.22F, 0.52F, 0.79F};
        const wope::Color xcol{224U, 228U, 232U, 255U};
        for (wope::f32 frac : xwalk_fracs) {
            const SplineSample xs = track.sample_at_distance(track.total_length * frac);
            for (wope::i32 lat = -half_w + 6; lat <= half_w - 6; lat += 10) {
                const wope::f32 lw = static_cast<wope::f32>(lat) / kWorldArtScaleF;
                const wope::Vec2 p0 = xs.pos + xs.normal * lw - xs.tangent * 3.0F;
                const wope::Vec2 p1 = xs.pos + xs.normal * lw + xs.tangent * 3.0F;
                stamp_line_segment(buf, p0, p1, xcol, 3);
            }
        }
    }
}

wope::Color tint_pixel_for_weather(wope::Color c, WeatherType weather, SurfaceType surface,
                                   bool is_ice_track, wope::u32 x, wope::u32 y, wope::u32 h,
                                   bool allow_puddles = true,
                                   TrackTheme theme = TrackTheme::Park) noexcept {
    auto clamp_u8 = [](wope::i32 v) noexcept -> wope::u8 {
        return static_cast<wope::u8>(std::clamp(v, 0, 255));
    };

    if (weather == WeatherType::Sunshine) {
        if (theme == TrackTheme::Galaxy) {
            return {clamp_u8(static_cast<wope::i32>(c.r) + 3),
                    clamp_u8(static_cast<wope::i32>(c.g) + 2),
                    clamp_u8(static_cast<wope::i32>(c.b) + 6), 255U};
        }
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
            const wope::u32 ph = wope::hash_2d(px + 131U, py + 977U);
            const wope::i32 lx = static_cast<wope::i32>(x % kPuddleCell) - kPuddleHalf;
            const wope::i32 ly = static_cast<wope::i32>(y % kPuddleCell) - kPuddleHalf;
            const bool in_puddle = ((ph & 15U) == 0U) && (lx * lx + ly * ly <= kPuddleR2);
            if (in_puddle) {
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

void draw_props(wope::PixelBuffer& buf, const TrackData& track, WeatherType weather) noexcept {
    constexpr wope::i32 kS = static_cast<wope::i32>(kWorldArtScale);
    const TrackTheme theme = track.palette.theme;
    auto tint = [&](wope::Color c) noexcept {
        return tint_pixel_for_weather(c, weather, SurfaceType::Grass, track.palette.is_ice_track,
                                      0U, 0U, 0U, false, theme);
    };
    auto prop_rect = [&](wope::i32 x0, wope::i32 y0, wope::i32 rw, wope::i32 rh,
                         wope::Color c) noexcept {
        buf.fill_rect(x0, y0, rw, rh, tint(c));
    };
    auto prop_px = [&](wope::i32 x, wope::i32 y, wope::Color c) noexcept {
        buf.set_pixel(x, y, tint(c));
    };
    auto fill_disk = [&](wope::i32 cx, wope::i32 cy, wope::i32 r, wope::Color c) noexcept {
        buf.fill_circle(cx, cy, r, tint(c));
    };

    for (const auto& prop : track.props) {
        const wope::i32 cx = static_cast<wope::i32>(std::lround(prop.pos.x * kWorldArtScaleF));
        const wope::i32 cy = static_cast<wope::i32>(std::lround(prop.pos.y * kWorldArtScaleF));
        const wope::i32 hw = static_cast<wope::i32>(std::lround(prop.size.x * 0.5F * kWorldArtScaleF));
        const wope::i32 hh = static_cast<wope::i32>(std::lround(prop.size.y * 0.5F * kWorldArtScaleF));

        if (prop.kind == kPropPitGarage) {
            // Theme-accented pit garage complex.
            const wope::Color fascia = (theme == TrackTheme::Galaxy)
                                           ? wope::Color{68U, 224U, 255U, 255U}
                                           : (theme == TrackTheme::Clouds
                                                  ? wope::Color{250U, 204U, 64U, 255U}
                                                  : (theme == TrackTheme::Beach ||
                                                             theme == TrackTheme::Islands
                                                         ? wope::Color{44U, 196U, 198U, 255U}
                                                         : (theme == TrackTheme::Volcano
                                                                ? wope::Color{248U, 102U, 30U, 255U}
                                                                : wope::Color{214U, 30U, 34U, 255U})));
            const wope::Color roof = (theme == TrackTheme::Galaxy)
                                         ? wope::Color{42U, 46U, 74U, 255U}
                                         : (theme == TrackTheme::Clouds
                                                ? wope::Color{236U, 240U, 250U, 255U}
                                                : wope::Color{184U, 190U, 198U, 255U});
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2, hh * 2, {20U, 24U, 28U, 255U});
            prop_rect(cx - hw, cy - hh, hw * 2, hh * 2, roof);
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2 - 4 * kS, hh * 2 - 6 * kS,
                      {64U, 72U, 82U, 255U});
            prop_rect(cx - hw + 2 * kS, cy + hh - 4 * kS, hw * 2 - 4 * kS, 2 * kS, fascia);
            prop_rect(cx - hw + 2 * kS, cy + hh - 2 * kS, hw * 2 - 4 * kS, kS,
                      {236U, 240U, 244U, 255U});
            for (wope::i32 x = cx - hw + 6 * kS; x < cx + hw - 6 * kS; x += 14 * kS) {
                prop_rect(x, cy - hh + 4 * kS, 10 * kS, hh * 2 - 10 * kS, {86U, 94U, 106U, 255U});
                prop_rect(x + 2 * kS, cy - hh + 6 * kS, 6 * kS, 3 * kS, {146U, 156U, 168U, 255U});
                prop_rect(x + 3 * kS, cy - hh + 7 * kS, 4 * kS, kS, {194U, 206U, 218U, 255U});
            }
        } else if (prop.kind == kPropGrandstand) {
            // High-res spectator grandstand with bleacher steps and dense crowd dots.
            const wope::Color frame_col =
                (theme == TrackTheme::Galaxy)
                    ? wope::Color{76U, 212U, 246U, 255U}
                    : (theme == TrackTheme::Clouds ? wope::Color{248U, 224U, 134U, 255U}
                                                   : wope::Color{216U, 220U, 226U, 255U});
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2, hh * 2, {18U, 22U, 26U, 255U});
            prop_rect(cx - hw, cy - hh, hw * 2, hh * 2, frame_col);
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2 - 4 * kS, hh * 2 - 4 * kS,
                      {68U, 72U, 80U, 255U});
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
                    const wope::u32 h = wope::hash_2d(static_cast<wope::u32>(std::max(0, x)),
                                                static_cast<wope::u32>(std::max(0, y)));
                    if ((h & 3U) != 0U) {
                        prop_rect(x, y, 2, 2, crowd[h % crowd.size()]);
                    }
                }
            }
        } else if (prop.kind == kPropBridgePylon) {
            // Red-and-white suspension bridge tower pylon at island/water crossings.
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2, hh * 2, {12U, 42U, 66U, 255U});
            prop_rect(cx - hw, cy - hh, hw * 2, hh * 2, {196U, 44U, 38U, 255U});
            prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2 - 4 * kS, hh * 2 - 4 * kS,
                      {236U, 240U, 244U, 255U});
            prop_rect(cx - 2 * kS, cy - 2 * kS, 4 * kS, 4 * kS, {250U, 206U, 54U, 255U});
        } else if (prop.kind == kPropBuilding) {
            if (theme == TrackTheme::City) {
                // Top-down urban skyscraper with glass roof, AC units, or helipad.
                const std::array<wope::Color, 4> roof_cols = {{
                    {84U, 102U, 124U, 255U},
                    {116U, 124U, 134U, 255U},
                    {68U, 94U, 118U, 255U},
                    {136U, 132U, 126U, 255U},
                }};
                const wope::Color rc = roof_cols[prop.variant % roof_cols.size()];
                prop_rect(cx - hw + 3 * kS, cy - hh + 3 * kS, hw * 2, hh * 2, {32U, 38U, 46U, 255U});
                prop_rect(cx - hw, cy - hh, hw * 2, hh * 2, {196U, 204U, 214U, 255U});
                prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2 - 4 * kS, hh * 2 - 4 * kS, rc);
                if (prop.variant == 0U && hw >= 10 * kS && hh >= 9 * kS) {
                    // Rooftop helipad ring + H.
                    fill_disk(cx, cy, 6 * kS, {54U, 62U, 74U, 255U});
                    prop_rect(cx - 3 * kS, cy - 3 * kS, kS, 6 * kS, {248U, 212U, 64U, 255U});
                    prop_rect(cx + 2 * kS, cy - 3 * kS, kS, 6 * kS, {248U, 212U, 64U, 255U});
                    prop_rect(cx - 3 * kS, cy, 6 * kS, kS, {248U, 212U, 64U, 255U});
                } else {
                    // Skylight vents & rooftop penthouse.
                    prop_rect(cx - hw + 5 * kS, cy - hh + 5 * kS, hw - 4 * kS, hh - 4 * kS,
                              {148U, 174U, 198U, 255U});
                    prop_rect(cx + 2 * kS, cy + 2 * kS, 4 * kS, 3 * kS, {172U, 178U, 186U, 255U});
                }
            } else if (theme == TrackTheme::Village) {
                // Pitched-roof countryside cottage with chimney.
                const std::array<wope::Color, 3> roof_a = {{
                    {192U, 74U, 48U, 255U},
                    {166U, 96U, 48U, 255U},
                    {86U, 106U, 134U, 255U},
                }};
                const std::array<wope::Color, 3> roof_b = {{
                    {154U, 54U, 36U, 255U},
                    {132U, 72U, 34U, 255U},
                    {64U, 82U, 108U, 255U},
                }};
                const wope::u8 v = prop.variant % 3U;
                prop_rect(cx - hw + 2 * kS, cy - hh + 2 * kS, hw * 2, hh * 2, {36U, 56U, 28U, 255U});
                prop_rect(cx - hw, cy - hh, hw * 2, hh * 2, {236U, 228U, 208U, 255U});
                prop_rect(cx - hw + kS, cy - hh + kS, hw * 2 - 2 * kS, hh - kS, roof_a[v]);
                prop_rect(cx - hw + kS, cy, hw * 2 - 2 * kS, hh - kS, roof_b[v]);
                // Roof ridge beam & chimney.
                prop_rect(cx - hw + kS, cy - kS / 2, hw * 2 - 2 * kS, kS, {236U, 214U, 178U, 255U});
                prop_rect(cx + hw - 5 * kS, cy - hh + 3 * kS, 3 * kS, 3 * kS, {126U, 118U, 112U, 255U});
            } else if (theme == TrackTheme::Beach || theme == TrackTheme::Islands) {
                // Thatched tropical beach cabana / tiki hut.
                const wope::i32 r = std::max(5 * kS, hw);
                fill_disk(cx + 2 * kS, cy + 2 * kS, r, {136U, 114U, 74U, 255U});
                for (wope::i32 dy = -r; dy <= r; ++dy) {
                    for (wope::i32 dx = -r; dx <= r; ++dx) {
                        const wope::i32 d2 = dx * dx + dy * dy;
                        if (d2 > r * r) {
                            continue;
                        }
                        const wope::f32 ang = std::atan2(static_cast<wope::f32>(dy),
                                                         static_cast<wope::f32>(dx));
                        const bool rib = (static_cast<wope::i32>(std::floor((ang + kPi) * 3.8F)) & 1) == 0;
                        wope::Color col = rib ? wope::Color{216U, 174U, 88U, 255U}
                                              : wope::Color{184U, 142U, 66U, 255U};
                        if (d2 < (r * r) / 10) {
                            col = {132U, 92U, 44U, 255U};
                        }
                        prop_px(cx + dx, cy + dy, col);
                    }
                }
            } else if (theme == TrackTheme::Desert) {
                // Stepped red sandstone mesa / butte.
                prop_rect(cx - hw + 3 * kS, cy - hh + 3 * kS, hw * 2, hh * 2, {128U, 84U, 48U, 255U});
                prop_rect(cx - hw, cy - hh, hw * 2, hh * 2, {158U, 76U, 44U, 255U});
                prop_rect(cx - hw + 3 * kS, cy - hh + 3 * kS, hw * 2 - 6 * kS, hh * 2 - 6 * kS,
                          {192U, 102U, 58U, 255U});
                prop_rect(cx - hw + 6 * kS, cy - hh + 5 * kS, hw * 2 - 12 * kS, hh * 2 - 10 * kS,
                          {216U, 134U, 78U, 255U});
            } else if (theme == TrackTheme::Mountains) {
                // Jagged snow-capped granite mountain peak.
                const wope::i32 r = std::max(6 * kS, hw);
                for (wope::i32 dy = -r; dy <= r; ++dy) {
                    for (wope::i32 dx = -r; dx <= r; ++dx) {
                        const wope::i32 manh = std::abs(dx) + std::abs(dy);
                        if (manh > r + r / 5) {
                            continue;
                        }
                        wope::Color col = (dx + dy < 0) ? wope::Color{136U, 144U, 156U, 255U}
                                                        : wope::Color{72U, 78U, 88U, 255U};
                        if (manh < r / 2) {
                            col = (dx - dy < 2) ? wope::Color{242U, 248U, 255U, 255U}
                                                : wope::Color{202U, 218U, 236U, 255U};
                        }
                        prop_px(cx + dx, cy + dy, col);
                    }
                }
            } else if (theme == TrackTheme::Volcano) {
                // Craggy obsidian rock spire with glowing ember crevices.
                const wope::i32 r = std::max(5 * kS, hw);
                for (wope::i32 dy = -r; dy <= r; ++dy) {
                    for (wope::i32 dx = -r; dx <= r; ++dx) {
                        const wope::i32 manh = std::abs(dx) + std::abs(dy);
                        if (manh > r) {
                            continue;
                        }
                        wope::Color col = (dx < 0) ? wope::Color{66U, 54U, 58U, 255U}
                                                   : wope::Color{32U, 26U, 30U, 255U};
                        if (std::abs(dx - dy) <= 1 && manh < (r * 2) / 3) {
                            col = {246U, 102U, 26U, 255U};
                        } else if (manh < r / 4) {
                            col = {92U, 78U, 84U, 255U};
                        }
                        prop_px(cx + dx, cy + dy, col);
                    }
                }
            } else if (theme == TrackTheme::Clouds) {
                // Multi-lobe puffy sunlit cumulus cloud island.
                const wope::i32 rx = std::max(6 * kS, hw);
                const wope::i32 ry = std::max(4 * kS, hh);
                const wope::i32 lobe_r = std::max(4 * kS, (rx + ry) / 3);
                fill_disk(cx - rx / 3, cy + ry / 5, lobe_r, {186U, 206U, 236U, 255U});
                fill_disk(cx + rx / 3, cy + ry / 5, lobe_r, {186U, 206U, 236U, 255U});
                fill_disk(cx, cy + ry / 4, lobe_r + kS, {198U, 216U, 244U, 255U});
                fill_disk(cx - rx / 3, cy - ry / 8, lobe_r - kS, {244U, 248U, 255U, 255U});
                fill_disk(cx + rx / 3, cy - ry / 8, lobe_r - kS, {244U, 248U, 255U, 255U});
                fill_disk(cx, cy - ry / 5, lobe_r, {254U, 254U, 255U, 255U});
            } else if (theme == TrackTheme::Galaxy) {
                // Colorful cosmic planet with optional planetary ring!
                const wope::i32 r = std::max(6 * kS, hw);
                const std::array<std::pair<wope::Color, wope::Color>, 5> planet_pal = {{
                    {{236U, 178U, 88U, 255U}, {184U, 118U, 56U, 255U}},
                    {{72U, 188U, 242U, 255U}, {38U, 116U, 178U, 255U}},
                    {{212U, 88U, 152U, 255U}, {136U, 42U, 114U, 255U}},
                    {{224U, 96U, 64U, 255U}, {152U, 48U, 36U, 255U}},
                    {{94U, 214U, 168U, 255U}, {44U, 134U, 112U, 255U}},
                }};
                const auto [col_hi, col_lo] = planet_pal[prop.variant % planet_pal.size()];
                const bool has_ring = (prop.variant % 2U == 0U);
                if (has_ring) {
                    const wope::i32 ring_rx = r + 7 * kS;
                    const wope::i32 ring_ry = std::max(3 * kS, r / 2);
                    for (wope::i32 dy = -ring_ry; dy <= ring_ry; ++dy) {
                        for (wope::i32 dx = -ring_rx; dx <= ring_rx; ++dx) {
                            const wope::f32 nx = static_cast<wope::f32>(dx) / static_cast<wope::f32>(ring_rx);
                            const wope::f32 ny = static_cast<wope::f32>(dy) / static_cast<wope::f32>(ring_ry);
                            const wope::f32 d = nx * nx + ny * ny;
                            if (d >= 0.56F && d <= 1.0F && dy < 0) {
                                prop_px(cx + dx, cy + dy, {226U, 212U, 168U, 255U});
                            }
                        }
                    }
                }
                for (wope::i32 dy = -r; dy <= r; ++dy) {
                    for (wope::i32 dx = -r; dx <= r; ++dx) {
                        if (dx * dx + dy * dy > r * r) {
                            continue;
                        }
                        const bool band = ((dy + r) / (3 * kS)) % 2 == 0;
                        wope::Color col = (dx + dy < r / 3) ? (band ? col_hi : col_lo) : col_lo;
                        if (dx + dy > (r * 2) / 3) {
                            col = {static_cast<wope::u8>(col.r / 2U),
                                   static_cast<wope::u8>(col.g / 2U),
                                   static_cast<wope::u8>(col.b / 2U), 255U};
                        }
                        prop_px(cx + dx, cy + dy, col);
                    }
                }
                if (has_ring) {
                    const wope::i32 ring_rx = r + 7 * kS;
                    const wope::i32 ring_ry = std::max(3 * kS, r / 2);
                    for (wope::i32 dy = 0; dy <= ring_ry; ++dy) {
                        for (wope::i32 dx = -ring_rx; dx <= ring_rx; ++dx) {
                            const wope::f32 nx = static_cast<wope::f32>(dx) / static_cast<wope::f32>(ring_rx);
                            const wope::f32 ny = static_cast<wope::f32>(dy) / static_cast<wope::f32>(ring_ry);
                            const wope::f32 d = nx * nx + ny * ny;
                            if (d >= 0.56F && d <= 1.0F) {
                                prop_px(cx + dx, cy + dy, {244U, 230U, 184U, 255U});
                            }
                        }
                    }
                }
            }
        } else if (prop.kind == kPropScenic) {
            if (theme == TrackTheme::Beach) {
                // Colorful striped beach umbrella + sun towel.
                const std::array<wope::Color, 4> ucols = {{
                    {238U, 62U, 58U, 255U},
                    {42U, 184U, 224U, 255U},
                    {248U, 198U, 48U, 255U},
                    {238U, 98U, 168U, 255U},
                }};
                const wope::Color uc = ucols[prop.variant % ucols.size()];
                const wope::i32 r = std::max(4 * kS, hw);
                // Beach towel next to umbrella.
                prop_rect(cx - r - 2 * kS, cy - 2 * kS, 5 * kS, 8 * kS, uc);
                prop_rect(cx - r - kS, cy, 3 * kS, 2 * kS, {248U, 248U, 246U, 255U});
                fill_disk(cx + 2 * kS, cy + 2 * kS, r, {168U, 144U, 94U, 255U});
                for (wope::i32 dy = -r; dy <= r; ++dy) {
                    for (wope::i32 dx = -r; dx <= r; ++dx) {
                        if (dx * dx + dy * dy > r * r) {
                            continue;
                        }
                        const wope::f32 ang = std::atan2(static_cast<wope::f32>(dy),
                                                         static_cast<wope::f32>(dx));
                        const bool stripe = (static_cast<wope::i32>(std::floor((ang + kPi) * 2.55F)) & 1) == 0;
                        prop_px(cx + dx, cy + dy, stripe ? uc : wope::Color{248U, 248U, 246U, 255U});
                    }
                }
                fill_disk(cx, cy, kS, {244U, 206U, 88U, 255U});
            } else if (theme == TrackTheme::Village) {
                // Countryside windmill tower with crossed wooden sails.
                const wope::i32 r = std::max(4 * kS, hw / 2);
                fill_disk(cx + 2 * kS, cy + 2 * kS, r, {38U, 62U, 30U, 255U});
                fill_disk(cx, cy, r, {236U, 230U, 214U, 255U});
                fill_disk(cx, cy, r - 2 * kS, {192U, 78U, 48U, 255U});
                prop_rect(cx - hw, cy - kS, hw * 2, 2 * kS, {242U, 232U, 198U, 255U});
                prop_rect(cx - kS, cy - hh, 2 * kS, hh * 2, {242U, 232U, 198U, 255U});
                fill_disk(cx, cy, 2 * kS, {118U, 78U, 42U, 255U});
            } else if (theme == TrackTheme::Islands) {
                // Red-and-white striped coastal lighthouse!
                const wope::i32 r = std::max(4 * kS, hw / 2 + kS);
                fill_disk(cx + 2 * kS, cy + 2 * kS, r, {24U, 78U, 38U, 255U});
                fill_disk(cx, cy, r, {242U, 244U, 246U, 255U});
                fill_disk(cx, cy, r - 2 * kS, {218U, 42U, 38U, 255U});
                fill_disk(cx, cy, r - 4 * kS, {254U, 236U, 118U, 255U});
            } else if (theme == TrackTheme::Volcano) {
                // Glowing mini volcanic magma vent.
                const wope::i32 r = std::max(4 * kS, hw / 2 + 2 * kS);
                fill_disk(cx, cy, r, {48U, 38U, 40U, 255U});
                fill_disk(cx, cy, (r * 2) / 3, {212U, 52U, 20U, 255U});
                fill_disk(cx, cy, r / 3, {255U, 218U, 64U, 255U});
            } else if (theme == TrackTheme::Clouds) {
                // Golden sky-temple gazebo dome.
                const wope::i32 r = std::max(4 * kS, hw / 2 + 2 * kS);
                fill_disk(cx + kS, cy + kS, r, {136U, 174U, 224U, 255U});
                fill_disk(cx, cy, r, {246U, 248U, 255U, 255U});
                fill_disk(cx, cy, r - 2 * kS, {250U, 204U, 62U, 255U});
                fill_disk(cx, cy, 2 * kS, {255U, 244U, 168U, 255U});
            } else if (theme == TrackTheme::Galaxy) {
                // Cratered floating asteroid rock.
                const wope::i32 r = std::max(3 * kS, hw / 2 + kS);
                fill_disk(cx, cy, r, {96U, 92U, 118U, 255U});
                fill_disk(cx - kS, cy - kS, std::max(2, r - 2 * kS), {124U, 118U, 146U, 255U});
                fill_disk(cx + kS, cy + kS, std::max(1, r / 3), {62U, 58U, 82U, 255U});
                fill_disk(cx - 2 * kS, cy + kS, std::max(1, r / 4), {68U, 64U, 88U, 255U});
            } else if (theme == TrackTheme::Park) {
                // Ornate park fountain or vibrant rose garden bed.
                const wope::i32 r = std::max(4 * kS, hw / 2 + 2 * kS);
                if (prop.variant == 0U) {
                    fill_disk(cx + kS, cy + kS, r, {32U, 74U, 34U, 255U});
                    fill_disk(cx, cy, r, {206U, 204U, 194U, 255U});
                    fill_disk(cx, cy, r - 2 * kS, {54U, 168U, 206U, 255U});
                    fill_disk(cx, cy, 2 * kS, {236U, 248U, 255U, 255U});
                } else {
                    fill_disk(cx, cy, r, {42U, 108U, 46U, 255U});
                    const wope::Color petal = (prop.variant == 1U)
                                                  ? wope::Color{242U, 84U, 122U, 255U}
                                                  : wope::Color{250U, 214U, 64U, 255U};
                    for (wope::i32 dy = -r + 2; dy <= r - 2; dy += 4) {
                        for (wope::i32 dx = -r + 2; dx <= r - 2; dx += 4) {
                            if (dx * dx + dy * dy <= (r - 2) * (r - 2)) {
                                prop_rect(cx + dx, cy + dy, 2, 2, petal);
                            }
                        }
                    }
                }
            } else if (theme == TrackTheme::Arctic) {
                // Snow igloo or blue glacier crystal.
                const wope::i32 r = std::max(4 * kS, hw / 2 + 2 * kS);
                fill_disk(cx + kS, cy + kS, r, {146U, 174U, 198U, 255U});
                fill_disk(cx, cy, r, {236U, 246U, 255U, 255U});
                fill_disk(cx - kS, cy - kS, r / 2, {250U, 254U, 255U, 255U});
                prop_rect(cx + r - 2 * kS, cy - 2 * kS, 4 * kS, 4 * kS, {194U, 220U, 242U, 255U});
            } else if (theme == TrackTheme::Mountains) {
                // Alpine timber chalet with snow roof.
                prop_rect(cx - hw / 2 + kS, cy - hh / 2 + kS, hw, hh, {56U, 60U, 68U, 255U});
                prop_rect(cx - hw / 2, cy - hh / 2, hw, hh, {148U, 102U, 62U, 255U});
                prop_rect(cx - hw / 2 + kS, cy - hh / 2 + kS, hw - 2 * kS, hh / 2,
                          {238U, 246U, 252U, 255U});
            } else {
                // Mossy boulder (Forest) or desert rock cluster (Desert).
                const wope::i32 r = std::max(4 * kS, hw / 2 + kS);
                const wope::Color rbase = (theme == TrackTheme::Desert)
                                              ? wope::Color{174U, 102U, 60U, 255U}
                                              : wope::Color{104U, 110U, 108U, 255U};
                const wope::Color rtop = (theme == TrackTheme::Desert)
                                             ? wope::Color{206U, 134U, 82U, 255U}
                                             : wope::Color{68U, 134U, 64U, 255U};
                fill_disk(cx + kS, cy + kS, r, {48U, 46U, 42U, 255U});
                fill_disk(cx, cy, r, rbase);
                fill_disk(cx - kS, cy - kS, std::max(2, r / 2), rtop);
            }
        } else {
            // kPropTree: Theme-tailored trees (palms, cacti, snow pines, woodland, oaks).
            const wope::i32 r = std::max(4 * kS, hw);
            const wope::i32 sh_off = 2 * kS;
            if (theme == TrackTheme::Beach || theme == TrackTheme::Islands) {
                // Star-frond tropical palm tree!
                const wope::Color p_shadow = (theme == TrackTheme::Beach)
                                                 ? wope::Color{168U, 144U, 96U, 255U}
                                                 : wope::Color{28U, 82U, 40U, 255U};
                for (int frond = 0; frond < 6; ++frond) {
                    const wope::f32 ang =
                        static_cast<wope::f32>(frond) * (kTwoPi / 6.0F) +
                        static_cast<wope::f32>(prop.variant) * 0.35F;
                    const wope::f32 ca = std::cos(ang);
                    const wope::f32 sa = std::sin(ang);
                    for (wope::i32 step = 1; step <= r; ++step) {
                        const wope::i32 fx = cx + static_cast<wope::i32>(std::lround(ca * step));
                        const wope::i32 fy = cy + static_cast<wope::i32>(std::lround(sa * step));
                        prop_rect(fx + sh_off - 1, fy + sh_off - 1, 3, 3, p_shadow);
                    }
                }
                for (int frond = 0; frond < 6; ++frond) {
                    const wope::f32 ang =
                        static_cast<wope::f32>(frond) * (kTwoPi / 6.0F) +
                        static_cast<wope::f32>(prop.variant) * 0.35F;
                    const wope::f32 ca = std::cos(ang);
                    const wope::f32 sa = std::sin(ang);
                    for (wope::i32 step = 1; step <= r; ++step) {
                        const wope::i32 fx = cx + static_cast<wope::i32>(std::lround(ca * step));
                        const wope::i32 fy = cy + static_cast<wope::i32>(std::lround(sa * step));
                        const wope::i32 w = (step < r * 2 / 3) ? 4 : 3;
                        const wope::Color fc = (step > r / 2)
                                                   ? wope::Color{96U, 188U, 64U, 255U}
                                                   : wope::Color{48U, 138U, 52U, 255U};
                        prop_rect(fx - w / 2, fy - w / 2, w, w, fc);
                    }
                }
                fill_disk(cx, cy, 2 * kS, {126U, 82U, 42U, 255U});
            } else if (theme == TrackTheme::Desert) {
                // Desert saguaro cactus with classic side arms.
                const wope::i32 cr = std::max(3 * kS, r / 2);
                prop_rect(cx - cr / 2 + sh_off, cy - cr + sh_off, cr, cr * 2,
                          {148U, 108U, 62U, 255U});
                prop_rect(cx - cr / 2, cy - cr, cr, cr * 2, {48U, 128U, 64U, 255U});
                prop_rect(cx - cr / 2 + 1, cy - cr + 1, std::max(1, cr - 2), cr * 2 - 2,
                          {72U, 162U, 78U, 255U});
                prop_rect(cx - cr - kS, cy - cr / 2, cr, cr / 2, {52U, 136U, 66U, 255U});
                prop_rect(cx + cr / 2, cy - cr / 4, cr, cr / 2, {52U, 136U, 66U, 255U});
            } else {
                // Rounded canopy tree (snow-dusted pines on Arctic/Mountains, rich woodland on Forest, lush oaks on Park/Village).
                const bool snow_pine =
                    track.palette.is_ice_track || theme == TrackTheme::Mountains;
                const wope::Color shadow_col =
                    track.palette.is_ice_track
                        ? wope::Color{142U, 168U, 192U, 255U}
                        : (theme == TrackTheme::Mountains ? wope::Color{56U, 62U, 70U, 255U}
                                                          : wope::Color{22U, 48U, 24U, 255U});
                for (wope::i32 dy = -r; dy <= r + sh_off; ++dy) {
                    for (wope::i32 dx = -r; dx <= r + sh_off; ++dx) {
                        const wope::i32 s_d2 =
                            (dx - sh_off) * (dx - sh_off) + (dy - sh_off) * (dy - sh_off);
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
                        const wope::u32 h = wope::hash_2d(static_cast<wope::u32>(std::max(0, cx + dx)),
                                                    static_cast<wope::u32>(std::max(0, cy + dy)));
                        wope::Color col{};
                        if (snow_pine) {
                            col = {26U, 72U, 78U, 255U};
                            if (dx + dy < -r / 4) {
                                col = (h & 1U) == 0U ? wope::Color{226U, 242U, 252U, 255U}
                                                     : wope::Color{198U, 224U, 244U, 255U};
                            } else if (dx + dy < r / 3) {
                                col = (h & 1U) == 0U ? wope::Color{38U, 96U, 98U, 255U}
                                                     : wope::Color{26U, 72U, 78U, 255U};
                            }
                        } else if (theme == TrackTheme::Forest && prop.variant == 2U) {
                            // Warm autumn gold/amber woodland tree accent in Suzuka Forest.
                            col = {152U, 76U, 30U, 255U};
                            if (dx + dy < -r / 3) {
                                col = (h & 1U) == 0U ? wope::Color{232U, 162U, 54U, 255U}
                                                     : wope::Color{212U, 134U, 42U, 255U};
                            } else if (dx + dy < r / 3) {
                                col = (h & 1U) == 0U ? wope::Color{186U, 102U, 36U, 255U}
                                                     : wope::Color{164U, 84U, 32U, 255U};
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
                            if (theme == TrackTheme::Village && prop.variant == 2U &&
                                (h & 31U) == 0U) {
                                col = {224U, 64U, 64U, 255U};  // Orchard apples!
                            }
                        }
                        prop_px(cx + dx, cy + dy, col);
                    }
                }
            }
        }
    }
}

void draw_f1_car_frame(wope::PixelBuffer& sheet, wope::u32 col, wope::u32 row,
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
            const wope::f32 lx = dx * ca + dy * sa;
            const wope::f32 ly = -dx * sa + dy * ca;
            const wope::f32 aly = std::abs(ly);

            bool hit = false;
            wope::Color c{};

            if (lx >= 7.1F && lx <= 9.2F && aly <= 4.7F) {
                hit = true;
                c = aly >= 3.8F ? driver.secondary_color : driver.primary_color;
                if (lx >= 8.4F && aly <= 3.6F) {
                    c = driver.accent_color;
                }
            } else if (lx >= 4.0F && lx <= 5.4F && aly >= 1.2F && aly <= 3.5F) {
                hit = true;
                c = carbon;
            } else if (lx >= 3.1F && lx <= 6.2F && aly >= 2.8F && aly <= 5.0F) {
                hit = true;
                const bool tread_hi = (tire_phase == 0U)
                                          ? ((lx >= 3.5F && lx <= 4.35F) || lx >= 5.45F)
                                          : (lx >= 4.35F && lx <= 5.45F);
                c = (tread_hi && aly <= 4.6F) ? tire_hi : tire;
            } else if (lx >= -7.4F && lx <= -3.7F && aly >= 2.9F && aly <= 5.3F) {
                hit = true;
                const bool tread_hi = (tire_phase == 0U)
                                          ? ((lx >= -6.9F && lx <= -5.85F) || lx >= -4.75F)
                                          : (lx >= -5.85F && lx <= -4.75F);
                c = (tread_hi && aly <= 4.9F) ? tire_hi : tire;
            } else if (lx >= -9.3F && lx <= -7.1F && aly <= 4.4F) {
                hit = true;
                c = aly >= 3.6F ? driver.accent_color : driver.secondary_color;
            } else if (lx > 1.8F && lx <= 8.5F) {
                const wope::f32 half_nose = 1.65F - (lx - 1.8F) * 0.14F;
                if (aly <= half_nose) {
                    hit = true;
                    c = (aly < 0.55F && lx > 4.2F) ? driver.secondary_color : driver.primary_color;
                }
            }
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
                sheet.set_pixel(base_x + static_cast<wope::i32>(px),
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
                sheet.set_pixel(base_x + static_cast<wope::i32>(px),
                                base_y + static_cast<wope::i32>(py), outline);
            }
        }
    }
}

struct RefinedTrackSample {
    SurfaceType surface{SurfaceType::Grass};
    wope::f32 signed_off{1000.0F};
    wope::f32 arc_s{0.0F};
    wope::f32 elevation{0.0F};
    wope::u8 layer{kTrackLayerGround};
    bool is_bridge{false};
};

[[nodiscard]] inline wope::f32 wrapped_arc_distance(wope::f32 a, wope::f32 b,
                                                    wope::f32 total_len) noexcept {
    if (total_len <= 0.0F) {
        return std::abs(a - b);
    }
    const wope::f32 d = std::abs(a - b);
    return std::min(d, std::max(0.0F, total_len - d));
}

[[nodiscard]] inline RefinedTrackSample refine_track_surface(const TrackData& track,
                                                             const TrackCell& coarse_cell,
                                                             wope::Vec2 world_pos) noexcept {
    const wope::f32 coarse_signed = static_cast<wope::f32>(coarse_cell.signed_offset_q) / 16.0F;
    const wope::usize n = track.samples.size();
    if (n == 0U || std::abs(coarse_signed) > track.corridor_half_width + 32.0F) {
        const SplineSample* smp =
            (n > 0U) ? &track.samples[static_cast<wope::usize>(coarse_cell.nearest_sample) % n]
                     : nullptr;
        return RefinedTrackSample{
            .surface = coarse_cell.surface,
            .signed_off = coarse_signed,
            .arc_s = smp != nullptr ? smp->arc_s : 0.0F,
            .elevation = smp != nullptr ? smp->elevation : 0.0F,
            .layer = smp != nullptr ? smp->layer : kTrackLayerGround,
            .is_bridge = (coarse_cell.flags & kTrackCellBridge) != 0U,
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
    const bool is_bridge = (best_t < 0.5F) ? a.is_bridge : b.is_bridge;
    const wope::u8 layer = (best_t < 0.5F) ? a.layer : b.layer;
    const wope::f32 elevation = a.elevation + best_t * (b.elevation - a.elevation);
    const bool is_deck = is_bridge || (layer == kTrackLayerOverpass);

    SurfaceType surface = SurfaceType::Grass;
    if (abs_off <= track.road_half_width) {
        surface = track.palette.is_ice_track ? SurfaceType::Ice : SurfaceType::Asphalt;
    } else if (abs_off <= track.road_half_width + track.kerb_width && abs_curv > 0.0045F) {
        surface = SurfaceType::Kerb;
    } else if (abs_off < track.corridor_half_width) {
        if (!is_deck && abs_curv > 0.0050F &&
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
        .elevation = elevation,
        .layer = layer,
        .is_bridge = is_bridge,
    };
}

}  // namespace

wope::Color weather_clear_color(const TrackPalette& palette, WeatherType weather) noexcept {
    wope::Color base = palette.has_water_backdrop ? palette.water_a : palette.turf_a;
    if (palette.theme == TrackTheme::Beach) {
        base = palette.water_a;
    } else if (palette.theme == TrackTheme::Clouds) {
        base = palette.water_a;
    }
    return tint_pixel_for_weather(base, weather, SurfaceType::Grass, palette.is_ice_track, 0U, 0U,
                                  0U, false, palette.theme);
}

std::vector<wope::u8> build_track_texture_rgba(const TrackData& track, WeatherType weather) {
    wope::PixelBuffer buf(kTrackTexWidth, kTrackTexHeight);
    const auto& pal = track.palette;
    const TrackTheme theme = pal.theme;
    constexpr wope::u32 kTexPerGrid = kGridCellSize * kWorldArtScale;
    const bool has_overpass = track.has_overpass && !track.overpass_grid.empty();
    const wope::i32 overpass_shadow_q_limit =
        static_cast<wope::i32>((track.corridor_half_width + 24.0F) * 16.0F);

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
            const wope::u32 h = wope::hash_2d(x, y);

            wope::Color col = pal.turf_a;
            bool is_limit_line = false;
            switch (sample.surface) {
                case SurfaceType::Asphalt: {
                    if (sample.is_bridge) {
                        // Planked timber & steel ocean bridge deck!
                        const wope::i32 plank = static_cast<wope::i32>(std::floor(sample.arc_s / 3.5F));
                        const wope::f32 plank_frac = sample.arc_s - std::floor(sample.arc_s / 3.5F) * 3.5F;
                        const bool joint = (std::fmod(sample.arc_s, 28.0F) < 1.1F);
                        if (joint) {
                            col = {82U, 92U, 106U, 255U};  // Steel expansion joint!
                        } else if (plank_frac < 0.45F) {
                            col = pal.accent_b;
                        } else {
                            col = ((plank & 1) == 0) ? pal.accent_a
                                                     : wope::Color{148U, 102U, 60U, 255U};
                            if ((h & 7U) == 0U) {
                                col = pal.accent_b;
                            }
                        }
                        if (abs_off < track.road_half_width * 0.36F && (h & 3U) == 0U) {
                            col = {118U, 80U, 46U, 255U};  // Worn bridge tire path.
                        }
                        if (abs_off >= track.road_half_width - 1.35F) {
                            col = {252U, 214U, 72U, 255U};  // Gold bridge lane stripes.
                            is_limit_line = true;
                        }
                    } else if (theme == TrackTheme::Galaxy) {
                        // Sleek cosmic titanium starway with glowing neon energy center & grid seams.
                        col = ((h & 7U) == 0U) ? pal.asphalt_b : pal.asphalt_a;
                        const bool grid_seam = std::fmod(sample.arc_s, 18.0F) < 0.75F;
                        if (grid_seam) {
                            col = {52U, 72U, 114U, 255U};
                        }
                        if (abs_off < 1.3F) {
                            col = {216U, 92U, 255U, 255U};  // Glowing neon center guide!
                            is_limit_line = true;
                        } else if (abs_off < track.road_half_width * 0.44F && (h & 3U) != 0U) {
                            col = pal.groove;
                        }
                        if (abs_off >= track.road_half_width - 1.4F) {
                            col = pal.line_white;
                            is_limit_line = true;
                        }
                    } else if (theme == TrackTheme::Clouds) {
                        // Pearl-marble skyway deck with golden lane trim.
                        const bool tile =
                            ((static_cast<wope::i32>(std::floor(sample.arc_s / 14.0F)) +
                              static_cast<wope::i32>(std::floor((sample.signed_off + 64.0F) / 14.0F))) &
                             1) == 0;
                        col = tile ? pal.asphalt_a : pal.asphalt_b;
                        if (abs_off < track.road_half_width * 0.40F && (h & 3U) != 0U) {
                            col = pal.groove;
                        }
                        if (abs_off >= track.road_half_width - 1.35F) {
                            col = pal.line_white;
                            is_limit_line = true;
                        }
                    } else if (theme == TrackTheme::Village) {
                        // Cobblestone-textured countryside road with worn tire lanes.
                        const wope::i32 brick =
                            (static_cast<wope::i32>(std::floor(sample.arc_s / 5.0F)) +
                             static_cast<wope::i32>(std::floor((sample.signed_off + 64.0F) / 4.5F))) &
                            1;
                        col = brick == 0 ? pal.asphalt_a : pal.asphalt_b;
                        if (abs_off < track.road_half_width * 0.42F && (h & 3U) != 0U) {
                            col = pal.groove;
                        }
                        if (abs_off >= track.road_half_width - 1.25F) {
                            col = pal.line_white;
                            is_limit_line = true;
                        }
                    } else {
                        col = ((h & 7U) == 0U) ? pal.asphalt_b : pal.asphalt_a;
                        if (abs_off < track.road_half_width * 0.42F) {
                            if ((h & 3U) != 0U) {
                                col = pal.groove;
                            }
                        } else if (abs_off < track.road_half_width * 0.52F && (h & 7U) == 1U) {
                            col = pal.groove;
                        }
                        if (abs_off >= track.road_half_width - 1.25F) {
                            col = pal.line_white;
                            is_limit_line = true;
                        }
                    }
                    break;
                }
                case SurfaceType::Ice: {
                    const wope::u32 sheen = ((x * 2U + y) / (18U * kWorldArtScale)) & 1U;
                    col = sheen == 0U ? pal.asphalt_a : pal.asphalt_b;
                    if (abs_off < track.road_half_width * 0.42F && (h & 3U) != 0U) {
                        col = pal.groove;
                    }
                    if ((h & 31U) == 0U) {
                        col = {214U, 240U, 255U, 255U};
                    } else if ((h & 127U) == 7U) {
                        col = {184U, 224U, 246U, 255U};
                    }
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
                        col = pal.is_ice_track
                                  ? wope::Color{152U, 182U, 208U, 255U}
                                  : (theme == TrackTheme::Galaxy
                                         ? wope::Color{82U, 64U, 134U, 255U}
                                         : (theme == TrackTheme::Volcano
                                                ? wope::Color{124U, 54U, 34U, 255U}
                                                : wope::Color{138U, 122U, 88U, 255U}));
                    }
                    break;
                }
                case SurfaceType::Barrier: {
                    const wope::i32 seg = static_cast<wope::i32>(std::floor(sample.arc_s / 14.0F));
                    if (sample.is_bridge) {
                        // Riveted steel suspension bridge truss guardrail.
                        if (abs_off < track.corridor_half_width + 1.4F ||
                            abs_off > track.corridor_half_width + 6.4F) {
                            col = {46U, 54U, 66U, 255U};
                        } else {
                            col = (seg & 1) == 0 ? wope::Color{212U, 54U, 44U, 255U}
                                                 : wope::Color{232U, 238U, 244U, 255U};
                        }
                    } else if (abs_off < track.corridor_half_width + 1.25F ||
                               abs_off > track.corridor_half_width + 6.75F) {
                        col = (theme == TrackTheme::Galaxy) ? wope::Color{18U, 22U, 42U, 255U}
                                                            : wope::Color{22U, 24U, 28U, 255U};
                    } else {
                        col = (seg & 1) == 0 ? pal.barrier_a : pal.barrier_b;
                    }
                    break;
                }
                case SurfaceType::Grass:
                default: {
                    if (sample.is_bridge && abs_off < track.corridor_half_width) {
                        // Steel & timber bridge shoulder walkway inside bridge guardrails.
                        const bool truss =
                            (static_cast<wope::i32>(std::floor(sample.arc_s / 7.0F)) & 1) == 0;
                        col = truss ? wope::Color{116U, 126U, 140U, 255U}
                                    : wope::Color{96U, 106U, 120U, 255U};
                        break;
                    }

                    // Theme-specific off-track landscape rendering!
                    if (theme == TrackTheme::Islands) {
                        const wope::f32 lsdf =
                            std::min(track.land_signed_distance({wx, wy}),
                                     track.feature_signed_distance({wx, wy}));
                        if (lsdf < -12.0F) {
                            // Lush tropical island grass interior.
                            const wope::u32 stripe = ((x + y) / (16U * kWorldArtScale)) & 1U;
                            col = stripe == 0U ? pal.turf_a : pal.turf_b;
                            if ((h & 15U) == 0U) {
                                col = pal.turf_b;
                            }
                        } else if (lsdf < 0.0F) {
                            // Golden sandy beach ring around each island.
                            col = ((h & 3U) == 0U) ? pal.gravel_b : pal.gravel_a;
                        } else if (lsdf < 5.0F) {
                            // Frothy white ocean surf hugging island coastlines.
                            const bool foam = ((x + y * 2U) & 7U) < 5U || (h & 3U) == 0U;
                            col = foam ? wope::Color{232U, 248U, 252U, 255U}
                                       : wope::Color{66U, 206U, 218U, 255U};
                        } else if (lsdf < 18.0F) {
                            // Bright shallow turquoise coral lagoon.
                            const bool wave = (((x + y * 2U) / (12U * kWorldArtScale)) & 1U) == 0U;
                            col = wave ? wope::Color{44U, 188U, 212U, 255U}
                                       : wope::Color{34U, 168U, 198U, 255U};
                        } else {
                            // Open deep ocean water with dark drop shadow right beside bridges!
                            const bool bridge_shadow =
                                sample.is_bridge && abs_off >= track.corridor_half_width + 7.5F &&
                                abs_off < track.corridor_half_width + 15.0F;
                            if (bridge_shadow) {
                                col = {12U, 72U, 106U, 255U};
                            } else {
                                const bool wave =
                                    (((x + y * 2U) / (14U * kWorldArtScale)) & 1U) == 0U;
                                col = wave ? pal.water_a : pal.water_b;
                                if ((h & 63U) == 0U) {
                                    col = {152U, 224U, 240U, 255U};
                                }
                            }
                        }
                    } else if (theme == TrackTheme::Beach) {
                        const wope::f32 lsdf = track.land_signed_distance({wx, wy});
                        if (lsdf > 14.0F) {
                            const bool wave = (((x + y * 2U) / (14U * kWorldArtScale)) & 1U) == 0U;
                            col = wave ? pal.water_a : pal.water_b;
                            if ((h & 47U) == 0U) {
                                col = pal.accent_a;
                            }
                        } else if (lsdf > 4.0F) {
                            col = pal.accent_b;
                            if ((h & 7U) == 0U) {
                                col = pal.water_b;
                            }
                        } else if (lsdf > 0.0F) {
                            // Rolling white ocean foam shoreline.
                            col = ((h & 3U) != 0U) ? pal.accent_a : pal.accent_b;
                        } else {
                            // Warm wind-rippled golden beach sand with occasional tiny shells.
                            const wope::f32 ripple = std::sin(wy * 0.24F + std::sin(wx * 0.045F) * 2.4F);
                            col = ripple > 0.15F ? pal.turf_a : pal.turf_b;
                            if ((h & 255U) == 3U) {
                                col = {248U, 240U, 232U, 255U};  // Tiny seashell.
                            } else if ((h & 15U) == 0U) {
                                col = pal.turf_b;
                            }
                        }
                    } else if (theme == TrackTheme::Village) {
                        if (abs_off < track.corridor_half_width) {
                            // Cobblestone village verges inside the corridor.
                            col = ((h & 3U) == 0U) ? pal.gravel_b : pal.gravel_a;
                        } else {
                            // Patchwork pastures & golden plowed wheat fields!
                            const wope::u32 patch_x = static_cast<wope::u32>(wx / 112.0F);
                            const wope::u32 patch_y = static_cast<wope::u32>(wy / 96.0F);
                            const bool is_wheat = ((patch_x + patch_y) & 1U) == 1U;
                            if (is_wheat) {
                                const bool furrow = ((y / (4U * kWorldArtScale)) & 1U) == 0U;
                                col = furrow ? pal.accent_a : pal.accent_b;
                                if ((h & 15U) == 0U) {
                                    col = pal.accent_b;
                                }
                            } else {
                                const wope::u32 stripe = ((x + y) / (16U * kWorldArtScale)) & 1U;
                                col = stripe == 0U ? pal.turf_a : pal.turf_b;
                            }
                        }
                    } else if (theme == TrackTheme::Desert) {
                        const wope::f32 fsdf = track.feature_signed_distance({wx, wy});
                        if (fsdf < -8.0F) {
                            // Shimmering desert oasis water pool.
                            const bool wave = (((x + y) / (10U * kWorldArtScale)) & 1U) == 0U;
                            col = wave ? pal.water_a : pal.water_b;
                            if ((h & 31U) == 0U) {
                                col = {174U, 238U, 242U, 255U};
                            }
                        } else if (fsdf < 4.0F) {
                            // Lush green oasis vegetation bank.
                            col = ((h & 3U) == 0U) ? wope::Color{56U, 134U, 58U, 255U}
                                                   : wope::Color{76U, 158U, 68U, 255U};
                        } else {
                            // Curved desert dune wind-ripple striations.
                            const wope::f32 dune = std::sin(wy * 0.16F + std::sin(wx * 0.03F) * 3.0F);
                            col = dune > 0.0F ? pal.turf_a : pal.turf_b;
                            if (dune > 0.78F && (h & 3U) == 0U) {
                                col = {238U, 188U, 118U, 255U};
                            } else if ((h & 31U) == 0U) {
                                col = pal.accent_a;
                            }
                        }
                    } else if (theme == TrackTheme::Mountains) {
                        // Stratified rocky granite mountain contours + snow-dusted outer ridges.
                        const wope::f32 elev = std::sin(wx * 0.018F) * 28.0F +
                                               std::cos(wy * 0.022F) * 24.0F +
                                               std::sin((wx + wy) * 0.012F) * 18.0F;
                        const wope::i32 band = static_cast<wope::i32>(std::floor(elev / 12.0F));
                        if (elev > 44.0F && abs_off > track.corridor_half_width + 18.0F) {
                            col = ((h & 3U) == 0U) ? pal.accent_b : pal.accent_a;
                        } else if ((band & 1) == 0) {
                            col = pal.turf_a;
                        } else {
                            col = pal.turf_b;
                        }
                        if ((h & 15U) == 0U) {
                            col = {74U, 80U, 90U, 255U};
                        }
                    } else if (theme == TrackTheme::Volcano) {
                        const wope::f32 fsdf = track.feature_signed_distance({wx, wy});
                        if (fsdf < 0.0F && abs_off > track.corridor_half_width + 8.0F) {
                            // Blazing molten caldera lava lake!
                            const wope::f32 swirl =
                                std::sin(wx * 0.07F + std::cos(wy * 0.06F) * 2.2F) * 6.0F;
                            const wope::f32 depth = fsdf + swirl;
                            if (depth < -26.0F) {
                                col = ((h & 3U) == 0U) ? pal.water_b : pal.accent_a;
                            } else if (depth < -10.0F) {
                                col = ((h & 3U) == 0U) ? pal.accent_a : pal.water_b;
                            } else if (depth < -3.0F) {
                                col = pal.water_a;
                            } else {
                                col = pal.accent_b;
                            }
                        } else {
                            // Organic domain-warped basalt fissures glowing brightest near the caldera.
                            const wope::f32 warp_x = wx + std::sin(wy * 0.028F + 0.7F) * 24.0F +
                                                     std::cos(wx * 0.017F) * 14.0F;
                            const wope::f32 warp_y = wy + std::cos(wx * 0.025F - 0.4F) * 24.0F +
                                                     std::sin(wy * 0.019F) * 14.0F;
                            const wope::f32 vein = std::abs(
                                std::sin(warp_x * 0.024F + std::cos(warp_y * 0.029F) * 1.8F));
                            const bool near_caldera = fsdf < 54.0F;
                            const wope::f32 crack_thresh = near_caldera ? 0.048F : 0.024F;
                            const bool crack = (vein < crack_thresh) &&
                                               abs_off > track.corridor_half_width + 12.0F;
                            if (crack) {
                                if (near_caldera && vein < 0.022F) {
                                    col = {226U, 82U, 24U, 255U};
                                } else {
                                    col = ((h & 3U) == 0U) ? wope::Color{178U, 52U, 22U, 255U}
                                                           : wope::Color{122U, 34U, 20U, 255U};
                                }
                            } else {
                                const wope::u32 tile = ((x + y) / (14U * kWorldArtScale)) & 1U;
                                col = tile == 0U ? pal.turf_a : pal.turf_b;
                                if ((h & 15U) == 0U) {
                                    col = {28U, 22U, 24U, 255U};
                                }
                            }
                        }
                    } else if (theme == TrackTheme::Clouds) {
                        if (abs_off < track.corridor_half_width) {
                            // Airy sunlit cloud-ledge shoulder around the floating skyway.
                            col = ((h & 3U) == 0U) ? pal.gravel_b : pal.gravel_a;
                        } else {
                            // Soft billowing cumulus cloud-sea floating over luminous sky blue!
                            const wope::f32 cw_x = wx + std::sin(wy * 0.014F) * 18.0F;
                            const wope::f32 cw_y = wy + std::cos(wx * 0.013F) * 16.0F;
                            const wope::f32 cloud_val =
                                std::sin(cw_x * 0.018F + 0.5F) * std::cos(cw_y * 0.020F) +
                                0.42F * std::cos(cw_x * 0.031F - 0.9F) *
                                    std::sin(cw_y * 0.029F + 0.4F);
                            if (cloud_val > 0.36F) {
                                col = (cloud_val > 0.62F) ? pal.accent_a : pal.accent_b;
                            } else if (cloud_val > 0.14F) {
                                col = (((x + y) & 1U) == 0U) ? pal.accent_b
                                                             : wope::Color{154U, 208U, 248U, 255U};
                            } else {
                                const wope::u32 band = (y / (36U * kWorldArtScale)) & 1U;
                                col = band == 0U ? pal.turf_a : pal.turf_b;
                            }
                        }
                    } else if (theme == TrackTheme::Galaxy) {
                        if (abs_off < track.corridor_half_width) {
                            // Cosmic dark-violet force-deck shoulder.
                            col = ((h & 7U) == 0U) ? pal.gravel_a : pal.gravel_b;
                        } else {
                            // Soft organic deep-space cosmic nebula clouds + crisp starfield!
                            const wope::f32 gx_w =
                                wx * 0.0085F + std::sin(wy * 0.0095F + 0.6F) * 1.4F;
                            const wope::f32 gy_w =
                                wy * 0.0090F + std::cos(wx * 0.0080F - 0.8F) * 1.3F;
                            const wope::f32 neb1 =
                                0.60F * std::sin(gx_w) * std::cos(gy_w) +
                                0.40F * std::sin(gx_w * 1.7F - gy_w * 1.2F + 1.1F);
                            const wope::f32 neb2 =
                                0.60F * std::cos(gx_w * 1.1F + 1.8F) * std::sin(gy_w * 1.3F - 0.5F) +
                                0.40F * std::cos(gx_w * 0.9F + gy_w * 1.6F);
                            col = pal.turf_a;
                            const bool dither_25 = ((x & 1U) == 0U) && ((y & 1U) == 0U);
                            const bool dither_50 = ((x + y) & 1U) == 0U;
                            if (neb1 > 0.32F) {
                                if (neb1 > 0.64F && dither_50) {
                                    col = {66U, 28U, 102U, 255U};
                                } else if (neb1 > 0.46F && dither_50) {
                                    col = {42U, 20U, 72U, 255U};
                                } else if (dither_25) {
                                    col = {26U, 16U, 50U, 255U};
                                }
                                if (neb1 > 0.78F && dither_25 && (h & 3U) == 0U) {
                                    col = pal.accent_a;
                                }
                            } else if (neb2 > 0.36F) {
                                if (neb2 > 0.66F && dither_50) {
                                    col = {18U, 56U, 96U, 255U};
                                } else if (neb2 > 0.50F && dither_50) {
                                    col = {14U, 38U, 70U, 255U};
                                } else if (dither_25) {
                                    col = {12U, 24U, 52U, 255U};
                                }
                                if (neb2 > 0.78F && dither_25 && (h & 3U) == 0U) {
                                    col = pal.accent_b;
                                }
                            }
                            // Crisp deep-space stars.
                            if ((h & 511U) == 0U) {
                                col = {246U, 250U, 255U, 255U};
                            } else if ((h & 1023U) == 17U) {
                                col = {112U, 232U, 255U, 255U};
                            } else if ((h & 1023U) == 73U) {
                                col = {252U, 214U, 128U, 255U};
                            } else if ((h & 1023U) == 141U) {
                                col = {242U, 126U, 252U, 255U};
                            }
                        }
                    } else if (pal.has_water_backdrop && abs_off > track.corridor_half_width + 26.0F) {
                        // Sparkling harbor water outside Monaco City quay.
                        const bool wave = (((x + y * 2U) / (14U * kWorldArtScale)) & 1U) == 0U;
                        col = wave ? pal.water_a : pal.water_b;
                        if ((h & 63U) == 0U) {
                            col = {144U, 214U, 232U, 255U};
                        }
                    } else if (pal.has_water_backdrop &&
                               abs_off > track.corridor_half_width + 23.0F) {
                        const bool joint =
                            (static_cast<wope::i32>(std::floor(sample.arc_s / 6.0F)) & 1) == 0 &&
                            std::fmod(sample.arc_s, 6.0F) < 0.45F;
                        col = joint ? wope::Color{156U, 164U, 174U, 255U}
                                    : wope::Color{206U, 212U, 218U, 255U};
                    } else if ((theme == TrackTheme::Park || theme == TrackTheme::Forest) &&
                               !track.feature_zones.empty() &&
                               track.feature_signed_distance({wx, wy}) < 3.0F &&
                               abs_off > track.corridor_half_width + 10.0F) {
                        // Park pond (Monza Park) or forest creek pool (Suzuka Forest).
                        const wope::f32 fsdf = track.feature_signed_distance({wx, wy});
                        if (fsdf >= -2.5F) {
                            col = (theme == TrackTheme::Park)
                                      ? pal.accent_a
                                      : wope::Color{138U, 126U, 98U, 255U};
                        } else {
                            const bool wave = (((x + y) / (12U * kWorldArtScale)) & 1U) == 0U;
                            col = wave ? pal.water_a : pal.water_b;
                            if ((h & 63U) == 0U) {
                                col = {174U, 234U, 246U, 255U};
                            }
                        }
                    } else {
                        // Mowed diagonal grass stripes (or concrete quay tiles on Monaco City).
                        const wope::u32 stripe = ((x + y) / (16U * kWorldArtScale)) & 1U;
                        col = stripe == 0U ? pal.turf_a : pal.turf_b;
                        if ((h & 15U) == 0U) {
                            col = pal.turf_b;
                        }
                    }
                    break;
                }
            }

            if (has_overpass) {
                // Cast a tapered SE drop shadow from the elevated Layer 1 overpass onto Layer 0.
                const wope::f32 probe_wx = wx - 5.5F;
                const wope::f32 probe_wy = wy - 6.5F;
                if (probe_wx >= 0.0F && probe_wx < static_cast<wope::f32>(kTrackWidth) &&
                    probe_wy >= 0.0F && probe_wy < static_cast<wope::f32>(kTrackHeight)) {
                    const wope::u32 pgx = std::min<wope::u32>(
                        kGridWidth - 1U, static_cast<wope::u32>(probe_wx) / kGridCellSize);
                    const wope::u32 pgy = std::min<wope::u32>(
                        kGridHeight - 1U, static_cast<wope::u32>(probe_wy) / kGridCellSize);
                    const TrackCell& pcell = track.overpass_grid
                        [static_cast<wope::usize>(pgy) * static_cast<wope::usize>(kGridWidth) +
                         static_cast<wope::usize>(pgx)];
                    if (std::abs(static_cast<wope::i32>(pcell.signed_offset_q)) <=
                        overpass_shadow_q_limit) {
                        const RefinedTrackSample probe =
                            refine_track_surface(track, pcell, {probe_wx, probe_wy});
                        if (probe.layer == kTrackLayerOverpass && probe.elevation >= 0.35F) {
                            const wope::f32 sh_wx = wx - 6.0F * probe.elevation;
                            const wope::f32 sh_wy = wy - 7.0F * probe.elevation;
                            if (sh_wx >= 0.0F && sh_wx < static_cast<wope::f32>(kTrackWidth) &&
                                sh_wy >= 0.0F && sh_wy < static_cast<wope::f32>(kTrackHeight)) {
                                const wope::u32 sgx = std::min<wope::u32>(
                                    kGridWidth - 1U,
                                    static_cast<wope::u32>(sh_wx) / kGridCellSize);
                                const wope::u32 sgy = std::min<wope::u32>(
                                    kGridHeight - 1U,
                                    static_cast<wope::u32>(sh_wy) / kGridCellSize);
                                const TrackCell& scell = track.overpass_grid
                                    [static_cast<wope::usize>(sgy) *
                                         static_cast<wope::usize>(kGridWidth) +
                                     static_cast<wope::usize>(sgx)];
                                const RefinedTrackSample ov =
                                    refine_track_surface(track, scell, {sh_wx, sh_wy});
                                const wope::f32 ov_abs = std::abs(ov.signed_off);
                                const bool on_other_span =
                                    (abs_off > track.corridor_half_width + 7.5F) ||
                                    (wrapped_arc_distance(sample.arc_s, ov.arc_s,
                                                          track.total_length) > 65.0F);
                                if (on_other_span && ov.layer == kTrackLayerOverpass &&
                                    ov.elevation >= 0.48F &&
                                    ov_abs <= track.corridor_half_width + 10.5F) {
                                    const wope::u32 sr = (theme == TrackTheme::Clouds) ? 62U : 54U;
                                    const wope::u32 sg = (theme == TrackTheme::Clouds) ? 66U : 56U;
                                    const wope::u32 sb = (theme == TrackTheme::Clouds) ? 78U : 64U;
                                    col = {
                                        static_cast<wope::u8>(
                                            (static_cast<wope::u32>(col.r) * sr) / 100U),
                                        static_cast<wope::u8>(
                                            (static_cast<wope::u32>(col.g) * sg) / 100U),
                                        static_cast<wope::u8>(
                                            (static_cast<wope::u32>(col.b) * sb) / 100U),
                                        255U,
                                    };
                                }
                            }
                        }
                    }
                }
            }

            col = tint_pixel_for_weather(col, weather, sample.surface, pal.is_ice_track, x, y, h,
                                         !is_limit_line, theme);
            buf.set_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y), col);
        }
    }

    draw_start_line_and_sectors(buf, track);
    draw_props(buf, track, weather);

    return buf.take_sanitized(wope::TextureAlphaMode::Opaque);
}

std::vector<wope::u8> build_overpass_texture_rgba(const TrackData& track, WeatherType weather) {
    if (!track.has_overpass || track.overpass_grid.empty()) {
        return {};
    }

    wope::PixelBuffer buf(kTrackTexWidth, kTrackTexHeight);
    const auto& pal = track.palette;
    const TrackTheme theme = pal.theme;
    constexpr wope::u32 kTexPerGrid = kGridCellSize * kWorldArtScale;
    const wope::f32 deck_edge = track.corridor_half_width + 8.0F;
    const wope::f32 rim_edge = deck_edge + 2.5F;
    const wope::i32 coarse_q_limit = static_cast<wope::i32>((rim_edge + 18.0F) * 16.0F);

    auto lift_rgb = [](wope::Color c, wope::i32 delta) noexcept -> wope::Color {
        return {
            static_cast<wope::u8>(std::clamp(static_cast<wope::i32>(c.r) + delta, 0, 255)),
            static_cast<wope::u8>(std::clamp(static_cast<wope::i32>(c.g) + delta, 0, 255)),
            static_cast<wope::u8>(std::clamp(static_cast<wope::i32>(c.b) + delta, 0, 255)),
            255U,
        };
    };

    for (wope::u32 y = 0U; y < kTrackTexHeight; ++y) {
        const wope::u32 gy = y / kTexPerGrid;
        const wope::f32 wy = (static_cast<wope::f32>(y) + 0.5F) / kWorldArtScaleF;
        const wope::usize row_off =
            static_cast<wope::usize>(gy) * static_cast<wope::usize>(kGridWidth);
        for (wope::u32 x = 0U; x < kTrackTexWidth; ++x) {
            const wope::u32 gx = x / kTexPerGrid;
            const TrackCell& cell = track.overpass_grid[row_off + static_cast<wope::usize>(gx)];
            if (std::abs(static_cast<wope::i32>(cell.signed_offset_q)) > coarse_q_limit) {
                continue;
            }
            const wope::f32 wx = (static_cast<wope::f32>(x) + 0.5F) / kWorldArtScaleF;
            const RefinedTrackSample sample = refine_track_surface(track, cell, {wx, wy});
            if (sample.layer != kTrackLayerOverpass || sample.elevation < 0.48F) {
                continue;
            }
            const wope::f32 abs_off = std::abs(sample.signed_off);
            if (abs_off > rim_edge) {
                continue;
            }

            const wope::u32 h = wope::hash_2d(x, y);
            const bool ramp_header_joint = sample.elevation < 0.525F;
            const bool ramp_abutment_cap = sample.elevation < 0.58F;
            wope::Color col{};
            bool is_limit_line = false;

            if (abs_off >= deck_edge) {
                // Structural outer bridge deck girder / cornice lip.
                const bool rivet = (static_cast<wope::i32>(std::floor(sample.arc_s / 8.0F)) & 1) == 0;
                if (theme == TrackTheme::Clouds) {
                    col = rivet ? wope::Color{216U, 182U, 92U, 255U}
                                : wope::Color{154U, 170U, 204U, 255U};
                } else if (theme == TrackTheme::Islands) {
                    col = rivet ? wope::Color{58U, 72U, 88U, 255U}
                                : wope::Color{32U, 42U, 54U, 255U};
                } else {
                    col = rivet ? wope::Color{52U, 58U, 68U, 255U}
                                : wope::Color{26U, 30U, 36U, 255U};
                }
                is_limit_line = true;
            } else if (abs_off >= track.corridor_half_width) {
                // Elevated bridge parapet & racing guardrail.
                const wope::i32 seg = static_cast<wope::i32>(std::floor(sample.arc_s / 14.0F));
                const bool post = std::fmod(sample.arc_s, 14.0F) < 1.8F;
                if (ramp_abutment_cap) {
                    // Solid stone/steel abutment pillars anchoring the ramp seam.
                    col = (theme == TrackTheme::Clouds) ? wope::Color{250U, 206U, 62U, 255U}
                                                        : wope::Color{186U, 194U, 206U, 255U};
                    if (abs_off < track.corridor_half_width + 1.2F ||
                        abs_off > deck_edge - 1.2F) {
                        col = {46U, 52U, 62U, 255U};
                    }
                } else if (theme == TrackTheme::Clouds) {
                    if (abs_off < track.corridor_half_width + 1.3F ||
                        abs_off > deck_edge - 1.3F) {
                        col = {136U, 152U, 184U, 255U};
                    } else if (post) {
                        col = {250U, 206U, 62U, 255U};
                    } else {
                        col = (seg & 1) == 0 ? wope::Color{246U, 248U, 255U, 255U}
                                             : wope::Color{228U, 236U, 248U, 255U};
                    }
                } else if (theme == TrackTheme::Islands) {
                    if (abs_off < track.corridor_half_width + 1.4F ||
                        abs_off > deck_edge - 1.5F) {
                        col = {42U, 50U, 62U, 255U};
                    } else if (post) {
                        col = {250U, 206U, 56U, 255U};
                    } else {
                        col = (seg & 1) == 0 ? wope::Color{216U, 52U, 42U, 255U}
                                             : wope::Color{236U, 242U, 248U, 255U};
                    }
                } else {
                    // Concrete viaduct parapet with crisp red/white racing inner rail.
                    if (abs_off < track.corridor_half_width + 1.1F ||
                        abs_off > deck_edge - 1.2F) {
                        col = {30U, 34U, 42U, 255U};
                    } else if (abs_off < track.corridor_half_width + 4.2F) {
                        col = (seg & 1) == 0 ? pal.barrier_a : pal.barrier_b;
                    } else {
                        col = post ? wope::Color{146U, 154U, 166U, 255U}
                                   : wope::Color{192U, 198U, 208U, 255U};
                    }
                }
                is_limit_line = true;
            } else if (sample.surface == SurfaceType::Kerb) {
                const wope::i32 stripe = static_cast<wope::i32>(std::floor(sample.arc_s / 8.0F));
                if (abs_off < track.road_half_width + 0.55F) {
                    col = {32U, 36U, 42U, 255U};
                } else {
                    col = (stripe & 1) == 0 ? pal.kerb_a : pal.kerb_b;
                }
            } else if (abs_off > track.road_half_width) {
                // Solid elevated bridge shoulder / service walkway.
                if (ramp_header_joint) {
                    col = {76U, 86U, 100U, 255U};
                } else if (theme == TrackTheme::Clouds) {
                    const bool inlay =
                        (static_cast<wope::i32>(std::floor(sample.arc_s / 10.0F)) & 1) == 0;
                    col = inlay ? wope::Color{228U, 236U, 250U, 255U}
                                : wope::Color{206U, 218U, 240U, 255U};
                } else if (theme == TrackTheme::Islands) {
                    const bool truss =
                        (static_cast<wope::i32>(std::floor(sample.arc_s / 7.0F)) & 1) == 0;
                    col = truss ? wope::Color{120U, 130U, 146U, 255U}
                                : wope::Color{96U, 106U, 122U, 255U};
                } else {
                    const bool grate = std::fmod(sample.arc_s, 18.0F) < 1.4F;
                    col = grate ? wope::Color{82U, 88U, 98U, 255U}
                                : (((h & 3U) == 0U) ? wope::Color{112U, 118U, 128U, 255U}
                                                    : wope::Color{126U, 132U, 142U, 255U});
                }
            } else {
                // Elevated bridge road surface.
                const bool deck_joint = ramp_header_joint || (std::fmod(sample.arc_s, 34.0F) < 1.1F);
                if (sample.is_bridge && theme == TrackTheme::Islands) {
                    const wope::i32 plank = static_cast<wope::i32>(std::floor(sample.arc_s / 3.5F));
                    const wope::f32 plank_frac =
                        sample.arc_s - std::floor(sample.arc_s / 3.5F) * 3.5F;
                    if (deck_joint) {
                        col = {86U, 98U, 114U, 255U};
                    } else if (plank_frac < 0.45F) {
                        col = pal.accent_b;
                    } else {
                        col = ((plank & 1) == 0) ? lift_rgb(pal.accent_a, 8)
                                                 : wope::Color{156U, 110U, 66U, 255U};
                        if ((h & 7U) == 0U) {
                            col = pal.accent_b;
                        }
                    }
                    if (abs_off < track.road_half_width * 0.36F && (h & 3U) == 0U) {
                        col = {124U, 86U, 50U, 255U};
                    }
                    if (abs_off >= track.road_half_width - 1.35F) {
                        col = {254U, 218U, 78U, 255U};
                        is_limit_line = true;
                    }
                } else if (theme == TrackTheme::Clouds) {
                    const bool tile =
                        ((static_cast<wope::i32>(std::floor(sample.arc_s / 14.0F)) +
                          static_cast<wope::i32>(
                              std::floor((sample.signed_off + 64.0F) / 14.0F))) &
                         1) == 0;
                    col = deck_joint ? wope::Color{248U, 206U, 72U, 255U}
                                     : (tile ? lift_rgb(pal.asphalt_a, 8)
                                             : lift_rgb(pal.asphalt_b, 8));
                    if (!deck_joint && abs_off < track.road_half_width * 0.40F && (h & 3U) != 0U) {
                        col = lift_rgb(pal.groove, 6);
                    }
                    if (abs_off >= track.road_half_width - 1.35F) {
                        col = {252U, 212U, 68U, 255U};
                        is_limit_line = true;
                    }
                } else {
                    // Viaduct bridge asphalt (slightly brighter than shadowed underpass below).
                    const wope::Color deck_a = lift_rgb(pal.asphalt_a, 10);
                    const wope::Color deck_b = lift_rgb(pal.asphalt_b, 10);
                    const wope::Color deck_groove = lift_rgb(pal.groove, 8);
                    if (deck_joint) {
                        col = {94U, 102U, 116U, 255U};
                    } else {
                        col = ((h & 7U) == 0U) ? deck_b : deck_a;
                        if (abs_off < track.road_half_width * 0.42F) {
                            if ((h & 3U) != 0U) {
                                col = deck_groove;
                            }
                        } else if (abs_off < track.road_half_width * 0.52F && (h & 7U) == 1U) {
                            col = deck_groove;
                        }
                    }
                    if (abs_off >= track.road_half_width - 1.35F) {
                        col = pal.line_white;
                        is_limit_line = true;
                    }
                }
            }

            col = tint_pixel_for_weather(col, weather, sample.surface, pal.is_ice_track, x, y, h,
                                         !is_limit_line, theme);
            buf.set_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y), col);
        }
    }

    // Draw dashed sector lines that happen to fall on the elevated overpass deck.
    const wope::i32 half_w =
        static_cast<wope::i32>(std::round(track.road_half_width * kWorldArtScaleF));
    const wope::Color sec_col = (theme == TrackTheme::Galaxy)
                                    ? wope::Color{216U, 108U, 252U, 255U}
                                    : wope::Color{206U, 214U, 224U, 255U};
    for (wope::u32 sec = 1U; sec <= 2U; ++sec) {
        const SplineSample ss =
            track.sample_at_distance(track.total_length * (static_cast<wope::f32>(sec) / 3.0F));
        if (ss.layer != kTrackLayerOverpass || ss.elevation < 0.48F) {
            continue;
        }
        for (wope::i32 lat = -half_w + 4; lat <= half_w - 4; ++lat) {
            if (((lat + 200) / 8) % 2 != 0) {
                continue;
            }
            const wope::f32 lat_w = static_cast<wope::f32>(lat) / kWorldArtScaleF;
            const wope::Vec2 p = (ss.pos + ss.normal * lat_w) * kWorldArtScaleF;
            const wope::i32 px = static_cast<wope::i32>(std::lround(p.x));
            const wope::i32 py = static_cast<wope::i32>(std::lround(p.y));
            buf.set_pixel(px, py, sec_col);
            buf.set_pixel(px, py + 1, sec_col);
        }
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_car_sheet_rgba() {
    wope::PixelBuffer sheet(kCarSheetWidth, kCarSheetHeight);
    const auto& roster = get_driver_roster();
    for (wope::u32 car = 0U; car < kCarCount; ++car) {
        for (wope::u32 frame = 0U; frame < kCarTireAnimFrames; ++frame) {
            const wope::u32 row = car * kCarTireAnimFrames + frame;
            for (wope::u32 col = 0U; col < kCarAngleCount; ++col) {
                draw_f1_car_frame(sheet, col, row, roster[car], frame);
            }
        }
    }
    return sheet.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_cloud_shadow_rgba() {
    return wope::fx::build_cloud_shadow_rgba(kCloudShadowWidth, kCloudShadowHeight,
                                             kWorldArtScaleF);
}

}  // namespace f1_racer
