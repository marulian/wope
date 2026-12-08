#pragma once

#include "wope/ecs/collision_events.hpp"
#include "wope/ecs/system.hpp"

namespace wope {
class EventBus;
class Input;
}  // namespace wope

namespace sandbox {

class PlayerMovementSystem final : public wope::ecs::ISystem {
public:
    explicit PlayerMovementSystem(const wope::Input& input);

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const wope::Input& input_;
};

class PlayerActionSystem final : public wope::ecs::ISystem {
public:
    explicit PlayerActionSystem(const wope::Input& input);

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const wope::Input& input_;
};

class EnemyAISystem final : public wope::ecs::ISystem {
public:
    EnemyAISystem(entt::registry& registry, wope::EventBus& events);
    ~EnemyAISystem() override;

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    void on_wall_hit(const wope::WallHitEvent& event);

    entt::registry& registry_;
    wope::EventBus& events_;
};

class CombatSystem final : public wope::ecs::ISystem {
public:
    CombatSystem(entt::registry& registry, wope::EventBus& events);
    ~CombatSystem() override;

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    void on_hit(const wope::HitEvent& event);
    void on_trigger(const wope::TriggerEvent& event);

    entt::registry& registry_;
    wope::EventBus& events_;
};

class CloudWindSystem final : public wope::ecs::ISystem {
public:
    void update(entt::registry& registry, wope::f32 dt) override;
};

class ScreenCameraSystem final : public wope::ecs::ISystem {
public:
    explicit ScreenCameraSystem(const wope::Input& input);

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const wope::Input& input_;
};

}  // namespace sandbox
