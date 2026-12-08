#pragma once

/**
 * @file collision_system.hpp
 * @brief ECS 2D collision system handling solid wall movement, hitbox/hurtbox damage overlaps, and triggers.
 */

#include "wope/ecs/system.hpp"

namespace wope {
class EventBus;
}

namespace wope::systems {

class CollisionSystem final : public ecs::ISystem {
public:
    explicit CollisionSystem(EventBus& events);

    void update(entt::registry& registry, f32 dt) override;

private:
    EventBus& events_;
};

}  // namespace wope::systems
