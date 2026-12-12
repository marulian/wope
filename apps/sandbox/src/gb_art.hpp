#pragma once

#include <array>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/renderer/render_types.hpp"

namespace sandbox {

struct GbPalette {
    std::array<wope::Color, 4> shades{};  // 0 = lightest, 1 = light, 2 = dark, 3 = darkest
    const char* name{};
};

enum class TileId : wope::u16 {
    Grass = 0,
    Flowers = 1,
    Path = 2,
    Tree = 3,
    Bush = 4,
    Water = 5,
    Rock = 6,
    Roof = 7,
    Wall = 8,
    Door = 9,
    Sign = 10,
    Fence = 11,
    Count = 12
};

inline constexpr wope::u32 kTileSize = 16U;
inline constexpr wope::u32 kTilesetCols = 4U;
inline constexpr wope::u32 kTilesetRows = 3U;
inline constexpr wope::u32 kTilesetWidth = kTileSize * kTilesetCols;
inline constexpr wope::u32 kTilesetHeight = kTileSize * kTilesetRows;

inline constexpr wope::u32 kPlayerSheetCols = 2U;
inline constexpr wope::u32 kPlayerSheetRows = 4U;
inline constexpr wope::u32 kPlayerSheetWidth = kTileSize * kPlayerSheetCols;
inline constexpr wope::u32 kPlayerSheetHeight = kTileSize * kPlayerSheetRows;

inline constexpr wope::u32 kSwordSheetWidth = kTileSize;
inline constexpr wope::u32 kSwordSheetHeight = kTileSize * 4U;

inline constexpr wope::u32 kEnemySheetCols = 2U;
inline constexpr wope::u32 kEnemySheetWidth = kTileSize * kEnemySheetCols;
inline constexpr wope::u32 kEnemySheetHeight = kTileSize;

inline constexpr wope::u32 kBigEnemySize = kTileSize * 2U;  // 32x32 (2x2 = 4 tiles)
inline constexpr wope::u32 kBigEnemySheetCols = 2U;
inline constexpr wope::u32 kBigEnemySheetWidth = kBigEnemySize * kBigEnemySheetCols;
inline constexpr wope::u32 kBigEnemySheetHeight = kBigEnemySize;

inline constexpr wope::u32 kHeartSize = 8U;

inline constexpr wope::u32 kCloudWidth = 64U;
inline constexpr wope::u32 kCloudHeight = 32U;
inline constexpr wope::u32 kCloudSheetCols = 2U;
inline constexpr wope::u32 kCloudDitherLevels = 8U;
inline constexpr wope::u32 kCloudSheetWidth = kCloudWidth * kCloudSheetCols;
inline constexpr wope::u32 kCloudSheetHeight = kCloudHeight * kCloudDitherLevels;

[[nodiscard]] const std::array<GbPalette, 3>& get_palettes() noexcept;
[[nodiscard]] std::vector<wope::u8> build_tileset_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_player_sheet_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_sword_sheet_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_enemy_sheet_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_big_enemy_sheet_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_spikes_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_heart_icon_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_heart_empty_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_mini_sword_rgba(const GbPalette& palette);
[[nodiscard]] std::vector<wope::u8> build_cloud_sheet_rgba(const GbPalette& palette);

}  // namespace sandbox
