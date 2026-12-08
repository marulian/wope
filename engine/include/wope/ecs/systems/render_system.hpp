#pragma once

/**
 * @file render_system.hpp
 * @brief ECS system rendering visible TilemapComponent and SpriteComponent entities.
 */

#include "wope/ecs/system.hpp"
#include "wope/math/math.hpp"

namespace wope {
class Renderer;
}

namespace wope::systems {

class RenderSystem final : public ecs::ISystem {
public:
    explicit RenderSystem(Renderer& renderer, Vec2 viewport_size = {160.0F, 128.0F});

    void update(entt::registry& registry, f32 dt) override;

private:
    Renderer& renderer_;
    Vec2 viewport_size_{160.0F, 128.0F};
};

}  // namespace wope::systems
