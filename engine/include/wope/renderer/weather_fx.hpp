#pragma once

/**
 * @file weather_fx.hpp
 * @brief Reusable cutout-safe 2D weather, atmosphere, cloud shadow, and screen-flash visual helpers.
 */

#include <algorithm>
#include <cmath>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class Renderer;
}

namespace wope::fx {

/// Pure-data state driver for timed radial action speedline bursts (parallels `wope::ui::BannerState`).
struct SpeedlinesState {
    f32 timer{0.0F};
    f32 max_timer{0.4F};
    f32 peak_intensity{0.0F};
    Color color{235U, 246U, 255U, 255U};

    void trigger(f32 duration, f32 peak, Color accent) noexcept {
        if (!std::isfinite(timer) || timer < 0.0F) {
            timer = 0.0F;
        }
        if (!std::isfinite(peak_intensity) || peak_intensity < 0.0F) {
            peak_intensity = 0.0F;
        }
        if (!std::isfinite(duration) || !std::isfinite(peak) || duration <= 0.0F) {
            return;
        }
        const f32 clamped_peak = std::clamp(peak, 0.0F, 1.0F);
        if (clamped_peak <= 0.0F) {
            return;
        }
        if (timer <= 0.0F || clamped_peak >= peak_intensity) {
            timer = std::max(timer, duration);
            max_timer = std::max(timer, 0.05F);
            peak_intensity = clamped_peak;
            color = accent;
        }
    }

    void update(f32 dt) noexcept {
        if (!std::isfinite(timer)) {
            timer = 0.0F;
            peak_intensity = 0.0F;
            return;
        }
        if (!std::isfinite(dt) || dt <= 0.0F || timer <= 0.0F) {
            return;
        }
        timer = (timer > dt) ? (timer - dt) : 0.0F;
        if (timer <= 0.0F) {
            peak_intensity = 0.0F;
        }
    }

    void clear() noexcept {
        timer = 0.0F;
        max_timer = 0.4F;
        peak_intensity = 0.0F;
    }

    [[nodiscard]] bool active() const noexcept {
        return std::isfinite(timer) && std::isfinite(peak_intensity) && timer > 0.0F &&
               peak_intensity > 0.0F;
    }

    [[nodiscard]] f32 intensity(f32 min_tail_ratio = 0.35F) const noexcept {
        if (!std::isfinite(timer) || !std::isfinite(peak_intensity) || timer <= 0.0F ||
            peak_intensity <= 0.0F) {
            return 0.0F;
        }
        const f32 tail =
            std::isfinite(min_tail_ratio) ? std::clamp(min_tail_ratio, 0.0F, 1.0F) : 0.35F;
        const f32 denom = (std::isfinite(max_timer) && max_timer > 0.05F) ? max_timer : 0.05F;
        const f32 decay = std::clamp(timer / denom, 0.0F, 1.0F);
        return std::clamp(peak_intensity * (tail + (1.0F - tail) * decay), 0.0F, 1.0F);
    }
};

/// Pure-data state driver for framerate-independent danger/vignette level smoothing and pulsing.
struct DangerPulseState {
    f32 level{0.0F};

    void update(f32 target_01, f32 dt, f32 blend_rate = 8.0F) noexcept {
        if (!std::isfinite(level)) {
            level = 0.0F;
        }
        if (!std::isfinite(target_01) || !std::isfinite(dt) || dt <= 0.0F) {
            return;
        }
        const f32 target = std::clamp(target_01, 0.0F, 1.0F);
        const f32 blend = exp_decay_factor(blend_rate, dt);
        level = std::clamp(level + (target - level) * blend, 0.0F, 1.0F);
        if (level < 0.005F && target <= 0.0F) {
            level = 0.0F;
        }
    }

    void clear() noexcept { level = 0.0F; }

    [[nodiscard]] bool active() const noexcept { return std::isfinite(level) && level > 0.0F; }

    [[nodiscard]] f32 pulsed(f32 time_sec, f32 base_freq = 7.0F,
                             f32 boost_freq = 6.0F) const noexcept {
        if (!std::isfinite(level) || level <= 0.0F) {
            return 0.0F;
        }
        const f32 clamped = std::clamp(level, 0.0F, 1.0F);
        if (!std::isfinite(time_sec) || !std::isfinite(base_freq) || !std::isfinite(boost_freq)) {
            return clamped;
        }
        const f32 freq = std::max(0.0F, base_freq + clamped * boost_freq);
        const f32 wave = 0.65F + 0.35F * std::sin(time_sec * freq);
        return std::clamp(clamped * wave, 0.0F, 1.0F);
    }
};

struct ParallaxRainConfig {
    u32 drop_count{104U};
    f32 pixels_per_unit{1.0F};
    f32 fg_fall_speed{265.0F};
    f32 bg_fall_speed{190.0F};
    f32 fg_wind_speed{-68.0F};
    f32 bg_wind_speed{-48.0F};
    Color fg_color{194U, 232U, 255U, 255U};
    Color bg_color{122U, 174U, 220U, 255U};
};

struct CloudShadowLayerConfig {
    u32 cloud_count{5U};
    Vec2 world_size{1024.0F, 768.0F};
    Vec2 texture_size{128.0F, 72.0F};
    f32 pixels_per_unit{1.0F};
    f32 base_drift_x{18.0F};
    f32 drift_x_step{3.2F};
    f32 base_drift_y{6.0F};
    f32 drift_y_alt{3.0F};
};

struct WindGustConfig {
    u32 streak_count{14U};
    f32 pixels_per_unit{1.0F};
    f32 parallax{0.65F};
    Color color{198U, 214U, 230U, 255U};
};

struct AmbientMotesConfig {
    u32 count{24U};
    u32 hash_salt_y{2029U};
    u32 hash_seed{5U};
    f32 pixels_per_unit{1.0F};
    f32 parallax{0.75F};
    Vec2 drift_vel{11.0F, 0.0F};
    f32 vertical_speed_spread{0.0F};
    Vec2 sway_amp{0.0F, 5.0F};
    Vec2 sway_freq{0.0F, 1.6F};
    f32 twinkle_freq{3.8F};
    f32 twinkle_threshold{0.15F};
    f32 highlight_threshold{0.72F};
    f32 pixel_size{2.0F};
    Color primary_color{252U, 218U, 96U, 255U};
    Color highlight_color{255U, 248U, 192U, 255U};
    bool use_twinkle{true};
    u32 highlight_stride{3U};
};

/// Generates a procedural cutout-dithered multi-lobe cloud shadow RGBA32 texture.
[[nodiscard]] std::vector<u8> build_cloud_shadow_rgba(
    u32 width = 128U, u32 height = 72U, f32 art_scale = 1.0F,
    Color shadow_color = Color{18U, 24U, 34U, 255U});

/// Draws multi-layer parallax falling rain streaks across an offscreen world canvas.
void draw_parallax_rain(Renderer& renderer, const Vec2& world_origin, const Vec2& canvas_size,
                        f32 clock_sec, const ParallaxRainConfig& cfg = {});

/// Draws drifting cutout-dithered cloud shadows wrapping across `cfg.world_size`.
void draw_drifting_cloud_shadows(Renderer& renderer, TextureHandle cloud_tex,
                                 const Vec2& world_origin, const Vec2& canvas_size, f32 clock_sec,
                                 const CloudShadowLayerConfig& cfg = {});

/// Draws pulsing wind-gust streaks drifting across an offscreen world canvas.
void draw_parallax_wind_gusts(Renderer& renderer, const Vec2& world_origin, const Vec2& canvas_size,
                              f32 clock_sec, const WindGustConfig& cfg = {});

/// Draws drifting atmospheric pixel motes (sunlit dust, rising embers, snow flecks, etc.).
void draw_parallax_motes(Renderer& renderer, const Vec2& world_origin, const Vec2& canvas_size,
                         f32 clock_sec, const AmbientMotesConfig& cfg = {});

/// Draws periodic diagonal shooting stars across a canvas.
void draw_shooting_stars(Renderer& renderer, const Vec2& canvas_size, f32 clock_sec, u32 count = 4U,
                         f32 pixels_per_unit = 1.0F,
                         Color trail_color = Color{142U, 236U, 255U, 255U},
                         Color head_color = Color{252U, 252U, 255U, 255U});

/// Draws gently swaying cutout-dithered sunbeams from the upper-right corner of `area`.
void draw_screen_sunbeams(Renderer& renderer, const RectF& area, f32 clock_sec, f32 scale = 1.0F,
                          Color color = Color{255U, 240U, 162U, 255U});

/// Draws an animated cutout-dithered overcast haze fringe along the top edge of `area`.
void draw_screen_haze_fringe(Renderer& renderer, const RectF& area, f32 clock_sec, f32 scale = 1.0F,
                             Color color = Color{96U, 114U, 134U, 255U});

/// Draws foreground screen-space falling rain streaks clipped to `area`.
/// When `secondary_color.a > 0`, odd-indexed rain streaks alternate to `secondary_color`
/// (enabling two-tone rain); otherwise all streaks use `color`.
void draw_screen_rain(Renderer& renderer, const RectF& area, f32 clock_sec, u32 drop_count = 32U,
                      f32 scale = 1.0F, Color color = Color{210U, 238U, 255U, 255U},
                      Color secondary_color = Color{0U, 0U, 0U, 0U});

/// Draws a non-blinding cutout-safe lightning sky-edge flash + upper dithered bolt glow.
void draw_screen_lightning_flash(Renderer& renderer, const RectF& area, f32 remaining_sec,
                                 f32 scale = 1.0F);

/// Draws a two-stage cutout-safe impact flash (brief warm whiteout -> amber/red border pulse).
void draw_screen_impact_flash(Renderer& renderer, const RectF& area, f32 remaining_sec,
                              f32 scale = 1.0F);

/// Draws radial pixel-art action speedlines around `viewport` perimeter for boost/chase urgency.
void draw_screen_speedlines(Renderer& renderer, const RectF& viewport, f32 intensity_01,
                            f32 time_sec, Color color = Color{235U, 246U, 255U, 255U});

/// Draws radial pixel-art action speedlines around the screen perimeter for boost/chase urgency.
void draw_screen_speedlines(Renderer& renderer, i32 width, i32 height, f32 intensity_01,
                            f32 time_sec, Color color = Color{235U, 246U, 255U, 255U});

/// Draws a pulsing 4x4 Bayer-dithered danger border vignette strictly inside `viewport`.
void draw_screen_danger_vignette(Renderer& renderer, const RectF& viewport, f32 danger_01,
                                 f32 time_sec, Color color = Color{220U, 32U, 36U, 255U});

/// Draws a pulsing 4x4 Bayer-dithered danger border vignette when an enemy closes in or on damage.
void draw_screen_danger_vignette(Renderer& renderer, i32 width, i32 height, f32 danger_01,
                                 f32 time_sec, Color color = Color{220U, 32U, 36U, 255U});

}  // namespace wope::fx
