#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace f1_racer {

inline constexpr wope::u32 kScreenWidth = 320U;
inline constexpr wope::u32 kScreenHeight = 240U;
inline constexpr wope::u32 kHudHeight = 20U;
inline constexpr wope::u32 kPlayfieldHeight = kScreenHeight - kHudHeight;
inline constexpr wope::u32 kWindowScale = 3U;

inline constexpr wope::f32 kMinCameraZoom = 0.75F;
inline constexpr wope::f32 kMaxCameraZoom = 1.25F;
inline constexpr wope::f32 kDefaultCameraZoom = 1.0F;

// Sized for min_zoom = 0.75x (320 / 0.75 + 2, 220 / 0.75 + 2).
inline constexpr wope::u32 kWorldCanvasWidth = 430U;
inline constexpr wope::u32 kWorldCanvasHeight = 296U;

inline constexpr wope::u32 kTrackWidth = 1024U;
inline constexpr wope::u32 kTrackHeight = 768U;
inline constexpr wope::u32 kGridCellSize = 2U;
inline constexpr wope::u32 kGridWidth = kTrackWidth / kGridCellSize;
inline constexpr wope::u32 kGridHeight = kTrackHeight / kGridCellSize;

inline constexpr wope::u32 kCarSpriteSize = 24U;
inline constexpr wope::u32 kCarAngleCount = 32U;
inline constexpr wope::u32 kCarCount = 6U;
inline constexpr wope::u32 kTotalLaps = 3U;
inline constexpr wope::u32 kPlayerStartSlot = 3U;

inline constexpr wope::f32 kPi = 3.14159265F;
inline constexpr wope::f32 kTwoPi = 6.28318530F;
inline constexpr wope::f32 kExplosionDuration = 1.45F;

enum class CircuitId : wope::u8 {
    Monza = 0,
    Monaco = 1,
    Suzuka = 2,
    Arctic = 3,
    Count = 4
};

enum class SurfaceType : wope::u8 {
    Grass = 0,
    Gravel = 1,
    Asphalt = 2,
    Kerb = 3,
    Barrier = 4,
    Ice = 5
};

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
    LapLog = 1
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
    PropBreak = 11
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
