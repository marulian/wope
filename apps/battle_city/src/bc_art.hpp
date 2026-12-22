#pragma once

#include <vector>

#include "bc_types.hpp"
#include "wope/renderer/render_types.hpp"

namespace battle_city {

inline constexpr wope::u32 kTilesetCols = 6U;
inline constexpr wope::u32 kTilesetWidth = kSubTileSize * kTilesetCols;
inline constexpr wope::u32 kTilesetHeight = kSubTileSize;

inline constexpr wope::u32 kTankSheetCols = 8U;   // 4 directions x 2 tread frames
inline constexpr wope::u32 kTankSheetRows = 10U;  // P1, Basic, Fast, Power, ArmorG, ArmorY, Bonus, P2, P3, P4
inline constexpr wope::u32 kTankSheetWidth = kTankSize * kTankSheetCols;
inline constexpr wope::u32 kTankSheetHeight = kTankSize * kTankSheetRows;

inline constexpr wope::u32 kEagleSheetCols = 2U;
inline constexpr wope::u32 kEagleSheetWidth = kTankSize * kEagleSheetCols;
inline constexpr wope::u32 kEagleSheetHeight = kTankSize;

inline constexpr wope::u32 kBulletSheetCols = 4U;
inline constexpr wope::u32 kBulletSheetWidth = kBulletSize * kBulletSheetCols;
inline constexpr wope::u32 kBulletSheetHeight = kBulletSize;

inline constexpr wope::u32 kExplosionSheetCols = 3U;
inline constexpr wope::u32 kExplosionSheetWidth = kExplosionSize * kExplosionSheetCols;
inline constexpr wope::u32 kExplosionSheetHeight = kExplosionSize;

inline constexpr wope::u32 kSpawnStarSheetCols = 4U;
inline constexpr wope::u32 kSpawnStarSheetWidth = kTankSize * kSpawnStarSheetCols;
inline constexpr wope::u32 kSpawnStarSheetHeight = kTankSize;

inline constexpr wope::u32 kShieldSheetCols = 2U;
inline constexpr wope::u32 kShieldSheetWidth = kTankSize * kShieldSheetCols;
inline constexpr wope::u32 kShieldSheetHeight = kTankSize;

inline constexpr wope::u32 kPowerUpSheetCols = 6U;
inline constexpr wope::u32 kPowerUpSheetWidth = kTankSize * kPowerUpSheetCols;
inline constexpr wope::u32 kPowerUpSheetHeight = kTankSize;

inline constexpr wope::u32 kHudIconCols = 3U;
inline constexpr wope::u32 kHudIconWidth = kSubTileSize * kHudIconCols;
inline constexpr wope::u32 kHudIconHeight = kSubTileSize;

inline constexpr wope::Color kNesBlack{0, 0, 0, 255};
inline constexpr wope::Color kNesBorderGray{99, 99, 99, 255};
inline constexpr wope::Color kNesWhite{252, 252, 252, 255};
inline constexpr wope::Color kNesGold{231, 156, 33, 255};
inline constexpr wope::Color kNesGoldLight{252, 224, 168, 255};
inline constexpr wope::Color kNesGoldDark{172, 100, 12, 255};
inline constexpr wope::Color kNesSilver{212, 212, 212, 255};
inline constexpr wope::Color kNesSilverDark{128, 128, 128, 255};
inline constexpr wope::Color kNesRed{216, 40, 0, 255};
inline constexpr wope::Color kNesRedDark{136, 20, 0, 255};
inline constexpr wope::Color kNesOrange{252, 152, 56, 255};
inline constexpr wope::Color kNesCyan{60, 188, 252, 255};
inline constexpr wope::Color kNesCyanDark{0, 112, 236, 255};
inline constexpr wope::Color kNesGreen{88, 216, 84, 255};
inline constexpr wope::Color kNesGreenDark{0, 148, 0, 255};
inline constexpr wope::Color kNesCoral{216, 72, 168, 255};

[[nodiscard]] constexpr wope::Color player_accent_color(wope::u32 player_index) noexcept {
    switch (player_index % kMaxPlayers) {
        case 0U:
            return kNesGold;
        case 1U:
            return kNesGreen;
        case 2U:
            return kNesCyan;
        case 3U:
            return kNesCoral;
        default:
            return kNesGold;
    }
}

[[nodiscard]] std::vector<wope::u8> build_tileset_rgba();
[[nodiscard]] std::vector<wope::u8> build_forest_tile_rgba();
[[nodiscard]] std::vector<wope::u8> build_tank_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_eagle_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_bullet_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_explosion_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_spawn_star_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_shield_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_powerup_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_hud_icons_rgba();

}  // namespace battle_city
