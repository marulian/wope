#pragma once

/**
 * @file fpc_types.hpp
 * @brief Shared constants, enums, weapon stat tables, level metadata, HUD snapshots, and EventBus
 *        payloads for Florida Phone Call.
 */

#include <array>
#include <entt/entity/entity.hpp>
#include <string_view>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace florida_phone_call {

// Display & unified 1:1 pixel-grid geometry (320x240 native -> 960x720 window).
inline constexpr wope::u32 kScreenWidth = 320U;
inline constexpr wope::u32 kScreenHeight = 240U;
inline constexpr wope::u32 kHudHeight = 24U;
inline constexpr wope::u32 kPlayfieldHeight = kScreenHeight - kHudHeight;  // 216
inline constexpr wope::u32 kWindowScale = 3U;

inline constexpr wope::f32 kMinCameraZoom = 0.80F;
inline constexpr wope::f32 kMaxCameraZoom = 1.35F;
inline constexpr wope::f32 kDefaultCameraZoom = 1.00F;

// Offscreen 1:1 world canvas sized for min_zoom = 0.80x (400x270) plus sampling gutter.
inline constexpr wope::u32 kWorldCanvasWidth = 416U;
inline constexpr wope::u32 kWorldCanvasHeight = 288U;

// Tile & level bounds.
inline constexpr wope::u32 kTileSize = 16U;
inline constexpr wope::f32 kTileSizeF = static_cast<wope::f32>(kTileSize);
inline constexpr wope::u32 kMaxLevelCols = 48U;
inline constexpr wope::u32 kMaxLevelRows = 36U;
inline constexpr wope::u32 kLevelCount = 4U;

// Core gameplay tuning.
inline constexpr wope::f32 kFixedDt = 1.0F / 60.0F;
inline constexpr wope::f32 kPlayerMoveSpeed = 108.0F;
inline constexpr wope::f32 kPlayerRadius = 5.5F;
inline constexpr wope::f32 kEnemyRadius = 5.5F;
inline constexpr wope::f32 kBossRadius = 9.5F;
inline constexpr wope::f32 kPlayerMaxHp = 100.0F;
inline constexpr wope::f32 kStandardEnemyHp = 100.0F;
inline constexpr wope::f32 kShotgunEnemyHp = 110.0F;
inline constexpr wope::f32 kBossMaxHp = 900.0F;
inline constexpr wope::f32 kComboWindowSec = 3.2F;
inline constexpr wope::f32 kPickupRadius = 18.0F;
inline constexpr wope::f32 kDoorInteractRadius = 22.0F;
inline constexpr wope::f32 kLockOnRange = 176.0F;
inline constexpr wope::f32 kCameraLookAheadPx = 28.0F;
inline constexpr wope::f32 kThrownWeaponSpeed = 240.0F;
inline constexpr wope::f32 kThrownWeaponStunSec = 1.6F;
inline constexpr wope::u32 kMaxDecals = 260U;
inline constexpr wope::u32 kMaxParticles = 240U;
inline constexpr wope::u32 kMaxFloatingTexts = 48U;

// 80s Neon Synthwave Miami palette (all opaque cutout-safe RGBA colors).
namespace palette {
inline constexpr wope::Color kMidnightBg{10U, 8U, 22U, 255U};
inline constexpr wope::Color kLetterboxBg{6U, 4U, 14U, 255U};
inline constexpr wope::Color kDeepViolet{24U, 14U, 44U, 255U};
inline constexpr wope::Color kPanelBg{14U, 10U, 30U, 255U};
inline constexpr wope::Color kNeonPink{255U, 42U, 138U, 255U};
inline constexpr wope::Color kNeonMagenta{218U, 36U, 198U, 255U};
inline constexpr wope::Color kNeonCyan{36U, 240U, 255U, 255U};
inline constexpr wope::Color kPalmTeal{22U, 184U, 154U, 255U};
inline constexpr wope::Color kSunsetOrange{255U, 114U, 48U, 255U};
inline constexpr wope::Color kAcidYellow{255U, 232U, 72U, 255U};
inline constexpr wope::Color kBloodBright{216U, 24U, 54U, 255U};
inline constexpr wope::Color kBloodDark{122U, 14U, 32U, 255U};
inline constexpr wope::Color kWhite{248U, 248U, 252U, 255U};
inline constexpr wope::Color kWarmCream{255U, 236U, 200U, 255U};
inline constexpr wope::Color kMutedSlate{122U, 118U, 152U, 255U};
inline constexpr wope::Color kGlassCyan{134U, 238U, 255U, 255U};
inline constexpr wope::Color kDangerRed{255U, 48U, 64U, 255U};
inline constexpr wope::Color kWoodBrown{148U, 88U, 54U, 255U};
inline constexpr wope::Color kConcreteLight{92U, 88U, 112U, 255U};
inline constexpr wope::Color kConcreteDark{48U, 44U, 66U, 255U};
inline constexpr wope::Color kShadowInk{8U, 6U, 14U, 255U};
}  // namespace palette

enum class GameState : wope::u8 {
    Title = 0,
    PhoneBriefing = 1,
    Playing = 2,
    Paused = 3,
    StageClear = 4,
    Dead = 5,
    Victory = 6,
};

enum class WeaponType : wope::u8 {
    Unarmed = 0,
    Bat = 1,
    Pistol = 2,
    Shotgun = 3,
    Grenade = 4,
    BossRocketLauncher = 5,
    Count = 6,
};

enum class TileType : wope::u16 {
    Void = 0,
    Asphalt = 1,
    Sidewalk = 2,
    FloorNeonTile = 3,
    FloorCarpet = 4,
    FloorWood = 5,
    FloorConcrete = 6,
    WallOuter = 7,
    WallInterior = 8,
    WallNeonTrim = 9,
    GlassWindow = 10,
    GlassShattered = 11,
    LowCover = 12,
    DoorFrame = 13,
    PhoneBooth = 14,
    ExitZone = 15,
    HazardStripe = 16,
    Count = 17,
};

enum class EnemyArchetype : wope::u8 {
    BatThug = 0,
    PistolMobster = 1,
    ShotgunEnforcer = 2,
    RocketBoss = 3,
    Count = 4,
};

enum class EnemyAIState : wope::u8 {
    Idle = 0,
    Patrol = 1,
    Investigate = 2,
    Alert = 3,
    Attack = 4,
    Stunned = 5,
    Dead = 6,
};

enum class BossPhase : wope::u8 {
    Phase1 = 1,
    Phase2 = 2,
    Phase3 = 3,
};

enum class BossAttackPattern : wope::u8 {
    Reposition = 0,
    AimRocket = 1,
    FireRocket = 2,
    BarrageTelegraph = 3,
    BarrageFire = 4,
    ShockwaveRecover = 5,
};

enum class DecalKind : wope::u8 {
    BloodPool = 0,
    BloodSplatter = 1,
    ShellCasing = 2,
    ShotgunShell = 3,
    ScorchMark = 4,
    GlassShards = 5,
    CorpseBat = 6,
    CorpsePistol = 7,
    CorpseShotgun = 8,
    CorpseBoss = 9,
};

enum class StageRank : wope::u8 {
    C = 0,
    B = 1,
    A = 2,
    S = 3,
};

enum class WeaponActionKind : wope::u8 {
    Pickup = 0,
    Drop = 1,
    Throw = 2,
    DryFire = 3,
    MeleeSwing = 4,
    GrenadeThrow = 5,
    GrenadeBounce = 6,
    BossTelegraph = 7,
};

struct WeaponSpec {
    WeaponType type{WeaponType::Unarmed};
    std::string_view name{};
    std::string_view short_label{};
    bool is_melee{true};
    bool is_explosive{false};
    bool is_boss_only{false};
    wope::i32 max_ammo{0};  // 0 = unlimited melee
    wope::f32 damage{55.0F};
    wope::f32 fire_cooldown{0.24F};
    wope::f32 projectile_speed{0.0F};
    wope::u32 projectile_count{0U};
    wope::f32 spread_rad{0.0F};
    wope::f32 range{18.0F};
    wope::f32 melee_arc_rad{0.95F};
    wope::f32 knockback{120.0F};
    wope::f32 noise_radius{32.0F};
    wope::f32 blast_radius{0.0F};
    wope::f32 fuse_sec{0.0F};
    wope::f32 shake_intensity{1.5F};
    wope::f32 shake_duration{0.08F};
    wope::Color accent_color{palette::kWarmCream};
};

inline constexpr std::array<WeaponSpec, static_cast<wope::usize>(WeaponType::Count)>
    kWeaponSpecs = {{
        WeaponSpec{
            .type = WeaponType::Unarmed,
            .name = "FISTS",
            .short_label = "FIST",
            .is_melee = true,
            .is_explosive = false,
            .is_boss_only = false,
            .max_ammo = 0,
            .damage = 55.0F,
            .fire_cooldown = 0.24F,
            .projectile_speed = 0.0F,
            .projectile_count = 0U,
            .spread_rad = 0.0F,
            .range = 17.0F,
            .melee_arc_rad = 0.90F,
            .knockback = 135.0F,
            .noise_radius = 28.0F,
            .blast_radius = 0.0F,
            .fuse_sec = 0.0F,
            .shake_intensity = 1.6F,
            .shake_duration = 0.07F,
            .accent_color = palette::kWarmCream,
        },
        WeaponSpec{
            .type = WeaponType::Bat,
            .name = "BASEBALL BAT",
            .short_label = "BAT",
            .is_melee = true,
            .is_explosive = false,
            .is_boss_only = false,
            .max_ammo = 0,
            .damage = 120.0F,
            .fire_cooldown = 0.30F,
            .projectile_speed = 0.0F,
            .projectile_count = 0U,
            .spread_rad = 0.0F,
            .range = 24.0F,
            .melee_arc_rad = 1.25F,
            .knockback = 210.0F,
            .noise_radius = 48.0F,
            .blast_radius = 0.0F,
            .fuse_sec = 0.0F,
            .shake_intensity = 3.2F,
            .shake_duration = 0.12F,
            .accent_color = palette::kSunsetOrange,
        },
        WeaponSpec{
            .type = WeaponType::Pistol,
            .name = "MIAMI 9MM",
            .short_label = "9MM",
            .is_melee = false,
            .is_explosive = false,
            .is_boss_only = false,
            .max_ammo = 12,
            .damage = 100.0F,
            .fire_cooldown = 0.18F,
            .projectile_speed = 380.0F,
            .projectile_count = 1U,
            .spread_rad = 0.035F,
            .range = 290.0F,
            .melee_arc_rad = 0.0F,
            .knockback = 95.0F,
            .noise_radius = 185.0F,
            .blast_radius = 0.0F,
            .fuse_sec = 0.0F,
            .shake_intensity = 2.4F,
            .shake_duration = 0.08F,
            .accent_color = palette::kNeonCyan,
        },
        WeaponSpec{
            .type = WeaponType::Shotgun,
            .name = "12G PUMP SHOTGUN",
            .short_label = "12G",
            .is_melee = false,
            .is_explosive = false,
            .is_boss_only = false,
            .max_ammo = 6,
            .damage = 46.0F,  // 6 pellets = 276 close-range burst
            .fire_cooldown = 0.56F,
            .projectile_speed = 340.0F,
            .projectile_count = 6U,
            .spread_rad = 0.30F,
            .range = 175.0F,
            .melee_arc_rad = 0.0F,
            .knockback = 185.0F,
            .noise_radius = 240.0F,
            .blast_radius = 0.0F,
            .fuse_sec = 0.0F,
            .shake_intensity = 5.2F,
            .shake_duration = 0.16F,
            .accent_color = palette::kNeonPink,
        },
        WeaponSpec{
            .type = WeaponType::Grenade,
            .name = "FRAG GRENADE",
            .short_label = "FRAG",
            .is_melee = false,
            .is_explosive = true,
            .is_boss_only = false,
            .max_ammo = 3,
            .damage = 220.0F,
            .fire_cooldown = 0.45F,
            .projectile_speed = 185.0F,
            .projectile_count = 8U,  // Shrapnel fragments on detonation
            .spread_rad = wope::kTwoPi,
            .range = 140.0F,
            .melee_arc_rad = 0.0F,
            .knockback = 240.0F,
            .noise_radius = 280.0F,
            .blast_radius = 56.0F,
            .fuse_sec = 1.35F,
            .shake_intensity = 7.0F,
            .shake_duration = 0.28F,
            .accent_color = palette::kAcidYellow,
        },
        WeaponSpec{
            .type = WeaponType::BossRocketLauncher,
            .name = "RPG-87 LAUNCHER",
            .short_label = "RPG",
            .is_melee = false,
            .is_explosive = true,
            .is_boss_only = true,
            .max_ammo = 0,
            .damage = 160.0F,
            .fire_cooldown = 1.85F,
            .projectile_speed = 205.0F,
            .projectile_count = 1U,
            .spread_rad = 0.04F,
            .range = 420.0F,
            .melee_arc_rad = 0.0F,
            .knockback = 260.0F,
            .noise_radius = 340.0F,
            .blast_radius = 52.0F,
            .fuse_sec = 0.0F,
            .shake_intensity = 8.0F,
            .shake_duration = 0.34F,
            .accent_color = palette::kDangerRed,
        },
    }};

[[nodiscard]] constexpr const WeaponSpec& weapon_spec(WeaponType type) noexcept {
    const auto idx = static_cast<wope::usize>(type);
    return kWeaponSpecs[idx < kWeaponSpecs.size() ? idx : 0U];
}

struct LevelMetadata {
    wope::u32 level_index{0U};
    std::string_view code_name{};
    std::string_view address{};
    std::string_view caller_name{};
    std::string_view briefing_line1{};
    std::string_view briefing_line2{};
    std::string_view briefing_line3{};
    bool is_boss_level{false};
    wope::f32 par_time_sec{45.0F};
    wope::u32 target_score_a{4500U};
    wope::u32 target_score_s{7500U};
    wope::Color accent_primary{palette::kNeonPink};
    wope::Color accent_secondary{palette::kNeonCyan};
};

struct FpcInputState {
    wope::Vec2 move_dir{0.0F, 0.0F};
    wope::Vec2 aim_dir{0.0F, 0.0F};
    wope::Vec2 aim_world_pos{0.0F, 0.0F};
    bool has_aim_world_pos{false};
    bool attack_held{false};
    bool attack_pressed{false};
    bool pickup_or_throw_pressed{false};
    bool grenade_pressed{false};
    bool interact_pressed{false};
    bool lock_on_pressed{false};
    bool restart_pressed{false};
    bool confirm_pressed{false};
    bool pause_pressed{false};
};

struct ComboScoreState {
    wope::u32 total_score{0U};
    wope::u32 stage_score{0U};
    wope::u32 combo_count{0U};
    wope::u32 max_combo{0U};
    wope::f32 combo_timer{0.0F};
    wope::u32 kills_in_stage{0U};
    wope::u32 total_enemies_in_stage{0U};
    wope::u32 shots_fired{0U};
    wope::u32 shots_hit{0U};
    wope::u32 deaths_in_stage{0U};
    wope::f32 stage_elapsed_sec{0.0F};
};

struct BossHudSnapshot {
    bool active{false};
    std::string_view name{"EL COMANDANTE"};
    wope::f32 hp{0.0F};
    wope::f32 max_hp{kBossMaxHp};
    BossPhase phase{BossPhase::Phase1};
    bool telegraphing{false};
    wope::f32 telegraph_progress{0.0F};
};

struct HudSnapshot {
    GameState game_state{GameState::Title};
    wope::u32 level_index{0U};
    std::string_view level_name{};
    wope::f32 player_hp{kPlayerMaxHp};
    wope::f32 player_max_hp{kPlayerMaxHp};
    bool player_alive{true};
    WeaponType equipped_weapon{WeaponType::Bat};
    wope::i32 ammo{0};
    wope::i32 max_ammo{0};
    wope::i32 grenades{0};
    wope::i32 max_grenades{3};
    wope::u32 total_score{0U};
    wope::u32 stage_score{0U};
    wope::u32 combo_count{0U};
    wope::u32 max_combo{0U};
    wope::f32 combo_timer{0.0F};
    wope::f32 combo_window{kComboWindowSec};
    wope::u32 enemies_remaining{0U};
    wope::u32 enemies_total{0U};
    bool stage_cleared{false};
    bool at_exit_car{false};
    bool lock_on_active{false};
    StageRank rank{StageRank::C};
    wope::f32 stage_elapsed_sec{0.0F};
    wope::u32 deaths{0U};
    BossHudSnapshot boss{};
};

[[nodiscard]] constexpr std::string_view rank_label(StageRank rank) noexcept {
    switch (rank) {
        case StageRank::S:
            return "S";
        case StageRank::A:
            return "A";
        case StageRank::B:
            return "B";
        case StageRank::C:
        default:
            return "C";
    }
}

[[nodiscard]] constexpr StageRank compute_stage_rank(wope::u32 stage_score,
                                                     const LevelMetadata& meta) noexcept {
    if (stage_score >= meta.target_score_s) {
        return StageRank::S;
    }
    if (stage_score >= meta.target_score_a) {
        return StageRank::A;
    }
    if (stage_score >= (meta.target_score_a * 2U) / 3U) {
        return StageRank::B;
    }
    return StageRank::C;
}

// --- EventBus Event Payloads ---

struct ShotFiredEvent {
    entt::entity shooter{entt::null};
    bool is_player{true};
    WeaponType weapon{WeaponType::Pistol};
    wope::Vec2 origin{0.0F, 0.0F};
    wope::Vec2 direction{1.0F, 0.0F};
    wope::f32 noise_radius{185.0F};
};

struct ExplosionEvent {
    wope::Vec2 origin{0.0F, 0.0F};
    wope::f32 radius{56.0F};
    wope::f32 damage{220.0F};
    bool from_boss{false};
    entt::entity source{entt::null};
};

struct EnemyKilledEvent {
    entt::entity enemy{entt::null};
    EnemyArchetype archetype{EnemyArchetype::BatThug};
    wope::Vec2 position{0.0F, 0.0F};
    WeaponType killed_by{WeaponType::Bat};
    wope::u32 combo_count{1U};
    wope::u32 points_awarded{500U};
    bool is_boss{false};
};

struct PlayerDamagedEvent {
    wope::f32 damage{100.0F};
    wope::f32 remaining_hp{0.0F};
    bool lethal{true};
    wope::Vec2 source_pos{0.0F, 0.0F};
    WeaponType weapon{WeaponType::Pistol};
};

struct DoorKickedEvent {
    entt::entity door{entt::null};
    wope::Vec2 position{0.0F, 0.0F};
    wope::Vec2 kick_dir{1.0F, 0.0F};
    bool by_player{true};
    wope::u32 stunned_count{0U};
};

struct GlassShatteredEvent {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    wope::Vec2 world_pos{0.0F, 0.0F};
    wope::Vec2 impact_dir{1.0F, 0.0F};
};

struct BossPhaseEvent {
    entt::entity boss{entt::null};
    BossPhase new_phase{BossPhase::Phase2};
    wope::Vec2 position{0.0F, 0.0F};
    wope::f32 hp_ratio{0.66F};
};

struct LevelClearedEvent {
    wope::u32 level_index{0U};
    wope::u32 stage_score{0U};
    wope::u32 max_combo{0U};
    wope::f32 clear_time_sec{0.0F};
    StageRank rank{StageRank::B};
    bool is_final_level{false};
};

struct WeaponActionEvent {
    bool is_player{true};
    WeaponType weapon{WeaponType::Bat};
    WeaponActionKind action{WeaponActionKind::MeleeSwing};
    wope::Vec2 position{0.0F, 0.0F};
};

// --- Timed World-Space VFX POD Structs ---

struct BulletTracerFx {
    wope::Vec2 start{0.0F, 0.0F};
    wope::Vec2 end{0.0F, 0.0F};
    wope::Color color{palette::kAcidYellow};
    wope::f32 life{0.07F};
    wope::f32 max_life{0.07F};
};

struct MeleeArcFx {
    wope::Vec2 origin{0.0F, 0.0F};
    wope::f32 aim_angle{0.0F};
    wope::f32 half_arc{1.25F};
    wope::f32 range{24.0F};
    wope::Color color{palette::kNeonCyan};
    bool is_bat{true};
    wope::f32 life{0.14F};
    wope::f32 max_life{0.14F};
};

struct RocketTelegraphFx {
    wope::Vec2 start{0.0F, 0.0F};
    wope::Vec2 end{0.0F, 0.0F};
    wope::f32 lock_radius{18.0F};
    wope::f32 charge_progress{0.0F};
    wope::f32 life{0.75F};
    wope::f32 max_life{0.75F};
};

struct MuzzleFlashFx {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::Vec2 dir{1.0F, 0.0F};
    wope::f32 radius{7.0F};
    wope::Color color{palette::kAcidYellow};
    wope::f32 life{0.06F};
    wope::f32 max_life{0.06F};
};

}  // namespace florida_phone_call
