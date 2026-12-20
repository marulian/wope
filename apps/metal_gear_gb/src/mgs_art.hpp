#pragma once

#include <array>
#include <vector>

#include "mgs_types.hpp"
#include "wope/renderer/render_types.hpp"

namespace metal_gear {

struct MgsPalette {
    const char* name{};
    wope::Color bg{};
    wope::Color floor_a{};
    wope::Color floor_b{};
    wope::Color wall_face{};
    wope::Color wall_dark{};
    wope::Color wall_top{};
    wope::Color accent{};
    wope::Color crate{};
    wope::Color water{};
    wope::Color suit_light{};
    wope::Color suit_dark{};
    wope::Color skin{};
    wope::Color guard_light{};
    wope::Color guard_dark{};
    wope::Color radar_bg{};
    wope::Color radar_fg{};
    wope::Color alert_red{};
    wope::Color caution_amber{};
    wope::Color white{};
    wope::Color black{};
};

inline constexpr wope::u32 kTilesetCols = 4U;
inline constexpr wope::u32 kTilesetRows = 4U;
inline constexpr wope::u32 kTilesetWidth = kTileSize * kTilesetCols;
inline constexpr wope::u32 kTilesetHeight = kTileSize * kTilesetRows;

inline constexpr wope::u32 kSnakeSheetCols = 2U;
inline constexpr wope::u32 kSnakeSheetRows = 17U;
inline constexpr wope::u32 kSnakeSheetWidth = kTileSize * kSnakeSheetCols;
inline constexpr wope::u32 kSnakeSheetHeight = kTileSize * kSnakeSheetRows;

inline constexpr wope::u32 kGuardSheetCols = 2U;
inline constexpr wope::u32 kGuardSheetRows = 5U;
inline constexpr wope::u32 kGuardSheetWidth = kTileSize * kGuardSheetCols;
inline constexpr wope::u32 kGuardSheetHeight = kTileSize * kGuardSheetRows;

inline constexpr wope::u32 kCameraSheetCols = 2U;
inline constexpr wope::u32 kCameraSheetWidth = kTileSize * kCameraSheetCols;
inline constexpr wope::u32 kCameraSheetHeight = kTileSize;

inline constexpr wope::u32 kIconSize = 8U;
inline constexpr wope::u32 kIconSheetCols = 8U;
inline constexpr wope::u32 kIconSheetWidth = kIconSize * kIconSheetCols;
inline constexpr wope::u32 kIconSheetHeight = kIconSize;

enum class IconId : wope::u32 {
    Exclamation = 0,
    Question = 1,
    SleepZ = 2,
    Keycard = 3,
    Ration = 4,
    Socom = 5,
    Box = 6,
    Bullet = 7
};

[[nodiscard]] const std::array<MgsPalette, 3>& get_palettes() noexcept;
[[nodiscard]] std::vector<wope::u8> build_base_tileset_rgba(const MgsPalette& pal);
[[nodiscard]] std::vector<wope::u8> build_fg_tileset_rgba(const MgsPalette& pal);
[[nodiscard]] std::vector<wope::u8> build_snake_sheet_rgba(const MgsPalette& pal);
[[nodiscard]] std::vector<wope::u8> build_guard_sheet_rgba(const MgsPalette& pal);
[[nodiscard]] std::vector<wope::u8> build_camera_sheet_rgba(const MgsPalette& pal);
[[nodiscard]] std::vector<wope::u8> build_icon_sheet_rgba(const MgsPalette& pal);

}  // namespace metal_gear
