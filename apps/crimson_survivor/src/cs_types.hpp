#pragma once

/**
 * @file cs_types.hpp
 * @brief Shared constants, enums, stat definitions, and event payloads for WOPE Crimson Survivor.
 */

#include <array>
#include <string_view>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace crimson_survivor {

// Display & unified 1:1 pixel-grid geometry (320x240 native -> 960x720 window).
inline constexpr wope::u32 kScreenWidth = 320U;
inline constexpr wope::u32 kScreenHeight = 240U;
inline constexpr wope::u32 kHudHeight = 24U;
inline constexpr wope::u32 kPlayfieldHeight = kScreenHeight - kHudHeight;  // 216
inline constexpr wope::u32 kWindowScale = 3U;

inline constexpr wope::f32 kMinCameraZoom = 0.75F;
inline constexpr wope::f32 kMaxCameraZoom = 1.50F;
inline constexpr wope::f32 kDefaultCameraZoom = 1.0F;

// Offscreen 1:1 world canvas sized for min_zoom = 0.75x (427x288) plus sampling gutter.
inline constexpr wope::u32 kWorldCanvasWidth = 432U;
inline constexpr wope::u32 kWorldCanvasHeight = 294U;

// Gothic courtyard arena: 80x80 tiles of 16x16 native art pixels = 1280x1280.
inline constexpr wope::u32 kTileSize = 16U;
inline constexpr wope::u32 kArenaTilesW = 80U;
inline constexpr wope::u32 kArenaTilesH = 80U;
inline constexpr wope::u32 kArenaWidth = kArenaTilesW * kTileSize;
inline constexpr wope::u32 kArenaHeight = kArenaTilesH * kTileSize;
inline constexpr wope::f32 kArenaWidthF = static_cast<wope::f32>(kArenaWidth);
inline constexpr wope::f32 kArenaHeightF = static_cast<wope::f32>(kArenaHeight);

// Run timeline milestones (seconds).
inline constexpr wope::f32 kMiniBossTimeSec = 90.0F;
inline constexpr wope::f32 kFinalBossTimeSec = 180.0F;

// Gameplay caps & tuning.
inline constexpr wope::u32 kMaxWeaponLevel = 5U;
inline constexpr wope::u32 kEvolvedWeaponLevel = 6U;
inline constexpr wope::u32 kBanquetUpgradeLevel = 99U;
inline constexpr wope::u32 kMaxPassiveLevel = 3U;
inline constexpr wope::u32 kMaxUpgradeChoices = 3U;
inline constexpr wope::u32 kMaxActiveEnemies = 160U;
inline constexpr wope::u32 kMaxGroundGems = 220U;
inline constexpr wope::u32 kMaxTorches = 14U;
inline constexpr wope::u32 kMaxDestructibleProps = 26U;

enum class GamePhase : wope::u8 {
    Title = 0,
    Playing = 1,
    LevelUp = 2,
    Paused = 3,
    Victory = 4,
    GameOver = 5,
};

enum class HeroId : wope::u8 {
    Hunter = 0,
    Arcanist = 1,
    Paladin = 2,
    Count = 3,
};

enum class WeaponType : wope::u8 {
    Whip = 0,
    MagicWand = 1,
    Knife = 2,
    Garlic = 3,
    OrbitalBible = 4,
    Lightning = 5,
    Count = 6,
};

enum class PassiveType : wope::u8 {
    HollowHeart = 0,  // +Max HP & heal (Evolves Whip -> Bloody Tear)
    EmptyTome = 1,    // -Cooldown (Evolves Magic Wand -> Holy Wand)
    SwiftBoots = 2,   // +Move Speed (Evolves Knife -> Thousand Edge)
    IronPlate = 3,    // +Armor & regen (Evolves Garlic -> Soul Eater)
    CrimsonMight = 4, // +Damage (Evolves Orbital Bible -> Unholy Vespers)
    Duplicator = 5,   // +Projectile / Strike count (Evolves Lightning -> Thunder Loop)
    Attractorb = 6,   // +XP Pickup Magnet Radius
    Count = 7,
};

enum class EnemyKind : wope::u8 {
    Bat = 0,
    Skeleton = 1,
    Zombie = 2,
    Ghost = 3,
    Cultist = 4,
    Knight = 5,
    Werewolf = 6,
    BloatFiend = 7,
    Gargoyle = 8,
    Necromancer = 9,
    VampireSpawn = 10,
    InfernalSkull = 11,
    MiniBoss = 12,
    FinalBoss = 13,
    Count = 14,
};

enum class XpGemTier : wope::u8 {
    Blue = 0,
    Green = 1,
    Red = 2,
};

enum class PickupKind : wope::u8 {
    RoastChicken = 0,
    MagnetOrb = 1,
    HolyRosary = 2,
    TreasureChest = 3,
    Count = 4,
};

enum class DestructiblePropKind : wope::u8 {
    TorchBrazier = 0,
    WoodenCrate = 1,
    CursedBarrel = 2,
    BoneUrn = 3,
    CrackedGravestone = 4,
    Count = 5,
};

enum class DestructibleState : wope::u8 {
    Intact = 0,
    Damaged = 1,
    Breaking = 2,
    Rubble = 3,
};

enum class TileId : wope::u16 {
    Cobble = 0,
    CobbleCracked = 1,
    CobbleMoss = 2,
    GrassDark = 3,
    PathStone = 4,
    RitualFloor = 5,
    WallFence = 6,
    StonePillar = 7,
    Gravestone = 8,
    Count = 9,
};

enum class SfxKind : wope::u8 {
    WhipSlash = 0,
    MagicCast = 1,
    KnifeThrow = 2,
    GarlicPulse = 3,
    LightningStrike = 4,
    EnemyHit = 5,
    EnemyDie = 6,
    XpPickup = 7,
    LevelUp = 8,
    UpgradePick = 9,
    Evolution = 10,
    PlayerHurt = 11,
    Dash = 12,
    TorchBreak = 13,
    PickupHeal = 14,
    PickupMagnet = 15,
    RosaryBlast = 16,
    ChestOpen = 17,
    BossWarning = 18,
    BossPhaseShift = 19,
    BossDash = 20,
    Victory = 21,
    GameOver = 22,
    PropBreak = 23,
    BarrelExplode = 24,
};

struct SfxEvent {
    SfxKind kind{SfxKind::EnemyHit};
    wope::f32 pitch_scale{1.0F};
};

struct HeroSpec {
    HeroId id{HeroId::Hunter};
    std::string_view name{};
    std::string_view title{};
    WeaponType starting_weapon{WeaponType::Whip};
    wope::f32 max_hp{100.0F};
    wope::f32 move_speed{76.0F};
    wope::f32 might_mult{1.0F};
    wope::f32 cooldown_mult{1.0F};
    wope::f32 armor{0.0F};
    wope::Color accent_color{224U, 58U, 72U, 255U};
};

struct WeaponMetadata {
    WeaponType type{WeaponType::Whip};
    std::string_view name{};
    std::string_view evolved_name{};
    std::string_view short_desc{};
    PassiveType synergy_passive{PassiveType::HollowHeart};
    wope::Color accent_color{240U, 96U, 96U, 255U};
};

struct PassiveMetadata {
    PassiveType type{PassiveType::HollowHeart};
    std::string_view name{};
    std::string_view short_desc{};
    wope::u32 max_level{kMaxPassiveLevel};
    wope::Color accent_color{120U, 210U, 255U, 255U};
};

struct UpgradeChoice {
    bool is_weapon{true};
    bool is_evolution{false};
    bool is_new{false};
    WeaponType weapon{WeaponType::Whip};
    PassiveType passive{PassiveType::HollowHeart};
    wope::u32 target_level{1U};
    std::string_view title{};
    std::string_view detail{};
};

struct PlayerInputState {
    wope::Vec2 move_dir{0.0F, 0.0F};
    bool dash_pressed{false};
};

struct SlashArcFx {
    wope::Vec2 origin{0.0F, 0.0F};
    wope::f32 dir_x{1.0F};
    wope::f32 half_width{36.0F};
    wope::f32 half_height{11.0F};
    wope::f32 life{0.18F};
    wope::f32 max_life{0.18F};
    bool evolved{false};
};

struct LightningBoltFx {
    wope::Vec2 target{0.0F, 0.0F};
    wope::f32 radius{22.0F};
    wope::f32 life{0.24F};
    wope::f32 max_life{0.24F};
    bool evolved{false};
};

struct PulseRingFx {
    wope::Vec2 center{0.0F, 0.0F};
    wope::f32 radius{32.0F};
    wope::Color color{180U, 232U, 154U, 255U};
    wope::f32 life{0.22F};
    wope::f32 max_life{0.22F};
};

struct BossDashTelegraphFx {
    wope::Vec2 start{0.0F, 0.0F};
    wope::Vec2 end{0.0F, 0.0F};
    wope::f32 life{0.5F};
    wope::f32 max_life{0.5F};
};

struct FireballExplosionFx {
    wope::Vec2 center{0.0F, 0.0F};
    wope::f32 max_radius{28.0F};
    wope::f32 life{0.75F};
    wope::f32 max_life{0.75F};
    wope::f32 spin{0.0F};
};

struct RadialBurstFx {
    wope::Vec2 center{0.0F, 0.0F};
    wope::f32 inner_r{4.0F};
    wope::f32 outer_r{22.0F};
    wope::u32 ray_count{10U};
    wope::f32 phase{0.0F};
    wope::Color color{255U, 232U, 152U, 255U};
    wope::f32 life{0.18F};
    wope::f32 max_life{0.18F};
};

struct SmokePuffFx {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::Vec2 vel{0.0F, -11.0F};
    wope::f32 age{0.0F};
    wope::f32 max_life{2.0F};
    wope::f32 sway_phase{0.0F};
    wope::f32 sway_amp{3.5F};
    wope::f32 radius{4.0F};
    wope::Color dark_color{34U, 30U, 42U, 255U};
    wope::Color mid_color{82U, 78U, 94U, 255U};
    wope::Color light_color{154U, 152U, 168U, 255U};
    bool flip_x{false};
};

struct ImpactFlashFx {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::Color color{255U, 248U, 210U, 255U};
    wope::f32 radius{7.0F};
    wope::f32 life{0.10F};
    wope::f32 max_life{0.10F};
    wope::u32 seed{0U};
};

struct SpeedlinesSnapshot {
    wope::f32 intensity{0.0F};
    wope::Color color{235U, 246U, 255U, 255U};
};

inline constexpr std::array<HeroSpec, static_cast<wope::usize>(HeroId::Count)> kHeroSpecs = {{
    HeroSpec{
        .id = HeroId::Hunter,
        .name = "BELMONT",
        .title = "CRIMSON HUNTER",
        .starting_weapon = WeaponType::Whip,
        .max_hp = 105.0F,
        .move_speed = 78.0F,
        .might_mult = 1.05F,
        .cooldown_mult = 1.0F,
        .armor = 0.0F,
        .accent_color = wope::Color{228U, 58U, 72U, 255U},
    },
    HeroSpec{
        .id = HeroId::Arcanist,
        .name = "LYRA",
        .title = "MOON ARCANIST",
        .starting_weapon = WeaponType::MagicWand,
        .max_hp = 85.0F,
        .move_speed = 84.0F,
        .might_mult = 1.0F,
        .cooldown_mult = 0.88F,
        .armor = 0.0F,
        .accent_color = wope::Color{92U, 198U, 255U, 255U},
    },
    HeroSpec{
        .id = HeroId::Paladin,
        .name = "ALDRIC",
        .title = "PLAGUE WARDEN",
        .starting_weapon = WeaponType::Garlic,
        .max_hp = 130.0F,
        .move_speed = 73.0F,
        .might_mult = 1.0F,
        .cooldown_mult = 1.0F,
        .armor = 2.0F,
        .accent_color = wope::Color{146U, 224U, 134U, 255U},
    },
}};

inline constexpr std::array<WeaponMetadata, static_cast<wope::usize>(WeaponType::Count)>
    kWeaponCatalog = {{
        WeaponMetadata{
            .type = WeaponType::Whip,
            .name = "CRIMSON WHIP",
            .evolved_name = "BLOODY TEAR",
            .short_desc = "WIDE HORIZONTAL CLEAVE",
            .synergy_passive = PassiveType::HollowHeart,
            .accent_color = wope::Color{242U, 76U, 90U, 255U},
        },
        WeaponMetadata{
            .type = WeaponType::MagicWand,
            .name = "MAGIC WAND",
            .evolved_name = "HOLY WAND",
            .short_desc = "AIMS AT NEAREST FOE",
            .synergy_passive = PassiveType::EmptyTome,
            .accent_color = wope::Color{96U, 206U, 255U, 255U},
        },
        WeaponMetadata{
            .type = WeaponType::Knife,
            .name = "SILVER KNIFE",
            .evolved_name = "THOUSAND EDGE",
            .short_desc = "FAST FACING BARRAGE",
            .synergy_passive = PassiveType::SwiftBoots,
            .accent_color = wope::Color{216U, 228U, 240U, 255U},
        },
        WeaponMetadata{
            .type = WeaponType::Garlic,
            .name = "GARLIC AURA",
            .evolved_name = "SOUL EATER",
            .short_desc = "DAMAGING KNOCKBACK RING",
            .synergy_passive = PassiveType::IronPlate,
            .accent_color = wope::Color{168U, 232U, 146U, 255U},
        },
        WeaponMetadata{
            .type = WeaponType::OrbitalBible,
            .name = "GRIMOIRE",
            .evolved_name = "UNHOLY VESPERS",
            .short_desc = "ORBITING ARCANE TOMES",
            .synergy_passive = PassiveType::CrimsonMight,
            .accent_color = wope::Color{248U, 198U, 78U, 255U},
        },
        WeaponMetadata{
            .type = WeaponType::Lightning,
            .name = "STORM RING",
            .evolved_name = "THUNDER LOOP",
            .short_desc = "RANDOM SKY LIGHTNING",
            .synergy_passive = PassiveType::Duplicator,
            .accent_color = wope::Color{170U, 234U, 255U, 255U},
        },
    }};

inline constexpr std::array<PassiveMetadata, static_cast<wope::usize>(PassiveType::Count)>
    kPassiveCatalog = {{
        PassiveMetadata{
            .type = PassiveType::HollowHeart,
            .name = "HOLLOW HEART",
            .short_desc = "+25 MAX HP & HEAL",
            .max_level = 3U,
            .accent_color = wope::Color{232U, 66U, 88U, 255U},
        },
        PassiveMetadata{
            .type = PassiveType::EmptyTome,
            .name = "EMPTY TOME",
            .short_desc = "-11% WEAPON COOLDOWN",
            .max_level = 3U,
            .accent_color = wope::Color{104U, 188U, 252U, 255U},
        },
        PassiveMetadata{
            .type = PassiveType::SwiftBoots,
            .name = "SWIFT BOOTS",
            .short_desc = "+12% MOVE SPEED",
            .max_level = 3U,
            .accent_color = wope::Color{122U, 234U, 178U, 255U},
        },
        PassiveMetadata{
            .type = PassiveType::IronPlate,
            .name = "IRON PLATE",
            .short_desc = "+2 ARMOR & REGEN",
            .max_level = 3U,
            .accent_color = wope::Color{184U, 196U, 212U, 255U},
        },
        PassiveMetadata{
            .type = PassiveType::CrimsonMight,
            .name = "CRIMSON MIGHT",
            .short_desc = "+18% WEAPON DAMAGE",
            .max_level = 3U,
            .accent_color = wope::Color{250U, 148U, 66U, 255U},
        },
        PassiveMetadata{
            .type = PassiveType::Duplicator,
            .name = "DUPLICATOR",
            .short_desc = "+1 PROJECTILE AMOUNT",
            .max_level = 2U,
            .accent_color = wope::Color{246U, 216U, 86U, 255U},
        },
        PassiveMetadata{
            .type = PassiveType::Attractorb,
            .name = "ATTRACTORB",
            .short_desc = "+40% GEM MAGNET",
            .max_level = 3U,
            .accent_color = wope::Color{198U, 128U, 255U, 255U},
        },
    }};

[[nodiscard]] constexpr const HeroSpec& hero_spec(HeroId id) noexcept {
    const auto idx = static_cast<wope::usize>(id);
    return kHeroSpecs[idx < kHeroSpecs.size() ? idx : 0U];
}

[[nodiscard]] constexpr const WeaponMetadata& weapon_meta(WeaponType type) noexcept {
    const auto idx = static_cast<wope::usize>(type);
    return kWeaponCatalog[idx < kWeaponCatalog.size() ? idx : 0U];
}

[[nodiscard]] constexpr const PassiveMetadata& passive_meta(PassiveType type) noexcept {
    const auto idx = static_cast<wope::usize>(type);
    return kPassiveCatalog[idx < kPassiveCatalog.size() ? idx : 0U];
}

[[nodiscard]] constexpr wope::u32 xp_required_for_level(wope::u32 level) noexcept {
    if (level <= 1U) {
        return 35U;
    }
    return 35U + (level - 1U) * 28U + ((level - 1U) * (level - 1U)) * 4U;
}

[[nodiscard]] constexpr wope::u32 xp_gem_value(XpGemTier tier) noexcept {
    switch (tier) {
        case XpGemTier::Blue:
            return 10U;
        case XpGemTier::Green:
            return 30U;
        case XpGemTier::Red:
            return 100U;
    }
    return 10U;
}

}  // namespace crimson_survivor
