#pragma once

/**
 * @file render_system.hpp
 * @brief ECS system rendering visible TilemapComponent and SpriteComponent entities.
 */

#include <functional>

#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/system.hpp"
#include "wope/math/math.hpp"

namespace wope {
class Renderer;
}

namespace wope::systems {

class RenderSystem final : public ecs::ISystem {
public:
    using LayerOverlayCallback =
        std::function<void(entt::registry&, const components::WorldCanvasFrame&)>;

    explicit RenderSystem(Renderer& renderer, Vec2 viewport_size = {160.0F, 128.0F},
                          f32 pixels_per_unit = 1.0F);

    /// Registers a custom draw pass executed once after all tilemaps and sprites with
    /// sort_layer <= max_background_layer and before higher layers.
    void set_overlay_after_layer(i32 max_background_layer, LayerOverlayCallback callback);

    void update(entt::registry& registry, f32 dt) override;

private:
    Renderer& renderer_;
    Vec2 viewport_size_{160.0F, 128.0F};
    f32 pixels_per_unit_{1.0F};
    i32 overlay_after_layer_{0};
    LayerOverlayCallback overlay_callback_{};
};

}  // namespace wope::systems
