#pragma once

/**
 * @file transform_system.hpp
 * @brief ECS system responsible for propagating HierarchyComponent & TransformComponent matrices.
 *
 * TODO(Phase 2): Implement topological hierarchy traversal in transform_system.cpp.
 */

#include "wope/ecs/system.hpp"

namespace wope::systems {

class TransformSystem final : public ecs::ISystem {
public:
    void update(entt::registry& registry, f32 dt) override;
};

}  // namespace wope::systems
