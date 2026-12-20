#pragma once

/**
 * @file collision_events.hpp
 * @brief Collision events emitted by CollisionSystem onto EventBus.
 */

#include <entt/entity/entity.hpp>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace wope {

struct WallHitEvent {
    entt::entity entity{entt::null};
    bool hit_x{false};
    bool hit_y{false};
    Vec2 normal{0.0F, 0.0F};
};

struct HitEvent {
    entt::entity hitbox_entity{entt::null};
    entt::entity hurtbox_entity{entt::null};
    entt::entity attacker{entt::null};
    i32 damage{1};
    Vec2 knockback_dir{0.0F, 1.0F};
    f32 knockback_speed{0.0F};
};

struct TriggerEvent {
    entt::entity trigger_entity{entt::null};
    entt::entity other_entity{entt::null};
};

}  // namespace wope
