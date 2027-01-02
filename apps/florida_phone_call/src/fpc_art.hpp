#pragma once

/**
 * @file fpc_art.hpp
 * @brief Procedural 80s neon synthwave pixel-art atlas generation and sprite coordinates for
 *        Florida Phone Call. Strictly enforces WOPE's cutout-only transparency contract.
 */

#include <vector>

#include "fpc_types.hpp"
#include "wope/core/types.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class Renderer;
}

namespace florida_phone_call {

// Tileset: 17 tiles x 16x16 in a single row (Opaque).
inline constexpr wope::u32 kTilesetCols = static_cast<wope::u32>(TileType::Count);
inline constexpr wope::u32 kTilesetWidth = kTilesetCols * kTileSize;
inline constexpr wope::u32 kTilesetHeight = kTileSize;

// Actors (top-down 16x16, Cutout): 4 columns (idle/walk0, walk1, attack, stunned) x 4 rows.
inline constexpr wope::u32 kActorSpriteSize = 16U;
inline constexpr wope::u32 kActorSheetCols = 4U;
inline constexpr wope::u32 kActorSheetRows = 4U;
inline constexpr wope::u32 kActorSheetWidth = kActorSheetCols * kActorSpriteSize;
inline constexpr wope::u32 kActorSheetHeight = kActorSheetRows * kActorSpriteSize;

enum class ActorRow : wope::u32 {
    Player = 0U,
    BatThug = 1U,
    PistolMobster = 2U,
    ShotgunEnforcer = 3U,
};

// Boss sheet (top-down 24x24, Cutout): 4 frames (idle, walk, aim, fire) x 2 rows (normal, enraged).
inline constexpr wope::u32 kBossSpriteSize = 24U;
inline constexpr wope::u32 kBossSheetCols = 4U;
inline constexpr wope::u32 kBossSheetRows = 2U;
inline constexpr wope::u32 kBossSheetWidth = kBossSheetCols * kBossSpriteSize;
inline constexpr wope::u32 kBossSheetHeight = kBossSheetRows * kBossSpriteSize;

// Props, weapons, projectiles, decals & smoke puffs (16x16 cells, 8 cols x 4 rows, Cutout).
inline constexpr wope::u32 kPropSpriteSize = 16U;
inline constexpr wope::u32 kPropSheetCols = 8U;
inline constexpr wope::u32 kPropSheetRows = 4U;
inline constexpr wope::u32 kPropSheetWidth = kPropSheetCols * kPropSpriteSize;
inline constexpr wope::u32 kPropSheetHeight = kPropSheetRows * kPropSpriteSize;

enum class PropSpriteId : wope::u32 {
    // Row 0: Weapons & ordnance
    WeaponBat = 0U,
    WeaponPistol = 1U,
    WeaponShotgun = 2U,
    WeaponGrenade = 3U,
    WeaponRocketLauncher = 4U,
    RocketWarhead = 5U,
    BulletOrb = 6U,
    GrenadeLive = 7U,

    // Row 1: Environment props & interactive objects
    PhoneBooth = 8U,
    NeonSign = 9U,
    PalmTree = 10U,
    ClubTable = 11U,
    SpeakerStack = 12U,
    CrateProp = 13U,
    DoorClosedH = 14U,
    DoorClosedV = 15U,

    // Row 2: Decals & corpses
    BloodPoolA = 16U,
    BloodPoolB = 17U,
    BloodSplatter = 18U,
    ScorchMark = 19U,
    GlassShards = 20U,
    CorpseStandard = 21U,
    CorpseEnforcer = 22U,
    CorpseBoss = 23U,

    // Row 3: Progressive 4-stage Bayer cutout smoke puffs (grey 24..27, neon-fire 28..31)
    SmokeGreyBase = 24U,
    SmokeFireBase = 28U,
};

// Getaway sports car (48x24, Cutout) — iconic 80s white/neon-pink Miami coupe.
inline constexpr wope::u32 kCarSpriteWidth = 48U;
inline constexpr wope::u32 kCarSpriteHeight = 24U;

// HUD / UI icons (12x12, 8 cols x 1 row, Cutout).
inline constexpr wope::u32 kUiIconSize = 12U;
inline constexpr wope::u32 kUiIconCount = 8U;
inline constexpr wope::u32 kUiIconSheetWidth = kUiIconCount * kUiIconSize;
inline constexpr wope::u32 kUiIconSheetHeight = kUiIconSize;

enum class UiIconId : wope::u32 {
    Unarmed = 0U,
    Bat = 1U,
    Pistol = 2U,
    Shotgun = 3U,
    Grenade = 4U,
    RocketLauncher = 5U,
    Phone = 6U,
    Skull = 7U,
};

struct FpcArtAtlas {
    wope::TextureHandle tileset{};
    wope::TextureHandle actors{};
    wope::TextureHandle boss{};
    wope::TextureHandle props{};
    wope::TextureHandle car{};
    wope::TextureHandle icons{};

    [[nodiscard]] bool valid() const noexcept {
        return tileset.valid() && actors.valid() && boss.valid() && props.valid() && car.valid() &&
               icons.valid();
    }
};

// --- Source Rectangle Helpers ---

[[nodiscard]] constexpr wope::RectF tile_source_rect(TileType tile) noexcept {
    const auto idx = static_cast<wope::u32>(tile);
    const wope::u32 clamped = idx < kTilesetCols ? idx : 0U;
    return wope::RectF{
        static_cast<wope::f32>(clamped * kTileSize),
        0.0F,
        kTileSizeF,
        kTileSizeF,
    };
}

[[nodiscard]] constexpr wope::RectF actor_source_rect(ActorRow row, wope::u32 frame) noexcept {
    const wope::u32 col = frame % kActorSheetCols;
    const wope::u32 r = static_cast<wope::u32>(row) % kActorSheetRows;
    return wope::RectF{
        static_cast<wope::f32>(col * kActorSpriteSize),
        static_cast<wope::f32>(r * kActorSpriteSize),
        static_cast<wope::f32>(kActorSpriteSize),
        static_cast<wope::f32>(kActorSpriteSize),
    };
}

[[nodiscard]] constexpr wope::RectF boss_source_rect(wope::u32 frame, bool enraged) noexcept {
    const wope::u32 col = frame % kBossSheetCols;
    const wope::u32 r = enraged ? 1U : 0U;
    return wope::RectF{
        static_cast<wope::f32>(col * kBossSpriteSize),
        static_cast<wope::f32>(r * kBossSpriteSize),
        static_cast<wope::f32>(kBossSpriteSize),
        static_cast<wope::f32>(kBossSpriteSize),
    };
}

[[nodiscard]] constexpr wope::RectF prop_source_rect(PropSpriteId id) noexcept {
    const auto idx = static_cast<wope::u32>(id);
    const wope::u32 col = idx % kPropSheetCols;
    const wope::u32 row = (idx / kPropSheetCols) % kPropSheetRows;
    return wope::RectF{
        static_cast<wope::f32>(col * kPropSpriteSize),
        static_cast<wope::f32>(row * kPropSpriteSize),
        static_cast<wope::f32>(kPropSpriteSize),
        static_cast<wope::f32>(kPropSpriteSize),
    };
}

[[nodiscard]] constexpr wope::RectF ui_icon_source_rect(UiIconId id) noexcept {
    const auto idx = static_cast<wope::u32>(id) % kUiIconCount;
    return wope::RectF{
        static_cast<wope::f32>(idx * kUiIconSize),
        0.0F,
        static_cast<wope::f32>(kUiIconSize),
        static_cast<wope::f32>(kUiIconSize),
    };
}

[[nodiscard]] constexpr UiIconId weapon_to_ui_icon(WeaponType type) noexcept {
    switch (type) {
        case WeaponType::Bat:
            return UiIconId::Bat;
        case WeaponType::Pistol:
            return UiIconId::Pistol;
        case WeaponType::Shotgun:
            return UiIconId::Shotgun;
        case WeaponType::Grenade:
            return UiIconId::Grenade;
        case WeaponType::BossRocketLauncher:
            return UiIconId::RocketLauncher;
        case WeaponType::Unarmed:
        default:
            return UiIconId::Unarmed;
    }
}

[[nodiscard]] constexpr PropSpriteId weapon_to_prop_sprite(WeaponType type) noexcept {
    switch (type) {
        case WeaponType::Bat:
            return PropSpriteId::WeaponBat;
        case WeaponType::Pistol:
            return PropSpriteId::WeaponPistol;
        case WeaponType::Shotgun:
            return PropSpriteId::WeaponShotgun;
        case WeaponType::Grenade:
            return PropSpriteId::WeaponGrenade;
        case WeaponType::BossRocketLauncher:
            return PropSpriteId::WeaponRocketLauncher;
        case WeaponType::Unarmed:
        default:
            return PropSpriteId::WeaponBat;
    }
}

// --- Pure CPU Procedural RGBA32 Generators (Cutout/Opaque Sanitized) ---

[[nodiscard]] std::vector<wope::u8> build_tileset_rgba();
[[nodiscard]] std::vector<wope::u8> build_actor_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_boss_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_props_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_car_sheet_rgba();
[[nodiscard]] std::vector<wope::u8> build_ui_icons_rgba();

// --- GPU Upload & Teardown Helpers ---

[[nodiscard]] FpcArtAtlas create_art_atlas(wope::Renderer& renderer);
void destroy_art_atlas(wope::Renderer& renderer, FpcArtAtlas& atlas) noexcept;

}  // namespace florida_phone_call
