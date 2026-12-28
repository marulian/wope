#pragma once

#include <array>
#include <string>
#include <vector>
#include <entt/entity/entity.hpp>

#include "tu3d_types.hpp"
#include "wope/ecs/steering2d.hpp"
#include "wope/renderer/render_types.hpp"
#include "wope/renderer/ui.hpp"

namespace tank_u_3d {

struct ForestTileComponent {
    wope::u32 grid_x{0U};
    wope::u32 grid_y{0U};
};

struct DestructibleProp {
    wope::u32 sim_id{0U};
    PropKind kind{PropKind::SupplyCrate};
    wope::Vec2 sim_pos{0.0F, 0.0F};
    wope::f32 half_size{5.0F};
    wope::i32 hp{1};
    wope::i32 max_hp{1};
    wope::f32 hit_flash_timer{0.0F};
    bool alive{true};
};

struct GiantEnemyState {
    bool active{false};
    bool alive{false};
    bool dying{false};
    wope::u32 sim_id{0U};
    wope::Vec2 sim_pos{104.0F, 34.0F};
    wope::Vec2 sim_vel{0.0F, 0.0F};
    wope::f32 yaw_rad{wope::kPi};
    wope::f32 radius{11.0F};
    wope::f32 move_speed{48.0F};
    wope::i32 hp{28};
    wope::i32 max_hp{28};
    wope::f32 gait_phase{0.0F};
    wope::f32 gait_speed{0.0F};
    wope::i32 last_foot_side{0};
    wope::f32 hit_flash_timer{0.0F};
    wope::f32 stagger_timer{0.0F};
    wope::f32 stomp_anim_timer{0.0F};
    wope::f32 stomp_cooldown{0.0F};
    wope::ai::ObstacleSteerState steer{
        .stuck_timer = 0.0F,
        .commit_timer = 0.0F,
        .bias = 1,
        .last_progress_pos = {104.0F, 34.0F},
    };
    wope::f32 death_timer{0.0F};
};

struct TankComponent {
    wope::u32 sim_id{0U};
    TankKind kind{TankKind::Player};
    wope::u32 player_index{0U};
    Direction facing{Direction::Up};
    wope::f32 move_speed{56.0F};
    wope::f32 fire_cooldown{0.25F};
    wope::f32 fire_timer{0.0F};
    wope::f32 recoil_timer{0.0F};
    wope::f32 anim_timer{0.0F};
    wope::u32 anim_frame{0U};
    wope::i32 hp{1};
    wope::i32 max_hp{1};
    wope::u32 power_tier{0U};
    wope::f32 shield_timer{0.0F};
    wope::f32 ice_slide_timer{0.0F};
    Direction ice_dir{Direction::Up};
    bool is_player{false};
    bool is_bonus{false};
    wope::f32 bonus_blink_timer{0.0F};
    bool alive{true};
};

struct PlayerTankComponent {
    wope::u32 player_index{0U};
    wope::u32 active_bullets{0U};
    wope::u32 max_bullets{1U};
    wope::f32 ai_turn_timer{0.0F};
    wope::f32 ai_fire_timer{0.35F};
};

struct EnemyTankComponent {
    wope::f32 ai_turn_timer{1.2F};
    wope::f32 ai_fire_timer{1.0F};
    wope::u32 points{100U};
};

struct BulletComponent {
    wope::u32 sim_id{0U};
    Direction dir{Direction::Up};
    wope::f32 speed{150.0F};
    bool from_player{false};
    bool steel_piercing{false};
    wope::u32 owner_sim_id{0U};
    wope::u32 owner_player_index{0U};
    bool alive{true};
};

struct EagleComponent {
    bool destroyed{false};
};

struct PowerUpComponent {
    wope::u32 sim_id{0U};
    PowerUpKind kind{PowerUpKind::Star};
    wope::f32 lifetime{12.0F};
    wope::f32 blink_timer{0.0F};
};

struct ExplosionComponent {
    wope::u32 sim_id{0U};
    bool large{false};
    wope::f32 timer{0.0F};
    wope::f32 duration{0.28F};
    wope::u32 frame{0U};
};

struct SpawnEffectComponent {
    wope::u32 sim_id{0U};
    TankKind kind{TankKind::Basic};
    wope::u32 player_index{0U};
    bool is_player{false};
    bool is_bonus{false};
    wope::f32 timer{0.0F};
    wope::f32 duration{0.70F};
    wope::u32 frame{0U};
};

struct ShieldRingComponent {
    wope::u32 sim_id{0U};
    wope::u32 owner_sim_id{0U};
    wope::u32 owner_player_index{0U};
    wope::f32 anim_timer{0.0F};
    wope::u32 frame{0U};
};

struct TankU3DStateComponent {
    // --- Serialized deterministic simulation state ---
    GamePhase phase{GamePhase::StageIntro};
    wope::u32 stage_index{0U};
    wope::i32 lives{3};
    wope::u32 active_player_count{1U};
    std::array<bool, kMaxPlayers> player_joined{true, false, false, false};
    std::array<wope::i32, kMaxPlayers> player_lives{3, 0, 0, 0};
    wope::u32 score{0U};
    wope::u32 enemies_remaining_to_spawn{0U};
    wope::u32 enemies_alive{0U};
    wope::u32 enemies_spawned_count{0U};
    wope::u32 stage_kills{0U};
    wope::f32 spawn_timer{0.4F};
    wope::u32 next_spawn_slot{0U};
    wope::f32 freeze_timer{0.0F};
    wope::f32 shovel_timer{0.0F};
    wope::f32 phase_timer{1.5F};
    wope::f32 game_over_y{static_cast<wope::f32>(kScreenHeight)};
    wope::u32 rng_state{0x19850909U};
    wope::u32 next_sim_id{1U};
    bool is_multiplayer{false};
    wope::u32 human_count{1U};
    std::array<wope::u32, kMaxPlayers> player_scores{0U, 0U, 0U, 0U};
    std::array<wope::u32, kMaxPlayers> player_kills{0U, 0U, 0U, 0U};
    std::array<bool, kMaxPlayers> player_autopilot{false, false, false, false};
    bool request_next_stage{false};
    bool request_restart_stage{false};
    bool request_restart_game{false};
    std::vector<DestructibleProp> props{};
    GiantEnemyState giant{};

    // --- Runtime entity caches (rebuilt on load_state, never serialized) ---
    entt::entity tilemap_entity{entt::null};
    entt::entity eagle_entity{entt::null};
    entt::entity player_entity{entt::null};
    std::array<entt::entity, kMaxPlayers> player_entities{entt::null, entt::null, entt::null,
                                                          entt::null};
    /// Incremented whenever the 26x26 tilemap changes so the 3D terrain mesh cache rebuilds lazily.
    wope::u32 map_revision{1U};

    // --- Local presentation/UI state (never serialized) ---
    wope::u32 local_player_index{0U};
    bool suppress_side_effects{false};
    wope::ui::BannerState banner{};
};

}  // namespace tank_u_3d
