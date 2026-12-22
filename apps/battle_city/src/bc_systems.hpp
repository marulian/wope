#pragma once

#include <span>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "bc_components.hpp"
#include "bc_types.hpp"
#include "wope/ecs/collision_events.hpp"
#include "wope/ecs/system.hpp"
#include "wope/platform/input_frame.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class EventBus;
class Input;
namespace components {
struct SpriteComponent;
}  // namespace components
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

[[nodiscard]] wope::PlayerInputFrame sample_local_bc_input(
    const wope::Input& input, wope::u32 gamepad_slot = 0U, bool include_keyboard = true) noexcept;

[[nodiscard]] wope::u32 alloc_sim_id(BattleStateComponent& state) noexcept;

void update_tank_sprite_rect(const TankComponent& tank,
                             wope::components::SpriteComponent& sprite) noexcept;
void update_bullet_sprite_rect(const BulletComponent& bullet,
                               wope::components::SpriteComponent& sprite) noexcept;
void update_explosion_sprite_rect(const ExplosionComponent& exp,
                                  wope::components::SpriteComponent& sprite) noexcept;
void update_spawn_star_sprite_rect(const SpawnEffectComponent& sp,
                                   wope::components::SpriteComponent& sprite) noexcept;
void update_shield_sprite_rect(const ShieldRingComponent& ring,
                               wope::components::SpriteComponent& sprite) noexcept;
void update_powerup_sprite_rect(const PowerUpComponent& pu,
                                wope::components::SpriteComponent& sprite) noexcept;

entt::entity create_tank_entity(entt::registry& registry, const BattleTextures& textures,
                                BattleStateComponent& state, const TankComponent& tank,
                                const wope::Vec3& pos, const PlayerTankComponent* player_opt,
                                const EnemyTankComponent* enemy_opt);
entt::entity create_bullet_entity(entt::registry& registry, const BattleTextures& textures,
                                  const BulletComponent& bullet, const wope::Vec3& pos);
entt::entity create_spawn_effect_entity(entt::registry& registry, const BattleTextures& textures,
                                        const SpawnEffectComponent& sp, const wope::Vec3& pos);
entt::entity create_powerup_entity(entt::registry& registry, const BattleTextures& textures,
                                   const PowerUpComponent& pu, const wope::Vec3& pos);
entt::entity create_explosion_entity(entt::registry& registry, const BattleTextures& textures,
                                     const ExplosionComponent& exp, const wope::Vec3& pos);
entt::entity create_shield_ring_entity(entt::registry& registry, const BattleTextures& textures,
                                       const ShieldRingComponent& ring, const wope::Vec3& pos);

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
    explicit PlayerTankSystem(const BattleTextures& textures);

    void set_inputs(std::span<const wope::PlayerInputFrame> inputs) noexcept;
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const BattleTextures& textures_;
    std::span<const wope::PlayerInputFrame> inputs_{};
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
