#pragma once

#include <array>
#include <entt/entity/entity.hpp>

#include "bc_types.hpp"

namespace battle_city {

struct TankComponent {
    TankKind kind{TankKind::Player};
    wope::u32 player_index{0U};
    Direction facing{Direction::Up};
    wope::f32 move_speed{56.0F};
    wope::f32 fire_cooldown{0.25F};
    wope::f32 fire_timer{0.0F};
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
};

struct EnemyTankComponent {
    wope::f32 ai_turn_timer{1.2F};
    wope::f32 ai_fire_timer{1.0F};
    wope::u32 points{100U};
};

struct BulletComponent {
    Direction dir{Direction::Up};
    wope::f32 speed{150.0F};
    bool from_player{false};
    bool steel_piercing{false};
    entt::entity owner{entt::null};
    bool alive{true};
};

struct EagleComponent {
    bool destroyed{false};
};

struct PowerUpComponent {
    PowerUpKind kind{PowerUpKind::Star};
    wope::f32 lifetime{12.0F};
    wope::f32 blink_timer{0.0F};
};

struct ExplosionComponent {
    bool large{false};
    wope::f32 timer{0.0F};
    wope::f32 duration{0.28F};
    wope::u32 frame{0U};
};

struct SpawnEffectComponent {
    TankKind kind{TankKind::Basic};
    wope::u32 player_index{0U};
    bool is_player{false};
    bool is_bonus{false};
    wope::f32 timer{0.0F};
    wope::f32 duration{0.70F};
    wope::u32 frame{0U};
};

struct ShieldRingComponent {
    entt::entity owner{entt::null};
    wope::f32 anim_timer{0.0F};
    wope::u32 frame{0U};
};

struct BattleStateComponent {
    GamePhase phase{GamePhase::StageIntro};
    wope::u32 stage_index{0U};
    wope::i32 lives{3};
    wope::u32 active_player_count{1U};
    std::array<bool, 4> player_joined{true, false, false, false};
    std::array<wope::i32, 4> player_lives{3, 0, 0, 0};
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
    wope::f32 game_over_y{240.0F};
    wope::u32 rng_state{0x19850909U};
    entt::entity tilemap_entity{entt::null};
    entt::entity eagle_entity{entt::null};
    entt::entity player_entity{entt::null};
    std::array<entt::entity, 4> player_entities{entt::null, entt::null, entt::null, entt::null};
    bool request_next_stage{false};
    bool request_restart_stage{false};
    bool request_restart_game{false};
};

}  // namespace battle_city
