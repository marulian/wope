#pragma once

#include <entt/entity/entity.hpp>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace sandbox {

enum class FacingDirection : wope::u8 {
    Down = 0,
    Up = 1,
    Left = 2,
    Right = 3
};

struct PlayerControllerComponent {
    wope::f32 move_speed{64.0F};
    FacingDirection facing{FacingDirection::Down};
    bool is_moving{false};
};

struct PlayerActionComponent {
    bool attacking{false};
    wope::f32 attack_timer{0.0F};
    wope::f32 attack_duration{0.18F};
    wope::f32 cooldown_timer{0.0F};
    wope::f32 attack_cooldown{0.12F};
    entt::entity sword_entity{entt::null};
};

struct HealthComponent {
    wope::i32 current{3};
    wope::i32 max{3};
};

struct DamageFeedbackComponent {
    wope::f32 invuln_timer{0.0F};
    wope::f32 invuln_duration{1.0F};
    wope::f32 knockback_timer{0.0F};
    wope::Vec2 knockback_velocity{0.0F, 0.0F};
    wope::f32 knockback_scale{1.0F};
    wope::f32 blink_timer{0.0F};
};

struct EnemyAIComponent {
    wope::f32 move_speed{26.0F};
    FacingDirection direction{FacingDirection::Left};
    wope::f32 turn_timer{1.5F};
    wope::f32 turn_interval{1.8F};
};

struct HeartPickupComponent {
    wope::i32 heal_amount{1};
};

struct WindComponent {
    wope::Vec2 direction{1.0F, 0.25F};
    wope::f32 speed{16.0F};
};

struct CloudComponent {
    wope::u32 variant{0U};
    wope::f32 speed_multiplier{1.0F};
    wope::RectF wrap_bounds{-304.0F, -224.0F, 928.0F, 704.0F};
};

struct ScreenCameraComponent {
    wope::i32 screen_x{0};
    wope::i32 screen_y{0};
    wope::i32 screen_cols{2};
    wope::i32 screen_rows{2};
    wope::f32 screen_width{160.0F};
    wope::f32 screen_height{128.0F};
    bool transitioning{false};
    wope::Vec2 start_pos{0.0F, 0.0F};
    wope::Vec2 target_pos{0.0F, 0.0F};
    wope::f32 transition_timer{0.0F};
    wope::f32 transition_duration{0.35F};
    wope::f32 target_zoom{1.0F};
    wope::f32 scroll_accum{0.0F};
};

}  // namespace sandbox
