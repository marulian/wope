#pragma once

#include <cmath>

#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace f1_racer_3d {

// Native 4:3 crisp 3D presentation (matching Tank U 3D: 480x360 scaled 2x to 960x720).
inline constexpr wope::u32 kScreenWidth = 480U;
inline constexpr wope::u32 kScreenHeight = 360U;
inline constexpr wope::u32 kHudHeight = 24U;
inline constexpr wope::u32 kViewportWidth = kScreenWidth;
inline constexpr wope::u32 kViewportHeight = kScreenHeight - kHudHeight;
inline constexpr wope::u32 kWindowScale = 2U;

// 2D simulation space (1024 x 768) -> 3D world space (128 x 96 units).
inline constexpr wope::f32 kWorldScale = 1.0F / 8.0F;
inline constexpr wope::f32 kWorldWidth = static_cast<wope::f32>(f1_racer::kTrackWidth) * kWorldScale;
inline constexpr wope::f32 kWorldDepth = static_cast<wope::f32>(f1_racer::kTrackHeight) * kWorldScale;
inline constexpr wope::f32 kBridgeDeckY = 0.24F;
inline constexpr wope::f32 kOverpassDeckY = 2.25F;
inline constexpr wope::f32 kOverpassDeckThickness = 0.40F;

/// Smoothly blends ground height (0.0) into ocean-bridge deck height (kBridgeDeckY)
/// across the island shoreline band so bridge crossings never pop vertically.
[[nodiscard]] inline wope::f32 smooth_bridge_base_y(const f1_racer::TrackData& track,
                                                    wope::Vec2 sim_pos) noexcept {
    if (track.palette.theme != f1_racer::TrackTheme::Islands || track.land_zones.empty()) {
        return 0.0F;
    }
    const wope::f32 sd = track.land_signed_distance(sim_pos);
    constexpr wope::f32 kRampStart = -12.0F;
    constexpr wope::f32 kRampEnd = 2.0F;
    if (sd <= kRampStart) {
        return 0.0F;
    }
    if (sd >= kRampEnd) {
        return kBridgeDeckY;
    }
    const wope::f32 t = (sd - kRampStart) / (kRampEnd - kRampStart);
    const wope::f32 s = t * t * (3.0F - 2.0F * t);
    return s * kBridgeDeckY;
}

/// Computes the 3D world Y surface height for a track spline sample (flat ground, ocean bridge, or sloped overpass).
[[nodiscard]] inline wope::f32 sample_deck_y(const f1_racer::SplineSample& smp) noexcept {
    const wope::f32 base_y = smp.is_bridge ? kBridgeDeckY : 0.0F;
    const wope::f32 elev = (smp.elevation < 0.0F) ? 0.0F : (smp.elevation > 1.0F ? 1.0F : smp.elevation);
    return base_y + elev * (kOverpassDeckY - base_y);
}

/// Computes continuous layer-aware 3D deck height and optional local ramp pitch (radians, +nose up) for a sim position.
[[nodiscard]] inline wope::f32 world_deck_y(const f1_racer::TrackData& track, wope::Vec2 sim_pos,
                                            wope::u8 layer = f1_racer::kTrackLayerGround,
                                            wope::f32* out_pitch_rad = nullptr,
                                            wope::f32 car_heading = 0.0F) noexcept {
    if (out_pitch_rad != nullptr) {
        *out_pitch_rad = 0.0F;
    }
    const bool use_smooth_bridge =
        (track.palette.theme == f1_racer::TrackTheme::Islands && !track.land_zones.empty());
    const auto tq = track.sample_at(sim_pos, layer);
    if (!track.has_overpass || track.samples.empty() || track.total_length <= 1.0F) {
        return use_smooth_bridge ? smooth_bridge_base_y(track, sim_pos)
                                 : (tq.on_bridge ? kBridgeDeckY : 0.0F);
    }

    auto eval_sample_y = [&](const f1_racer::SplineSample& s) noexcept -> wope::f32 {
        const wope::f32 base_y =
            use_smooth_bridge ? smooth_bridge_base_y(track, s.pos)
                              : (s.is_bridge ? kBridgeDeckY : 0.0F);
        const wope::f32 elev = (s.elevation < 0.0F) ? 0.0F : (s.elevation > 1.0F ? 1.0F : s.elevation);
        return base_y + elev * (kOverpassDeckY - base_y);
    };

    // Refine discrete grid spline_s by projecting onto the local spline tangent for buttery-smooth ramps.
    const f1_racer::SplineSample base_smp = track.sample_at_distance(tq.spline_s);
    const wope::f32 raw_along = wope::dot(sim_pos - base_smp.pos, base_smp.tangent);
    const wope::f32 along = (raw_along < -12.0F) ? -12.0F : (raw_along > 12.0F ? 12.0F : raw_along);
    const wope::f32 exact_s = tq.spline_s + along;
    const f1_racer::SplineSample smp = track.sample_at_distance(exact_s);
    const wope::f32 deck_y = eval_sample_y(smp);

    if (out_pitch_rad != nullptr) {
        constexpr wope::f32 kProbeSim = 7.5F;
        const f1_racer::SplineSample ahead = track.sample_at_distance(exact_s + kProbeSim);
        const f1_racer::SplineSample behind = track.sample_at_distance(exact_s - kProbeSim);
        const wope::f32 dy = eval_sample_y(ahead) - eval_sample_y(behind);
        if (std::abs(dy) > 0.0005F) {
            const wope::f32 dy_ds = dy / (2.0F * kProbeSim * kWorldScale);
            const wope::Vec2 car_fwd = wope::angle_to_vec2(car_heading);
            const wope::f32 align = wope::dot(car_fwd, smp.tangent);
            *out_pitch_rad = std::atan(dy_ds * align);
        }
    }

    return deck_y;
}

// Shared F1 broadcast UI palette.
inline constexpr wope::Color kBgDark{12U, 14U, 20U, 255U};
inline constexpr wope::Color kPanelBg{18U, 22U, 30U, 255U};
inline constexpr wope::Color kPanelAlt{28U, 34U, 46U, 255U};
inline constexpr wope::Color kPanelBorder{66U, 78U, 96U, 255U};
inline constexpr wope::Color kF1Red{226U, 34U, 34U, 255U};
inline constexpr wope::Color kTextWhite{242U, 246U, 252U, 255U};
inline constexpr wope::Color kTextMuted{148U, 160U, 178U, 255U};
inline constexpr wope::Color kGold{252U, 208U, 54U, 255U};
inline constexpr wope::Color kSilver{206U, 214U, 226U, 255U};
inline constexpr wope::Color kBronze{212U, 134U, 72U, 255U};
inline constexpr wope::Color kCyan{62U, 224U, 248U, 255U};
inline constexpr wope::Color kGreen{68U, 224U, 112U, 255U};
inline constexpr wope::Color kPurple{214U, 102U, 252U, 255U};

enum class CameraViewPreset3D : wope::u8 {
    BroadcastTilt = 0,
    TacticalHigh = 1,
    DynamicChase = 2,
    Count = 3
};

[[nodiscard]] constexpr const char* camera_preset_name(CameraViewPreset3D preset) noexcept {
    switch (preset) {
        case CameraViewPreset3D::BroadcastTilt:
            return "BROADCAST 3D";
        case CameraViewPreset3D::TacticalHigh:
            return "TACTICAL HIGH";
        case CameraViewPreset3D::DynamicChase:
            return "LOW DYNAMIC";
        case CameraViewPreset3D::Count:
        default:
            return "BROADCAST 3D";
    }
}

[[nodiscard]] constexpr wope::OrbitCameraPreset3D camera_preset_params(
    CameraViewPreset3D preset, wope::f32 zoom_factor = 1.0F) noexcept {
    const wope::f32 inv_zoom = 1.0F / (zoom_factor > 0.25F ? zoom_factor : 1.0F);
    switch (preset) {
        case CameraViewPreset3D::BroadcastTilt:
            return wope::OrbitCameraPreset3D{
                .pitch_deg = 57.0F,
                .yaw_deg = 0.0F,
                .distance = 27.5F * inv_zoom,
                .fov_deg = 42.0F,
                .follow_weight = 1.0F,
                .near_z = 2.0F,
                .far_z = 190.0F,
            };
        case CameraViewPreset3D::TacticalHigh:
            return wope::OrbitCameraPreset3D{
                .pitch_deg = 73.0F,
                .yaw_deg = 0.0F,
                .distance = 33.5F * inv_zoom,
                .fov_deg = 38.0F,
                .follow_weight = 1.0F,
                .near_z = 2.0F,
                .far_z = 210.0F,
            };
        case CameraViewPreset3D::DynamicChase:
            return wope::OrbitCameraPreset3D{
                .pitch_deg = 41.0F,
                .yaw_deg = 0.0F,
                .distance = 22.0F * inv_zoom,
                .fov_deg = 48.0F,
                .follow_weight = 1.0F,
                .near_z = 1.6F,
                .far_z = 190.0F,
            };
        case CameraViewPreset3D::Count:
        default:
            return camera_preset_params(CameraViewPreset3D::BroadcastTilt, zoom_factor);
    }
}

/// Converts 2D F1 simulation coordinates (X East, Y South) to 3D world coordinates (X East, Y Up, Z South).
[[nodiscard]] inline wope::Vec3 sim_to_world_pos(wope::Vec2 sim_pos,
                                                 wope::f32 world_y = 0.0F) noexcept {
    return {sim_pos.x * kWorldScale, world_y, sim_pos.y * kWorldScale};
}

/// Converts 2D F1 heading (radians CW from +X in screen Y-down) to 3D Y-axis rotation for a +X-facing mesh.
[[nodiscard]] inline wope::f32 sim_heading_to_yaw(wope::f32 heading) noexcept {
    return -heading;
}

struct ThemeAtmosphere3D {
    wope::Color sky_top{26U, 52U, 88U, 255U};
    wope::Color sky_bottom{68U, 108U, 146U, 255U};
    wope::DirectionalLight3D light{};
};

[[nodiscard]] inline wope::Color scale_color_rgb(wope::Color c, wope::f32 r_mul, wope::f32 g_mul,
                                                 wope::f32 b_mul) noexcept {
    auto clamp_ch = [](wope::f32 v) noexcept -> wope::u8 {
        if (v < 0.0F) {
            return 0U;
        }
        if (v > 255.0F) {
            return 255U;
        }
        return static_cast<wope::u8>(v);
    };
    return {clamp_ch(static_cast<wope::f32>(c.r) * r_mul),
            clamp_ch(static_cast<wope::f32>(c.g) * g_mul),
            clamp_ch(static_cast<wope::f32>(c.b) * b_mul), c.a};
}

[[nodiscard]] inline ThemeAtmosphere3D build_theme_atmosphere(
    f1_racer::TrackTheme theme, f1_racer::WeatherType weather) noexcept {
    ThemeAtmosphere3D atm{};
    atm.light.direction = {0.38F, 0.84F, 0.39F};
    atm.light.sun_color = {255U, 248U, 230U, 255U};
    atm.light.sky_ambient = {124U, 148U, 178U, 255U};
    atm.light.ground_ambient = {62U, 72U, 60U, 255U};
    atm.light.ambient_strength = 0.44F;
    atm.light.diffuse_strength = 0.72F;
    atm.light.enable_fog = true;
    atm.light.fog_start = 62.0F;
    atm.light.fog_end = 132.0F;

    switch (theme) {
        case f1_racer::TrackTheme::Park:
            atm.sky_top = {36U, 96U, 152U, 255U};
            atm.sky_bottom = {112U, 168U, 206U, 255U};
            atm.light.fog_color = {88U, 134U, 118U, 255U};
            break;
        case f1_racer::TrackTheme::City:
            atm.sky_top = {32U, 74U, 126U, 255U};
            atm.sky_bottom = {118U, 154U, 188U, 255U};
            atm.light.ground_ambient = {72U, 76U, 86U, 255U};
            atm.light.fog_color = {92U, 118U, 146U, 255U};
            break;
        case f1_racer::TrackTheme::Forest:
            atm.sky_top = {26U, 72U, 96U, 255U};
            atm.sky_bottom = {84U, 136U, 128U, 255U};
            atm.light.ground_ambient = {42U, 68U, 48U, 255U};
            atm.light.fog_color = {64U, 102U, 92U, 255U};
            break;
        case f1_racer::TrackTheme::Arctic:
            atm.sky_top = {68U, 118U, 168U, 255U};
            atm.sky_bottom = {184U, 214U, 238U, 255U};
            atm.light.sun_color = {244U, 250U, 255U, 255U};
            atm.light.sky_ambient = {164U, 198U, 232U, 255U};
            atm.light.ground_ambient = {118U, 146U, 174U, 255U};
            atm.light.ambient_strength = 0.50F;
            atm.light.fog_color = {168U, 202U, 228U, 255U};
            break;
        case f1_racer::TrackTheme::Beach:
            atm.sky_top = {28U, 126U, 198U, 255U};
            atm.sky_bottom = {112U, 204U, 232U, 255U};
            atm.light.sun_color = {255U, 246U, 214U, 255U};
            atm.light.ground_ambient = {114U, 102U, 76U, 255U};
            atm.light.fog_color = {96U, 182U, 212U, 255U};
            break;
        case f1_racer::TrackTheme::Village:
            atm.sky_top = {46U, 108U, 164U, 255U};
            atm.sky_bottom = {144U, 186U, 210U, 255U};
            atm.light.sun_color = {255U, 244U, 216U, 255U};
            atm.light.ground_ambient = {78U, 86U, 54U, 255U};
            atm.light.fog_color = {118U, 152U, 142U, 255U};
            break;
        case f1_racer::TrackTheme::Desert:
            atm.sky_top = {104U, 134U, 182U, 255U};
            atm.sky_bottom = {228U, 186U, 124U, 255U};
            atm.light.direction = {0.48F, 0.80F, 0.35F};
            atm.light.sun_color = {255U, 236U, 194U, 255U};
            atm.light.sky_ambient = {174U, 156U, 128U, 255U};
            atm.light.ground_ambient = {124U, 86U, 54U, 255U};
            atm.light.fog_color = {206U, 166U, 114U, 255U};
            break;
        case f1_racer::TrackTheme::Islands:
            atm.sky_top = {20U, 108U, 178U, 255U};
            atm.sky_bottom = {76U, 184U, 212U, 255U};
            atm.light.ground_ambient = {42U, 96U, 116U, 255U};
            atm.light.fog_color = {58U, 154U, 186U, 255U};
            break;
        case f1_racer::TrackTheme::Mountains:
            atm.sky_top = {44U, 78U, 126U, 255U};
            atm.sky_bottom = {146U, 174U, 204U, 255U};
            atm.light.sky_ambient = {144U, 168U, 198U, 255U};
            atm.light.ground_ambient = {72U, 78U, 92U, 255U};
            atm.light.fog_color = {122U, 148U, 176U, 255U};
            break;
        case f1_racer::TrackTheme::Volcano:
            atm.sky_top = {36U, 18U, 24U, 255U};
            atm.sky_bottom = {112U, 42U, 28U, 255U};
            atm.light.sun_color = {255U, 198U, 142U, 255U};
            atm.light.sky_ambient = {148U, 78U, 62U, 255U};
            atm.light.ground_ambient = {164U, 68U, 28U, 255U};
            atm.light.ambient_strength = 0.48F;
            atm.light.diffuse_strength = 0.70F;
            atm.light.fog_color = {88U, 36U, 26U, 255U};
            atm.light.fog_start = 52.0F;
            atm.light.fog_end = 118.0F;
            break;
        case f1_racer::TrackTheme::Clouds:
            atm.sky_top = {64U, 146U, 224U, 255U};
            atm.sky_bottom = {196U, 228U, 252U, 255U};
            atm.light.sun_color = {255U, 250U, 236U, 255U};
            atm.light.sky_ambient = {184U, 212U, 246U, 255U};
            atm.light.ground_ambient = {144U, 172U, 214U, 255U};
            atm.light.ambient_strength = 0.52F;
            atm.light.fog_color = {176U, 214U, 246U, 255U};
            break;
        case f1_racer::TrackTheme::Galaxy:
            atm.sky_top = {8U, 8U, 24U, 255U};
            atm.sky_bottom = {26U, 16U, 54U, 255U};
            atm.light.sun_color = {218U, 232U, 255U, 255U};
            atm.light.sky_ambient = {122U, 96U, 196U, 255U};
            atm.light.ground_ambient = {54U, 38U, 108U, 255U};
            atm.light.ambient_strength = 0.52F;
            atm.light.diffuse_strength = 0.68F;
            atm.light.fog_color = {20U, 14U, 44U, 255U};
            atm.light.fog_start = 58.0F;
            atm.light.fog_end = 128.0F;
            break;
    }

    if (weather == f1_racer::WeatherType::Cloudy) {
        atm.sky_top = scale_color_rgb(atm.sky_top, 0.78F, 0.82F, 0.90F);
        atm.sky_bottom = scale_color_rgb(atm.sky_bottom, 0.82F, 0.86F, 0.92F);
        atm.light.sun_color = scale_color_rgb(atm.light.sun_color, 0.84F, 0.88F, 0.96F);
        atm.light.diffuse_strength *= 0.76F;
        atm.light.ambient_strength = std::min(0.62F, atm.light.ambient_strength + 0.08F);
        atm.light.fog_color = scale_color_rgb(atm.light.fog_color, 0.82F, 0.86F, 0.94F);
        atm.light.fog_start *= 0.88F;
    } else if (weather == f1_racer::WeatherType::Rain) {
        atm.sky_top = scale_color_rgb(atm.sky_top, 0.52F, 0.58F, 0.70F);
        atm.sky_bottom = scale_color_rgb(atm.sky_bottom, 0.58F, 0.66F, 0.78F);
        atm.light.sun_color = scale_color_rgb(atm.light.sun_color, 0.70F, 0.78F, 0.94F);
        atm.light.sky_ambient = scale_color_rgb(atm.light.sky_ambient, 0.72F, 0.80F, 0.94F);
        atm.light.diffuse_strength *= 0.62F;
        atm.light.ambient_strength = std::min(0.56F, atm.light.ambient_strength + 0.04F);
        atm.light.fog_color = scale_color_rgb(atm.light.fog_color, 0.60F, 0.68F, 0.82F);
        atm.light.fog_start = 40.0F;
        atm.light.fog_end = 98.0F;
    }

    return atm;
}

}  // namespace f1_racer_3d
