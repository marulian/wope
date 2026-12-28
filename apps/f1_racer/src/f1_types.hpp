#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace f1_racer {

inline constexpr wope::u32 kScreenWidth = 320U;
inline constexpr wope::u32 kScreenHeight = 240U;
inline constexpr wope::u32 kHudHeight = 20U;
inline constexpr wope::u32 kPlayfieldHeight = kScreenHeight - kHudHeight;
inline constexpr wope::u32 kWindowScale = 3U;

inline constexpr wope::u32 kWorldArtScale = 2U;
inline constexpr wope::f32 kWorldArtScaleF = static_cast<wope::f32>(kWorldArtScale);
inline constexpr wope::u32 kDisplayWidth = kScreenWidth * kWorldArtScale;
inline constexpr wope::u32 kDisplayHeight = kScreenHeight * kWorldArtScale;
inline constexpr wope::u32 kDisplayHudHeight = kHudHeight * kWorldArtScale;
inline constexpr wope::u32 kDisplayPlayfieldHeight = kPlayfieldHeight * kWorldArtScale;

inline constexpr wope::f32 kMinCameraZoom = 0.75F;
inline constexpr wope::f32 kMaxCameraZoom = 1.25F;
inline constexpr wope::f32 kSpeedZoomStartZoom = 1.15F;
inline constexpr wope::f32 kSpeedZoomMinZoom = kMinCameraZoom;
inline constexpr wope::f32 kDefaultCameraZoom = kSpeedZoomStartZoom;
inline constexpr wope::f32 kSpeedZoomMinSpeed = 12.0F;
inline constexpr wope::f32 kSpeedZoomMaxSpeed = 215.0F;
inline constexpr wope::f32 kSpeedZoomOutRate = 4.0F;
inline constexpr wope::f32 kSpeedZoomInRate = 2.4F;

/// Maps car speed (sim units/sec) to a dynamic camera zoom factor.
/// Starts slightly zoomed in at standstill (`kSpeedZoomStartZoom`) and smoothly
/// zooms out toward `kSpeedZoomMinZoom` as speed climbs so upcoming corners stay visible.
[[nodiscard]] inline wope::f32 compute_speed_camera_zoom(wope::f32 speed) noexcept {
    if (!std::isfinite(speed)) {
        return kSpeedZoomStartZoom;
    }
    const wope::f32 abs_speed = std::abs(speed);
    const wope::f32 t = wope::smoothstep(kSpeedZoomMinSpeed, kSpeedZoomMaxSpeed, abs_speed);
    const wope::f32 zoom = kSpeedZoomStartZoom + (kSpeedZoomMinZoom - kSpeedZoomStartZoom) * t;
    return std::clamp(zoom, kMinCameraZoom, kMaxCameraZoom);
}

/// Exponentially steps `current_zoom` toward `compute_speed_camera_zoom(speed)`,
/// zooming out faster on acceleration than zooming back in under braking.
[[nodiscard]] inline wope::f32 step_speed_camera_zoom(wope::f32 current_zoom, wope::f32 speed,
                                                      wope::f32 dt) noexcept {
    const wope::f32 target = compute_speed_camera_zoom(speed);
    if (!std::isfinite(current_zoom) || !std::isfinite(dt) || dt <= 0.0F) {
        return target;
    }
    const wope::f32 clamped_curr = std::clamp(current_zoom, kMinCameraZoom, kMaxCameraZoom);
    const wope::f32 rate = (target < clamped_curr) ? kSpeedZoomOutRate : kSpeedZoomInRate;
    const wope::f32 blend = wope::exp_decay_factor(rate, dt);
    return std::clamp(clamped_curr + (target - clamped_curr) * blend, kMinCameraZoom,
                      kMaxCameraZoom);
}

// Sized for min_zoom = 0.75x in art pixels ((320 / 0.75 + 2) * kWorldArtScale, etc.).
inline constexpr wope::u32 kWorldCanvasWidth = 430U * kWorldArtScale;
inline constexpr wope::u32 kWorldCanvasHeight = 296U * kWorldArtScale;

inline constexpr wope::u32 kTrackWidth = 1024U;
inline constexpr wope::u32 kTrackHeight = 768U;
inline constexpr wope::u32 kTrackTexWidth = kTrackWidth * kWorldArtScale;
inline constexpr wope::u32 kTrackTexHeight = kTrackHeight * kWorldArtScale;
inline constexpr wope::u32 kGridCellSize = 2U;
inline constexpr wope::u32 kGridWidth = kTrackWidth / kGridCellSize;
inline constexpr wope::u32 kGridHeight = kTrackHeight / kGridCellSize;
inline constexpr wope::u8 kTrackLayerGround = 0U;
inline constexpr wope::u8 kTrackLayerOverpass = 1U;
inline constexpr wope::u8 kTrackLayerCount = 2U;

inline constexpr wope::u32 kCarSpriteSize = 24U * kWorldArtScale;
inline constexpr wope::u32 kCarAngleCount = 32U;
inline constexpr wope::u32 kCarCount = 6U;
inline constexpr wope::u32 kTotalLaps = 3U;
inline constexpr wope::u32 kPlayerStartSlot = 3U;

inline constexpr wope::f32 kPi = 3.14159265F;
inline constexpr wope::f32 kTwoPi = 6.28318530F;
inline constexpr wope::f32 kExplosionDuration = 1.45F;

inline constexpr wope::u32 kCupCount = 3U;
inline constexpr wope::u32 kTracksPerCup = 4U;

enum class CupId : wope::u8 {
    Classic = 0,
    Horizon = 1,
    Extreme = 2,
    Count = 3
};

enum class CircuitId : wope::u8 {
    // Cup 1: Classic Cup
    Monza = 0,
    Monaco = 1,
    Suzuka = 2,
    Arctic = 3,
    // Cup 2: Horizon Cup
    Beach = 4,
    Village = 5,
    Desert = 6,
    Islands = 7,
    // Cup 3: Extreme Cup
    Mountains = 8,
    Volcano = 9,
    Clouds = 10,
    Galaxy = 11,
    Count = 12
};

enum class TrackTheme : wope::u8 {
    Park = 0,
    City = 1,
    Forest = 2,
    Arctic = 3,
    Beach = 4,
    Village = 5,
    Desert = 6,
    Islands = 7,
    Mountains = 8,
    Volcano = 9,
    Clouds = 10,
    Galaxy = 11
};

struct CupInfo {
    CupId id{CupId::Classic};
    const char* name{"CLASSIC CUP"};
    const char* short_name{"CLASSIC"};
    const char* subtitle{"PARK, CITY, FOREST AND ARCTIC ICE"};
    wope::Color accent_color{250U, 206U, 52U, 255U};
    std::array<CircuitId, kTracksPerCup> circuits{
        CircuitId::Monza, CircuitId::Monaco, CircuitId::Suzuka, CircuitId::Arctic};
};

struct CircuitSummary {
    CircuitId id{CircuitId::Monza};
    CupId cup{CupId::Classic};
    wope::u32 slot_in_cup{0U};
    const char* short_name{"MONZA"};
    const char* tag{"PARK"};
    wope::Color tag_color{94U, 224U, 126U, 255U};
    TrackTheme theme{TrackTheme::Park};
};

[[nodiscard]] constexpr CupInfo get_cup_info(CupId cup) noexcept {
    switch (cup) {
        case CupId::Classic:
            return CupInfo{
                .id = CupId::Classic,
                .name = "CLASSIC CUP",
                .short_name = "CLASSIC",
                .subtitle = "PARK, CITY, FOREST AND ARCTIC ICE",
                .accent_color = {250U, 206U, 52U, 255U},
                .circuits = {CircuitId::Monza, CircuitId::Monaco, CircuitId::Suzuka,
                             CircuitId::Arctic},
            };
        case CupId::Horizon:
            return CupInfo{
                .id = CupId::Horizon,
                .name = "HORIZON CUP",
                .short_name = "HORIZON",
                .subtitle = "BEACH, VILLAGE, DESERT AND ISLANDS",
                .accent_color = {54U, 218U, 184U, 255U},
                .circuits = {CircuitId::Beach, CircuitId::Village, CircuitId::Desert,
                             CircuitId::Islands},
            };
        case CupId::Extreme:
            return CupInfo{
                .id = CupId::Extreme,
                .name = "EXTREME CUP",
                .short_name = "EXTREME",
                .subtitle = "MOUNTAINS, VOLCANO, CLOUDS AND GALAXY",
                .accent_color = {216U, 112U, 255U, 255U},
                .circuits = {CircuitId::Mountains, CircuitId::Volcano, CircuitId::Clouds,
                             CircuitId::Galaxy},
            };
        case CupId::Count:
        default:
            return get_cup_info(CupId::Classic);
    }
}

[[nodiscard]] constexpr CircuitSummary get_circuit_summary(CircuitId circuit) noexcept {
    switch (circuit) {
        case CircuitId::Monza:
            return {CircuitId::Monza, CupId::Classic, 0U, "MONZA", "PARK",
                    {96U, 224U, 124U, 255U}, TrackTheme::Park};
        case CircuitId::Monaco:
            return {CircuitId::Monaco, CupId::Classic, 1U, "MONACO", "CITY",
                    {98U, 188U, 250U, 255U}, TrackTheme::City};
        case CircuitId::Suzuka:
            return {CircuitId::Suzuka, CupId::Classic, 2U, "SUZUKA", "FOREST",
                    {76U, 202U, 126U, 255U}, TrackTheme::Forest};
        case CircuitId::Arctic:
            return {CircuitId::Arctic, CupId::Classic, 3U, "ARCTIC", "ICE",
                    {118U, 224U, 255U, 255U}, TrackTheme::Arctic};
        case CircuitId::Beach:
            return {CircuitId::Beach, CupId::Horizon, 0U, "CORAL", "BEACH",
                    {252U, 212U, 96U, 255U}, TrackTheme::Beach};
        case CircuitId::Village:
            return {CircuitId::Village, CupId::Horizon, 1U, "VALLEY", "VILLAGE",
                    {236U, 142U, 88U, 255U}, TrackTheme::Village};
        case CircuitId::Desert:
            return {CircuitId::Desert, CupId::Horizon, 2U, "SAHARA", "DESERT",
                    {246U, 174U, 78U, 255U}, TrackTheme::Desert};
        case CircuitId::Islands:
            return {CircuitId::Islands, CupId::Horizon, 3U, "ISLANDS", "BRIDGES",
                    {64U, 224U, 226U, 255U}, TrackTheme::Islands};
        case CircuitId::Mountains:
            return {CircuitId::Mountains, CupId::Extreme, 0U, "ALPINE", "MOUNTAIN",
                    {188U, 204U, 224U, 255U}, TrackTheme::Mountains};
        case CircuitId::Volcano:
            return {CircuitId::Volcano, CupId::Extreme, 1U, "MAGMA", "VOLCANO",
                    {255U, 112U, 54U, 255U}, TrackTheme::Volcano};
        case CircuitId::Clouds:
            return {CircuitId::Clouds, CupId::Extreme, 2U, "SKYWAY", "CLOUDS",
                    {174U, 226U, 255U, 255U}, TrackTheme::Clouds};
        case CircuitId::Galaxy:
            return {CircuitId::Galaxy, CupId::Extreme, 3U, "NEBULA", "GALAXY",
                    {216U, 118U, 255U, 255U}, TrackTheme::Galaxy};
        case CircuitId::Count:
        default:
            return get_circuit_summary(CircuitId::Monza);
    }
}

[[nodiscard]] constexpr CupId cup_of_circuit(CircuitId circuit) noexcept {
    return get_circuit_summary(circuit).cup;
}

[[nodiscard]] constexpr wope::u32 circuit_slot_in_cup(CircuitId circuit) noexcept {
    return get_circuit_summary(circuit).slot_in_cup;
}

[[nodiscard]] constexpr CircuitId circuit_for_cup_slot(CupId cup, wope::u32 slot) noexcept {
    return get_cup_info(cup).circuits[slot % kTracksPerCup];
}

[[nodiscard]] constexpr wope::u32 cup_points_for_position(wope::u32 position_1based) noexcept {
    switch (position_1based) {
        case 1U: return 10U;
        case 2U: return 6U;
        case 3U: return 4U;
        case 4U: return 3U;
        case 5U: return 2U;
        case 6U: return 1U;
        default: return 0U;
    }
}

struct CupChampionshipState {
    bool active{false};
    CupId cup_id{CupId::Classic};
    wope::u32 race_index{0U};
    bool race_recorded{false};
    bool completed{false};
    std::array<wope::u32, kCarCount> total_points{};
    std::array<wope::u32, kCarCount> last_race_points{};
    std::array<wope::u32, kCarCount> wins{};
    std::array<wope::u32, kCarCount> fastest_laps{};
    std::array<wope::u32, kCarCount> standings{{0U, 1U, 2U, 3U, 4U, 5U}};

    void start(CupId cup) noexcept {
        active = true;
        cup_id = cup;
        race_index = 0U;
        race_recorded = false;
        completed = false;
        total_points.fill(0U);
        last_race_points.fill(0U);
        wins.fill(0U);
        fastest_laps.fill(0U);
        for (wope::u32 i = 0U; i < kCarCount; ++i) {
            standings[i] = i;
        }
    }

    void reset() noexcept {
        active = false;
        race_index = 0U;
        race_recorded = false;
        completed = false;
        total_points.fill(0U);
        last_race_points.fill(0U);
        wins.fill(0U);
        fastest_laps.fill(0U);
        for (wope::u32 i = 0U; i < kCarCount; ++i) {
            standings[i] = i;
        }
    }

    [[nodiscard]] CircuitId current_circuit() const noexcept {
        return circuit_for_cup_slot(cup_id, race_index);
    }

    void record_race(const std::array<wope::u32, kCarCount>& race_standings,
                     const std::array<bool, kCarCount>& finished_flags,
                     wope::u32 fastest_lap_car) noexcept {
        if (!active || race_recorded) {
            return;
        }
        race_recorded = true;
        last_race_points.fill(0U);
        for (wope::u32 pos = 0U; pos < kCarCount; ++pos) {
            const wope::u32 ci = race_standings[pos];
            if (ci >= kCarCount || !finished_flags[ci]) {
                continue;
            }
            const wope::u32 pts = cup_points_for_position(pos + 1U);
            last_race_points[ci] += pts;
            total_points[ci] += pts;
            if (pos == 0U) {
                ++wins[ci];
            }
        }
        if (fastest_lap_car < kCarCount && finished_flags[fastest_lap_car]) {
            last_race_points[fastest_lap_car] += 1U;
            total_points[fastest_lap_car] += 1U;
            ++fastest_laps[fastest_lap_car];
        }
        for (wope::u32 i = 0U; i < kCarCount; ++i) {
            standings[i] = i;
        }
        std::sort(standings.begin(), standings.end(), [&](wope::u32 a, wope::u32 b) {
            if (total_points[a] != total_points[b]) {
                return total_points[a] > total_points[b];
            }
            if (wins[a] != wins[b]) {
                return wins[a] > wins[b];
            }
            if (fastest_laps[a] != fastest_laps[b]) {
                return fastest_laps[a] > fastest_laps[b];
            }
            return a < b;
        });
        if (race_index + 1U >= kTracksPerCup) {
            completed = true;
        }
    }
};

enum class SurfaceType : wope::u8 {
    Grass = 0,
    Gravel = 1,
    Asphalt = 2,
    Kerb = 3,
    Barrier = 4,
    Ice = 5
};

enum class WeatherType : wope::u8 {
    Sunshine = 0,
    Cloudy = 1,
    Rain = 2,
    Count = 3
};

struct WeatherParams {
    WeatherType type{WeatherType::Sunshine};
    const char* name{"SUNSHINE"};
    const char* short_name{"SUN"};
    const char* hud_hint{"DRY TRACK - HIGH GRIP"};
    wope::Color badge_color{250U, 206U, 52U, 255U};
    wope::f32 max_speed_mult{1.02F};
    wope::f32 accel_mult{1.02F};
    wope::f32 lateral_grip_mult{1.00F};
    wope::f32 ice_lateral_grip_mult{1.00F};
    wope::f32 drag_mult{1.00F};
    wope::f32 brake_mult{1.00F};
    wope::f32 drift_threshold{22.0F};
    wope::f32 ers_drain_mult{1.08F};
    wope::f32 ers_recharge_mult{0.86F};
    wope::f32 slipstream_mult{1.00F};
    wope::f32 ai_corner_mult{1.00F};
    wope::f32 ai_brake_mult{1.00F};
    wope::f32 ai_slip_comp{0.15F};
    wope::f32 ai_ers_lat_limit{45.0F};
    wope::f32 wind_speed_mult{0.85F};
    wope::u32 perched_bird_count{10U};
    wope::u32 sky_bird_count{4U};
};

[[nodiscard]] constexpr WeatherParams get_weather_params(WeatherType weather) noexcept {
    switch (weather) {
        case WeatherType::Sunshine:
            return WeatherParams{
                .type = WeatherType::Sunshine,
                .name = "SUNSHINE",
                .short_name = "SUN",
                .hud_hint = "DRY TRACK - HIGH GRIP",
                .badge_color = {250U, 206U, 52U, 255U},
                .max_speed_mult = 1.02F,
                .accel_mult = 1.02F,
                .lateral_grip_mult = 1.00F,
                .ice_lateral_grip_mult = 1.00F,
                .drag_mult = 1.00F,
                .brake_mult = 1.00F,
                .drift_threshold = 22.0F,
                .ers_drain_mult = 1.08F,
                .ers_recharge_mult = 0.86F,
                .slipstream_mult = 1.00F,
                .ai_corner_mult = 1.00F,
                .ai_brake_mult = 1.00F,
                .ai_slip_comp = 0.15F,
                .ai_ers_lat_limit = 45.0F,
                .wind_speed_mult = 0.85F,
                .perched_bird_count = 10U,
                .sky_bird_count = 4U,
            };
        case WeatherType::Cloudy:
            return WeatherParams{
                .type = WeatherType::Cloudy,
                .name = "CLOUDY",
                .short_name = "CLOUDY",
                .hud_hint = "COOL AIR - FAST ERS",
                .badge_color = {168U, 198U, 224U, 255U},
                .max_speed_mult = 1.00F,
                .accel_mult = 0.99F,
                .lateral_grip_mult = 0.86F,
                .ice_lateral_grip_mult = 0.92F,
                .drag_mult = 0.96F,
                .brake_mult = 0.94F,
                .drift_threshold = 19.0F,
                .ers_drain_mult = 0.86F,
                .ers_recharge_mult = 1.32F,
                .slipstream_mult = 1.22F,
                .ai_corner_mult = 0.96F,
                .ai_brake_mult = 0.94F,
                .ai_slip_comp = 0.20F,
                .ai_ers_lat_limit = 40.0F,
                .wind_speed_mult = 1.55F,
                .perched_bird_count = 4U,
                .sky_bird_count = 2U,
            };
        case WeatherType::Rain:
            return WeatherParams{
                .type = WeatherType::Rain,
                .name = "RAIN",
                .short_name = "RAIN",
                .hud_hint = "WET TRACK - LOW GRIP",
                .badge_color = {88U, 186U, 255U, 255U},
                .max_speed_mult = 0.93F,
                .accel_mult = 0.88F,
                .lateral_grip_mult = 0.42F,
                .ice_lateral_grip_mult = 0.72F,
                .drag_mult = 1.16F,
                .brake_mult = 0.72F,
                .drift_threshold = 13.5F,
                .ers_drain_mult = 0.94F,
                .ers_recharge_mult = 1.15F,
                .slipstream_mult = 0.80F,
                .ai_corner_mult = 0.82F,
                .ai_brake_mult = 0.70F,
                .ai_slip_comp = 0.36F,
                .ai_ers_lat_limit = 20.0F,
                .wind_speed_mult = 2.15F,
                .perched_bird_count = 0U,
                .sky_bird_count = 0U,
            };
        case WeatherType::Count:
        default:
            return get_weather_params(WeatherType::Sunshine);
    }
}

[[nodiscard]] constexpr WeatherType pick_random_weather(
    wope::u32 random_value, bool avoid_previous = false,
    WeatherType previous = WeatherType::Sunshine) noexcept {
    constexpr wope::u32 kCount = static_cast<wope::u32>(WeatherType::Count);
    if (!avoid_previous) {
        return static_cast<WeatherType>(random_value % kCount);
    }
    const wope::u32 prev_idx = static_cast<wope::u32>(previous) % kCount;
    const wope::u32 step = 1U + (random_value % (kCount - 1U));
    return static_cast<WeatherType>((prev_idx + step) % kCount);
}

[[nodiscard]] constexpr WeatherType decode_match_weather(wope::u64 match_seed) noexcept {
    const wope::u64 z = wope::mix_seed_u64(match_seed >> 8U);
    return static_cast<WeatherType>(z % static_cast<wope::u64>(WeatherType::Count));
}

enum class RacePhase : wope::u8 {
    CircuitSelect = 0,
    GridCountdown = 1,
    Racing = 2,
    Paused = 3,
    CheckeredFlag = 4,
    Results = 5,
    MultiplayerLobby = 6
};

inline constexpr wope::u16 kInputBtnGas = 1U << 0U;
inline constexpr wope::u16 kInputBtnBrake = 1U << 1U;
inline constexpr wope::u16 kInputBtnErs = 1U << 2U;

[[nodiscard]] constexpr wope::u64 encode_match_seed(CircuitId circuit, wope::u64 rng_seed) noexcept {
    const wope::u64 cid = static_cast<wope::u64>(static_cast<wope::u8>(circuit) %
                                                 static_cast<wope::u8>(CircuitId::Count));
    return (rng_seed & ~0xFFULL) | cid;
}

[[nodiscard]] constexpr CircuitId decode_match_circuit(wope::u64 match_seed) noexcept {
    const wope::u64 raw = match_seed & 0xFFULL;
    if (raw >= static_cast<wope::u64>(CircuitId::Count)) {
        return CircuitId::Monza;
    }
    return static_cast<CircuitId>(static_cast<wope::u8>(raw));
}

enum class ResultsTab : wope::u8 {
    Leaderboard = 0,
    LapLog = 1,
    CupStandings = 2
};

enum class SfxId : wope::u8 {
    CountdownBeep = 0,
    LightsOut = 1,
    LapComplete = 2,
    FastestLap = 3,
    CheckeredFlag = 4,
    Collision = 5,
    KerbRumble = 6,
    ErsBoost = 7,
    MenuTick = 8,
    EnginePulse = 9,
    Explosion = 10,
    PropBreak = 11,
    RainAmbience = 12,
    Thunder = 13,
    WindGust = 14,
    WaterSpray = 15
};

struct DriverProfile {
    const char* code{};
    const char* name{};
    bool is_player{false};
    wope::u32 livery_index{0U};
    wope::Color primary_color{};
    wope::Color secondary_color{};
    wope::Color accent_color{};
    wope::Color helmet_color{};
    wope::f32 ai_pace{0.95F};
    wope::f32 ai_aggression{0.5F};
    wope::f32 preferred_lane{0.0F};
};

struct LapLogEntry {
    wope::u32 car_index{0U};
    wope::u32 lap_number{0U};
    wope::u32 race_position{1U};
    wope::f32 lap_time_sec{0.0F};
    wope::f32 total_time_sec{0.0F};
    bool is_player{false};
    bool is_personal_best{false};
    bool is_overall_best{false};
};

[[nodiscard]] inline wope::f32 wrap_angle(wope::f32 rad) noexcept {
    return wope::wrap_angle(rad);
}

[[nodiscard]] inline std::string format_lap_time(wope::f32 sec) {
    if (!std::isfinite(sec) || sec <= 0.0F) {
        return "--:--.--";
    }
    const wope::i32 total_cs = static_cast<wope::i32>(std::llround(static_cast<double>(sec) * 100.0));
    const wope::i32 clamped_cs = std::max(0, total_cs);
    const wope::i32 minutes = clamped_cs / 6000;
    const wope::i32 rem_cs = clamped_cs % 6000;
    const wope::i32 seconds = rem_cs / 100;
    const wope::i32 centis = rem_cs % 100;

    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%d:%02d.%02d", minutes, seconds, centis);
    return std::string(buf);
}

[[nodiscard]] inline std::string format_gap_time(wope::f32 gap_sec) {
    if (!std::isfinite(gap_sec) || gap_sec < 0.0F) {
        return "+0.00";
    }
    const wope::i32 total_cs =
        static_cast<wope::i32>(std::llround(static_cast<double>(gap_sec) * 100.0));
    const wope::i32 clamped_cs = std::max(0, total_cs);
    const wope::i32 seconds = clamped_cs / 100;
    const wope::i32 centis = clamped_cs % 100;

    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "+%d.%02d", seconds, centis);
    return std::string(buf);
}

[[nodiscard]] inline wope::i32 speed_to_kmh(wope::f32 speed_px_s) noexcept {
    return static_cast<wope::i32>(std::round(std::abs(speed_px_s) * 1.78F));
}

[[nodiscard]] inline const std::array<DriverProfile, kCarCount>& get_driver_roster() noexcept {
    static constexpr std::array<DriverProfile, kCarCount> kRoster = {{
        DriverProfile{
            .code = "VER",
            .name = "VERSTAPPEN",
            .is_player = false,
            .livery_index = 0U,
            .primary_color = {20U, 34U, 78U, 255U},
            .secondary_color = {225U, 24U, 52U, 255U},
            .accent_color = {248U, 208U, 40U, 255U},
            .helmet_color = {248U, 248U, 252U, 255U},
            .ai_pace = 0.99F,
            .ai_aggression = 0.85F,
            .preferred_lane = -0.18F,
        },
        DriverProfile{
            .code = "LEC",
            .name = "LECLERC",
            .is_player = false,
            .livery_index = 1U,
            .primary_color = {216U, 24U, 32U, 255U},
            .secondary_color = {242U, 244U, 246U, 255U},
            .accent_color = {246U, 202U, 42U, 255U},
            .helmet_color = {226U, 40U, 44U, 255U},
            .ai_pace = 0.97F,
            .ai_aggression = 0.72F,
            .preferred_lane = 0.15F,
        },
        DriverProfile{
            .code = "NOR",
            .name = "NORRIS",
            .is_player = false,
            .livery_index = 2U,
            .primary_color = {242U, 126U, 24U, 255U},
            .secondary_color = {36U, 40U, 48U, 255U},
            .accent_color = {64U, 196U, 240U, 255U},
            .helmet_color = {220U, 246U, 52U, 255U},
            .ai_pace = 0.96F,
            .ai_aggression = 0.68F,
            .preferred_lane = -0.05F,
        },
        DriverProfile{
            .code = "YOU",
            .name = "PLAYER",
            .is_player = true,
            .livery_index = 3U,
            .primary_color = {34U, 212U, 238U, 255U},
            .secondary_color = {246U, 250U, 252U, 255U},
            .accent_color = {250U, 204U, 48U, 255U},
            .helmet_color = {250U, 204U, 48U, 255U},
            .ai_pace = 0.98F,
            .ai_aggression = 0.70F,
            .preferred_lane = 0.0F,
        },
        DriverProfile{
            .code = "HAM",
            .name = "HAMILTON",
            .is_player = false,
            .livery_index = 4U,
            .primary_color = {196U, 206U, 214U, 255U},
            .secondary_color = {28U, 206U, 186U, 255U},
            .accent_color = {34U, 38U, 44U, 255U},
            .helmet_color = {236U, 224U, 48U, 255U},
            .ai_pace = 0.95F,
            .ai_aggression = 0.62F,
            .preferred_lane = 0.20F,
        },
        DriverProfile{
            .code = "ALO",
            .name = "ALONSO",
            .is_player = false,
            .livery_index = 5U,
            .primary_color = {18U, 112U, 78U, 255U},
            .secondary_color = {176U, 232U, 54U, 255U},
            .accent_color = {238U, 244U, 240U, 255U},
            .helmet_color = {48U, 152U, 236U, 255U},
            .ai_pace = 0.93F,
            .ai_aggression = 0.76F,
            .preferred_lane = -0.22F,
        },
    }};
    return kRoster;
}

}  // namespace f1_racer
