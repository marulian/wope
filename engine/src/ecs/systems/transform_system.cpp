#include "wope/ecs/systems/transform_system.hpp"

namespace wope::systems {

void TransformSystem::update([[maybe_unused]] entt::registry& registry,
                             [[maybe_unused]] f32 dt) {
    // TODO(Phase 2): Propagate HierarchyComponent world transforms.
}

}  // namespace wope::systems
