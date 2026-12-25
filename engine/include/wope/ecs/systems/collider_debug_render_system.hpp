#pragma once

/**
 * @file collider_debug_render_system.hpp
 * @brief Debug visualization system drawing color-coded outlines for wall, hurtbox, hitbox, and trigger bounds.
 */

#include "wope/ecs/system.hpp"
#include "wope/math/math.hpp"

namespace wope {
class Renderer;
}

namespace wope::systems {

class ColliderDebugRenderSystem final : public ecs::ISystem {
public:
    explicit ColliderDebugRenderSystem(Renderer& renderer,
                                       Vec2 viewport_size = {160.0F, 128.0F},
                                       f32 pixels_per_unit = 1.0F);

    void set_enabled(bool enabled) noexcept { enabled_ = enabled; }
    [[nodiscard]] bool is_enabled() const noexcept { return enabled_; }
    void toggle() noexcept { enabled_ = !enabled_; }
    [[nodiscard]] f32 pixels_per_unit() const noexcept { return pixels_per_unit_; }

    void update(entt::registry& registry, f32 dt) override;

private:
    Renderer& renderer_;
    Vec2 viewport_size_{160.0F, 128.0F};
    f32 pixels_per_unit_{1.0F};
    bool enabled_{false};
};

}  // namespace wope::systems
