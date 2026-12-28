#include "wope/renderer/weather_fx.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "wope/core/rng.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/renderer/pixel_buffer.hpp"
#include "wope/renderer/renderer.hpp"
#include "wope/renderer/ui.hpp"

namespace wope::fx {

namespace {

[[nodiscard]] inline f32 wrap_positive(f32 value, f32 span) noexcept {
    if (span <= 0.0F) {
        return 0.0F;
    }
    f32 r = std::fmod(value, span);
    if (r < 0.0F) {
        r += span;
    }
    return r;
}

}  // namespace

std::vector<u8> build_cloud_shadow_rgba(u32 width, u32 height, f32 art_scale, Color shadow_color) {
    if (width == 0U || height == 0U) {
        return {};
    }
    const f32 safe_scale = art_scale > 0.0F ? art_scale : 1.0F;
    const f32 ref_w = 128.0F;
    const f32 ref_h = 72.0F;
    const f32 sx = (static_cast<f32>(width) / safe_scale) / ref_w;
    const f32 sy = (static_cast<f32>(height) / safe_scale) / ref_h;

    struct Lobe {
        f32 cx;
        f32 cy;
        f32 rx;
        f32 ry;
    };
    constexpr std::array<Lobe, 5> kLobes = {{
        {32.0F, 40.0F, 28.0F, 18.0F},
        {54.0F, 28.0F, 32.0F, 22.0F},
        {82.0F, 32.0F, 30.0F, 21.0F},
        {98.0F, 44.0F, 24.0F, 16.0F},
        {64.0F, 44.0F, 36.0F, 19.0F},
    }};

    PixelBuffer buf(width, height);
    for (u32 y = 0U; y < height; ++y) {
        const f32 fy = (static_cast<f32>(y) + 0.5F) / safe_scale;
        for (u32 x = 0U; x < width; ++x) {
            const f32 fx = (static_cast<f32>(x) + 0.5F) / safe_scale;
            f32 min_norm_d2 = 9.0F;
            for (const auto& lobe : kLobes) {
                const f32 dx = (fx - lobe.cx * sx) / std::max(1.0F, lobe.rx * sx);
                const f32 dy = (fy - lobe.cy * sy) / std::max(1.0F, lobe.ry * sy);
                min_norm_d2 = std::min(min_norm_d2, dx * dx + dy * dy);
            }
            if (min_norm_d2 > 1.0F) {
                continue;
            }
            const bool emit = (min_norm_d2 <= 0.72F)
                                  ? (((x & 1U) == 0U) && ((y & 1U) == 0U))
                                  : ((((x + y) & 3U) == 0U) && ((y & 1U) == 0U));
            if (emit) {
                buf.set_pixel(static_cast<i32>(x), static_cast<i32>(y), shadow_color);
            }
        }
    }

    return buf.take_sanitized(TextureAlphaMode::Cutout);
}

void draw_parallax_rain(Renderer& renderer, const Vec2& world_origin, const Vec2& canvas_size,
                        f32 clock_sec, const ParallaxRainConfig& cfg) {
    if (canvas_size.x <= 0.0F || canvas_size.y <= 0.0F || cfg.drop_count == 0U) {
        return;
    }
    const u32 cw_u = static_cast<u32>(std::max(1.0F, std::round(canvas_size.x)));
    const u32 ch_u = static_cast<u32>(std::max(1.0F, std::round(canvas_size.y)));
    const f32 kS = cfg.pixels_per_unit > 0.0F ? cfg.pixels_per_unit : 1.0F;

    for (u32 i = 0U; i < cfg.drop_count; ++i) {
        const u32 h = hash_2d(i, 7919U, 31U);
        const bool foreground = (i % 3U) == 0U;
        const f32 fall_speed = (foreground ? cfg.fg_fall_speed : cfg.bg_fall_speed) * kS;
        const f32 wind_speed = (foreground ? cfg.fg_wind_speed : cfg.bg_wind_speed) * kS;
        const f32 base_x = static_cast<f32>(h % cw_u);
        const f32 base_y = static_cast<f32>((h >> 9U) % ch_u);
        const f32 parallax = foreground ? 1.12F : 0.88F;

        const f32 rx =
            wrap_positive(base_x - world_origin.x * parallax + clock_sec * wind_speed, canvas_size.x);
        const f32 ry =
            wrap_positive(base_y - world_origin.y * parallax + clock_sec * fall_speed, canvas_size.y);

        const f32 dx = (foreground ? -3.0F : -2.0F) * kS;
        const f32 dy = (foreground ? 9.0F : 6.0F) * kS;
        renderer.draw_line({rx, ry}, {rx + dx, ry + dy}, foreground ? cfg.fg_color : cfg.bg_color);
    }
}

void draw_drifting_cloud_shadows(Renderer& renderer, TextureHandle cloud_tex,
                                 const Vec2& world_origin, const Vec2& canvas_size, f32 clock_sec,
                                 const CloudShadowLayerConfig& cfg) {
    if (!cloud_tex.valid() || cfg.cloud_count == 0U || canvas_size.x <= 0.0F ||
        canvas_size.y <= 0.0F || cfg.world_size.x <= 0.0F || cfg.world_size.y <= 0.0F ||
        cfg.texture_size.x <= 0.0F || cfg.texture_size.y <= 0.0F) {
        return;
    }
    const f32 kS = cfg.pixels_per_unit > 0.0F ? cfg.pixels_per_unit : 1.0F;
    const f32 pad_x = std::max(64.0F, cfg.texture_size.x / kS);
    const f32 pad_y = std::max(48.0F, cfg.texture_size.y / kS);
    const f32 wrap_w = cfg.world_size.x + pad_x * 2.0F;
    const f32 wrap_h = cfg.world_size.y + pad_y * 2.0F;
    const u32 scatter_x = static_cast<u32>(std::max(1.0F, std::round(wrap_w)));
    const u32 scatter_y = static_cast<u32>(std::max(1.0F, std::round(wrap_h)));
    const f32 cull_margin = std::max(cfg.texture_size.x, cfg.texture_size.y) * 0.75F;
    const RectF src{0.0F, 0.0F, cfg.texture_size.x, cfg.texture_size.y};

    for (u32 ci = 0U; ci < cfg.cloud_count; ++ci) {
        const u32 h = hash_2d(ci, 4099U, 17U);
        const f32 sx = static_cast<f32>(h % scatter_x);
        const f32 sy = static_cast<f32>((h >> 10U) % scatter_y);
        const f32 drift_x = cfg.base_drift_x + static_cast<f32>(ci) * cfg.drift_x_step;
        const f32 drift_y = cfg.base_drift_y + static_cast<f32>(ci & 1U) * cfg.drift_y_alt;
        const f32 wx = wrap_positive(sx + clock_sec * drift_x, wrap_w) - pad_x;
        const f32 wy = wrap_positive(sy + clock_sec * drift_y, wrap_h) - pad_y;

        const Vec2 cp = components::snap_to_canvas_grid(Vec2{wx, wy} * kS, world_origin);
        if (!components::is_visible_on_canvas(cp, {0.0F, 0.0F}, canvas_size, cull_margin)) {
            continue;
        }
        const FlipMode flip = (ci & 1U) == 0U ? FlipMode::None : FlipMode::Horizontal;
        renderer.draw_texture(
            cloud_tex, src,
            RectF{std::round(cp.x - cfg.texture_size.x * 0.5F),
                  std::round(cp.y - cfg.texture_size.y * 0.5F), cfg.texture_size.x,
                  cfg.texture_size.y},
            flip);
    }
}

void draw_parallax_wind_gusts(Renderer& renderer, const Vec2& world_origin, const Vec2& canvas_size,
                              f32 clock_sec, const WindGustConfig& cfg) {
    if (canvas_size.x <= 0.0F || canvas_size.y <= 0.0F || cfg.streak_count == 0U) {
        return;
    }
    const u32 cw_u = static_cast<u32>(std::max(1.0F, std::round(canvas_size.x)));
    const u32 ch_u = static_cast<u32>(std::max(1.0F, std::round(canvas_size.y)));
    const f32 kS = cfg.pixels_per_unit > 0.0F ? cfg.pixels_per_unit : 1.0F;

    for (u32 wi = 0U; wi < cfg.streak_count; ++wi) {
        const u32 h = hash_2d(wi, 613U, 9U);
        const f32 spd = (88.0F + static_cast<f32>(h % 45U)) * kS;
        const f32 gx = wrap_positive(
            static_cast<f32>(h % cw_u) + clock_sec * spd - world_origin.x * cfg.parallax,
            canvas_size.x);
        const f32 gy = wrap_positive(
            static_cast<f32>((h >> 8U) % ch_u) + clock_sec * 14.0F * kS - world_origin.y * cfg.parallax,
            canvas_size.y);
        const f32 pulse = std::sin(clock_sec * 2.4F + static_cast<f32>(wi) * 1.1F);
        if (pulse > 0.25F) {
            const f32 len = (7.0F + (pulse - 0.25F) * 10.0F) * kS;
            renderer.draw_line({gx, gy}, {gx + len, gy + 1.5F * kS}, cfg.color);
        }
    }
}

void draw_parallax_motes(Renderer& renderer, const Vec2& world_origin, const Vec2& canvas_size,
                         f32 clock_sec, const AmbientMotesConfig& cfg) {
    if (canvas_size.x <= 0.0F || canvas_size.y <= 0.0F || cfg.count == 0U) {
        return;
    }
    const u32 cw_u = static_cast<u32>(std::max(1.0F, std::round(canvas_size.x)));
    const u32 ch_u = static_cast<u32>(std::max(1.0F, std::round(canvas_size.y)));
    const f32 kS = cfg.pixels_per_unit > 0.0F ? cfg.pixels_per_unit : 1.0F;

    for (u32 i = 0U; i < cfg.count; ++i) {
        const u32 h = hash_2d(i, cfg.hash_salt_y, cfg.hash_seed);
        const f32 fi = static_cast<f32>(i);
        const f32 sway_x =
            cfg.sway_amp.x != 0.0F ? std::sin(clock_sec * cfg.sway_freq.x + fi) * cfg.sway_amp.x * kS
                                   : 0.0F;
        const f32 sway_y =
            cfg.sway_amp.y != 0.0F ? std::sin(clock_sec * cfg.sway_freq.y + fi) * cfg.sway_amp.y * kS
                                   : 0.0F;
        const f32 extra_vy =
            cfg.vertical_speed_spread != 0.0F
                ? static_cast<f32>(h % static_cast<u32>(std::max(1.0F, std::abs(cfg.vertical_speed_spread)))) *
                      (cfg.vertical_speed_spread < 0.0F ? -1.0F : 1.0F)
                : 0.0F;

        const f32 mx = wrap_positive(
            static_cast<f32>(h % cw_u) + clock_sec * cfg.drift_vel.x * kS + sway_x -
                world_origin.x * cfg.parallax,
            canvas_size.x);
        const f32 my = wrap_positive(
            static_cast<f32>((h >> 8U) % ch_u) + clock_sec * (cfg.drift_vel.y + extra_vy) * kS +
                sway_y - world_origin.y * cfg.parallax,
            canvas_size.y);

        if (cfg.use_twinkle) {
            const f32 twinkle = std::sin(clock_sec * cfg.twinkle_freq + fi * 0.9F);
            if (twinkle <= cfg.twinkle_threshold) {
                continue;
            }
            const Color col =
                twinkle > cfg.highlight_threshold ? cfg.highlight_color : cfg.primary_color;
            renderer.draw_rect_filled({mx, my, cfg.pixel_size, cfg.pixel_size}, col);
        } else {
            const bool hi = cfg.highlight_stride > 0U && (i % cfg.highlight_stride) == 0U;
            renderer.draw_rect_filled({mx, my, cfg.pixel_size, cfg.pixel_size},
                                      hi ? cfg.highlight_color : cfg.primary_color);
        }
    }
}

void draw_shooting_stars(Renderer& renderer, const Vec2& canvas_size, f32 clock_sec, u32 count,
                         f32 pixels_per_unit, Color trail_color, Color head_color) {
    if (canvas_size.x <= 0.0F || canvas_size.y <= 0.0F || count == 0U) {
        return;
    }
    const u32 cw_u = static_cast<u32>(std::max(1.0F, std::round(canvas_size.x)));
    const u32 ch_u = static_cast<u32>(std::max(1.0F, std::round(canvas_size.y)));
    const f32 kS = pixels_per_unit > 0.0F ? pixels_per_unit : 1.0F;

    for (u32 si = 0U; si < count; ++si) {
        const f32 cycle = wrap_positive(clock_sec * 0.55F + static_cast<f32>(si) * 0.37F, 1.0F);
        if (cycle > 0.24F) {
            continue;
        }
        const u32 h = hash_2d(si, 8191U, 7U);
        const f32 t = cycle / 0.24F;
        const f32 sx = wrap_positive(static_cast<f32>(h % cw_u) + t * 140.0F * kS, canvas_size.x);
        const f32 sy =
            wrap_positive(static_cast<f32>((h >> 9U) % ch_u) + t * 64.0F * kS, canvas_size.y);
        renderer.draw_line({sx, sy}, {sx - 12.0F * kS, sy - 5.5F * kS}, trail_color);
        renderer.draw_rect_filled({sx, sy, 2.0F, 2.0F}, head_color);
    }
}

void draw_screen_sunbeams(Renderer& renderer, const RectF& area, f32 clock_sec, f32 scale,
                          Color color) {
    if (area.w <= 0.0F || area.h <= 0.0F) {
        return;
    }
    const f32 kS = scale > 0.0F ? scale : 1.0F;
    const f32 sway = std::sin(clock_sec * 0.9F) * 6.0F * kS;
    renderer.draw_dithered_triangle(
        {area.x + area.w - 6.0F * kS, area.y},
        {area.x + area.w - 84.0F * kS + sway, area.y + 84.0F * kS},
        {area.x + area.w - 42.0F * kS + sway, area.y + 92.0F * kS}, color, 6U);
    renderer.draw_dithered_triangle(
        {area.x + area.w, area.y + 10.0F * kS},
        {area.x + area.w - 36.0F * kS - sway * 0.5F, area.y + 72.0F * kS},
        {area.x + area.w - 8.0F * kS - sway * 0.5F, area.y + 76.0F * kS}, color, 6U);
}

void draw_screen_haze_fringe(Renderer& renderer, const RectF& area, f32 clock_sec, f32 scale,
                             Color color) {
    if (area.w <= 0.0F || area.h <= 0.0F) {
        return;
    }
    const f32 kS = scale > 0.0F ? scale : 1.0F;
    const i32 phase = static_cast<i32>(std::floor(clock_sec * 12.0F * kS));
    const i32 width_i = static_cast<i32>(area.w);
    const i32 max_rows = std::min(6, static_cast<i32>(area.h));
    for (i32 row = 0; row < max_rows; ++row) {
        const i32 stride = 4 + row * 2;
        const i32 start_px = ((phase + row * 3) % stride + stride) % stride;
        for (i32 px = start_px; px < width_i; px += stride) {
            renderer.draw_point({area.x + static_cast<f32>(px), area.y + static_cast<f32>(row)},
                                color);
        }
    }
}

void draw_screen_rain(Renderer& renderer, const RectF& area, f32 clock_sec, u32 drop_count,
                      f32 scale, Color color, Color secondary_color) {
    if (area.w <= 0.0F || area.h <= 0.0F || drop_count == 0U) {
        return;
    }
    const f32 kS = scale > 0.0F ? scale : 1.0F;
    const u32 w_u = static_cast<u32>(std::max(1.0F, std::round(area.w)));
    const u32 h_u = static_cast<u32>(std::max(1.0F, std::round(area.h)));
    const bool use_secondary = (secondary_color.a > 0U);
    const Color alt_color =
        use_secondary ? Color{secondary_color.r, secondary_color.g, secondary_color.b, 255U}
                      : color;

    for (u32 i = 0U; i < drop_count; ++i) {
        const u32 h = hash_2d(i, 9973U, 41U);
        const f32 rx = wrap_positive(static_cast<f32>(h % w_u) - clock_sec * 96.0F * kS, area.w);
        const f32 ry =
            wrap_positive(static_cast<f32>((h >> 9U) % h_u) + clock_sec * 320.0F * kS, area.h);
        const Vec2 p0{area.x + rx, area.y + ry};
        const Vec2 p1{p0.x - 3.0F * kS, std::min(area.y + area.h - 1.0F, p0.y + 10.0F * kS)};
        renderer.draw_line(p0, p1, ((i & 1U) != 0U && use_secondary) ? alt_color : color);
    }
}

void draw_screen_lightning_flash(Renderer& renderer, const RectF& area, f32 remaining_sec,
                                 f32 scale) {
    if (remaining_sec <= 0.0F || area.w <= 0.0F || area.h <= 0.0F) {
        return;
    }
    const f32 kS = scale > 0.0F ? scale : 1.0F;
    const Color bolt_col = remaining_sec > 0.09F ? Color{228U, 244U, 255U, 255U}
                                                 : Color{112U, 186U, 255U, 255U};
    const f32 thick = (remaining_sec > 0.09F ? 3.0F : 1.0F) * kS;
    ui::draw_border_flash(renderer, area, thick, bolt_col);
    if (remaining_sec > 0.105F) {
        renderer.draw_dithered_triangle({area.x, area.y}, {area.x + area.w, area.y},
                                        {area.x + area.w * 0.5F, area.y + 44.0F * kS},
                                        Color{216U, 238U, 255U, 255U}, 4U);
    }
}

void draw_screen_impact_flash(Renderer& renderer, const RectF& area, f32 remaining_sec, f32 scale) {
    if (remaining_sec <= 0.0F || area.w <= 0.0F || area.h <= 0.0F) {
        return;
    }
    const f32 kS = scale > 0.0F ? scale : 1.0F;
    if (remaining_sec > 0.095F) {
        renderer.draw_rect_filled(area, Color{255U, 248U, 212U, 255U});
    } else {
        const Color border_col = remaining_sec > 0.05F ? Color{255U, 152U, 36U, 255U}
                                                       : Color{220U, 42U, 22U, 255U};
        const f32 thick = (remaining_sec > 0.05F ? 4.0F : 2.0F) * kS;
        ui::draw_border_flash(renderer, area, thick, border_col);
    }
}

void draw_screen_speedlines(Renderer& renderer, const RectF& viewport, f32 intensity_01,
                            f32 time_sec, Color color) {
    if (!std::isfinite(viewport.x) || !std::isfinite(viewport.y) || !std::isfinite(viewport.w) ||
        !std::isfinite(viewport.h) || viewport.w < 2.0F || viewport.h < 2.0F ||
        std::abs(viewport.x) > 1.0e7F || std::abs(viewport.y) > 1.0e7F || viewport.w > 1.0e7F ||
        viewport.h > 1.0e7F || !std::isfinite(intensity_01) || !std::isfinite(time_sec) ||
        intensity_01 <= 0.01F) {
        return;
    }
    const f32 intensity = std::clamp(intensity_01, 0.0F, 1.0F);
    color.a = 255U;

    const f32 min_x = std::floor(viewport.x);
    const f32 min_y = std::floor(viewport.y);
    const f32 span_x = std::floor(viewport.w) - 1.0F;
    const f32 span_y = std::floor(viewport.h) - 1.0F;
    if (span_x < 1.0F || span_y < 1.0F) {
        return;
    }
    const f32 max_x = min_x + span_x;
    const f32 max_y = min_y + span_y;
    const f32 half_x = span_x * 0.5F;
    const f32 half_y = span_y * 0.5F;
    const Vec2 center{min_x + half_x, min_y + half_y};

    const auto clamp_pt = [&](Vec2 pt) noexcept -> Vec2 {
        return Vec2{
            std::clamp(std::round(pt.x), min_x, max_x),
            std::clamp(std::round(pt.y), min_y, max_y),
        };
    };

    const u32 ray_count = 16U + static_cast<u32>(std::lround(intensity * 28.0F));
    const f32 step = kTwoPi / static_cast<f32>(ray_count);
    const u32 frame_tick =
        static_cast<u32>(std::max<i64>(0, static_cast<i64>(std::floor(time_sec * 18.0F))));

    for (u32 i = 0U; i < ray_count; ++i) {
        const u32 h = hash_2d(i, frame_tick, 0x5EED11U);
        const f32 jitter = (static_cast<f32>(h & 255U) * (1.0F / 255.0F) - 0.5F) * step * 0.55F;
        const f32 ang = static_cast<f32>(i) * step + jitter;

        // Flicker gate so lines zip dynamically around the perimeter.
        const f32 gate = static_cast<f32>((h >> 8U) & 255U) * (1.0F / 255.0F);
        if (gate > 0.45F + 0.55F * intensity) {
            continue;
        }

        const Vec2 dir{std::cos(ang), std::sin(ang)};
        const f32 adx = std::abs(dir.x);
        const f32 ady = std::abs(dir.y);
        const f32 tx = adx > 1.0e-5F ? (half_x / adx) : 1.0e9F;
        const f32 ty = ady > 1.0e-5F ? (half_y / ady) : 1.0e9F;
        const f32 edge_r = std::min(tx, ty);
        if (!(edge_r > 1.0F)) {
            continue;
        }

        const f32 len_var = static_cast<f32>((h >> 16U) & 255U) * (1.0F / 255.0F);
        const f32 inner_ratio = std::clamp(0.84F - intensity * 0.24F - len_var * 0.14F, 0.48F, 0.92F);
        const Vec2 p0 = clamp_pt(center + dir * (edge_r * inner_ratio));
        const Vec2 p1 = clamp_pt(center + dir * edge_r);
        renderer.draw_line(p0, p1, color);

        // At high intensity, thicken occasional primary rays by 1px perpendicularly (clamped).
        if (intensity > 0.65F && (i % 3U) == 0U) {
            const Vec2 perp{std::round(-dir.y), std::round(dir.x)};
            renderer.draw_line(clamp_pt(p0 + perp), clamp_pt(p1 + perp), color);
        }
    }
}

void draw_screen_speedlines(Renderer& renderer, i32 width, i32 height, f32 intensity_01,
                            f32 time_sec, Color color) {
    if (width <= 1 || height <= 1) {
        return;
    }
    draw_screen_speedlines(renderer,
                           RectF{0.0F, 0.0F, static_cast<f32>(width), static_cast<f32>(height)},
                           intensity_01, time_sec, color);
}

void draw_screen_danger_vignette(Renderer& renderer, const RectF& viewport, f32 danger_01,
                                 f32 time_sec, Color color) {
    if (!std::isfinite(viewport.x) || !std::isfinite(viewport.y) || !std::isfinite(viewport.w) ||
        !std::isfinite(viewport.h) || viewport.w < 1.0F || viewport.h < 1.0F ||
        std::abs(viewport.x) > 1.0e7F || std::abs(viewport.y) > 1.0e7F || viewport.w > 1.0e7F ||
        viewport.h > 1.0e7F || !std::isfinite(danger_01) || !std::isfinite(time_sec) ||
        danger_01 <= 0.01F) {
        return;
    }
    const i32 vx = static_cast<i32>(std::floor(viewport.x));
    const i32 vy = static_cast<i32>(std::floor(viewport.y));
    const i32 width = static_cast<i32>(std::floor(viewport.w));
    const i32 height = static_cast<i32>(std::floor(viewport.h));
    if (width <= 0 || height <= 0) {
        return;
    }

    const f32 danger = std::clamp(danger_01, 0.0F, 1.0F);
    color.a = 255U;

    const f32 pulse_freq = 4.5F + danger * 7.5F;
    const f32 pulse = 0.65F + 0.35F * std::sin(time_sec * pulse_freq);
    const f32 effective = std::clamp(danger * pulse, 0.0F, 1.0F);
    if (effective <= 0.01F) {
        return;
    }

    const i32 min_dim = std::min(width, height);
    const i32 cell = (min_dim >= 240) ? 2 : 1;
    const i32 max_band = std::max(cell, (min_dim / 4 / cell) * cell);
    const i32 raw_band = std::clamp(
        static_cast<i32>(std::lround(static_cast<f32>(min_dim) * (0.04F + 0.12F * effective))),
        cell, max_band);
    const i32 band = std::max(cell, (raw_band / cell) * cell);

    // Crisp outer warning frame strictly inside `viewport` on the 1:1 pixel grid.
    const RectF clamped_area{static_cast<f32>(vx), static_cast<f32>(vy),
                             static_cast<f32>(width), static_cast<f32>(height)};
    ui::draw_border_flash(renderer, clamped_area, effective > 0.55F ? 2.0F : 1.0F, color);

    // Ordered 4x4 Bayer-dithered fade along all 4 perimeter strips aligned to `cell` boundaries.
    constexpr std::array<u8, 16> kBayer4x4 = {
        0U,  8U,  2U,  10U,
        12U, 4U,  14U, 6U,
        3U,  11U, 1U,  9U,
        15U, 7U,  13U, 5U,
    };

    const f32 inv_band = 1.0F / static_cast<f32>(band);

    const auto flush_run = [&](i32 run_start, i32 run_end, i32 ly, i32 cell_h) {
        const i32 run_w = run_end - run_start;
        if (run_w <= 0 || cell_h <= 0) {
            return;
        }
        if (run_w == 1 && cell_h == 1) {
            renderer.draw_point({static_cast<f32>(vx + run_start), static_cast<f32>(vy + ly)},
                                color);
        } else {
            renderer.draw_rect_filled({static_cast<f32>(vx + run_start), static_cast<f32>(vy + ly),
                                       static_cast<f32>(run_w), static_cast<f32>(cell_h)},
                                      color);
        }
    };

    const auto draw_strip = [&](i32 lx0, i32 ly0, i32 lx1, i32 ly1) {
        for (i32 ly = ly0; ly < ly1; ly += cell) {
            const u32 by = (static_cast<u32>(ly / cell) & 3U) * 4U;
            const i32 cell_h = std::min(cell, ly1 - ly);
            const i32 dy = std::min(ly, height - (ly + cell_h));
            i32 run_start = -1;
            i32 run_end = -1;

            for (i32 lx = lx0; lx < lx1; lx += cell) {
                const i32 cell_w = std::min(cell, lx1 - lx);
                const i32 dx = std::min(lx, width - (lx + cell_w));
                const i32 edge_dist = std::min(dx, dy);
                bool lit = false;
                if (edge_dist < band) {
                    const f32 edge_t = 1.0F - static_cast<f32>(edge_dist) * inv_band;
                    const f32 cov = std::clamp(edge_t * edge_t * effective * 0.92F, 0.0F, 1.0F);
                    const u32 level = static_cast<u32>(std::floor(cov * 16.0F + 0.5F));
                    lit = (level > 0U && kBayer4x4[by + (static_cast<u32>(lx / cell) & 3U)] < level);
                }

                if (lit) {
                    if (run_start < 0) {
                        run_start = lx;
                    }
                    run_end = lx + cell_w;
                } else if (run_start >= 0) {
                    flush_run(run_start, run_end, ly, cell_h);
                    run_start = -1;
                    run_end = -1;
                }
            }
            if (run_start >= 0) {
                flush_run(run_start, run_end, ly, cell_h);
            }
        }
    };

    // Cell-aligned non-overlapping top, bottom, left-mid, right-mid strips.
    const i32 top_y1 = std::min(band, height);
    draw_strip(0, 0, width, top_y1);

    const i32 bot_y0 = std::max(top_y1, ((height - band) / cell) * cell);
    if (bot_y0 < height) {
        draw_strip(0, bot_y0, width, height);
    }

    if (top_y1 < bot_y0) {
        const i32 left_x1 = std::min(band, width);
        draw_strip(0, top_y1, left_x1, bot_y0);
        const i32 right_x0 = std::max(left_x1, ((width - band) / cell) * cell);
        if (right_x0 < width) {
            draw_strip(right_x0, top_y1, width, bot_y0);
        }
    }
}

void draw_screen_danger_vignette(Renderer& renderer, i32 width, i32 height, f32 danger_01,
                                 f32 time_sec, Color color) {
    if (width <= 0 || height <= 0) {
        return;
    }
    draw_screen_danger_vignette(
        renderer, RectF{0.0F, 0.0F, static_cast<f32>(width), static_cast<f32>(height)},
        danger_01, time_sec, color);
}

}  // namespace wope::fx
