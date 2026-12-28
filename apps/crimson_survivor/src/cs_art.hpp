#pragma once

/**
 * @file cs_art.hpp
 * @brief Procedural 16-bit gothic pixel-art texture generators for WOPE Crimson Survivor.
 */

#include <vector>

#include "cs_types.hpp"
#include "wope/core/types.hpp"

namespace crimson_survivor {

// Tileset: 9 tiles x 16x16 in a single row.
inline constexpr wope::u32 kTilesetCols = static_cast<wope::u32>(TileId::Count);
inline constexpr wope::u32 kTilesetWidth = kTilesetCols * kTileSize;
inline constexpr wope::u32 kTilesetHeight = kTileSize;

// Heroes: 2 walk frames x 3 heroes (16x16 each).
inline constexpr wope::u32 kHeroSpriteSize = 16U;
inline constexpr wope::u32 kHeroSheetWidth = 2U * kHeroSpriteSize;
inline constexpr wope::u32 kHeroSheetHeight =
    static_cast<wope::u32>(HeroId::Count) * kHeroSpriteSize;

// Standard enemies: 2 anim frames x 12 archetypes (16x16 each).
inline constexpr wope::u32 kEnemySpriteSize = 16U;
inline constexpr wope::u32 kStandardEnemyRows = 12U;
inline constexpr wope::u32 kEnemySheetWidth = 2U * kEnemySpriteSize;
inline constexpr wope::u32 kEnemySheetHeight = kStandardEnemyRows * kEnemySpriteSize;

// Bosses: 2 anim frames x 2 bosses (32x32 each): row 0 = MiniBoss, row 1 = FinalBoss.
inline constexpr wope::u32 kBossSpriteSize = 32U;
inline constexpr wope::u32 kBossSheetWidth = 2U * kBossSpriteSize;
inline constexpr wope::u32 kBossSheetHeight = 2U * kBossSpriteSize;

// Props, projectiles, gems, pickups, destructibles & cutout smoke puffs: 8 cols x 6 rows (16x16 each).
inline constexpr wope::u32 kPropSpriteSize = 16U;
inline constexpr wope::u32 kPropSheetCols = 8U;
inline constexpr wope::u32 kPropSheetRows = 6U;
inline constexpr wope::u32 kPropSheetWidth = kPropSheetCols * kPropSpriteSize;
inline constexpr wope::u32 kPropSheetHeight = kPropSheetRows * kPropSpriteSize;

// UI icons: 13 icons (6 weapons + 7 passives) x 12x12 in one row.
inline constexpr wope::u32 kIconSize = 12U;
inline constexpr wope::u32 kIconCount =
    static_cast<wope::u32>(WeaponType::Count) + static_cast<wope::u32>(PassiveType::Count);
inline constexpr wope::u32 kIconSheetWidth = kIconCount * kIconSize;
inline constexpr wope::u32 kIconSheetHeight = kIconSize;

namespace prop_index {
inline constexpr wope::u32 kMagicBolt = 0U;
inline constexpr wope::u32 kHolyBolt = 1U;
inline constexpr wope::u32 kSilverKnife = 2U;
inline constexpr wope::u32 kThousandEdge = 3U;
inline constexpr wope::u32 kGrimoire = 4U;
inline constexpr wope::u32 kUnholyVespers = 5U;
inline constexpr wope::u32 kEnemyOrb = 6U;
inline constexpr wope::u32 kBossOrb = 7U;

inline constexpr wope::u32 kGemBlue = 8U;
inline constexpr wope::u32 kGemGreen = 9U;
inline constexpr wope::u32 kGemRed = 10U;
inline constexpr wope::u32 kChicken = 11U;
inline constexpr wope::u32 kMagnet = 12U;
inline constexpr wope::u32 kRosary = 13U;
inline constexpr wope::u32 kChest = 14U;
inline constexpr wope::u32 kTorch = 15U;

// Row 2: WoodenCrate (16..19) & CursedBarrel (20..23) [Intact, Cracked, Breaking, Rubble]
inline constexpr wope::u32 kCrateBase = 16U;
inline constexpr wope::u32 kBarrelBase = 20U;

// Row 3: BoneUrn (24..27) & CrackedGravestone (28..31) [Intact, Cracked, Breaking, Rubble]
inline constexpr wope::u32 kUrnBase = 24U;
inline constexpr wope::u32 kGravestoneBase = 28U;

// Row 4: TorchBrazier (32..35) [Intact, Cracked, Breaking, Rubble] + extras (36..39)
inline constexpr wope::u32 kTorchBase = 32U;
inline constexpr wope::u32 kTorchFlicker = 36U;
inline constexpr wope::u32 kScorchDecal = 37U;
inline constexpr wope::u32 kAshDecal = 38U;
inline constexpr wope::u32 kEmberDecal = 39U;

// Row 5: Pre-baked 4-stage progressive cutout Bayer smoke puffs (ash: 40..43, crimson: 44..47).
inline constexpr wope::u32 kSmokeBase = 40U;
inline constexpr wope::u32 kSmokeCrimsonBase = 44U;
}  // namespace prop_index

[[nodiscard]] constexpr wope::u32 destructible_prop_sprite_index(DestructiblePropKind kind,
                                                                 wope::u32 stage) noexcept {
    const wope::u32 s = stage < 4U ? stage : 3U;
    switch (kind) {
        case DestructiblePropKind::TorchBrazier:
            return prop_index::kTorchBase + s;
        case DestructiblePropKind::WoodenCrate:
            return prop_index::kCrateBase + s;
        case DestructiblePropKind::CursedBarrel:
            return prop_index::kBarrelBase + s;
        case DestructiblePropKind::BoneUrn:
            return prop_index::kUrnBase + s;
        case DestructiblePropKind::CrackedGravestone:
            return prop_index::kGravestoneBase + s;
        default:
            return prop_index::kCrateBase + s;
    }
}

[[nodiscard]] std::vector<wope::u8> build_tileset_rgba();
[[nodiscard]] std::vector<wope::u8> build_hero_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_enemy_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_boss_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_props_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_icon_sheet_rgba();

}  // namespace crimson_survivor
