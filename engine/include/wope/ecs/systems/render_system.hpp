#pragma once

/**
 * @file render_system.hpp
 * @brief ECS system rendering visible TilemapComponent and SpriteComponent entities.
 */

#include <functional>
#include <vector>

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

    /// Replaces any registered overlays with a single custom draw pass executed once after all
    /// tilemaps and sprites with sort_layer <= max_background_layer and before higher layers.
    void set_overlay_after_layer(i32 max_background_layer, LayerOverlayCallback callback);

    /// Appends an additional custom draw pass executed once after all tilemaps and sprites with
    /// sort_layer <= max_background_layer and before higher layers.
    void add_overlay_after_layer(i32 max_background_layer, LayerOverlayCallback callback);

    /// Removes all registered custom layer overlay passes.
    void clear_overlays() noexcept;

    void update(entt::registry& registry, f32 dt) override;

private:
    struct LayerOverlayEntry {
        i32 max_background_layer{0};
        LayerOverlayCallback callback{};
    };

    Renderer& renderer_;
    Vec2 viewport_size_{160.0F, 128.0F};
    f32 pixels_per_unit_{1.0F};
    std::vector<LayerOverlayEntry> overlays_{};
};

}  // namespace wope::systems
