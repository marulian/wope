#pragma once

/**
 * @file transform.hpp
 * @brief Spatial transform and parent-child hierarchy components.
 *
 * TODO(Phase 2): Add dirty flags and cached world-space matrix updated by TransformSystem.
 */

#include <algorithm>
#include <cmath>
#include <entt/entity/entity.hpp>

#include "wope/math/math.hpp"

namespace wope::components {

struct TransformComponent {
    Vec3 position{0.0F, 0.0F, 0.0F};
    Quat rotation{};
    Vec3 scale{1.0F, 1.0F, 1.0F};
};

/// Visual-only previous-tick transform snapshot for decoupled high-FPS render interpolation.
/// Kept strictly outside deterministic rollback snapshots; set `snap = true` on spawn/reset/teleport.
struct PreviousTransformComponent {
    Vec3 position{0.0F, 0.0F, 0.0F};
    Quat rotation{};
    Vec3 scale{1.0F, 1.0F, 1.0F};
    f32 heading{0.0F};
    /// Optional squared-distance threshold (> 0) beyond which interpolation automatically snaps.
    f32 teleport_snap_dist_sq{0.0F};
    bool snap{true};
};

[[nodiscard]] inline bool should_snap_transform(const PreviousTransformComponent& prev,
                                                const TransformComponent& curr) noexcept {
    if (prev.snap) {
        return true;
    }
    if (prev.teleport_snap_dist_sq > 0.0F) {
        const Vec3 d = curr.position - prev.position;
        if (length_sq(d) > prev.teleport_snap_dist_sq) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline Vec3 interpolate_position(const PreviousTransformComponent& prev,
                                               const TransformComponent& curr,
                                               f32 alpha) noexcept {
    if (should_snap_transform(prev, curr)) {
        return curr.position;
    }
    const f32 t = std::isfinite(alpha) ? std::clamp(alpha, 0.0F, 1.0F) : 1.0F;
    return lerp(prev.position, curr.position, t);
}

[[nodiscard]] inline Vec3 interpolate_scale(const PreviousTransformComponent& prev,
                                            const TransformComponent& curr,
                                            f32 alpha) noexcept {
    if (should_snap_transform(prev, curr)) {
        return curr.scale;
    }
    const f32 t = std::isfinite(alpha) ? std::clamp(alpha, 0.0F, 1.0F) : 1.0F;
    return lerp(prev.scale, curr.scale, t);
}

/// Shortest-arc angular interpolation in radians (`[-pi, +pi]`), honoring `snap`.
[[nodiscard]] inline f32 interpolate_heading(f32 prev_heading, f32 curr_heading, f32 alpha,
                                             bool snap = false) noexcept {
    if (snap || !std::isfinite(prev_heading) || !std::isfinite(curr_heading)) {
        return std::isfinite(curr_heading) ? wrap_angle(curr_heading) : 0.0F;
    }
    const f32 t = std::isfinite(alpha) ? std::clamp(alpha, 0.0F, 1.0F) : 1.0F;
    const f32 delta = wrapped_delta(prev_heading, curr_heading, kTwoPi);
    return wrap_angle(prev_heading + delta * t);
}

struct HierarchyComponent {
    entt::entity parent{entt::null};
    entt::entity first_child{entt::null};
    entt::entity next_sibling{entt::null};
};

}  // namespace wope::components
