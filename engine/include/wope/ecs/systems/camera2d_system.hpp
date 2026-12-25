#pragma once

/**
 * @file camera2d_system.hpp
 * @brief Smooth 2D follow camera system with look-ahead/corner peek, bounds clamping, and shake.
 */

#include "wope/ecs/system.hpp"

namespace wope {
class Input;
namespace components {
struct CameraComponent;
}  // namespace components
}  // namespace wope

namespace wope::systems {

/// Applies standard zoom hotkeys (`+`/`=`/`KpPlus`, `-`/`KpMinus`, `0` reset) and scroll wheel
/// delta to `camera.zoom`, clamped to `[camera.min_zoom, camera.max_zoom]`. Returns true if changed.
bool apply_camera_zoom_input(const Input& input, components::CameraComponent& camera,
                             f32 default_zoom = 1.0F, f32 key_step = 0.125F,
                             f32 wheel_step = 0.08F) noexcept;

class Camera2DSystem final : public ecs::ISystem {
public:
    Camera2DSystem() = default;

    void update(entt::registry& registry, f32 dt) override;

private:
    f32 shake_phase_{0.0F};
};

}  // namespace wope::systems
