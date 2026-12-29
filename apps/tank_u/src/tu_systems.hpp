#pragma once

#include <span>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "tu_components.hpp"
#include "tu_types.hpp"
#include "wope/ecs/collision_events.hpp"
#include "wope/ecs/registry_utils.hpp"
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

namespace tank_u {

struct TankUTextures {
    wope::TextureHandle tanks{};
    wope::TextureHandle bullets{};
    wope::TextureHandle explosions{};
    wope::TextureHandle spawn_stars{};
    wope::TextureHandle shields{};
    wope::TextureHandle powerups{};
};

[[nodiscard]] wope::PlayerInputFrame sample_local_tu_input(
    const wope::Input& input, wope::u32 gamepad_slot = 0U, bool include_keyboard = true) noexcept;

[[nodiscard]] wope::u32 alloc_sim_id(TankUStateComponent& state) noexcept;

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

entt::entity create_tank_entity(entt::registry& registry, const TankUTextures& textures,
                                TankUStateComponent& state, const TankComponent& tank,
                                const wope::Vec3& pos, const PlayerTankComponent* player_opt,
                                const EnemyTankComponent* enemy_opt);
entt::entity create_bullet_entity(entt::registry& registry, const TankUTextures& textures,
                                  const BulletComponent& bullet, const wope::Vec3& pos);
entt::entity create_spawn_effect_entity(entt::registry& registry, const TankUTextures& textures,
                                        const SpawnEffectComponent& sp, const wope::Vec3& pos);
entt::entity create_powerup_entity(entt::registry& registry, const TankUTextures& textures,
                                   const PowerUpComponent& pu, const wope::Vec3& pos);
entt::entity create_explosion_entity(entt::registry& registry, const TankUTextures& textures,
                                     const ExplosionComponent& exp, const wope::Vec3& pos);
entt::entity create_shield_ring_entity(entt::registry& registry, const TankUTextures& textures,
                                       const ShieldRingComponent& ring, const wope::Vec3& pos);

class SpawnAndEffectsSystem final : public wope::ecs::ISystem {
public:
    SpawnAndEffectsSystem(const TankUTextures& textures,
                          const std::vector<TankKind>& wave_queue);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const TankUTextures& textures_;
    const std::vector<TankKind>& wave_queue_;
    std::vector<wope::ecs::SortedEntity<wope::u32>> sorted_scratch_{};
    std::vector<entt::entity> destroy_scratch_{};
};

class PlayerTankSystem final : public wope::ecs::ISystem {
public:
    explicit PlayerTankSystem(const TankUTextures& textures);

    void set_inputs(std::span<const wope::PlayerInputFrame> inputs) noexcept;
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const TankUTextures& textures_;
    std::span<const wope::PlayerInputFrame> inputs_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> enemy_scratch_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> player_scratch_{};
    std::vector<wope::Vec3> sorted_enemies_scratch_{};
};

class EnemyTankAISystem final : public wope::ecs::ISystem {
public:
    EnemyTankAISystem(entt::registry& registry, wope::EventBus& events,
                      const TankUTextures& textures);
    ~EnemyTankAISystem() override;

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    void on_wall_hit(const wope::WallHitEvent& event);

    entt::registry& registry_;
    wope::EventBus& events_;
    const TankUTextures& textures_;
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

class BulletSystem final : public wope::ecs::ISystem {
public:
    explicit BulletSystem(const TankUTextures& textures);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const TankUTextures& textures_;
    std::vector<wope::ecs::SortedEntity<wope::u32>> bullet_scratch_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> tank_scratch_{};
};

class PowerUpSystem final : public wope::ecs::ISystem {
public:
    explicit PowerUpSystem(const TankUTextures& textures);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const TankUTextures& textures_;
    std::vector<wope::ecs::SortedEntity<wope::u32>> pu_scratch_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> player_scratch_{};
    std::vector<wope::ecs::SortedEntity<wope::u32>> enemy_scratch_{};
    std::vector<entt::entity> destroy_scratch_{};
};

}  // namespace tank_u
