#include "tu_systems.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <entt/entity/registry.hpp>

#include "tu_art.hpp"
#include "tu_components.hpp"
#include "tu_stages.hpp"
#include "wope/core/events.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/tag.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/platform/input.hpp"
#include "wope/platform/input_frame.hpp"

namespace tank_u {

namespace {

[[nodiscard]] wope::u32 next_rng(wope::u32& state) noexcept {
    state = state * 1664525U + 1013904223U;
    return state;
}

[[nodiscard]] wope::u32 tank_sprite_row(const TankComponent& tank) noexcept {
    if (tank.is_player) {
        static constexpr std::array<wope::u32, kMaxPlayers> kPlayerRows = {0U, 7U, 8U, 9U};
        return kPlayerRows[tank.player_index % kMaxPlayers];
    }
    if (tank.is_bonus && (static_cast<int>(tank.bonus_blink_timer * 6.0F) % 2 == 1)) {
        return 6U;
    }
    switch (tank.kind) {
        case TankKind::Player:
            return 0U;
        case TankKind::Basic:
            return 1U;
        case TankKind::Fast:
            return 2U;
        case TankKind::Power:
            return 3U;
        case TankKind::Armor:
            if (tank.hp >= 4) {
                return 4U;
            }
            if (tank.hp >= 2) {
                return 5U;
            }
            return 1U;
    }
    return 1U;
}

void spawn_explosion(entt::registry& registry, const TankUTextures& textures,
                     TankUStateComponent& state, wope::Vec2 center, bool large) {
    const wope::f32 half = static_cast<wope::f32>(kExplosionSize) * 0.5F;
    const ExplosionComponent exp{
        .sim_id = alloc_sim_id(state),
        .large = large,
        .timer = 0.0F,
        .duration = large ? 0.36F : 0.20F,
        .frame = 0U,
    };
    (void)create_explosion_entity(registry, textures, exp,
                                  {center.x - half, center.y - half, 0.0F});
}

void spawn_shield_ring(entt::registry& registry, const TankUTextures& textures,
                       TankUStateComponent& state, const TankComponent& owner_tank,
                       const wope::Vec3& pos) {
    const ShieldRingComponent ring{
        .sim_id = alloc_sim_id(state),
        .owner_sim_id = owner_tank.sim_id,
        .owner_player_index = owner_tank.player_index % kMaxPlayers,
        .anim_timer = 0.0F,
        .frame = 0U,
    };
    (void)create_shield_ring_entity(registry, textures, ring, pos);
}

void spawn_bullet_for_tank(entt::registry& registry, const TankUTextures& textures,
                           TankUStateComponent& state, const TankComponent& tank,
                           const wope::Vec3& tank_pos) {
    wope::f32 bx = tank_pos.x + 6.0F;
    wope::f32 by = tank_pos.y + 6.0F;
    switch (tank.facing) {
        case Direction::Up:
            by = tank_pos.y - 2.0F;
            break;
        case Direction::Down:
            by = tank_pos.y + 14.0F;
            break;
        case Direction::Left:
            bx = tank_pos.x - 2.0F;
            break;
        case Direction::Right:
            bx = tank_pos.x + 14.0F;
            break;
    }

    wope::f32 speed = 155.0F;
    bool piercing = false;
    if (tank.is_player) {
        if (tank.power_tier >= 1U) {
            speed = 210.0F;
        }
        if (tank.power_tier >= 3U) {
            piercing = true;
        }
    } else if (tank.kind == TankKind::Power) {
        speed = 200.0F;
    }

    const BulletComponent bullet{
        .sim_id = alloc_sim_id(state),
        .dir = tank.facing,
        .speed = speed,
        .from_player = tank.is_player,
        .steel_piercing = piercing,
        .owner_sim_id = tank.sim_id,
        .owner_player_index = tank.is_player ? (tank.player_index % kMaxPlayers) : 0U,
        .alive = true,
    };
    (void)create_bullet_entity(registry, textures, bullet, {bx, by, 0.0F});
}

void queue_player_spawn(entt::registry& registry, const TankUTextures& textures,
                        TankUStateComponent& state, wope::u32 player_index) {
    const wope::Vec2 pad = player_spawn_pos(player_index);
    const SpawnEffectComponent sp{
        .sim_id = alloc_sim_id(state),
        .kind = TankKind::Player,
        .player_index = player_index % kMaxPlayers,
        .is_player = true,
        .is_bonus = false,
        .timer = 0.0F,
        .duration = 0.70F,
        .frame = 0U,
    };
    (void)create_spawn_effect_entity(registry, textures, sp, {pad.x, pad.y, 0.0F});
}

void create_tank_from_spawn(entt::registry& registry, const TankUTextures& textures,
                            TankUStateComponent& state, const SpawnEffectComponent& sp,
                            const wope::Vec3& pos) {
    TankComponent tc{};
    tc.sim_id = alloc_sim_id(state);
    tc.kind = sp.kind;
    tc.player_index = sp.player_index % kMaxPlayers;
    tc.is_player = sp.is_player;
    tc.is_bonus = sp.is_bonus;
    tc.alive = true;

    if (sp.is_player) {
        tc.facing = Direction::Up;
        tc.move_speed = 58.0F;
        tc.fire_cooldown = 0.22F;
        tc.hp = 1;
        tc.max_hp = 1;
        tc.shield_timer = 3.0F;
        const PlayerTankComponent pt{.player_index = tc.player_index};
        (void)create_tank_entity(registry, textures, state, tc, pos, &pt, nullptr);
        spawn_shield_ring(registry, textures, state, tc, pos);
    } else {
        tc.facing = Direction::Down;
        wope::u32 pts = 100U;
        switch (sp.kind) {
            case TankKind::Basic:
                tc.move_speed = 38.0F;
                tc.fire_cooldown = 1.10F;
                tc.hp = 1;
                pts = 100U;
                break;
            case TankKind::Fast:
                tc.move_speed = 62.0F;
                tc.fire_cooldown = 0.85F;
                tc.hp = 1;
                pts = 200U;
                break;
            case TankKind::Power:
                tc.move_speed = 46.0F;
                tc.fire_cooldown = 0.65F;
                tc.hp = 1;
                pts = 300U;
                break;
            case TankKind::Armor:
                tc.move_speed = 36.0F;
                tc.fire_cooldown = 0.95F;
                tc.hp = 4;
                pts = 400U;
                break;
            default:
                break;
        }
        tc.max_hp = tc.hp;
        const wope::f32 fire_delay =
            0.55F + static_cast<wope::f32>(next_rng(state.rng_state) % 100U) * 0.01F;
        const EnemyTankComponent ai{
            .ai_turn_timer = 1.2F,
            .ai_fire_timer = fire_delay,
            .points = pts,
        };
        (void)create_tank_entity(registry, textures, state, tc, pos, nullptr, &ai);
    }
}

[[nodiscard]] bool is_rect_occupied_by_tank(entt::registry& registry,
                                            const wope::RectF& box) {
    constexpr wope::f32 kTankFootprint = static_cast<wope::f32>(kTankSize);
    auto tank_view = registry.view<TankComponent, wope::components::TransformComponent>();
    for (auto e : tank_view) {
        if (!tank_view.get<TankComponent>(e).alive) {
            continue;
        }
        const auto& tf = tank_view.get<wope::components::TransformComponent>(e);
        const wope::RectF r{tf.position.x, tf.position.y, kTankFootprint, kTankFootprint};
        if (wope::components::rects_overlap(box, r)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool is_rect_occupied_by_tank_or_spawn(entt::registry& registry,
                                                     const wope::RectF& box) {
    if (is_rect_occupied_by_tank(registry, box)) {
        return true;
    }
    constexpr wope::f32 kTankFootprint = static_cast<wope::f32>(kTankSize);
    auto sp_view = registry.view<SpawnEffectComponent, wope::components::TransformComponent>();
    for (auto e : sp_view) {
        const auto& tf = sp_view.get<wope::components::TransformComponent>(e);
        const wope::RectF r{tf.position.x, tf.position.y, kTankFootprint, kTankFootprint};
        if (wope::components::rects_overlap(box, r)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool would_tank_box_overlap_other_tank(entt::registry& registry, entt::entity self,
                                                     const wope::RectF& candidate_box) {
    auto tank_view = registry.view<TankComponent, wope::components::TransformComponent>();
    for (auto e : tank_view) {
        if (e == self || !tank_view.get<TankComponent>(e).alive) {
            continue;
        }
        const auto& tf = tank_view.get<wope::components::TransformComponent>(e);
        const wope::RectF other_box{tf.position.x + 1.0F, tf.position.y + 1.0F, 14.0F, 14.0F};
        if (wope::components::rects_overlap(candidate_box, other_box)) {
            return true;
        }
    }
    return false;
}

void spawn_random_powerup(entt::registry& registry, const TankUTextures& textures,
                          TankUStateComponent& state) {
    if (!registry.valid(state.tilemap_entity)) {
        return;
    }
    const auto& map = registry.get<wope::components::TilemapComponent>(state.tilemap_entity);

    wope::Vec2 chosen{96.0F, 96.0F};
    for (int attempt = 0; attempt < 24; ++attempt) {
        const wope::i32 tx = static_cast<wope::i32>(next_rng(state.rng_state) % (kGridSize - 1U));
        const wope::i32 ty = static_cast<wope::i32>(next_rng(state.rng_state) % (kGridSize - 3U));
        if (!map.is_tile_solid(tx, ty) && !map.is_tile_solid(tx + 1, ty) &&
            !map.is_tile_solid(tx, ty + 1) && !map.is_tile_solid(tx + 1, ty + 1)) {
            chosen = wope::Vec2{static_cast<wope::f32>(tx * 8), static_cast<wope::f32>(ty * 8)};
            break;
        }
    }

    const auto kind = static_cast<PowerUpKind>(next_rng(state.rng_state) %
                                               static_cast<wope::u32>(PowerUpKind::Count));
    const PowerUpComponent pu{
        .sim_id = alloc_sim_id(state),
        .kind = kind,
        .lifetime = 12.0F,
        .blink_timer = 0.0F,
    };
    (void)create_powerup_entity(registry, textures, pu, {chosen.x, chosen.y, 0.0F});
}

void trigger_game_over(TankUStateComponent& state) noexcept {
    if (state.phase != GamePhase::GameOver && state.phase != GamePhase::Victory) {
        state.phase = GamePhase::GameOver;
        state.phase_timer = 0.0F;
        state.game_over_y = static_cast<wope::f32>(kScreenHeight);
    }
}

void check_stage_clear(TankUStateComponent& state) noexcept {
    if (state.phase == GamePhase::Playing && state.enemies_alive == 0U &&
        state.enemies_remaining_to_spawn == 0U) {
        if (state.stage_index + 1U >= kStageCount) {
            state.phase = GamePhase::Victory;
        } else {
            state.phase = GamePhase::StageClear;
        }
        state.phase_timer = 2.2F;
    }
}

[[nodiscard]] bool is_safe_to_fire_from(Direction facing, const wope::Vec3& pos) noexcept {
    if (facing == Direction::Down && pos.x >= 76.0F && pos.x <= 120.0F) {
        return false;
    }
    if (facing == Direction::Right && pos.y >= 174.0F && pos.x <= 112.0F) {
        return false;
    }
    if (facing == Direction::Left && pos.y >= 174.0F && pos.x >= 86.0F) {
        return false;
    }
    return true;
}

[[nodiscard]] wope::PlayerInputFrame synthesize_autopilot_input(
    TankUStateComponent& state, PlayerTankComponent& player, const TankComponent& tank,
    const wope::Vec3& tf_pos, const std::vector<wope::Vec3>& sorted_enemies, wope::f32 dt) noexcept {
    player.ai_turn_timer -= dt;
    player.ai_fire_timer -= dt;

    Direction chosen = tank.facing;
    if (player.ai_turn_timer <= 0.0F) {
        bool steered_to_enemy = false;
        if (!sorted_enemies.empty() && (next_rng(state.rng_state) % 10U) < 7U) {
            wope::f32 best_dist_sq = 1.0e9F;
            wope::Vec3 target_pos{};
            for (const auto& epos : sorted_enemies) {
                const wope::f32 dx = epos.x - tf_pos.x;
                const wope::f32 dy = epos.y - tf_pos.y;
                const wope::f32 d2 = dx * dx + dy * dy;
                if (d2 < best_dist_sq) {
                    best_dist_sq = d2;
                    target_pos = epos;
                }
            }
            const wope::f32 dx = target_pos.x - tf_pos.x;
            const wope::f32 dy = target_pos.y - tf_pos.y;
            if (std::abs(dx) >= std::abs(dy)) {
                chosen = (dx >= 0.0F) ? Direction::Right : Direction::Left;
            } else {
                chosen = (dy >= 0.0F) ? Direction::Down : Direction::Up;
            }
            steered_to_enemy = true;
        }
        if (!steered_to_enemy) {
            chosen = static_cast<Direction>(next_rng(state.rng_state) % 4U);
        }
        player.ai_turn_timer =
            0.55F + static_cast<wope::f32>(next_rng(state.rng_state) % 10U) * 0.08F;
    }

    wope::PlayerInputFrame frame{};
    switch (chosen) {
        case Direction::Up:
            frame.move_y = -127;
            break;
        case Direction::Down:
            frame.move_y = 127;
            break;
        case Direction::Left:
            frame.move_x = -127;
            break;
        case Direction::Right:
            frame.move_x = 127;
            break;
    }

    if (player.ai_fire_timer <= 0.0F) {
        if (is_safe_to_fire_from(chosen, tf_pos)) {
            frame.buttons = static_cast<wope::u16>(frame.buttons | kInputBtnFire);
        }
        player.ai_fire_timer =
            0.40F + static_cast<wope::f32>(next_rng(state.rng_state) % 8U) * 0.08F;
    }
    return frame;
}

}  // namespace

wope::PlayerInputFrame sample_local_tu_input(const wope::Input& input, wope::u32 gamepad_slot,
                                             bool include_keyboard) noexcept {
    static const wope::InputActionMap kActionMap = []() {
        wope::InputActionMap map{};
        map.stick_deadzone = 0.25F;
        map.bind_action(wope::ActionBinding{
            .button_mask = kInputBtnFire,
            .primary_key = wope::KeyCode::Space,
            .secondary_key = wope::KeyCode::Z,
            .primary_gamepad = wope::GamepadButton::South,
            .secondary_gamepad = wope::GamepadButton::East,
        });
        return map;
    }();
    return kActionMap.sample(input, gamepad_slot, include_keyboard);
}

wope::u32 alloc_sim_id(TankUStateComponent& state) noexcept {
    if (state.next_sim_id == 0U) {
        state.next_sim_id = 1U;
    }
    return state.next_sim_id++;
}

void update_tank_sprite_rect(const TankComponent& tank,
                             wope::components::SpriteComponent& sprite) noexcept {
    const wope::u32 col = static_cast<wope::u32>(tank.facing) * 2U + (tank.anim_frame % 2U);
    const wope::u32 row = tank_sprite_row(tank);
    sprite.source_rect = wope::RectF{
        static_cast<wope::f32>(col * kTankSize),
        static_cast<wope::f32>(row * kTankSize),
        static_cast<wope::f32>(kTankSize),
        static_cast<wope::f32>(kTankSize),
    };
}

void update_bullet_sprite_rect(const BulletComponent& bullet,
                               wope::components::SpriteComponent& sprite) noexcept {
    sprite.source_rect = wope::RectF{
        static_cast<wope::f32>(static_cast<wope::u32>(bullet.dir) * kBulletSize),
        0.0F,
        static_cast<wope::f32>(kBulletSize),
        static_cast<wope::f32>(kBulletSize),
    };
}

void update_explosion_sprite_rect(const ExplosionComponent& exp,
                                  wope::components::SpriteComponent& sprite) noexcept {
    const wope::u32 total = exp.large ? 3U : 2U;
    const wope::u32 frame = std::min(total - 1U, exp.frame);
    sprite.source_rect = wope::RectF{
        static_cast<wope::f32>(frame * kExplosionSize),
        0.0F,
        static_cast<wope::f32>(kExplosionSize),
        static_cast<wope::f32>(kExplosionSize),
    };
}

void update_spawn_star_sprite_rect(const SpawnEffectComponent& sp,
                                   wope::components::SpriteComponent& sprite) noexcept {
    const wope::u32 frame = sp.frame % kSpawnStarSheetCols;
    sprite.source_rect = wope::RectF{
        static_cast<wope::f32>(frame * kTankSize),
        0.0F,
        static_cast<wope::f32>(kTankSize),
        static_cast<wope::f32>(kTankSize),
    };
}

void update_shield_sprite_rect(const ShieldRingComponent& ring,
                               wope::components::SpriteComponent& sprite) noexcept {
    const wope::u32 frame = ring.frame % kShieldSheetCols;
    sprite.source_rect = wope::RectF{
        static_cast<wope::f32>(frame * kTankSize),
        0.0F,
        static_cast<wope::f32>(kTankSize),
        static_cast<wope::f32>(kTankSize),
    };
}

void update_powerup_sprite_rect(const PowerUpComponent& pu,
                                wope::components::SpriteComponent& sprite) noexcept {
    sprite.source_rect = wope::RectF{
        static_cast<wope::f32>(static_cast<wope::u32>(pu.kind) * kTankSize),
        0.0F,
        static_cast<wope::f32>(kTankSize),
        static_cast<wope::f32>(kTankSize),
    };
    sprite.visible = (static_cast<int>(pu.blink_timer * 8.0F) % 2 == 0);
}

entt::entity create_tank_entity(entt::registry& registry, const TankUTextures& textures,
                                TankUStateComponent& state, const TankComponent& tank,
                                const wope::Vec3& pos, const PlayerTankComponent* player_opt,
                                const EnemyTankComponent* enemy_opt) {
    const auto entity = registry.create();
    TankComponent tc = tank;
    if (tc.is_player) {
        const wope::u32 p_idx = tc.player_index % kMaxPlayers;
        tc.player_index = p_idx;
        if (p_idx == 0U) {
            state.player_entity = entity;
        }
        state.player_entities[p_idx] = entity;
        registry.emplace<wope::components::TagComponent>(entity, "PlayerTank");
        PlayerTankComponent pt =
            player_opt != nullptr ? *player_opt : PlayerTankComponent{.player_index = p_idx};
        pt.player_index = p_idx;
        registry.emplace<PlayerTankComponent>(entity, pt);
    } else {
        registry.emplace<wope::components::TagComponent>(entity, "EnemyTank");
        const EnemyTankComponent ai = enemy_opt != nullptr ? *enemy_opt : EnemyTankComponent{};
        registry.emplace<EnemyTankComponent>(entity, ai);
    }

    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    registry.emplace<wope::components::VelocityComponent>(entity);
    registry.emplace<wope::components::WallColliderComponent>(
        entity, wope::components::WallColliderComponent{
                    .bounds = {.offset = {1.0F, 1.0F}, .size = {14.0F, 14.0F}},
                    .corner_nudge = false,
                    .active = true,
                });
    wope::components::SpriteComponent sprite{
        .texture = textures.tanks,
        .source_rect = {0.0F, 0.0F, static_cast<wope::f32>(kTankSize),
                        static_cast<wope::f32>(kTankSize)},
        .size = {static_cast<wope::f32>(kTankSize), static_cast<wope::f32>(kTankSize)},
        .sort_layer = 10,
    };
    update_tank_sprite_rect(tc, sprite);
    registry.emplace<wope::components::SpriteComponent>(entity, sprite);
    registry.emplace<TankComponent>(entity, tc);
    return entity;
}

entt::entity create_bullet_entity(entt::registry& registry, const TankUTextures& textures,
                                  const BulletComponent& bullet, const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    wope::components::SpriteComponent sprite{
        .texture = textures.bullets,
        .size = {static_cast<wope::f32>(kBulletSize), static_cast<wope::f32>(kBulletSize)},
        .sort_layer = 20,
    };
    update_bullet_sprite_rect(bullet, sprite);
    registry.emplace<wope::components::SpriteComponent>(entity, sprite);
    registry.emplace<BulletComponent>(entity, bullet);
    return entity;
}

entt::entity create_spawn_effect_entity(entt::registry& registry, const TankUTextures& textures,
                                        const SpawnEffectComponent& sp, const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    wope::components::SpriteComponent sprite{
        .texture = textures.spawn_stars,
        .size = {static_cast<wope::f32>(kTankSize), static_cast<wope::f32>(kTankSize)},
        .sort_layer = 20,
    };
    update_spawn_star_sprite_rect(sp, sprite);
    registry.emplace<wope::components::SpriteComponent>(entity, sprite);
    registry.emplace<SpawnEffectComponent>(entity, sp);
    return entity;
}

entt::entity create_powerup_entity(entt::registry& registry, const TankUTextures& textures,
                                   const PowerUpComponent& pu, const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    wope::components::SpriteComponent sprite{
        .texture = textures.powerups,
        .size = {static_cast<wope::f32>(kTankSize), static_cast<wope::f32>(kTankSize)},
        .sort_layer = 35,
    };
    update_powerup_sprite_rect(pu, sprite);
    registry.emplace<wope::components::SpriteComponent>(entity, sprite);
    registry.emplace<PowerUpComponent>(entity, pu);
    return entity;
}

entt::entity create_explosion_entity(entt::registry& registry, const TankUTextures& textures,
                                     const ExplosionComponent& exp, const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    wope::components::SpriteComponent sprite{
        .texture = textures.explosions,
        .size = {static_cast<wope::f32>(kExplosionSize), static_cast<wope::f32>(kExplosionSize)},
        .sort_layer = 40,
    };
    update_explosion_sprite_rect(exp, sprite);
    registry.emplace<wope::components::SpriteComponent>(entity, sprite);
    registry.emplace<ExplosionComponent>(entity, exp);
    return entity;
}

entt::entity create_shield_ring_entity(entt::registry& registry, const TankUTextures& textures,
                                       const ShieldRingComponent& ring, const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    wope::components::SpriteComponent sprite{
        .texture = textures.shields,
        .size = {static_cast<wope::f32>(kTankSize), static_cast<wope::f32>(kTankSize)},
        .sort_layer = 25,
    };
    update_shield_sprite_rect(ring, sprite);
    registry.emplace<wope::components::SpriteComponent>(entity, sprite);
    registry.emplace<ShieldRingComponent>(entity, ring);
    return entity;
}

SpawnAndEffectsSystem::SpawnAndEffectsSystem(const TankUTextures& textures,
                                             const std::vector<TankKind>& wave_queue)
    : textures_(textures), wave_queue_(wave_queue) {}

void SpawnAndEffectsSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = wope::ecs::find_singleton<TankUStateComponent>(registry);
    if (state == nullptr) {
        return;
    }

    // Explosions animate during Playing, StageClear, GameOver, and Victory.
    if (state->phase != GamePhase::Paused && state->phase != GamePhase::MultiplayerLobby) {
        wope::ecs::collect_sorted_entities<ExplosionComponent, wope::components::SpriteComponent>(
            registry, sorted_scratch_,
            [](entt::entity, const ExplosionComponent& exp,
               const wope::components::SpriteComponent&) noexcept { return exp.sim_id; });

        destroy_scratch_.clear();
        for (const auto& item : sorted_scratch_) {
            auto& exp = registry.get<ExplosionComponent>(item.entity);
            auto& sprite = registry.get<wope::components::SpriteComponent>(item.entity);
            exp.timer += dt;
            if (exp.timer >= exp.duration) {
                destroy_scratch_.push_back(item.entity);
                continue;
            }
            const wope::u32 total = exp.large ? 3U : 2U;
            exp.frame = std::min(
                total - 1U,
                static_cast<wope::u32>((exp.timer / exp.duration) * static_cast<wope::f32>(total)));
            update_explosion_sprite_rect(exp, sprite);
        }
        for (auto entity : destroy_scratch_) {
            if (registry.valid(entity)) {
                registry.destroy(entity);
            }
        }
    }

    // Shield rings follow their owner (looked up deterministically via player slot + sim_id).
    if (state->phase != GamePhase::Paused && state->phase != GamePhase::MultiplayerLobby) {
        wope::ecs::collect_sorted_entities<ShieldRingComponent,
                                           wope::components::TransformComponent,
                                           wope::components::SpriteComponent>(
            registry, sorted_scratch_,
            [](entt::entity, const ShieldRingComponent& ring,
               const wope::components::TransformComponent&,
               const wope::components::SpriteComponent&) noexcept { return ring.sim_id; });

        destroy_scratch_.clear();
        for (const auto& item : sorted_scratch_) {
            auto& ring = registry.get<ShieldRingComponent>(item.entity);
            const entt::entity owner_entity =
                state->player_entities[ring.owner_player_index % kMaxPlayers];
            if (owner_entity == entt::null || !registry.valid(owner_entity) ||
                !registry.all_of<TankComponent>(owner_entity)) {
                destroy_scratch_.push_back(item.entity);
                continue;
            }
            const auto& owner_tank = registry.get<TankComponent>(owner_entity);
            if (owner_tank.sim_id != ring.owner_sim_id || !owner_tank.alive ||
                owner_tank.shield_timer <= 0.0F) {
                destroy_scratch_.push_back(item.entity);
                continue;
            }
            const auto& owner_tf = registry.get<wope::components::TransformComponent>(owner_entity);
            auto& ring_tf = registry.get<wope::components::TransformComponent>(item.entity);
            auto& sprite = registry.get<wope::components::SpriteComponent>(item.entity);
            ring_tf.position = owner_tf.position;
            ring.anim_timer += dt;
            if (ring.anim_timer >= 0.06F) {
                ring.anim_timer = 0.0F;
                ring.frame = (ring.frame + 1U) % kShieldSheetCols;
                update_shield_sprite_rect(ring, sprite);
            }
        }
        for (auto entity : destroy_scratch_) {
            if (registry.valid(entity)) {
                registry.destroy(entity);
            }
        }
    }

    if (state->phase == GamePhase::StageIntro) {
        state->phase_timer -= dt;
        if (state->phase_timer <= 0.0F) {
            state->phase = GamePhase::Playing;
            state->phase_timer = 0.0F;
        }
        return;
    }

    if (state->phase == GamePhase::StageClear) {
        state->phase_timer -= dt;
        if (state->phase_timer <= 0.0F) {
            state->request_next_stage = true;
        }
        return;
    }

    if (state->phase == GamePhase::GameOver) {
        state->game_over_y = std::max(108.0F, state->game_over_y - 90.0F * dt);
        return;
    }

    if (state->phase != GamePhase::Playing) {
        return;
    }

    if (state->freeze_timer > 0.0F) {
        state->freeze_timer = std::max(0.0F, state->freeze_timer - dt);
    }
    if (state->shovel_timer > 0.0F) {
        state->shovel_timer -= dt;
        if (state->shovel_timer <= 0.0F) {
            state->shovel_timer = 0.0F;
            if (registry.valid(state->tilemap_entity)) {
                auto& map = registry.get<wope::components::TilemapComponent>(state->tilemap_entity);
                set_eagle_fortress_tiles(map, TileType::Brick);
            }
        }
    }

    // Advance active spawn star animations in canonical sim_id order.
    wope::ecs::collect_sorted_entities<SpawnEffectComponent, wope::components::TransformComponent,
                                       wope::components::SpriteComponent>(
        registry, sorted_scratch_,
        [](entt::entity, const SpawnEffectComponent& sp,
           const wope::components::TransformComponent&,
           const wope::components::SpriteComponent&) noexcept { return sp.sim_id; });

    // Defer materializing a tank while another tank occupies the spawn pad, up to a bounded cap
    // so an AFK or frozen occupant cannot permanently block respawns or wave completion.
    constexpr wope::f32 kMaxSpawnWaitExtra = 1.5F;
    destroy_scratch_.clear();
    for (const auto& item : sorted_scratch_) {
        auto& sp = registry.get<SpawnEffectComponent>(item.entity);
        const auto pos = registry.get<wope::components::TransformComponent>(item.entity).position;
        auto& sprite = registry.get<wope::components::SpriteComponent>(item.entity);
        sp.timer += dt;
        const wope::RectF pad_rect{pos.x, pos.y, static_cast<wope::f32>(kTankSize),
                                   static_cast<wope::f32>(kTankSize)};
        const bool ready = sp.timer >= sp.duration;
        const bool can_materialize =
            ready &&
            (!is_rect_occupied_by_tank(registry, pad_rect) ||
             sp.timer >= sp.duration + kMaxSpawnWaitExtra);
        if (can_materialize) {
            const SpawnEffectComponent sp_copy = sp;
            destroy_scratch_.push_back(item.entity);
            create_tank_from_spawn(registry, textures_, *state, sp_copy, pos);
        } else {
            sp.frame = static_cast<wope::u32>(sp.timer / 0.08F) % kSpawnStarSheetCols;
            update_spawn_star_sprite_rect(sp, sprite);
        }
    }
    for (auto entity : destroy_scratch_) {
        if (registry.valid(entity)) {
            registry.destroy(entity);
        }
    }

    // Periodically spawn next enemy from stage queue into the 3 top slots.
    if (state->enemies_alive < 4U && state->enemies_remaining_to_spawn > 0U) {
        state->spawn_timer -= dt;
        if (state->spawn_timer <= 0.0F) {
            static constexpr std::array<wope::Vec2, 3> kSpawnPads = {{
                {0.0F, 0.0F},
                {96.0F, 0.0F},
                {192.0F, 0.0F},
            }};
            const wope::Vec2 pad = kSpawnPads[state->next_spawn_slot % 3U];
            state->next_spawn_slot = (state->next_spawn_slot + 1U) % 3U;

            const wope::RectF pad_rect{pad.x, pad.y, static_cast<wope::f32>(kTankSize),
                                       static_cast<wope::f32>(kTankSize)};
            if (!is_rect_occupied_by_tank_or_spawn(registry, pad_rect)) {
                const wope::usize wave_idx = state->enemies_spawned_count;
                const TankKind kind =
                    (wave_idx < wave_queue_.size()) ? wave_queue_[wave_idx] : TankKind::Basic;
                const bool is_bonus = ((state->enemies_spawned_count + 1U) % 4U == 0U);

                const SpawnEffectComponent sp{
                    .sim_id = alloc_sim_id(*state),
                    .kind = kind,
                    .player_index = 0U,
                    .is_player = false,
                    .is_bonus = is_bonus,
                    .timer = 0.0F,
                    .duration = 0.70F,
                    .frame = 0U,
                };
                (void)create_spawn_effect_entity(registry, textures_, sp, {pad.x, pad.y, 0.0F});

                ++state->enemies_spawned_count;
                --state->enemies_remaining_to_spawn;
                ++state->enemies_alive;
                state->spawn_timer = 1.6F;
            } else {
                state->spawn_timer = 0.35F;
            }
        }
    }
}

PlayerTankSystem::PlayerTankSystem(const TankUTextures& textures) : textures_(textures) {}

void PlayerTankSystem::set_inputs(std::span<const wope::PlayerInputFrame> inputs) noexcept {
    inputs_ = inputs;
}

void PlayerTankSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = wope::ecs::find_singleton<TankUStateComponent>(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        inputs_ = {};
        return;
    }

    const wope::components::TilemapComponent* map =
        registry.valid(state->tilemap_entity)
            ? registry.try_get<wope::components::TilemapComponent>(state->tilemap_entity)
            : nullptr;

    // Collect enemy positions sorted by sim_id for deterministic autopilot targeting.
    wope::ecs::collect_sorted_entities<EnemyTankComponent, TankComponent,
                                       wope::components::TransformComponent>(
        registry, enemy_scratch_,
        [](entt::entity, const EnemyTankComponent&, const TankComponent& tank,
           const wope::components::TransformComponent&) noexcept { return tank.sim_id; });
    sorted_enemies_scratch_.clear();
    for (const auto& item : enemy_scratch_) {
        if (registry.get<TankComponent>(item.entity).alive) {
            sorted_enemies_scratch_.push_back(
                registry.get<wope::components::TransformComponent>(item.entity).position);
        }
    }

    // Iterate player tanks sorted strictly ascending by player_index.
    wope::ecs::collect_sorted_entities<PlayerTankComponent, TankComponent,
                                       wope::components::TransformComponent,
                                       wope::components::VelocityComponent,
                                       wope::components::SpriteComponent>(
        registry, player_scratch_,
        [](entt::entity, const PlayerTankComponent& pt, const TankComponent&,
           const wope::components::TransformComponent&, const wope::components::VelocityComponent&,
           const wope::components::SpriteComponent&) noexcept { return pt.player_index; });

    for (const auto& item : player_scratch_) {
        const auto entity = item.entity;
        auto& player = registry.get<PlayerTankComponent>(entity);
        auto& tank = registry.get<TankComponent>(entity);
        auto& tf = registry.get<wope::components::TransformComponent>(entity);
        auto& vel = registry.get<wope::components::VelocityComponent>(entity);
        auto& sprite = registry.get<wope::components::SpriteComponent>(entity);

        if (tank.fire_timer > 0.0F) {
            tank.fire_timer = std::max(0.0F, tank.fire_timer - dt);
        }
        if (tank.shield_timer > 0.0F) {
            tank.shield_timer = std::max(0.0F, tank.shield_timer - dt);
        }

        const wope::u32 p_idx = player.player_index % kMaxPlayers;
        wope::PlayerInputFrame frame{};
        if (state->player_autopilot[p_idx]) {
            frame = synthesize_autopilot_input(*state, player, tank, tf.position,
                                               sorted_enemies_scratch_, dt);
        } else if (p_idx < inputs_.size()) {
            frame = inputs_[p_idx];
        }

        const wope::Vec2 move_vec = frame.move_vec();
        const bool stick_vert = std::abs(move_vec.y) >= std::abs(move_vec.x);
        const bool up = stick_vert && move_vec.y < -0.05F;
        const bool down = stick_vert && move_vec.y > 0.05F;
        const bool left = !stick_vert && move_vec.x < -0.05F;
        const bool right = !stick_vert && move_vec.x > 0.05F;

        bool moving = false;
        Direction desired = tank.facing;
        if (up) {
            desired = Direction::Up;
            moving = true;
        } else if (down) {
            desired = Direction::Down;
            moving = true;
        } else if (left) {
            desired = Direction::Left;
            moving = true;
        } else if (right) {
            desired = Direction::Right;
            moving = true;
        }

        const bool on_ice =
            map != nullptr &&
            map->tile_at(static_cast<wope::i32>((tf.position.x + 8.0F) / 8.0F),
                         static_cast<wope::i32>((tf.position.y + 8.0F) / 8.0F)) ==
                static_cast<wope::u16>(TileType::Ice);

        if (moving) {
            if (desired != tank.facing) {
                // Subtle grid-rail snap on perpendicular axis when turning into 16px corridors,
                // skipped if snapping would push the tank into another alive tank.
                if (desired == Direction::Up || desired == Direction::Down) {
                    const wope::f32 snapped_x = std::round(tf.position.x / 8.0F) * 8.0F;
                    if (std::abs(snapped_x - tf.position.x) <= 4.0F) {
                        const wope::RectF snapped_box{snapped_x + 1.0F, tf.position.y + 1.0F, 14.0F,
                                                      14.0F};
                        if (!would_tank_box_overlap_other_tank(registry, entity, snapped_box)) {
                            tf.position.x = snapped_x;
                        }
                    }
                } else {
                    const wope::f32 snapped_y = std::round(tf.position.y / 8.0F) * 8.0F;
                    if (std::abs(snapped_y - tf.position.y) <= 4.0F) {
                        const wope::RectF snapped_box{tf.position.x + 1.0F, snapped_y + 1.0F, 14.0F,
                                                      14.0F};
                        if (!would_tank_box_overlap_other_tank(registry, entity, snapped_box)) {
                            tf.position.y = snapped_y;
                        }
                    }
                }
                tank.facing = desired;
            }

            const wope::Vec2 dir = direction_to_vec(tank.facing);
            vel.velocity = wope::Vec2{dir.x * tank.move_speed, dir.y * tank.move_speed};
            tank.ice_dir = tank.facing;
            tank.ice_slide_timer = on_ice ? 0.22F : 0.0F;

            tank.anim_timer += dt;
            if (tank.anim_timer >= 0.07F) {
                tank.anim_timer = 0.0F;
                tank.anim_frame ^= 1U;
            }
        } else if (on_ice && tank.ice_slide_timer > 0.0F) {
            tank.ice_slide_timer = std::max(0.0F, tank.ice_slide_timer - dt);
            const wope::Vec2 dir = direction_to_vec(tank.ice_dir);
            vel.velocity = wope::Vec2{dir.x * tank.move_speed * 0.7F,
                                      dir.y * tank.move_speed * 0.7F};
        } else {
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            tank.ice_slide_timer = 0.0F;
        }

        update_tank_sprite_rect(tank, sprite);

        if (frame.has_button(kInputBtnFire) && tank.fire_timer <= 0.0F &&
            player.active_bullets < player.max_bullets) {
            spawn_bullet_for_tank(registry, textures_, *state, tank, tf.position);
            ++player.active_bullets;
            tank.fire_timer = tank.fire_cooldown;
        }
    }

    inputs_ = {};
}

EnemyTankAISystem::EnemyTankAISystem(entt::registry& registry, wope::EventBus& events,
                                     const TankUTextures& textures)
    : registry_(registry), events_(events), textures_(textures) {
    events_.dispatcher().sink<wope::WallHitEvent>().connect<&EnemyTankAISystem::on_wall_hit>(this);
}

EnemyTankAISystem::~EnemyTankAISystem() {
    events_.dispatcher().sink<wope::WallHitEvent>().disconnect(this);
}

void EnemyTankAISystem::on_wall_hit(const wope::WallHitEvent& event) {
    if (!registry_.valid(event.entity) || !registry_.all_of<TankComponent>(event.entity)) {
        return;
    }
    if (auto* ai = registry_.try_get<EnemyTankComponent>(event.entity)) {
        ai->ai_turn_timer = 0.0F;
    } else if (auto* player = registry_.try_get<PlayerTankComponent>(event.entity)) {
        player->ai_turn_timer = 0.0F;
    }
}

void EnemyTankAISystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = wope::ecs::find_singleton<TankUStateComponent>(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    const bool frozen = state->freeze_timer > 0.0F;
    wope::ecs::collect_sorted_entities<EnemyTankComponent, TankComponent,
                                       wope::components::TransformComponent,
                                       wope::components::VelocityComponent,
                                       wope::components::SpriteComponent>(
        registry, enemy_scratch_,
        [](entt::entity, const EnemyTankComponent&, const TankComponent& tank,
           const wope::components::TransformComponent&, const wope::components::VelocityComponent&,
           const wope::components::SpriteComponent&) noexcept { return tank.sim_id; });

    for (const auto& item : enemy_scratch_) {
        const auto entity = item.entity;
        auto& ai = registry.get<EnemyTankComponent>(entity);
        auto& tank = registry.get<TankComponent>(entity);
        const auto& tf = registry.get<wope::components::TransformComponent>(entity);
        auto& vel = registry.get<wope::components::VelocityComponent>(entity);
        auto& sprite = registry.get<wope::components::SpriteComponent>(entity);

        if (tank.is_bonus) {
            tank.bonus_blink_timer += dt;
        }

        if (frozen) {
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            update_tank_sprite_rect(tank, sprite);
            continue;
        }

        if (tank.fire_timer > 0.0F) {
            tank.fire_timer = std::max(0.0F, tank.fire_timer - dt);
        }

        ai.ai_turn_timer -= dt;
        if (ai.ai_turn_timer <= 0.0F) {
            const wope::u32 roll = next_rng(state->rng_state) % 10U;
            if (roll < 4U) {
                tank.facing = Direction::Down;
            } else if (roll < 6U) {
                tank.facing = Direction::Left;
            } else if (roll < 8U) {
                tank.facing = Direction::Right;
            } else {
                tank.facing = (roll == 8U) ? Direction::Up : opposite_direction(tank.facing);
            }
            ai.ai_turn_timer =
                0.8F + static_cast<wope::f32>(next_rng(state->rng_state) % 14U) * 0.12F;
        }

        const wope::Vec2 dir = direction_to_vec(tank.facing);
        vel.velocity = wope::Vec2{dir.x * tank.move_speed, dir.y * tank.move_speed};

        tank.anim_timer += dt;
        if (tank.anim_timer >= 0.09F) {
            tank.anim_timer = 0.0F;
            tank.anim_frame ^= 1U;
        }
        update_tank_sprite_rect(tank, sprite);

        ai.ai_fire_timer -= dt;
        if (ai.ai_fire_timer <= 0.0F && tank.fire_timer <= 0.0F) {
            spawn_bullet_for_tank(registry, textures_, *state, tank, tf.position);
            tank.fire_timer = tank.fire_cooldown;
            ai.ai_fire_timer =
                0.7F + static_cast<wope::f32>(next_rng(state->rng_state) % 12U) * 0.12F;
        }
    }
}

void TankBlockingSystem::update(entt::registry& registry, wope::f32 dt) {
    const auto* state = wope::ecs::find_singleton<TankUStateComponent>(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    wope::ecs::collect_sorted_entities<TankComponent, wope::components::TransformComponent>(
        registry, tank_scratch_,
        [](entt::entity, const TankComponent& tc,
           const wope::components::TransformComponent&) noexcept { return tc.sim_id; });

    box_scratch_.clear();
    box_scratch_.reserve(tank_scratch_.size());
    wope::usize alive_count = 0U;
    for (wope::usize i = 0U; i < tank_scratch_.size(); ++i) {
        const entt::entity e = tank_scratch_[i].entity;
        if (!registry.get<TankComponent>(e).alive) {
            continue;
        }
        tank_scratch_[alive_count++] = tank_scratch_[i];
        const auto& tf = registry.get<wope::components::TransformComponent>(e);
        box_scratch_.push_back(wope::RectF{tf.position.x + 1.0F, tf.position.y + 1.0F, 14.0F, 14.0F});
    }
    tank_scratch_.resize(alive_count);
    swept_box_scratch_.assign(box_scratch_.begin(), box_scratch_.end());

    for (wope::usize i = 0U; i < tank_scratch_.size(); ++i) {
        const entt::entity mover_entity = tank_scratch_[i].entity;
        if (!registry.all_of<wope::components::VelocityComponent>(mover_entity)) {
            continue;
        }
        auto& vel = registry.get<wope::components::VelocityComponent>(mover_entity);
        if (vel.velocity.x == 0.0F && vel.velocity.y == 0.0F) {
            continue;
        }
        const auto& tf = registry.get<wope::components::TransformComponent>(mover_entity);
        const wope::RectF& current_box = box_scratch_[i];
        const wope::RectF candidate{
            tf.position.x + vel.velocity.x * dt + 1.0F,
            tf.position.y + vel.velocity.y * dt + 1.0F,
            14.0F,
            14.0F,
        };
        bool blocked = false;
        for (wope::usize j = 0U; j < tank_scratch_.size(); ++j) {
            if (j == i) {
                continue;
            }
            // Temporarily waive tank-vs-tank blocking between already-overlapping tanks
            // (e.g. when a tank spawns onto a parked/frozen occupant) so both can separate freely.
            if (wope::components::rects_overlap(current_box, box_scratch_[j])) {
                continue;
            }
            if (wope::components::rects_overlap(candidate, swept_box_scratch_[j])) {
                blocked = true;
                break;
            }
        }
        if (blocked) {
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            if (auto* enemy = registry.try_get<EnemyTankComponent>(mover_entity)) {
                enemy->ai_turn_timer = 0.0F;
            } else if (auto* player = registry.try_get<PlayerTankComponent>(mover_entity)) {
                player->ai_turn_timer = 0.0F;
            }
        } else {
            const wope::f32 min_x = std::min(current_box.x, candidate.x);
            const wope::f32 min_y = std::min(current_box.y, candidate.y);
            const wope::f32 max_x = std::max(current_box.x + current_box.w, candidate.x + candidate.w);
            const wope::f32 max_y = std::max(current_box.y + current_box.h, candidate.y + candidate.h);
            swept_box_scratch_[i] = wope::RectF{min_x, min_y, max_x - min_x, max_y - min_y};
        }
    }
}

BulletSystem::BulletSystem(const TankUTextures& textures) : textures_(textures) {}

void BulletSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = wope::ecs::find_singleton<TankUStateComponent>(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    wope::components::TilemapComponent* map =
        registry.valid(state->tilemap_entity)
            ? registry.try_get<wope::components::TilemapComponent>(state->tilemap_entity)
            : nullptr;

    // Collect bullets and tanks in canonical sim_id order for 100% determinism across peers.
    wope::ecs::collect_sorted_entities<BulletComponent, wope::components::TransformComponent>(
        registry, bullet_scratch_,
        [](entt::entity, const BulletComponent& b,
           const wope::components::TransformComponent&) noexcept { return b.sim_id; });

    wope::ecs::collect_sorted_entities<TankComponent, wope::components::TransformComponent>(
        registry, tank_scratch_,
        [](entt::entity, const TankComponent& tc,
           const wope::components::TransformComponent&) noexcept { return tc.sim_id; });

    // 1. Move bullets and resolve bounds / tilemap / Eagle collisions.
    for (const auto& item : bullet_scratch_) {
        const auto entity = item.entity;
        auto& b = registry.get<BulletComponent>(entity);
        if (!b.alive) {
            continue;
        }
        auto& tf = registry.get<wope::components::TransformComponent>(entity);
        const wope::Vec2 dvec = direction_to_vec(b.dir);
        tf.position.x += dvec.x * b.speed * dt;
        tf.position.y += dvec.y * b.speed * dt;

        const wope::f32 cx = tf.position.x + 2.0F;
        const wope::f32 cy = tf.position.y + 2.0F;
        if (cx < 0.0F || cy < 0.0F || cx >= static_cast<wope::f32>(kPlayfieldSize) ||
            cy >= static_cast<wope::f32>(kPlayfieldSize)) {
            b.alive = false;
            spawn_explosion(registry, textures_, *state,
                            {std::clamp(cx, 0.0F, static_cast<wope::f32>(kPlayfieldSize)),
                             std::clamp(cy, 0.0F, static_cast<wope::f32>(kPlayfieldSize))},
                            false);
            continue;
        }

        if (map != nullptr) {
            const wope::RectF brect{tf.position.x, tf.position.y, 4.0F, 4.0F};
            const wope::i32 min_tx = static_cast<wope::i32>(std::floor(brect.x / 8.0F));
            const wope::i32 max_tx = static_cast<wope::i32>(std::floor((brect.x + 3.99F) / 8.0F));
            const wope::i32 min_ty = static_cast<wope::i32>(std::floor(brect.y / 8.0F));
            const wope::i32 max_ty = static_cast<wope::i32>(std::floor((brect.y + 3.99F) / 8.0F));

            bool hit_tile = false;
            bool hit_eagle = false;
            for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
                for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
                    if (!map->in_bounds(tx, ty)) {
                        continue;
                    }
                    const TileType tt = static_cast<TileType>(map->tile_at(tx, ty));
                    if (tt == TileType::EagleBase) {
                        hit_eagle = true;
                        hit_tile = true;
                    } else if (tt == TileType::Brick || tt == TileType::Steel) {
                        hit_tile = true;
                        const bool can_break =
                            (tt == TileType::Brick) || (tt == TileType::Steel && b.steel_piercing);
                        if (can_break) {
                            const wope::usize idx =
                                static_cast<wope::usize>(ty) * map->width +
                                static_cast<wope::usize>(tx);
                            if (idx < map->tiles.size()) {
                                map->tiles[idx] = static_cast<wope::u16>(TileType::Empty);
                            }
                            // Classic 2-subtile wide blast along perpendicular axis.
                            const wope::i32 ntx =
                                (b.dir == Direction::Up || b.dir == Direction::Down)
                                    ? (tx ^ 1)
                                    : tx;
                            const wope::i32 nty =
                                (b.dir == Direction::Left || b.dir == Direction::Right)
                                    ? (ty ^ 1)
                                    : ty;
                            if (map->in_bounds(ntx, nty)) {
                                const TileType nt = static_cast<TileType>(map->tile_at(ntx, nty));
                                if ((nt == TileType::Brick) ||
                                    (nt == TileType::Steel && b.steel_piercing)) {
                                    const wope::usize nidx =
                                        static_cast<wope::usize>(nty) * map->width +
                                        static_cast<wope::usize>(ntx);
                                    if (nidx < map->tiles.size()) {
                                        map->tiles[nidx] = static_cast<wope::u16>(TileType::Empty);
                                    }
                                }
                            }
                        }
                    }
                }
            }

            if (hit_eagle && registry.valid(state->eagle_entity)) {
                auto& eagle = registry.get<EagleComponent>(state->eagle_entity);
                if (!eagle.destroyed) {
                    eagle.destroyed = true;
                    auto& esprite =
                        registry.get<wope::components::SpriteComponent>(state->eagle_entity);
                    esprite.source_rect.x = static_cast<wope::f32>(kTankSize);
                    spawn_explosion(registry, textures_, *state, {104.0F, 200.0F}, true);
                    trigger_game_over(*state);
                }
                b.alive = false;
                continue;
            }
            if (hit_tile) {
                b.alive = false;
                spawn_explosion(registry, textures_, *state, {cx, cy}, false);
                continue;
            }
        }
    }

    // 2. Bullet vs. opposing bullet cancellation.
    for (wope::usize i = 0U; i < bullet_scratch_.size(); ++i) {
        auto& bi = registry.get<BulletComponent>(bullet_scratch_[i].entity);
        if (!bi.alive) {
            continue;
        }
        const auto& tfi =
            registry.get<wope::components::TransformComponent>(bullet_scratch_[i].entity);
        const wope::RectF ri{tfi.position.x, tfi.position.y, 4.0F, 4.0F};

        for (wope::usize j = i + 1U; j < bullet_scratch_.size(); ++j) {
            auto& bj = registry.get<BulletComponent>(bullet_scratch_[j].entity);
            if (!bj.alive || bi.from_player == bj.from_player) {
                continue;
            }
            const auto& tfj =
                registry.get<wope::components::TransformComponent>(bullet_scratch_[j].entity);
            const wope::RectF rj{tfj.position.x, tfj.position.y, 4.0F, 4.0F};
            if (wope::components::rects_overlap(ri, rj)) {
                bi.alive = false;
                bj.alive = false;
                spawn_explosion(registry, textures_, *state,
                                {tfi.position.x + 2.0F, tfi.position.y + 2.0F}, false);
                break;
            }
        }
    }

    // 3. Bullet vs. opposing tank hits.
    for (const auto& bitem : bullet_scratch_) {
        auto& b = registry.get<BulletComponent>(bitem.entity);
        if (!b.alive) {
            continue;
        }
        const auto& btf = registry.get<wope::components::TransformComponent>(bitem.entity);
        const wope::RectF brect{btf.position.x, btf.position.y, 4.0F, 4.0F};

        for (const auto& titem : tank_scratch_) {
            auto& tank = registry.get<TankComponent>(titem.entity);
            if (!tank.alive || tank.is_player == b.from_player) {
                continue;
            }
            const auto& ttf = registry.get<wope::components::TransformComponent>(titem.entity);
            const wope::RectF trect{ttf.position.x + 1.0F, ttf.position.y + 1.0F, 14.0F, 14.0F};
            if (!wope::components::rects_overlap(brect, trect)) {
                continue;
            }

            b.alive = false;
            if (tank.shield_timer > 0.0F) {
                spawn_explosion(registry, textures_, *state,
                                {btf.position.x + 2.0F, btf.position.y + 2.0F}, false);
                break;
            }

            if (tank.is_bonus) {
                tank.is_bonus = false;
                spawn_random_powerup(registry, textures_, *state);
            }

            --tank.hp;
            if (tank.hp <= 0) {
                tank.alive = false;
                spawn_explosion(registry, textures_, *state,
                                {ttf.position.x + 8.0F, ttf.position.y + 8.0F}, true);
                if (tank.is_player) {
                    const wope::u32 p_idx = tank.player_index % kMaxPlayers;
                    --state->player_lives[p_idx];
                    wope::i32 total_lives = 0;
                    for (wope::u32 i = 0U; i < kMaxPlayers; ++i) {
                        if (state->player_joined[i]) {
                            total_lives += std::max(0, state->player_lives[i]);
                        }
                    }
                    state->lives = total_lives;
                    if (state->player_lives[p_idx] > 0) {
                        queue_player_spawn(registry, textures_, *state, p_idx);
                    } else if (total_lives <= 0) {
                        trigger_game_over(*state);
                    }
                } else {
                    if (const auto* enemy = registry.try_get<EnemyTankComponent>(titem.entity)) {
                        state->score += enemy->points;
                        if (b.from_player) {
                            const wope::u32 killer = b.owner_player_index % kMaxPlayers;
                            state->player_scores[killer] += enemy->points;
                            ++state->player_kills[killer];
                        }
                    }
                    ++state->stage_kills;
                    if (state->enemies_alive > 0U) {
                        --state->enemies_alive;
                    }
                    check_stage_clear(*state);
                }
            } else {
                spawn_explosion(registry, textures_, *state,
                                {btf.position.x + 2.0F, btf.position.y + 2.0F}, false);
            }
            break;
        }
    }

    // 4. Destroy dead bullets and tanks after all iteration completes.
    for (const auto& bitem : bullet_scratch_) {
        const auto& b = registry.get<BulletComponent>(bitem.entity);
        if (b.alive) {
            continue;
        }
        if (b.from_player) {
            const entt::entity owner_entity =
                state->player_entities[b.owner_player_index % kMaxPlayers];
            if (owner_entity != entt::null && registry.valid(owner_entity) &&
                registry.all_of<TankComponent, PlayerTankComponent>(owner_entity) &&
                registry.get<TankComponent>(owner_entity).sim_id == b.owner_sim_id) {
                auto& pt = registry.get<PlayerTankComponent>(owner_entity);
                if (pt.active_bullets > 0U) {
                    --pt.active_bullets;
                }
            }
        }
        registry.destroy(bitem.entity);
    }

    for (const auto& titem : tank_scratch_) {
        if (registry.get<TankComponent>(titem.entity).alive) {
            continue;
        }
        if (titem.entity == state->player_entity) {
            state->player_entity = entt::null;
        }
        for (auto& pe : state->player_entities) {
            if (pe == titem.entity) {
                pe = entt::null;
            }
        }
        registry.destroy(titem.entity);
    }
}

PowerUpSystem::PowerUpSystem(const TankUTextures& textures) : textures_(textures) {}

void PowerUpSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = wope::ecs::find_singleton<TankUStateComponent>(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    wope::ecs::collect_sorted_entities<PowerUpComponent, wope::components::TransformComponent,
                                       wope::components::SpriteComponent>(
        registry, pu_scratch_,
        [](entt::entity, const PowerUpComponent& pu, const wope::components::TransformComponent&,
           const wope::components::SpriteComponent&) noexcept { return pu.sim_id; });

    wope::ecs::collect_sorted_entities<PlayerTankComponent, TankComponent,
                                       wope::components::TransformComponent>(
        registry, player_scratch_,
        [](entt::entity, const PlayerTankComponent& pt, const TankComponent&,
           const wope::components::TransformComponent&) noexcept { return pt.player_index; });

    destroy_scratch_.clear();
    for (const auto& item : pu_scratch_) {
        const auto entity = item.entity;
        auto& pu = registry.get<PowerUpComponent>(entity);
        const auto& ptf = registry.get<wope::components::TransformComponent>(entity);
        auto& sprite = registry.get<wope::components::SpriteComponent>(entity);

        pu.lifetime -= dt;
        pu.blink_timer += dt;
        sprite.visible = (static_cast<int>(pu.blink_timer * 8.0F) % 2 == 0);
        if (pu.lifetime <= 0.0F) {
            destroy_scratch_.push_back(entity);
            continue;
        }

        entt::entity picker = entt::null;
        wope::Vec3 picker_pos{};
        const wope::RectF pu_rect{ptf.position.x, ptf.position.y, 16.0F, 16.0F};
        for (const auto& pitem : player_scratch_) {
            const auto& player_tf =
                registry.get<wope::components::TransformComponent>(pitem.entity);
            const wope::RectF pl_rect{player_tf.position.x, player_tf.position.y, 16.0F, 16.0F};
            if (wope::components::rects_overlap(pu_rect, pl_rect)) {
                picker = pitem.entity;
                picker_pos = player_tf.position;
                break;
            }
        }
        if (picker == entt::null) {
            continue;
        }

        const wope::u32 p_idx =
            registry.get<PlayerTankComponent>(picker).player_index % kMaxPlayers;
        state->score += 500U;
        state->player_scores[p_idx] += 500U;
        destroy_scratch_.push_back(entity);

        switch (pu.kind) {
            case PowerUpKind::Star: {
                auto& tank = registry.get<TankComponent>(picker);
                auto& pt = registry.get<PlayerTankComponent>(picker);
                if (tank.power_tier < 3U) {
                    ++tank.power_tier;
                }
                if (tank.power_tier >= 2U) {
                    pt.max_bullets = 2U;
                }
                break;
            }
            case PowerUpKind::Helmet: {
                auto& tank = registry.get<TankComponent>(picker);
                const bool needed_ring = tank.shield_timer <= 0.0F;
                tank.shield_timer = 8.0F;
                if (needed_ring) {
                    spawn_shield_ring(registry, textures_, *state, tank, picker_pos);
                }
                break;
            }
            case PowerUpKind::Shovel:
                if (registry.valid(state->tilemap_entity)) {
                    auto& map =
                        registry.get<wope::components::TilemapComponent>(state->tilemap_entity);
                    set_eagle_fortress_tiles(map, TileType::Steel);
                    state->shovel_timer = 12.0F;
                }
                break;
            case PowerUpKind::Clock:
                state->freeze_timer = 8.0F;
                break;
            case PowerUpKind::Grenade: {
                wope::ecs::collect_sorted_entities<EnemyTankComponent, TankComponent,
                                                   wope::components::TransformComponent>(
                    registry, enemy_scratch_,
                    [](entt::entity, const EnemyTankComponent&, const TankComponent& tank,
                       const wope::components::TransformComponent&) noexcept {
                        return tank.sim_id;
                    });
                for (const auto& eitem : enemy_scratch_) {
                    const auto ee = eitem.entity;
                    if (!registry.get<TankComponent>(ee).alive) {
                        continue;
                    }
                    const auto& etf = registry.get<wope::components::TransformComponent>(ee);
                    const auto& enemy = registry.get<EnemyTankComponent>(ee);
                    state->score += enemy.points;
                    state->player_scores[p_idx] += enemy.points;
                    ++state->stage_kills;
                    ++state->player_kills[p_idx];
                    if (state->enemies_alive > 0U) {
                        --state->enemies_alive;
                    }
                    spawn_explosion(registry, textures_, *state,
                                    {etf.position.x + 8.0F, etf.position.y + 8.0F}, true);
                    registry.destroy(ee);
                }
                check_stage_clear(*state);
                break;
            }
            case PowerUpKind::ExtraLife: {
                ++state->player_lives[p_idx];
                ++state->lives;
                break;
            }
            default:
                break;
        }
    }

    for (auto entity : destroy_scratch_) {
        if (registry.valid(entity)) {
            registry.destroy(entity);
        }
    }
}

}  // namespace tank_u
