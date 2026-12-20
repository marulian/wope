#pragma once

/**
 * @file physics2d.hpp
 * @brief 2D velocity and distinct bounding-box collider components (wall, hurtbox, hitbox, trigger).
 */

#include <entt/entity/entity.hpp>

#include "wope/core/types.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope::collision_layer {

inline constexpr u32 kNone = 0U;
inline constexpr u32 kWorld = 1U << 0U;
inline constexpr u32 kPlayer = 1U << 1U;
inline constexpr u32 kEnemy = 1U << 2U;
inline constexpr u32 kPlayerAttack = 1U << 3U;
inline constexpr u32 kEnemyAttack = 1U << 4U;
inline constexpr u32 kHazard = 1U << 5U;
inline constexpr u32 kTrigger = 1U << 6U;

}  // namespace wope::collision_layer

namespace wope::components {

struct BoxBounds {
    Vec2 offset{0.0F, 0.0F};
    Vec2 size{16.0F, 16.0F};

    [[nodiscard]] constexpr RectF world_rect(const Vec3& pos) const noexcept {
        return RectF{pos.x + offset.x, pos.y + offset.y, size.x, size.y};
    }
};

[[nodiscard]] constexpr bool rects_overlap(const RectF& a, const RectF& b) noexcept {
    return a.x < (b.x + b.w) && (a.x + a.w) > b.x && a.y < (b.y + b.h) && (a.y + a.h) > b.y;
}

struct VelocityComponent {
    Vec2 velocity{0.0F, 0.0F};
};

/// Solid world/tilemap movement collider (typically a smaller feet box for top-down games).
struct WallColliderComponent {
    BoxBounds bounds{};
    bool corner_nudge{true};
    bool active{true};
    u8 tile_mask{tile_flag::kSolid};
    bool snap_to_wall{false};
};

using BoxColliderComponent = WallColliderComponent;

/// Damage-receiving bounding box (e.g., character torso/body).
struct HurtboxComponent {
    BoxBounds bounds{};
    u32 layer{collision_layer::kNone};
    u32 mask{collision_layer::kNone};
    bool active{true};
};

/// Damage-dealing bounding box (e.g., sword slash, enemy contact box, floor spikes).
struct HitboxComponent {
    BoxBounds bounds{};
    u32 layer{collision_layer::kNone};
    u32 mask{collision_layer::kNone};
    i32 damage{1};
    f32 knockback{110.0F};
    entt::entity owner{entt::null};
    bool active{true};
};

/// Non-blocking overlap sensor (e.g., pickups, doors, pressure plates).
struct TriggerColliderComponent {
    BoxBounds bounds{};
    u32 layer{collision_layer::kTrigger};
    u32 mask{collision_layer::kPlayer};
    bool active{true};
};

}  // namespace wope::components
