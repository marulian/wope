#include "wope/ecs/world.hpp"

namespace wope::ecs {

Entity World::create_entity() {
    return registry_.create();
}

void World::destroy_entity(Entity entity) {
    if (registry_.valid(entity)) {
        registry_.destroy(entity);
    }
}

void World::clear() {
    registry_.clear();
}

void World::run_phase(SystemPhase phase, f32 dt) {
    const usize idx = static_cast<usize>(phase);
    if (idx >= kPhaseCount) {
        return;
    }

    for (auto& system : systems_[idx]) {
        if (system != nullptr) {
            system->update(registry_, dt);
        }
    }
}

}  // namespace wope::ecs
