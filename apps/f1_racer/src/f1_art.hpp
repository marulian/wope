#pragma once

#include <vector>

#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/core/types.hpp"

namespace f1_racer {

inline constexpr wope::u32 kCarTireAnimFrames = 2U;
inline constexpr wope::u32 kCarSheetWidth = kCarAngleCount * kCarSpriteSize;
inline constexpr wope::u32 kCarSheetHeight = kCarCount * kCarTireAnimFrames * kCarSpriteSize;
inline constexpr wope::u32 kCloudShadowWidth = 128U * kWorldArtScale;
inline constexpr wope::u32 kCloudShadowHeight = 72U * kWorldArtScale;

[[nodiscard]] wope::Color weather_clear_color(const TrackPalette& palette,
                                              WeatherType weather) noexcept;
[[nodiscard]] std::vector<wope::u8> build_track_texture_rgba(
    const TrackData& track, WeatherType weather = WeatherType::Sunshine);
[[nodiscard]] std::vector<wope::u8> build_overpass_texture_rgba(
    const TrackData& track, WeatherType weather = WeatherType::Sunshine);
[[nodiscard]] std::vector<wope::u8> build_car_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_cloud_shadow_rgba();

}  // namespace f1_racer
