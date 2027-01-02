#pragma once

/**
 * @file fpc_components.hpp
 * @brief Pure-data EnTT ECS components for Florida Phone Call.
 */

#include <entt/entity/entity.hpp>
#include <string>

#include "fpc_types.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace florida_phone_call {

struct PositionComponent {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::Vec2 prev_pos{0.0F, 0.0F};
};

struct VelocityComponent {
    wope::Vec2 vel{0.0F, 0.0F};
    wope::Vec2 knockback_vel{0.0F, 0.0F};
    wope::f32 drag{10.0F};
};

struct AimDirectionComponent {
    wope::Vec2 dir{1.0F, 0.0F};
    wope::f32 angle_rad{0.0F};
};

struct CircleColliderComponent {
    wope::f32 radius{kPlayerRadius};
    bool solid_to_actors{true};
    bool solid_to_walls{true};
};

struct HealthComponent {
    wope::f32 hp{kPlayerMaxHp};
    wope::f32 max_hp{kPlayerMaxHp};
    wope::f32 invuln_timer{0.0F};
    wope::f32 hit_flash_timer{0.0F};
    bool alive{true};
};

struct WeaponSlotComponent {
    WeaponType weapon{WeaponType::Bat};
    wope::i32 ammo{0};
    wope::i32 max_ammo{0};
    wope::f32 fire_cooldown{0.0F};
    wope::f32 attack_anim_timer{0.0F};
    wope::f32 swing_side{1.0F};
};

struct PlayerStateComponent {
    wope::i32 grenades{2};
    wope::i32 max_grenades{3};
    wope::f32 grenade_cooldown{0.0F};
    wope::f32 kick_cooldown{0.0F};
    wope::f32 walk_cycle{0.0F};
    bool is_moving{false};
    entt::entity lock_on_target{entt::null};
    wope::Vec2 reticle_world_pos{0.0F, 0.0F};
};

/// Represents both stationary floor pickups and spinning thrown weapons.
struct GroundWeaponComponent {
    WeaponType weapon{WeaponType::Pistol};
    wope::i32 ammo{12};
    bool is_grenade_pickup{false};
    wope::i32 grenade_count{1};
    wope::f32 spin_angle{0.0F};
    wope::f32 bob_phase{0.0F};
    bool thrown_active{false};
    entt::entity thrown_by{entt::null};
    wope::f32 pickup_delay{0.0F};
};

struct EnemyAIComponent {
    EnemyArchetype archetype{EnemyArchetype::BatThug};
    EnemyAIState state{EnemyAIState::Idle};
    wope::f32 move_speed{68.0F};
    wope::f32 vision_range{152.0F};
    wope::f32 vision_half_angle_rad{1.05F};
    wope::f32 hearing_multiplier{1.0F};
    wope::f32 reaction_timer{0.0F};
    wope::f32 state_timer{0.0F};
    wope::f32 stun_timer{0.0F};
    wope::f32 walk_cycle{0.0F};
    wope::Vec2 home_pos{0.0F, 0.0F};
    wope::Vec2 patrol_target{0.0F, 0.0F};
    wope::Vec2 last_known_player_pos{0.0F, 0.0F};
    bool has_patrol_target{false};
    bool patrol_heading_to_target{true};
    bool has_heard_sound{false};
    bool is_boss{false};
};

struct BossAIComponent {
    BossPhase phase{BossPhase::Phase1};
    BossAttackPattern pattern{BossAttackPattern::Reposition};
    wope::f32 pattern_timer{1.2F};
    wope::f32 telegraph_timer{0.0F};
    wope::f32 telegraph_duration{0.85F};
    wope::u32 salvo_remaining{0U};
    wope::f32 salvo_interval_timer{0.0F};
    wope::Vec2 locked_target_pos{0.0F, 0.0F};
    wope::Vec2 strafe_target{0.0F, 0.0F};
    wope::f32 strafe_dir{1.0F};
    bool phase2_triggered{false};
    bool phase3_triggered{false};
};

struct ProjectileComponent {
    WeaponType source_weapon{WeaponType::Pistol};
    entt::entity owner{entt::null};
    bool from_player{true};
    wope::f32 damage{100.0F};
    wope::f32 radius{2.5F};
    wope::f32 knockback{95.0F};
    wope::f32 lifetime{1.2F};
    wope::Vec2 origin{0.0F, 0.0F};
};

struct GrenadeEntityComponent {
    entt::entity owner{entt::null};
    bool from_player{true};
    wope::f32 fuse_timer{1.35F};
    wope::f32 max_fuse{1.35F};
    wope::f32 blast_radius{56.0F};
    wope::f32 damage{220.0F};
    wope::f32 z_height{6.0F};
    wope::f32 z_vel{48.0F};
    wope::u8 bounce_count{0U};
    wope::f32 spin_angle{0.0F};
};

struct RocketEntityComponent {
    entt::entity owner{entt::null};
    bool from_boss{true};
    wope::f32 damage{160.0F};
    wope::f32 blast_radius{52.0F};
    wope::f32 radius{4.5F};
    wope::f32 lifetime{3.5F};
    wope::f32 smoke_timer{0.0F};
    wope::Vec2 direction{1.0F, 0.0F};
};

struct MeleeSwingComponent {
    entt::entity owner{entt::null};
    bool from_player{true};
    WeaponType weapon{WeaponType::Bat};
    wope::Vec2 aim_dir{1.0F, 0.0F};
    wope::f32 range{24.0F};
    wope::f32 half_arc_rad{1.25F};
    wope::f32 damage{120.0F};
    wope::f32 knockback{210.0F};
    wope::f32 lifetime{0.12F};
    wope::f32 max_lifetime{0.12F};
    bool has_applied_hit{false};
};

struct DoorEntityComponent {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    bool horizontal{true};
    wope::f32 hinge_angle{0.0F};
    wope::f32 angular_vel{0.0F};
    wope::f32 open_amount{0.0F};
    bool is_open{false};
    bool locked{false};
    bool blown_off{false};
    wope::Vec2 hinge_world_pos{0.0F, 0.0F};
    wope::f32 door_length{kTileSizeF};
};

struct DecalComponent {
    DecalKind kind{DecalKind::BloodPool};
    wope::f32 rotation_rad{0.0F};
    wope::f32 scale{1.0F};
    wope::Color tint{palette::kBloodBright};
    wope::u8 variant{0U};
    wope::i32 sort_order{0};
};

struct ParticleComponent {
    wope::Color color{palette::kNeonPink};
    wope::f32 life{0.35F};
    wope::f32 max_life{0.35F};
    wope::u8 size_px{2U};
    wope::f32 drag{6.0F};
};

struct FloatingTextComponent {
    std::string text{};
    wope::Color color{palette::kAcidYellow};
    wope::Color shadow_color{palette::kShadowInk};
    wope::f32 life{0.65F};
    wope::f32 max_life{0.65F};
    wope::i32 scale{1};
};

}  // namespace florida_phone_call
