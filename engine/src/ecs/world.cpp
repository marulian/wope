#include "wope/ecs/world.hpp"

namespace wope::ecs {

World::World() {
    registry_.ctx().emplace<TimeStep>();
}

void World::set_time(const TimeStep& time) noexcept {
    if (auto* existing = registry_.ctx().find<TimeStep>(); existing != nullptr) {
        *existing = time;
    }
}

const TimeStep& World::time() const noexcept {
    if (const auto* existing = registry_.ctx().find<TimeStep>(); existing != nullptr) {
        return *existing;
    }
    static const TimeStep kDefault{};
    return kDefault;
}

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
