#pragma once

/**
 * @file sprite_animation_system.hpp
 * @brief ECS system advancing SpriteAnimationComponent frames and updating SpriteComponent source rects.
 */

#include "wope/ecs/system.hpp"

namespace wope::systems {

class SpriteAnimationSystem final : public ecs::ISystem {
public:
    void update(entt::registry& registry, f32 dt) override;
};

}  // namespace wope::systems
