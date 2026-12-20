#pragma once

/**
 * @file camera2d_system.hpp
 * @brief Smooth 2D follow camera system with look-ahead/corner peek, bounds clamping, and shake.
 */

#include "wope/ecs/system.hpp"

namespace wope::systems {

class Camera2DSystem final : public ecs::ISystem {
public:
    Camera2DSystem() = default;

    void update(entt::registry& registry, f32 dt) override;

private:
    f32 shake_phase_{0.0F};
};

}  // namespace wope::systems
