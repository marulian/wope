#pragma once

/**
 * @file transform.hpp
 * @brief Spatial transform and parent-child hierarchy components.
 *
 * TODO(Phase 2): Add dirty flags and cached world-space matrix updated by TransformSystem.
 */

#include <entt/entity/entity.hpp>

#include "wope/math/math.hpp"

namespace wope::components {

struct TransformComponent {
    Vec3 position{0.0F, 0.0F, 0.0F};
    Quat rotation{};
    Vec3 scale{1.0F, 1.0F, 1.0F};
};

struct HierarchyComponent {
    entt::entity parent{entt::null};
    entt::entity first_child{entt::null};
    entt::entity next_sibling{entt::null};
};

}  // namespace wope::components
