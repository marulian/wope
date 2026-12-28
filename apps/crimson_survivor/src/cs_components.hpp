#pragma once

/**
 * @file cs_components.hpp
 * @brief Pure-data EnTT ECS components for WOPE Crimson Survivor.
 */

#include <array>
#include <entt/entity/entity.hpp>
#include <string>

#include "cs_types.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/ui.hpp"

namespace crimson_survivor {

struct GameStateComponent {
    GamePhase phase{GamePhase::Title};
    HeroId selected_hero{HeroId::Hunter};
    wope::f32 elapsed_sec{0.0F};
    wope::u32 tick_count{0U};
    wope::u32 kill_count{0U};
    wope::u32 wave_index{0U};
    wope::f32 spawn_timer{0.0F};
    wope::f32 swarm_timer{8.0F};
    wope::f32 torch_respawn_timer{12.0F};
    wope::f32 prop_respawn_timer{14.0F};
    bool mini_boss_spawned{false};
    bool mini_boss_defeated{false};
    bool final_boss_spawned{false};
    bool final_boss_defeated{false};
    entt::entity final_boss_entity{entt::null};

    // Pending level-up draft state.
    wope::u32 pending_level_ups{0U};
    wope::u32 choice_count{0U};
    wope::u32 selected_choice{0U};
    std::array<UpgradeChoice, kMaxUpgradeChoices> choices{};

    // Screen-level feedback & banners.
    wope::f32 lightning_flash_timer{0.0F};
    wope::f32 impact_flash_timer{0.0F};
    wope::f32 speedlines_timer{0.0F};
    wope::f32 speedlines_max_timer{0.40F};
    wope::f32 speedlines_intensity{0.0F};
    wope::Color speedlines_color{235U, 246U, 255U, 255U};
    wope::f32 boss_danger_level{0.0F};
    wope::ui::BannerState banner{};

    // Run telemetry: total damage dealt per weapon type.
    std::array<wope::u64, static_cast<wope::usize>(WeaponType::Count)> weapon_damage{};
    wope::u32 xp_combo_count{0U};
    wope::f32 xp_combo_timer{0.0F};
};

struct PlayerComponent {
    HeroId hero{HeroId::Hunter};
    wope::f32 hp{100.0F};
    wope::f32 max_hp{100.0F};
    wope::f32 base_move_speed{76.0F};
    wope::f32 base_might{1.0F};
    wope::f32 base_cooldown{1.0F};
    wope::f32 base_armor{0.0F};
    wope::f32 regen_accumulator{0.0F};

    wope::u32 level{1U};
    wope::u32 xp{0U};
    wope::u32 xp_to_next{xp_required_for_level(1U)};

    wope::Vec2 facing{1.0F, 0.0F};
    wope::f32 invuln_timer{0.0F};
    wope::f32 dash_timer{0.0F};
    wope::f32 dash_cooldown{0.0F};
    wope::Vec2 dash_dir{1.0F, 0.0F};
    wope::f32 hit_flash_timer{0.0F};
    wope::f32 magnet_surge_timer{0.0F};
    bool is_moving{false};
};

struct WeaponInventoryComponent {
    std::array<wope::u8, static_cast<wope::usize>(WeaponType::Count)> weapon_levels{};
    std::array<wope::f32, static_cast<wope::usize>(WeaponType::Count)> weapon_cooldowns{};
    std::array<wope::u8, static_cast<wope::usize>(PassiveType::Count)> passive_levels{};

    // Burst fire state for multi-projectile weapons (Magic Wand & Silver Knife).
    wope::u8 wand_burst_remaining{0U};
    wope::f32 wand_burst_timer{0.0F};
    wope::u8 knife_burst_remaining{0U};
    wope::f32 knife_burst_timer{0.0F};

    // Orbiting Grimoire active cycle & angle.
    wope::f32 orbital_angle{0.0F};
    wope::f32 orbital_active_timer{0.0F};
    wope::u32 soul_eater_ticks{0U};
};

struct EnemyComponent {
    EnemyKind kind{EnemyKind::Bat};
    wope::f32 hp{18.0F};
    wope::f32 max_hp{18.0F};
    wope::f32 move_speed{36.0F};
    wope::f32 contact_damage{8.0F};
    wope::f32 radius{6.0F};
    wope::f32 knockback_resist{0.0F};
    wope::f32 ai_timer{0.0F};
    wope::f32 action_timer{0.0F};
    wope::f32 ai_phase{0.0F};
    wope::Vec2 charge_dir{0.0F, 0.0F};
    wope::f32 hit_flash_timer{0.0F};
    wope::f32 orbital_hit_cd{0.0F};
    wope::Vec2 knockback_vel{0.0F, 0.0F};
    XpGemTier drop_tier{XpGemTier::Blue};
    bool passes_walls{false};
    bool is_boss{false};
};

struct BossComponent {
    wope::u8 phase{1U};       // 1, 2, or 3
    wope::u8 attack_state{0U};  // 0=stalk, 1=telegraph_dash, 2=dashing, 3=spiral_cast
    wope::f32 state_timer{2.2F};
    wope::f32 shoot_timer{1.2F};
    wope::f32 summon_timer{6.0F};
    wope::f32 spiral_angle{0.0F};
    wope::Vec2 dash_target{0.0F, 0.0F};
    wope::Vec2 dash_vel{0.0F, 0.0F};
};

struct ProjectileComponent {
    WeaponType source_weapon{WeaponType::MagicWand};
    wope::Vec2 velocity{0.0F, 0.0F};
    wope::f32 damage{16.0F};
    wope::f32 radius{4.0F};
    wope::f32 knockback{70.0F};
    wope::f32 lifetime{1.8F};
    wope::i32 pierce_left{1};
    bool evolved{false};
    entt::entity last_hit{entt::null};
};

struct EnemyProjectileComponent {
    wope::Vec2 velocity{0.0F, 0.0F};
    wope::f32 damage{12.0F};
    wope::f32 radius{4.0F};
    wope::f32 lifetime{3.5F};
    bool from_boss{false};
};

struct XpGemComponent {
    XpGemTier tier{XpGemTier::Blue};
    wope::u32 xp_value{10U};
    wope::f32 magnet_speed{0.0F};
    bool magnetized{false};
    wope::f32 bob_phase{0.0F};
};

struct PickupComponent {
    PickupKind kind{PickupKind::RoastChicken};
    wope::f32 bob_phase{0.0F};
    wope::f32 lifetime{45.0F};
};

struct DestructiblePropComponent {
    DestructiblePropKind kind{DestructiblePropKind::TorchBrazier};
    DestructibleState state{DestructibleState::Intact};
    wope::f32 hp{12.0F};
    wope::f32 max_hp{12.0F};
    wope::f32 radius{6.5F};
    wope::f32 hit_flash_timer{0.0F};
    wope::f32 orbital_hit_cd{0.0F};
    wope::f32 shake_timer{0.0F};
    wope::f32 anim_timer{0.0F};
    wope::f32 anim_duration{0.38F};
    wope::f32 rubble_duration{1.85F};
    wope::f32 smoke_emit_timer{0.0F};
    wope::f32 flicker_phase{0.0F};
    wope::u32 spawn_slot{0U};
    bool is_torch_slot{false};
    bool loot_spawned{false};
};

}  // namespace crimson_survivor
