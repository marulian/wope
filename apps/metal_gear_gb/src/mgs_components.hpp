#pragma once

#include <array>
#include <entt/entity/entity.hpp>
#include <vector>

#include "mgs_types.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace metal_gear {

struct NoiseEvent {
    wope::Vec2 position{0.0F, 0.0F};
    wope::f32 radius{72.0F};
    bool from_wall_knock{false};
};

struct SfxEvent {
    SfxId id{SfxId::Codec};
};

struct MissionStateComponent {
    wope::u32 stage_index{0U};
    StageStatus status{StageStatus::Briefing};
    AlertPhase alert_phase{AlertPhase::Infiltration};
    wope::f32 phase_timer{0.0F};
    wope::Vec2 last_known_player_pos{0.0F, 0.0F};
    wope::f32 alert_flash_timer{0.0F};
    bool has_keycard{false};
    bool radar_enabled{true};
    bool any_enemy_sees_player{false};
    wope::u32 total_alerts{0U};
    wope::f32 mission_time{0.0F};
    wope::f32 briefing_timer{0.0F};
    bool request_next_stage{false};
    bool request_restart_stage{false};
    bool request_restart_game{false};
};

struct SnakeComponent {
    FacingDirection facing{FacingDirection::Right};
    SnakePosture posture{SnakePosture::Standing};
    FacingDirection wall_dir{FacingDirection::Up};
    FacingDirection last_move_axis{FacingDirection::Right};
    wope::f32 stand_speed{56.0F};
    wope::f32 crawl_speed{32.0F};
    wope::f32 shimmy_speed{34.0F};
    wope::f32 wall_push_timer{0.0F};
    wope::f32 knock_timer{0.0F};
    wope::f32 attack_timer{0.0F};
    wope::f32 attack_cooldown{0.0F};
    wope::f32 noisy_step_timer{0.0F};
    wope::f32 invuln_timer{0.0F};
    wope::f32 blink_timer{0.0F};
    wope::f32 peek_amount{0.0F};
    bool peeking{false};
    bool is_moving{false};
    bool has_box{false};
    bool has_socom{false};
    bool box_noticed{false};
    EquippedWeapon weapon{EquippedWeapon::Fist};
    wope::i32 hp{4};
    wope::i32 max_hp{4};
    wope::i32 ammo{0};
    wope::i32 rations{0};
    entt::entity punch_hitbox{entt::null};
    bool held_up{false};
    bool held_down{false};
    bool held_left{false};
    bool held_right{false};
};

enum class GuardState : wope::u8 {
    Patrol = 0,
    Investigate = 1,
    AlertChase = 2,
    Stunned = 3
};

struct GuardAIComponent {
    GuardState state{GuardState::Patrol};
    FacingDirection facing{FacingDirection::Down};
    wope::f32 view_angle{kPi * 0.5F};
    wope::f32 patrol_speed{26.0F};
    wope::f32 chase_speed{42.0F};
    wope::f32 vision_range{64.0F};
    wope::f32 vision_half_angle{0.50F};
    wope::i32 hp{3};
    wope::i32 max_hp{3};
    wope::f32 state_timer{0.0F};
    wope::f32 shoot_cooldown{0.0F};
    wope::f32 stun_timer{0.0F};
    wope::f32 question_timer{0.0F};
    wope::f32 alert_icon_timer{0.0F};
    wope::f32 path_timer{0.0F};
    wope::f32 wait_timer{0.0F};
    wope::f32 invuln_timer{0.0F};
    wope::Vec2 investigate_pos{0.0F, 0.0F};
    std::vector<wope::Vec2> patrol_points{};
    wope::usize patrol_index{0U};
    std::vector<wope::Vec2> path_points{};
    wope::usize path_index{0U};
};

struct SecurityCameraComponent {
    wope::f32 base_angle{kPi * 0.5F};
    wope::f32 current_angle{kPi * 0.5F};
    wope::f32 sweep_half_arc{0.65F};
    wope::f32 sweep_speed{1.1F};
    wope::f32 phase{0.0F};
    wope::f32 range{66.0F};
    wope::f32 half_angle{0.34F};
    wope::f32 blind_spot_radius{14.0F};
    wope::f32 disabled_timer{0.0F};
    bool sees_player{false};
};

struct ProjectileComponent {
    wope::Vec2 velocity{0.0F, 0.0F};
    wope::f32 life{1.2F};
    bool from_player{true};
};

struct PickupComponent {
    PickupKind kind{PickupKind::Ration};
    wope::i32 amount{1};
};

struct NoiseRippleComponent {
    wope::Vec2 center{0.0F, 0.0F};
    wope::f32 radius{2.0F};
    wope::f32 max_radius{68.0F};
    wope::f32 speed{120.0F};
    bool from_knock{false};
};

struct DoorTriggerComponent {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    bool open{false};
};

struct StageExitComponent {
    wope::f32 pulse_timer{0.0F};
};

}  // namespace metal_gear
