#pragma once

#include "mgs_components.hpp"
#include "wope/ecs/collision_events.hpp"
#include "wope/ecs/system.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class EventBus;
class Input;
class Renderer;
}  // namespace wope

namespace metal_gear {

struct MgsPalette;

class SnakeMovementSystem final : public wope::ecs::ISystem {
public:
    SnakeMovementSystem(const wope::Input& input, wope::EventBus& events);

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const wope::Input& input_;
    wope::EventBus& events_;
};

class SnakeActionSystem final : public wope::ecs::ISystem {
public:
    SnakeActionSystem(const wope::Input& input, wope::EventBus& events,
                      wope::TextureHandle icon_tex);

    void set_icon_texture(wope::TextureHandle icon_tex) noexcept { icon_tex_ = icon_tex; }
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const wope::Input& input_;
    wope::EventBus& events_;
    wope::TextureHandle icon_tex_{};
};

class StealthAISystem final : public wope::ecs::ISystem {
public:
    StealthAISystem(entt::registry& registry, wope::EventBus& events,
                    wope::TextureHandle icon_tex);
    ~StealthAISystem() override;

    void set_icon_texture(wope::TextureHandle icon_tex) noexcept { icon_tex_ = icon_tex; }
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    void on_noise(const NoiseEvent& event);

    entt::registry& registry_;
    wope::EventBus& events_;
    wope::TextureHandle icon_tex_{};
};

class ProjectileAndInteractionSystem final : public wope::ecs::ISystem {
public:
    ProjectileAndInteractionSystem(entt::registry& registry, wope::EventBus& events);
    ~ProjectileAndInteractionSystem() override;

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    void on_hit(const wope::HitEvent& event);
    void on_trigger(const wope::TriggerEvent& event);

    entt::registry& registry_;
    wope::EventBus& events_;
};

class StealthOverlayRenderSystem final : public wope::ecs::ISystem {
public:
    StealthOverlayRenderSystem(wope::Renderer& renderer, wope::Vec2 viewport_size,
                               const MgsPalette* palette, wope::TextureHandle icon_tex);

    void set_palette(const MgsPalette* palette) noexcept { palette_ = palette; }
    void set_icon_texture(wope::TextureHandle icon_tex) noexcept { icon_tex_ = icon_tex; }
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    wope::Renderer& renderer_;
    wope::Vec2 viewport_size_{160.0F, 128.0F};
    const MgsPalette* palette_{nullptr};
    wope::TextureHandle icon_tex_{};
};

}  // namespace metal_gear
