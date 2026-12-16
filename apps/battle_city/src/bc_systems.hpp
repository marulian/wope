#pragma once

#include <entt/entity/fwd.hpp>
#include <vector>

#include "bc_types.hpp"
#include "wope/ecs/collision_events.hpp"
#include "wope/ecs/system.hpp"
#include "wope/platform/input_frame.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class EventBus;
class Input;
}  // namespace wope

namespace battle_city {

struct BattleTextures {
    wope::TextureHandle tanks{};
    wope::TextureHandle bullets{};
    wope::TextureHandle explosions{};
    wope::TextureHandle spawn_stars{};
    wope::TextureHandle shields{};
    wope::TextureHandle powerups{};
};

class SpawnAndEffectsSystem final : public wope::ecs::ISystem {
public:
    SpawnAndEffectsSystem(const BattleTextures& textures,
                          const std::vector<TankKind>& wave_queue);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const BattleTextures& textures_;
    const std::vector<TankKind>& wave_queue_;
};

class PlayerTankSystem final : public wope::ecs::ISystem {
public:
    PlayerTankSystem(const wope::Input& input, const BattleTextures& textures);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const wope::Input& input_;
    const BattleTextures& textures_;
    wope::InputActionMap action_map_{};
};

class EnemyTankAISystem final : public wope::ecs::ISystem {
public:
    EnemyTankAISystem(entt::registry& registry, wope::EventBus& events,
                      const BattleTextures& textures);
    ~EnemyTankAISystem() override;

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    void on_wall_hit(const wope::WallHitEvent& event);

    entt::registry& registry_;
    wope::EventBus& events_;
    const BattleTextures& textures_;
};

class TankBlockingSystem final : public wope::ecs::ISystem {
public:
    void update(entt::registry& registry, wope::f32 dt) override;
};

class BulletSystem final : public wope::ecs::ISystem {
public:
    explicit BulletSystem(const BattleTextures& textures);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const BattleTextures& textures_;
};

class PowerUpSystem final : public wope::ecs::ISystem {
public:
    explicit PowerUpSystem(const BattleTextures& textures);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const BattleTextures& textures_;
};

}  // namespace battle_city
