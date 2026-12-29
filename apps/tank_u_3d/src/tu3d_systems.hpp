#pragma once

#include <span>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "tu3d_components.hpp"
#include "tu3d_types.hpp"
#include "wope/ecs/collision_events.hpp"
#include "wope/ecs/registry_utils.hpp"
#include "wope/ecs/system.hpp"
#include "wope/platform/input_frame.hpp"

namespace wope {
class EventBus;
class Input;
}  // namespace wope

namespace tank_u_3d {

[[nodiscard]] wope::PlayerInputFrame sample_local_tu3d_input(
    const wope::Input& input, wope::u32 gamepad_slot = 0U, bool include_keyboard = true) noexcept;

[[nodiscard]] wope::u32 alloc_sim_id(TankU3DStateComponent& state) noexcept;

entt::entity create_tank_entity(entt::registry& registry, TankU3DStateComponent& state,
                                const TankComponent& tank, const wope::Vec3& pos,
                                const PlayerTankComponent* player_opt,
                                const EnemyTankComponent* enemy_opt);
entt::entity create_bullet_entity(entt::registry& registry, const BulletComponent& bullet,
                                  const wope::Vec3& pos);
entt::entity create_spawn_effect_entity(entt::registry& registry, const SpawnEffectComponent& sp,
                                        const wope::Vec3& pos);
entt::entity create_powerup_entity(entt::registry& registry, const PowerUpComponent& pu,
                                   const wope::Vec3& pos);
entt::entity create_explosion_entity(entt::registry& registry, const ExplosionComponent& exp,
                                     const wope::Vec3& pos);
entt::entity create_shield_ring_entity(entt::registry& registry, const ShieldRingComponent& ring,
                                       const wope::Vec3& pos);

[[nodiscard]] DestructibleProp make_destructible_prop(TankU3DStateComponent& state, PropKind kind,
                                                      wope::Vec2 sim_pos) noexcept;
[[nodiscard]] GiantEnemyState make_giant_enemy(TankU3DStateComponent& state) noexcept;

class SpawnAndEffectsSystem final : public wope::ecs::ISystem {
public:
    SpawnAndEffectsSystem(const std::vector<TankKind>& wave_queue,
                          std::vector<SimEvent>& sim_events);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const std::vector<TankKind>& wave_queue_;
    std::vector<SimEvent>& sim_events_;
    std::vector<wope::ecs::SortedEntity<wope::u32>> sorted_scratch_{};
    std::vector<entt::entity> destroy_scratch_{};
};

class PlayerTankSystem final : public wope::ecs::ISystem {
public:
    explicit PlayerTankSystem(std::vector<SimEvent>& sim_events);

    void set_inputs(std::span<const wope::PlayerInputFrame> inputs) noexcept;
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    std::vector<SimEvent>& sim_events_;
    std::span<const wope::PlayerInputFrame> inputs_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> enemy_scratch_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> player_scratch_{};
    std::vector<wope::Vec3> sorted_enemies_scratch_{};
};

class EnemyTankAISystem final : public wope::ecs::ISystem {
public:
    EnemyTankAISystem(entt::registry& registry, wope::EventBus& events,
                      std::vector<SimEvent>& sim_events);
    ~EnemyTankAISystem() override;

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    void on_wall_hit(const wope::WallHitEvent& event);

    entt::registry& registry_;
    wope::EventBus& events_;
    std::vector<SimEvent>& sim_events_;
    std::vector<wope::ecs::SortedEntity<wope::u32>> enemy_scratch_{};
};

class TankBlockingSystem final : public wope::ecs::ISystem {
public:
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    std::vector<wope::ecs::SortedEntity<wope::u32>> tank_scratch_{};
    std::vector<wope::RectF> box_scratch_{};
    std::vector<wope::RectF> swept_box_scratch_{};
};

class GiantEnemySystem final : public wope::ecs::ISystem {
public:
    explicit GiantEnemySystem(std::vector<SimEvent>& sim_events);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    std::vector<SimEvent>& sim_events_;
};

class BulletSystem final : public wope::ecs::ISystem {
public:
    explicit BulletSystem(std::vector<SimEvent>& sim_events);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    std::vector<SimEvent>& sim_events_;
    std::vector<wope::ecs::SortedEntity<wope::u32>> bullet_scratch_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> tank_scratch_{};
};

class PowerUpSystem final : public wope::ecs::ISystem {
public:
    explicit PowerUpSystem(std::vector<SimEvent>& sim_events);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    std::vector<SimEvent>& sim_events_;
    std::vector<wope::ecs::SortedEntity<wope::u32>> pu_scratch_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> player_scratch_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> enemy_scratch_{};
    std::vector<entt::entity> destroy_scratch_{};
};

}  // namespace tank_u_3d
