#include "tu3d_systems.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <entt/entity/registry.hpp>

#include "tu3d_components.hpp"
#include "tu3d_stages.hpp"
#include "wope/core/events.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/tag.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/platform/input.hpp"
#include "wope/platform/input_frame.hpp"
#include "wope/renderer/anim3d.hpp"

namespace tank_u_3d {

namespace {

[[nodiscard]] TankU3DStateComponent* find_state(entt::registry& registry) {
    TankU3DStateComponent* found = nullptr;
    auto view = registry.view<TankU3DStateComponent>();
    for (auto entity : view) {
        if (found == nullptr) {
            found = &view.get<TankU3DStateComponent>(entity);
        }
    }
    return found;
}

[[nodiscard]] wope::u32 next_rng(wope::u32& state) noexcept {
    state = state * 1664525U + 1013904223U;
    return state;
}

void emit_event(const TankU3DStateComponent& state, std::vector<SimEvent>& out,
                const SimEvent& ev) {
    if (!state.suppress_side_effects) {
        out.push_back(ev);
    }
}

void spawn_explosion(entt::registry& registry, TankU3DStateComponent& state, wope::Vec2 center,
                     bool large) {
    const wope::f32 half = static_cast<wope::f32>(kExplosionSize) * 0.5F;
    const ExplosionComponent exp{
        .sim_id = alloc_sim_id(state),
        .large = large,
        .timer = 0.0F,
        .duration = large ? 0.38F : 0.22F,
        .frame = 0U,
    };
    (void)create_explosion_entity(registry, exp, {center.x - half, center.y - half, 0.0F});
}

void spawn_shield_ring(entt::registry& registry, TankU3DStateComponent& state,
                       const TankComponent& owner_tank, const wope::Vec3& pos) {
    const ShieldRingComponent ring{
        .sim_id = alloc_sim_id(state),
        .owner_sim_id = owner_tank.sim_id,
        .owner_player_index = owner_tank.player_index % kMaxPlayers,
        .anim_timer = 0.0F,
        .frame = 0U,
    };
    (void)create_shield_ring_entity(registry, ring, pos);
}

void spawn_bullet_for_tank(entt::registry& registry, TankU3DStateComponent& state,
                           TankComponent& tank, const wope::Vec3& tank_pos,
                           std::vector<SimEvent>& sim_events) {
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

    tank.recoil_timer = 0.14F;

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
    (void)create_bullet_entity(registry, bullet, {bx, by, 0.0F});

    emit_event(state, sim_events,
               SimEvent{
                   .kind = SimEventKind::TankFired,
                   .sim_pos = {bx + 2.0F, by + 2.0F},
                   .dir = tank.facing,
                   .tank_sim_id = tank.sim_id,
                   .value = tank.power_tier,
                   .is_player = tank.is_player,
               });
}

void queue_player_spawn(entt::registry& registry, TankU3DStateComponent& state,
                        wope::u32 player_index) {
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
    (void)create_spawn_effect_entity(registry, sp, {pad.x, pad.y, 0.0F});
}

void create_tank_from_spawn(entt::registry& registry, TankU3DStateComponent& state,
                            const SpawnEffectComponent& sp, const wope::Vec3& pos) {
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
        (void)create_tank_entity(registry, state, tc, pos, &pt, nullptr);
        spawn_shield_ring(registry, state, tc, pos);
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
        (void)create_tank_entity(registry, state, tc, pos, nullptr, &ai);
    }
}

[[nodiscard]] bool is_rect_occupied_by_tank_or_spawn(entt::registry& registry,
                                                     const wope::RectF& box) {
    auto tank_view = registry.view<TankComponent, wope::components::TransformComponent>();
    for (auto e : tank_view) {
        const auto& tf = tank_view.get<wope::components::TransformComponent>(e);
        const wope::RectF r{tf.position.x, tf.position.y, 16.0F, 16.0F};
        if (wope::components::rects_overlap(box, r)) {
            return true;
        }
    }
    auto sp_view = registry.view<SpawnEffectComponent, wope::components::TransformComponent>();
    for (auto e : sp_view) {
        const auto& tf = sp_view.get<wope::components::TransformComponent>(e);
        const wope::RectF r{tf.position.x, tf.position.y, 16.0F, 16.0F};
        if (wope::components::rects_overlap(box, r)) {
            return true;
        }
    }
    return false;
}

void spawn_random_powerup(entt::registry& registry, TankU3DStateComponent& state,
                          std::vector<SimEvent>& sim_events) {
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
    (void)create_powerup_entity(registry, pu, {chosen.x, chosen.y, 0.0F});
    emit_event(state, sim_events,
               SimEvent{
                   .kind = SimEventKind::PowerUpSpawned,
                   .sim_pos = {chosen.x + 8.0F, chosen.y + 8.0F},
                   .value = static_cast<wope::u32>(kind),
               });
}

void trigger_game_over(TankU3DStateComponent& state, std::vector<SimEvent>& sim_events) noexcept {
    if (state.phase != GamePhase::GameOver && state.phase != GamePhase::Victory) {
        state.phase = GamePhase::GameOver;
        state.phase_timer = 0.0F;
        state.game_over_y = static_cast<wope::f32>(kScreenHeight);
        emit_event(state, sim_events, SimEvent{.kind = SimEventKind::GameOver});
    }
}

void check_stage_clear(TankU3DStateComponent& state, std::vector<SimEvent>& sim_events) noexcept {
    const bool giant_remaining = state.giant.active && (state.giant.alive || state.giant.dying);
    if (state.phase == GamePhase::Playing && state.enemies_alive == 0U &&
        state.enemies_remaining_to_spawn == 0U && !giant_remaining) {
        if (state.stage_index + 1U >= kStageCount) {
            state.phase = GamePhase::Victory;
            emit_event(state, sim_events, SimEvent{.kind = SimEventKind::Victory});
        } else {
            state.phase = GamePhase::StageClear;
            emit_event(state, sim_events, SimEvent{.kind = SimEventKind::StageClear});
        }
        state.phase_timer = 2.2F;
    }
}

struct SortedEntity {
    wope::u32 key{0U};
    entt::entity entity{entt::null};
};

void sort_by_key(std::vector<SortedEntity>& items) {
    std::sort(items.begin(), items.end(), [](const SortedEntity& a, const SortedEntity& b) {
        return a.key < b.key;
    });
}

[[nodiscard]] wope::f32 wrap_angle_rad(wope::f32 a) noexcept {
    while (a > wope::kPi) {
        a -= wope::kTwoPi;
    }
    while (a < -wope::kPi) {
        a += wope::kTwoPi;
    }
    return a;
}

[[nodiscard]] wope::Vec2 safe_normalize_2d(wope::Vec2 v, wope::Vec2 fallback = {0.0F, 1.0F}) noexcept {
    const wope::f32 len_sq = v.x * v.x + v.y * v.y;
    if (len_sq > 1.0e-5F) {
        const wope::f32 inv = 1.0F / std::sqrt(len_sq);
        return {v.x * inv, v.y * inv};
    }
    return fallback;
}

void destroy_player_tank(entt::registry& registry, TankU3DStateComponent& state,
                         entt::entity entity, TankComponent& tank, wope::Vec2 center,
                         std::vector<SimEvent>& sim_events) {
    if (!tank.alive || !tank.is_player) {
        return;
    }
    tank.alive = false;
    tank.hp = 0;
    spawn_explosion(registry, state, center, true);
    emit_event(state, sim_events,
               SimEvent{.kind = SimEventKind::TankDestroyed,
                        .sim_pos = center,
                        .tank_sim_id = tank.sim_id,
                        .is_player = true});

    const wope::u32 p_idx = tank.player_index % kMaxPlayers;
    --state.player_lives[p_idx];
    wope::i32 total_lives = 0;
    for (wope::u32 i = 0U; i < kMaxPlayers; ++i) {
        if (state.player_joined[i]) {
            total_lives += std::max(0, state.player_lives[i]);
        }
    }
    state.lives = total_lives;
    if (state.player_lives[p_idx] > 0) {
        queue_player_spawn(registry, state, p_idx);
    } else if (total_lives <= 0) {
        trigger_game_over(state, sim_events);
    }

    if (entity == state.player_entity) {
        state.player_entity = entt::null;
    }
    for (auto& pe : state.player_entities) {
        if (pe == entity) {
            pe = entt::null;
        }
    }
}

void kill_giant_enemy(entt::registry& registry, TankU3DStateComponent& state,
                      wope::u32 killer_player_idx, bool award_to_player,
                      std::vector<SimEvent>& sim_events) {
    auto& giant = state.giant;
    if (!giant.active || !giant.alive) {
        return;
    }
    giant.hp = 0;
    giant.alive = false;
    giant.dying = true;
    giant.death_timer = 1.60F;
    giant.sim_vel = {0.0F, 0.0F};
    giant.gait_speed = 0.0F;

    constexpr wope::u32 kBossBonus = 3000U;
    state.score += kBossBonus;
    ++state.stage_kills;
    if (award_to_player) {
        const wope::u32 p_idx = killer_player_idx % kMaxPlayers;
        state.player_scores[p_idx] += kBossBonus;
        ++state.player_kills[p_idx];
    }

    spawn_explosion(registry, state, giant.sim_pos, true);
    spawn_explosion(registry, state, giant.sim_pos + wope::Vec2{-8.0F, -6.0F}, true);
    spawn_explosion(registry, state, giant.sim_pos + wope::Vec2{8.0F, 6.0F}, true);
    emit_event(state, sim_events,
               SimEvent{.kind = SimEventKind::GiantDestroyed,
                        .sim_pos = giant.sim_pos,
                        .tank_sim_id = giant.sim_id,
                        .hit_dir = {0.0F, 1.0F}});

    // Defeating the Colossus triggers a clearing shockwave over remaining escort wave tanks.
    state.enemies_remaining_to_spawn = 0U;
    std::vector<SortedEntity> enemies{};
    auto eview = registry.view<EnemyTankComponent, TankComponent,
                               wope::components::TransformComponent>();
    for (auto ee : eview) {
        if (eview.get<TankComponent>(ee).alive) {
            enemies.push_back(SortedEntity{
                .key = eview.get<TankComponent>(ee).sim_id,
                .entity = ee,
            });
        }
    }
    sort_by_key(enemies);
    for (const auto& item : enemies) {
        const auto ee = item.entity;
        const auto& etf = registry.get<wope::components::TransformComponent>(ee);
        const wope::Vec2 ec{etf.position.x + 8.0F, etf.position.y + 8.0F};
        spawn_explosion(registry, state, ec, true);
        emit_event(state, sim_events,
                   SimEvent{.kind = SimEventKind::TankDestroyed, .sim_pos = ec});
        if (state.enemies_alive > 0U) {
            --state.enemies_alive;
        }
        registry.destroy(ee);
    }
    // Also clear pending enemy spawn stars so Stage 4 clears cleanly once the collapse finishes.
    std::vector<entt::entity> enemy_spawns{};
    auto sp_view = registry.view<SpawnEffectComponent>();
    for (auto se : sp_view) {
        if (!sp_view.get<SpawnEffectComponent>(se).is_player) {
            enemy_spawns.push_back(se);
        }
    }
    for (auto se : enemy_spawns) {
        if (registry.valid(se)) {
            if (state.enemies_alive > 0U) {
                --state.enemies_alive;
            }
            registry.destroy(se);
        }
    }
}

void damage_giant_enemy(entt::registry& registry, TankU3DStateComponent& state, wope::i32 damage,
                        wope::f32 stagger_sec, wope::Vec2 hit_pos, wope::Vec2 hit_dir,
                        wope::u32 attacker_player_idx, bool from_player,
                        std::vector<SimEvent>& sim_events) {
    auto& giant = state.giant;
    if (!giant.active || !giant.alive || giant.dying || damage <= 0) {
        return;
    }
    giant.hp = std::max(0, giant.hp - damage);
    giant.hit_flash_timer = 0.16F;
    giant.stagger_timer = std::max(giant.stagger_timer, stagger_sec);

    if (from_player) {
        const wope::u32 p_idx = attacker_player_idx % kMaxPlayers;
        state.score += 50U;
        state.player_scores[p_idx] += 50U;
    }

    spawn_explosion(registry, state, hit_pos, damage >= 3);
    emit_event(state, sim_events,
               SimEvent{.kind = SimEventKind::GiantHit,
                        .sim_pos = hit_pos,
                        .tank_sim_id = giant.sim_id,
                        .value = static_cast<wope::u32>(damage),
                        .is_player = from_player,
                        .hit_dir = safe_normalize_2d(hit_dir)});

    if (giant.hp <= 0) {
        kill_giant_enemy(registry, state, attacker_player_idx, from_player, sim_events);
    }
}

void detonate_barrel_chain(entt::registry& registry, TankU3DStateComponent& state,
                           wope::usize initial_prop_idx, wope::u32 attacker_player_idx,
                           bool from_player, std::vector<SimEvent>& sim_events) {
    constexpr wope::f32 kBlastRadius = 30.0F;
    constexpr wope::f32 kBlastRadiusSq = kBlastRadius * kBlastRadius;

    std::vector<wope::usize> blast_queue{};
    blast_queue.push_back(initial_prop_idx);

    wope::components::TilemapComponent* map =
        registry.valid(state.tilemap_entity)
            ? registry.try_get<wope::components::TilemapComponent>(state.tilemap_entity)
            : nullptr;

    for (wope::usize qi = 0U; qi < blast_queue.size(); ++qi) {
        const wope::usize bidx = blast_queue[qi];
        if (bidx >= state.props.size()) {
            continue;
        }
        const wope::Vec2 origin = state.props[bidx].sim_pos;
        const wope::u32 barrel_sim_id = state.props[bidx].sim_id;

        spawn_explosion(registry, state, origin, true);
        emit_event(state, sim_events,
                   SimEvent{.kind = SimEventKind::BarrelExplosion,
                            .sim_pos = origin,
                            .tank_sim_id = barrel_sim_id,
                            .is_player = from_player});

        // 1. Shatter nearby Brick tiles within blast radius (never breaks Steel or EagleBase).
        if (map != nullptr) {
            const wope::i32 min_tx = std::max<wope::i32>(
                0, static_cast<wope::i32>(std::floor((origin.x - kBlastRadius) / 8.0F)));
            const wope::i32 max_tx = std::min<wope::i32>(
                static_cast<wope::i32>(kGridSize) - 1,
                static_cast<wope::i32>(std::floor((origin.x + kBlastRadius) / 8.0F)));
            const wope::i32 min_ty = std::max<wope::i32>(
                0, static_cast<wope::i32>(std::floor((origin.y - kBlastRadius) / 8.0F)));
            const wope::i32 max_ty = std::min<wope::i32>(
                static_cast<wope::i32>(kGridSize) - 1,
                static_cast<wope::i32>(std::floor((origin.y + kBlastRadius) / 8.0F)));
            for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
                for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
                    const TileType tt = static_cast<TileType>(map->tile_at(tx, ty));
                    if (tt != TileType::Brick) {
                        continue;
                    }
                    const wope::Vec2 tcenter{
                        static_cast<wope::f32>(tx * 8) + 4.0F,
                        static_cast<wope::f32>(ty * 8) + 4.0F,
                    };
                    const wope::Vec2 d{tcenter.x - origin.x, tcenter.y - origin.y};
                    if (d.x * d.x + d.y * d.y <= kBlastRadiusSq) {
                        const wope::usize idx =
                            static_cast<wope::usize>(ty) * map->width +
                            static_cast<wope::usize>(tx);
                        if (idx < map->tiles.size()) {
                            map->tiles[idx] = static_cast<wope::u16>(TileType::Empty);
                            ++state.map_revision;
                            emit_event(state, sim_events,
                                       SimEvent{.kind = SimEventKind::BrickDestroyed,
                                                .sim_pos = tcenter,
                                                .hit_dir = safe_normalize_2d(d)});
                        }
                    }
                }
            }
        }

        // 2. Chain-detonate adjacent barrels and shatter nearby destructible props.
        for (wope::usize pi = 0U; pi < state.props.size(); ++pi) {
            auto& other = state.props[pi];
            if (!other.alive) {
                continue;
            }
            const wope::Vec2 d{other.sim_pos.x - origin.x, other.sim_pos.y - origin.y};
            const wope::f32 reach = kBlastRadius + other.half_size;
            if (d.x * d.x + d.y * d.y > reach * reach) {
                continue;
            }
            const wope::Vec2 blast_dir = safe_normalize_2d(d);
            other.hp -= 2;
            other.hit_flash_timer = 0.14F;
            if (other.hp <= 0) {
                other.hp = 0;
                other.alive = false;
                if (from_player) {
                    const wope::u32 pts = (other.kind == PropKind::WatchTower) ? 150U : 50U;
                    const wope::u32 p_idx = attacker_player_idx % kMaxPlayers;
                    state.score += pts;
                    state.player_scores[p_idx] += pts;
                }
                emit_event(state, sim_events,
                           SimEvent{.kind = SimEventKind::PropDestroyed,
                                    .sim_pos = other.sim_pos,
                                    .tank_sim_id = other.sim_id,
                                    .value = static_cast<wope::u32>(other.kind),
                                    .is_player = from_player,
                                    .hit_dir = blast_dir});
                if (other.kind == PropKind::ExplosiveBarrel) {
                    blast_queue.push_back(pi);
                } else {
                    spawn_explosion(registry, state, other.sim_pos,
                                    other.kind == PropKind::WatchTower);
                }
            } else {
                emit_event(state, sim_events,
                           SimEvent{.kind = SimEventKind::PropHit,
                                    .sim_pos = other.sim_pos,
                                    .tank_sim_id = other.sim_id,
                                    .value = static_cast<wope::u32>(other.kind),
                                    .hit_dir = blast_dir});
            }
        }

        // 3. Damage nearby enemy tanks within blast radius.
        std::vector<SortedEntity> enemies{};
        auto eview = registry.view<EnemyTankComponent, TankComponent,
                                   wope::components::TransformComponent>();
        for (auto ee : eview) {
            if (eview.get<TankComponent>(ee).alive) {
                enemies.push_back(SortedEntity{
                    .key = eview.get<TankComponent>(ee).sim_id,
                    .entity = ee,
                });
            }
        }
        sort_by_key(enemies);
        for (const auto& eitem : enemies) {
            const auto ee = eitem.entity;
            auto& etank = registry.get<TankComponent>(ee);
            const auto& etf = registry.get<wope::components::TransformComponent>(ee);
            const wope::Vec2 ec{etf.position.x + 8.0F, etf.position.y + 8.0F};
            const wope::Vec2 d{ec.x - origin.x, ec.y - origin.y};
            const wope::f32 reach = kBlastRadius + 8.0F;
            if (d.x * d.x + d.y * d.y > reach * reach) {
                continue;
            }
            etank.hp -= 2;
            if (etank.hp <= 0) {
                etank.alive = false;
                if (etank.is_bonus) {
                    etank.is_bonus = false;
                    spawn_random_powerup(registry, state, sim_events);
                }
                const auto& enemy = registry.get<EnemyTankComponent>(ee);
                state.score += enemy.points;
                if (from_player) {
                    const wope::u32 killer = attacker_player_idx % kMaxPlayers;
                    state.player_scores[killer] += enemy.points;
                    ++state.player_kills[killer];
                }
                ++state.stage_kills;
                if (state.enemies_alive > 0U) {
                    --state.enemies_alive;
                }
                spawn_explosion(registry, state, ec, true);
                emit_event(state, sim_events,
                           SimEvent{.kind = SimEventKind::TankDestroyed,
                                    .sim_pos = ec,
                                    .tank_sim_id = etank.sim_id});
                registry.destroy(ee);
                check_stage_clear(state, sim_events);
            } else {
                emit_event(state, sim_events,
                           SimEvent{.kind = SimEventKind::TankHit,
                                    .sim_pos = ec,
                                    .tank_sim_id = etank.sim_id});
            }
        }

        // 4. Big bonus damage + heavy stagger to Giant Enemy if caught in the blast!
        if (state.giant.active && state.giant.alive && !state.giant.dying) {
            const wope::Vec2 d{state.giant.sim_pos.x - origin.x, state.giant.sim_pos.y - origin.y};
            const wope::f32 reach = kBlastRadius + state.giant.radius + 4.0F;
            if (d.x * d.x + d.y * d.y <= reach * reach) {
                damage_giant_enemy(registry, state, 4, 0.85F, state.giant.sim_pos,
                                   safe_normalize_2d(d), attacker_player_idx, from_player,
                                   sim_events);
            }
        }
    }
}

void damage_prop(entt::registry& registry, TankU3DStateComponent& state, wope::usize prop_idx,
                 wope::i32 damage, wope::Vec2 hit_dir, wope::u32 attacker_player_idx,
                 bool from_player, std::vector<SimEvent>& sim_events) {
    if (prop_idx >= state.props.size()) {
        return;
    }
    auto& prop = state.props[prop_idx];
    if (!prop.alive || damage <= 0) {
        return;
    }

    const wope::Vec2 norm_dir = safe_normalize_2d(hit_dir);
    prop.hp -= damage;
    prop.hit_flash_timer = 0.14F;

    if (prop.hp > 0) {
        spawn_explosion(registry, state, prop.sim_pos, false);
        emit_event(state, sim_events,
                   SimEvent{.kind = SimEventKind::PropHit,
                            .sim_pos = prop.sim_pos,
                            .tank_sim_id = prop.sim_id,
                            .value = static_cast<wope::u32>(prop.kind),
                            .is_player = from_player,
                            .hit_dir = norm_dir});
        return;
    }

    prop.hp = 0;
    prop.alive = false;
    if (from_player) {
        const wope::u32 pts = (prop.kind == PropKind::WatchTower) ? 150U : 50U;
        const wope::u32 p_idx = attacker_player_idx % kMaxPlayers;
        state.score += pts;
        state.player_scores[p_idx] += pts;
    }

    emit_event(state, sim_events,
               SimEvent{.kind = SimEventKind::PropDestroyed,
                        .sim_pos = prop.sim_pos,
                        .tank_sim_id = prop.sim_id,
                        .value = static_cast<wope::u32>(prop.kind),
                        .is_player = from_player,
                        .hit_dir = norm_dir});

    if (prop.kind == PropKind::ExplosiveBarrel) {
        detonate_barrel_chain(registry, state, prop_idx, attacker_player_idx, from_player,
                              sim_events);
    } else {
        spawn_explosion(registry, state, prop.sim_pos, prop.kind == PropKind::WatchTower);
    }
}

[[nodiscard]] bool is_giant_pos_blocked(const wope::components::TilemapComponent* map,
                                        wope::Vec2 pos, wope::f32 radius) noexcept {
    const wope::f32 max_c = static_cast<wope::f32>(kPlayfieldSize) - radius;
    if (pos.x < radius || pos.y < radius || pos.x > max_c || pos.y > max_c) {
        return true;
    }
    if (map == nullptr) {
        return false;
    }
    // Use slightly inset body radius for steel/water so Giant glides smoothly through corridors.
    const wope::f32 r = radius * 0.82F;
    const wope::i32 min_tx =
        std::max<wope::i32>(0, static_cast<wope::i32>(std::floor((pos.x - r) / 8.0F)));
    const wope::i32 max_tx = std::min<wope::i32>(
        static_cast<wope::i32>(kGridSize) - 1,
        static_cast<wope::i32>(std::floor((pos.x + r) / 8.0F)));
    const wope::i32 min_ty =
        std::max<wope::i32>(0, static_cast<wope::i32>(std::floor((pos.y - r) / 8.0F)));
    const wope::i32 max_ty = std::min<wope::i32>(
        static_cast<wope::i32>(kGridSize) - 1,
        static_cast<wope::i32>(std::floor((pos.y + r) / 8.0F)));

    for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
        for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
            const TileType tt = static_cast<TileType>(map->tile_at(tx, ty));
            if (tt == TileType::Steel || tt == TileType::Water || tt == TileType::EagleBase) {
                return true;
            }
        }
    }
    return false;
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
    TankU3DStateComponent& state, PlayerTankComponent& player, const TankComponent& tank,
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

wope::PlayerInputFrame sample_local_tu3d_input(const wope::Input& input, wope::u32 gamepad_slot,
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

wope::u32 alloc_sim_id(TankU3DStateComponent& state) noexcept {
    if (state.next_sim_id == 0U) {
        state.next_sim_id = 1U;
    }
    return state.next_sim_id++;
}

entt::entity create_tank_entity(entt::registry& registry, TankU3DStateComponent& state,
                                const TankComponent& tank, const wope::Vec3& pos,
                                const PlayerTankComponent* player_opt,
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
    registry.emplace<TankComponent>(entity, tc);
    return entity;
}

entt::entity create_bullet_entity(entt::registry& registry, const BulletComponent& bullet,
                                  const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    registry.emplace<BulletComponent>(entity, bullet);
    return entity;
}

entt::entity create_spawn_effect_entity(entt::registry& registry, const SpawnEffectComponent& sp,
                                        const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    registry.emplace<SpawnEffectComponent>(entity, sp);
    return entity;
}

entt::entity create_powerup_entity(entt::registry& registry, const PowerUpComponent& pu,
                                   const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    registry.emplace<PowerUpComponent>(entity, pu);
    return entity;
}

entt::entity create_explosion_entity(entt::registry& registry, const ExplosionComponent& exp,
                                     const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    registry.emplace<ExplosionComponent>(entity, exp);
    return entity;
}

entt::entity create_shield_ring_entity(entt::registry& registry, const ShieldRingComponent& ring,
                                       const wope::Vec3& pos) {
    const auto entity = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        entity, wope::components::TransformComponent{.position = pos});
    registry.emplace<ShieldRingComponent>(entity, ring);
    return entity;
}

DestructibleProp make_destructible_prop(TankU3DStateComponent& state, PropKind kind,
                                        wope::Vec2 sim_pos) noexcept {
    DestructibleProp prop{};
    prop.sim_id = alloc_sim_id(state);
    prop.kind = kind;
    prop.sim_pos = sim_pos;
    prop.alive = true;
    prop.hit_flash_timer = 0.0F;
    switch (kind) {
        case PropKind::ExplosiveBarrel:
            prop.hp = 1;
            prop.max_hp = 1;
            prop.half_size = 4.2F;
            break;
        case PropKind::SupplyCrate:
            prop.hp = 1;
            prop.max_hp = 1;
            prop.half_size = 4.6F;
            break;
        case PropKind::SandbagBarricade:
            prop.hp = 2;
            prop.max_hp = 2;
            prop.half_size = 5.0F;
            break;
        case PropKind::WatchTower:
            prop.hp = 3;
            prop.max_hp = 3;
            prop.half_size = 5.6F;
            break;
        default:
            prop.hp = 1;
            prop.max_hp = 1;
            prop.half_size = 4.6F;
            break;
    }
    return prop;
}

GiantEnemyState make_giant_enemy(TankU3DStateComponent& state) noexcept {
    GiantEnemyState giant{};
    giant.active = true;
    giant.alive = true;
    giant.dying = false;
    giant.sim_id = alloc_sim_id(state);
    giant.sim_pos = {104.0F, 34.0F};
    giant.sim_vel = {0.0F, 0.0F};
    giant.yaw_rad = wope::kPi;
    giant.radius = 11.0F;
    giant.move_speed = 48.0F;
    giant.hp = 28;
    giant.max_hp = 28;
    giant.last_progress_pos = giant.sim_pos;
    giant.steer_bias = 1;
    return giant;
}

SpawnAndEffectsSystem::SpawnAndEffectsSystem(const std::vector<TankKind>& wave_queue,
                                             std::vector<SimEvent>& sim_events)
    : wave_queue_(wave_queue), sim_events_(sim_events) {}

void SpawnAndEffectsSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = find_state(registry);
    if (state == nullptr) {
        return;
    }

    if (state->phase != GamePhase::Paused && state->phase != GamePhase::MultiplayerLobby) {
        std::vector<SortedEntity> exp_entities{};
        auto exp_view = registry.view<ExplosionComponent>();
        for (auto entity : exp_view) {
            exp_entities.push_back(SortedEntity{
                .key = exp_view.get<ExplosionComponent>(entity).sim_id,
                .entity = entity,
            });
        }
        sort_by_key(exp_entities);

        std::vector<entt::entity> finished_explosions{};
        for (const auto& item : exp_entities) {
            auto& exp = registry.get<ExplosionComponent>(item.entity);
            exp.timer += dt;
            if (exp.timer >= exp.duration) {
                finished_explosions.push_back(item.entity);
                continue;
            }
            const wope::u32 total = exp.large ? 3U : 2U;
            exp.frame = std::min(
                total - 1U,
                static_cast<wope::u32>((exp.timer / exp.duration) * static_cast<wope::f32>(total)));
        }
        for (auto entity : finished_explosions) {
            if (registry.valid(entity)) {
                registry.destroy(entity);
            }
        }
    }

    if (state->phase != GamePhase::Paused && state->phase != GamePhase::MultiplayerLobby) {
        std::vector<SortedEntity> ring_entities{};
        auto ring_view = registry.view<ShieldRingComponent, wope::components::TransformComponent>();
        for (auto entity : ring_view) {
            ring_entities.push_back(SortedEntity{
                .key = ring_view.get<ShieldRingComponent>(entity).sim_id,
                .entity = entity,
            });
        }
        sort_by_key(ring_entities);

        std::vector<entt::entity> expired_rings{};
        for (const auto& item : ring_entities) {
            auto& ring = registry.get<ShieldRingComponent>(item.entity);
            const entt::entity owner_entity =
                state->player_entities[ring.owner_player_index % kMaxPlayers];
            if (owner_entity == entt::null || !registry.valid(owner_entity) ||
                !registry.all_of<TankComponent>(owner_entity)) {
                expired_rings.push_back(item.entity);
                continue;
            }
            const auto& owner_tank = registry.get<TankComponent>(owner_entity);
            if (owner_tank.sim_id != ring.owner_sim_id || !owner_tank.alive ||
                owner_tank.shield_timer <= 0.0F) {
                expired_rings.push_back(item.entity);
                continue;
            }
            const auto& owner_tf = registry.get<wope::components::TransformComponent>(owner_entity);
            auto& ring_tf = registry.get<wope::components::TransformComponent>(item.entity);
            ring_tf.position = owner_tf.position;
            ring.anim_timer += dt;
            if (ring.anim_timer >= 0.06F) {
                ring.anim_timer = 0.0F;
                ring.frame = (ring.frame + 1U) % 2U;
            }
        }
        for (auto entity : expired_rings) {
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
        state->game_over_y = std::max(142.0F, state->game_over_y - 140.0F * dt);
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
                ++state->map_revision;
            }
        }
    }

    std::vector<SortedEntity> spawn_entities{};
    auto spawn_view = registry.view<SpawnEffectComponent, wope::components::TransformComponent>();
    for (auto entity : spawn_view) {
        spawn_entities.push_back(SortedEntity{
            .key = spawn_view.get<SpawnEffectComponent>(entity).sim_id,
            .entity = entity,
        });
    }
    sort_by_key(spawn_entities);

    std::vector<entt::entity> finished_spawns{};
    for (const auto& item : spawn_entities) {
        auto& sp = registry.get<SpawnEffectComponent>(item.entity);
        sp.timer += dt;
        if (sp.timer >= sp.duration) {
            finished_spawns.push_back(item.entity);
        } else {
            sp.frame = static_cast<wope::u32>(sp.timer / 0.08F) % 4U;
        }
    }
    for (auto entity : finished_spawns) {
        if (!registry.valid(entity)) {
            continue;
        }
        const auto sp = registry.get<SpawnEffectComponent>(entity);
        const auto pos = registry.get<wope::components::TransformComponent>(entity).position;
        registry.destroy(entity);
        create_tank_from_spawn(registry, *state, sp, pos);
    }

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

            if (!is_rect_occupied_by_tank_or_spawn(registry, {pad.x, pad.y, 16.0F, 16.0F})) {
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
                (void)create_spawn_effect_entity(registry, sp, {pad.x, pad.y, 0.0F});

                ++state->enemies_spawned_count;
                --state->enemies_remaining_to_spawn;
                ++state->enemies_alive;
                state->spawn_timer = 1.6F;
            } else {
                state->spawn_timer = 0.35F;
            }
        }
    }
    (void)sim_events_;
}

PlayerTankSystem::PlayerTankSystem(std::vector<SimEvent>& sim_events) : sim_events_(sim_events) {}

void PlayerTankSystem::set_inputs(std::span<const wope::PlayerInputFrame> inputs) noexcept {
    inputs_ = inputs;
}

void PlayerTankSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = find_state(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        inputs_ = {};
        return;
    }

    const wope::components::TilemapComponent* map =
        registry.valid(state->tilemap_entity)
            ? registry.try_get<wope::components::TilemapComponent>(state->tilemap_entity)
            : nullptr;

    std::vector<SortedEntity> enemy_items{};
    auto enemy_view = registry.view<EnemyTankComponent, TankComponent,
                                    wope::components::TransformComponent>();
    for (auto e : enemy_view) {
        if (enemy_view.get<TankComponent>(e).alive) {
            enemy_items.push_back(SortedEntity{
                .key = enemy_view.get<TankComponent>(e).sim_id,
                .entity = e,
            });
        }
    }
    sort_by_key(enemy_items);
    std::vector<wope::Vec3> sorted_enemies{};
    sorted_enemies.reserve(enemy_items.size() + 1U);
    for (const auto& item : enemy_items) {
        sorted_enemies.push_back(
            registry.get<wope::components::TransformComponent>(item.entity).position);
    }
    if (state->giant.active && state->giant.alive && !state->giant.dying) {
        // Offset by (-8, -8) so center-to-center delta matches tank TransformComponent positions.
        sorted_enemies.push_back(
            wope::Vec3{state->giant.sim_pos.x - 8.0F, state->giant.sim_pos.y - 8.0F, 0.0F});
    }

    std::vector<SortedEntity> player_items{};
    auto view = registry.view<PlayerTankComponent, TankComponent,
                              wope::components::TransformComponent,
                              wope::components::VelocityComponent>();
    for (auto entity : view) {
        player_items.push_back(SortedEntity{
            .key = view.get<PlayerTankComponent>(entity).player_index,
            .entity = entity,
        });
    }
    sort_by_key(player_items);

    for (const auto& item : player_items) {
        const auto entity = item.entity;
        auto& player = registry.get<PlayerTankComponent>(entity);
        auto& tank = registry.get<TankComponent>(entity);
        auto& tf = registry.get<wope::components::TransformComponent>(entity);
        auto& vel = registry.get<wope::components::VelocityComponent>(entity);

        if (tank.fire_timer > 0.0F) {
            tank.fire_timer = std::max(0.0F, tank.fire_timer - dt);
        }
        if (tank.recoil_timer > 0.0F) {
            tank.recoil_timer = std::max(0.0F, tank.recoil_timer - dt);
        }
        if (tank.shield_timer > 0.0F) {
            tank.shield_timer = std::max(0.0F, tank.shield_timer - dt);
        }

        const wope::u32 p_idx = player.player_index % kMaxPlayers;
        wope::PlayerInputFrame frame{};
        if (state->player_autopilot[p_idx]) {
            frame = synthesize_autopilot_input(*state, player, tank, tf.position, sorted_enemies,
                                               dt);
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
                if (desired == Direction::Up || desired == Direction::Down) {
                    const wope::f32 snapped_x = std::round(tf.position.x / 8.0F) * 8.0F;
                    if (std::abs(snapped_x - tf.position.x) <= 4.0F) {
                        tf.position.x = snapped_x;
                    }
                } else {
                    const wope::f32 snapped_y = std::round(tf.position.y / 8.0F) * 8.0F;
                    if (std::abs(snapped_y - tf.position.y) <= 4.0F) {
                        tf.position.y = snapped_y;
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

        if (frame.has_button(kInputBtnFire) && tank.fire_timer <= 0.0F &&
            player.active_bullets < player.max_bullets) {
            spawn_bullet_for_tank(registry, *state, tank, tf.position, sim_events_);
            ++player.active_bullets;
            tank.fire_timer = tank.fire_cooldown;
        }
    }

    inputs_ = {};
}

EnemyTankAISystem::EnemyTankAISystem(entt::registry& registry, wope::EventBus& events,
                                     std::vector<SimEvent>& sim_events)
    : registry_(registry), events_(events), sim_events_(sim_events) {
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
    auto* state = find_state(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    const bool frozen = state->freeze_timer > 0.0F;
    std::vector<SortedEntity> enemy_items{};
    auto view = registry.view<EnemyTankComponent, TankComponent,
                              wope::components::TransformComponent,
                              wope::components::VelocityComponent>();
    for (auto entity : view) {
        enemy_items.push_back(SortedEntity{
            .key = view.get<TankComponent>(entity).sim_id,
            .entity = entity,
        });
    }
    sort_by_key(enemy_items);

    for (const auto& item : enemy_items) {
        const auto entity = item.entity;
        auto& ai = registry.get<EnemyTankComponent>(entity);
        auto& tank = registry.get<TankComponent>(entity);
        const auto& tf = registry.get<wope::components::TransformComponent>(entity);
        auto& vel = registry.get<wope::components::VelocityComponent>(entity);

        if (tank.recoil_timer > 0.0F) {
            tank.recoil_timer = std::max(0.0F, tank.recoil_timer - dt);
        }
        if (tank.is_bonus) {
            tank.bonus_blink_timer += dt;
        }

        if (frozen) {
            vel.velocity = wope::Vec2{0.0F, 0.0F};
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

        ai.ai_fire_timer -= dt;
        if (ai.ai_fire_timer <= 0.0F && tank.fire_timer <= 0.0F) {
            spawn_bullet_for_tank(registry, *state, tank, tf.position, sim_events_);
            tank.fire_timer = tank.fire_cooldown;
            ai.ai_fire_timer =
                0.7F + static_cast<wope::f32>(next_rng(state->rng_state) % 12U) * 0.12F;
        }
    }
}

void TankBlockingSystem::update(entt::registry& registry, wope::f32 dt) {
    const auto* state = find_state(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    struct TankBox {
        wope::u32 sim_id;
        entt::entity entity;
        wope::RectF current;
    };
    std::vector<TankBox> boxes{};
    auto tank_view = registry.view<TankComponent, wope::components::TransformComponent>();
    for (auto entity : tank_view) {
        const auto& tc = tank_view.get<TankComponent>(entity);
        if (!tc.alive) {
            continue;
        }
        const auto& tf = tank_view.get<wope::components::TransformComponent>(entity);
        boxes.push_back(TankBox{
            .sim_id = tc.sim_id,
            .entity = entity,
            .current = wope::RectF{tf.position.x + 1.0F, tf.position.y + 1.0F, 14.0F, 14.0F},
        });
    }
    std::sort(boxes.begin(), boxes.end(), [](const TankBox& a, const TankBox& b) {
        return a.sim_id < b.sim_id;
    });

    for (const auto& mover : boxes) {
        if (!registry.all_of<wope::components::VelocityComponent>(mover.entity)) {
            continue;
        }
        auto& vel = registry.get<wope::components::VelocityComponent>(mover.entity);
        if (vel.velocity.x == 0.0F && vel.velocity.y == 0.0F) {
            continue;
        }
        const auto& tf = registry.get<wope::components::TransformComponent>(mover.entity);
        const wope::RectF candidate{
            tf.position.x + vel.velocity.x * dt + 1.0F,
            tf.position.y + vel.velocity.y * dt + 1.0F,
            14.0F,
            14.0F,
        };
        bool blocked = false;
        for (const auto& other : boxes) {
            if (other.entity != mover.entity &&
                wope::components::rects_overlap(candidate, other.current)) {
                blocked = true;
                break;
            }
        }
        if (!blocked) {
            for (const auto& prop : state->props) {
                if (!prop.alive) {
                    continue;
                }
                const wope::RectF prect{
                    prop.sim_pos.x - prop.half_size,
                    prop.sim_pos.y - prop.half_size,
                    prop.half_size * 2.0F,
                    prop.half_size * 2.0F,
                };
                if (wope::components::rects_overlap(candidate, prect) &&
                    !wope::components::rects_overlap(mover.current, prect)) {
                    blocked = true;
                    break;
                }
            }
        }
        if (!blocked && state->giant.active && state->giant.alive && !state->giant.dying) {
            // Keep separation radius strictly smaller than stomp_reach (giant.radius + 9.5F)
            // so the Giant can still close in and stomp players while preventing pass-through.
            const wope::f32 block_r = state->giant.radius + 6.5F;
            const wope::f32 block_r_sq = block_r * block_r;
            const wope::Vec2 cur_center{tf.position.x + 8.0F, tf.position.y + 8.0F};
            const wope::Vec2 cand_center{
                tf.position.x + vel.velocity.x * dt + 8.0F,
                tf.position.y + vel.velocity.y * dt + 8.0F,
            };
            const wope::f32 cur_dx = cur_center.x - state->giant.sim_pos.x;
            const wope::f32 cur_dy = cur_center.y - state->giant.sim_pos.y;
            const wope::f32 cand_dx = cand_center.x - state->giant.sim_pos.x;
            const wope::f32 cand_dy = cand_center.y - state->giant.sim_pos.y;
            const wope::f32 cur_d2 = cur_dx * cur_dx + cur_dy * cur_dy;
            const wope::f32 cand_d2 = cand_dx * cand_dx + cand_dy * cand_dy;
            if (cand_d2 < block_r_sq && cand_d2 < cur_d2) {
                blocked = true;
            }
        }
        if (blocked) {
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            if (auto* enemy = registry.try_get<EnemyTankComponent>(mover.entity)) {
                enemy->ai_turn_timer = 0.0F;
            } else if (auto* player = registry.try_get<PlayerTankComponent>(mover.entity)) {
                player->ai_turn_timer = 0.0F;
            }
        }
    }
}

GiantEnemySystem::GiantEnemySystem(std::vector<SimEvent>& sim_events) : sim_events_(sim_events) {}

void GiantEnemySystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = find_state(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    // Decay hit flash timers on destructible props.
    for (auto& prop : state->props) {
        if (prop.hit_flash_timer > 0.0F) {
            prop.hit_flash_timer = std::max(0.0F, prop.hit_flash_timer - dt);
        }
    }

    auto& giant = state->giant;
    if (!giant.active) {
        return;
    }

    if (giant.dying) {
        const wope::f32 prev_timer = giant.death_timer;
        giant.death_timer = std::max(0.0F, giant.death_timer - dt);
        const wope::i32 prev_step = static_cast<wope::i32>(prev_timer / 0.28F);
        const wope::i32 cur_step = static_cast<wope::i32>(giant.death_timer / 0.28F);
        if (cur_step < prev_step && giant.death_timer > 0.05F) {
            const wope::f32 ox =
                static_cast<wope::f32>(static_cast<wope::i32>(next_rng(state->rng_state) % 19U) - 9);
            const wope::f32 oy =
                static_cast<wope::f32>(static_cast<wope::i32>(next_rng(state->rng_state) % 19U) - 9);
            spawn_explosion(registry, *state, {giant.sim_pos.x + ox, giant.sim_pos.y + oy}, true);
        }
        if (giant.death_timer <= 0.0F) {
            giant.dying = false;
            giant.active = false;
            check_stage_clear(*state, sim_events_);
        }
        return;
    }

    if (!giant.alive) {
        return;
    }

    if (giant.hit_flash_timer > 0.0F) {
        giant.hit_flash_timer = std::max(0.0F, giant.hit_flash_timer - dt);
    }
    if (giant.stagger_timer > 0.0F) {
        giant.stagger_timer = std::max(0.0F, giant.stagger_timer - dt);
    }
    if (giant.stomp_anim_timer > 0.0F) {
        giant.stomp_anim_timer = std::max(0.0F, giant.stomp_anim_timer - dt);
    }
    if (giant.stomp_cooldown > 0.0F) {
        giant.stomp_cooldown = std::max(0.0F, giant.stomp_cooldown - dt);
    }
    if (giant.steer_commit_timer > 0.0F) {
        giant.steer_commit_timer = std::max(0.0F, giant.steer_commit_timer - dt);
    }

    if (state->freeze_timer > 0.0F) {
        giant.sim_vel = {0.0F, 0.0F};
        giant.gait_speed = 0.0F;
        return;
    }

    wope::components::TilemapComponent* map =
        registry.valid(state->tilemap_entity)
            ? registry.try_get<wope::components::TilemapComponent>(state->tilemap_entity)
            : nullptr;

    // Collect alive player tanks deterministically sorted by player_index (no heap allocation).
    struct PlayerTarget {
        wope::u32 player_index{0U};
        entt::entity entity{entt::null};
        wope::Vec2 center{0.0F, 0.0F};
    };
    std::array<PlayerTarget, kMaxPlayers> players{};
    wope::usize player_count = 0U;
    auto pview = registry.view<PlayerTankComponent, TankComponent,
                               wope::components::TransformComponent>();
    for (auto pe : pview) {
        const auto& tank = pview.get<TankComponent>(pe);
        if (!tank.alive || player_count >= kMaxPlayers) {
            continue;
        }
        const auto& tf = pview.get<wope::components::TransformComponent>(pe);
        players[player_count++] = PlayerTarget{
            .player_index = pview.get<PlayerTankComponent>(pe).player_index,
            .entity = pe,
            .center = {tf.position.x + 8.0F, tf.position.y + 8.0F},
        };
    }
    std::sort(players.data(), players.data() + player_count,
              [](const PlayerTarget& a, const PlayerTarget& b) {
                  return a.player_index < b.player_index;
              });

    // Target nearest alive player (or center-south ambush point while players respawn).
    wope::Vec2 target_pos{104.0F, 152.0F};
    wope::f32 best_dist_sq = 1.0e9F;
    for (wope::usize i = 0U; i < player_count; ++i) {
        const auto& pt = players[i];
        const wope::f32 dx = pt.center.x - giant.sim_pos.x;
        const wope::f32 dy = pt.center.y - giant.sim_pos.y;
        const wope::f32 d2 = dx * dx + dy * dy;
        if (d2 < best_dist_sq) {
            best_dist_sq = d2;
            target_pos = pt.center;
        }
    }

    const wope::Vec2 to_target{target_pos.x - giant.sim_pos.x, target_pos.y - giant.sim_pos.y};
    const wope::f32 dist_to_target = std::sqrt(to_target.x * to_target.x + to_target.y * to_target.y);
    const wope::Vec2 desired_dir = safe_normalize_2d(to_target, {0.0F, 1.0F});

    if (giant.stagger_timer > 0.0F) {
        giant.sim_vel = {0.0F, 0.0F};
        giant.gait_speed *= 0.85F;
    } else if (dist_to_target > 2.0F) {
        // Enrage speed boost below 50% HP for tense endgame pursuit.
        const wope::f32 speed =
            (giant.hp * 2 <= giant.max_hp) ? (giant.move_speed * 1.12F) : giant.move_speed;
        const wope::f32 step_dist = speed * dt;
        const wope::f32 bias_sign = (giant.steer_bias >= 0) ? 1.0F : -1.0F;

        // Candidate steering angles (in radians) including a ~95 deg wall-follow angle so Giant
        // glides cleanly around flat Steel pillars / EagleBase walls without oscillating.
        static constexpr std::array<wope::f32, 11> kUncommittedOffsets = {
            0.0F, 0.45F, -0.45F, 0.90F, -0.90F, 1.35F, -1.35F, 1.65F, -1.65F, 2.05F, -2.05F,
        };
        static constexpr std::array<wope::f32, 11> kCommittedOffsets = {
            0.0F, 0.45F, 0.90F, 1.35F, 1.65F, 2.05F, -0.45F, -0.90F, -1.35F, -1.65F, -2.05F,
        };
        const bool committed = (giant.steer_commit_timer > 0.0F);
        const auto& angle_offsets = committed ? kCommittedOffsets : kUncommittedOffsets;
        const wope::f32 base_angle = std::atan2(desired_dir.y, desired_dir.x);
        wope::Vec2 chosen_pos = giant.sim_pos;
        wope::Vec2 chosen_dir = desired_dir;
        bool moved = false;

        // Probe slightly ahead too so Giant curves cleanly around pillars before grazing corners.
        const wope::f32 lookahead = std::max(step_dist, 4.5F);
        const wope::f32 commit_mid = std::min(dist_to_target, lookahead * 2.0F);
        const wope::f32 commit_far = std::min(dist_to_target, lookahead * 3.5F);
        for (wope::usize ai = 0U; ai < angle_offsets.size(); ++ai) {
            const wope::f32 raw_offset = angle_offsets[ai];
            const wope::f32 offset = raw_offset * bias_sign;
            if (ai == 0U && committed) {
                // During corner-commit, stay on the detour unless a deeper lookahead corridor
                // along desired_dir is completely clear (avoids oscillating on Steel/Eagle corners).
                const wope::Vec2 mid_probe{giant.sim_pos.x + desired_dir.x * commit_mid,
                                           giant.sim_pos.y + desired_dir.y * commit_mid};
                const wope::Vec2 far_probe{giant.sim_pos.x + desired_dir.x * commit_far,
                                           giant.sim_pos.y + desired_dir.y * commit_far};
                if (is_giant_pos_blocked(map, mid_probe, giant.radius) ||
                    is_giant_pos_blocked(map, far_probe, giant.radius)) {
                    continue;
                }
            }
            const wope::f32 ang = base_angle + offset;
            const wope::Vec2 dir{std::cos(ang), std::sin(ang)};
            const wope::Vec2 cand{giant.sim_pos.x + dir.x * step_dist,
                                  giant.sim_pos.y + dir.y * step_dist};
            const wope::Vec2 probe{giant.sim_pos.x + dir.x * lookahead,
                                   giant.sim_pos.y + dir.y * lookahead};
            const bool need_probe = (std::abs(raw_offset) <= 0.50F);
            if (!is_giant_pos_blocked(map, cand, giant.radius) &&
                (!need_probe || !is_giant_pos_blocked(map, probe, giant.radius))) {
                chosen_pos = cand;
                chosen_dir = dir;
                moved = true;
                if (ai >= 1U) {
                    if (raw_offset < 0.0F) {
                        giant.steer_bias = -giant.steer_bias;
                    }
                    giant.steer_commit_timer = std::max(giant.steer_commit_timer, 0.35F);
                }
                break;
            }
        }

        // Axis-slide fallback if tight between obstacles.
        if (!moved) {
            const wope::Vec2 slide_x{giant.sim_pos.x + desired_dir.x * step_dist, giant.sim_pos.y};
            const wope::Vec2 slide_y{giant.sim_pos.x, giant.sim_pos.y + desired_dir.y * step_dist};
            if (std::abs(desired_dir.x) > 0.05F &&
                !is_giant_pos_blocked(map, slide_x, giant.radius)) {
                chosen_pos = slide_x;
                chosen_dir = {desired_dir.x >= 0.0F ? 1.0F : -1.0F, 0.0F};
                moved = true;
            } else if (std::abs(desired_dir.y) > 0.05F &&
                       !is_giant_pos_blocked(map, slide_y, giant.radius)) {
                chosen_pos = slide_y;
                chosen_dir = {0.0F, desired_dir.y >= 0.0F ? 1.0F : -1.0F};
                moved = true;
            }
        }

        if (moved) {
            giant.sim_vel = {(chosen_pos.x - giant.sim_pos.x) / std::max(dt, 1.0e-4F),
                             (chosen_pos.y - giant.sim_pos.y) / std::max(dt, 1.0e-4F)};
            giant.sim_pos = chosen_pos;
        } else {
            giant.sim_vel = {0.0F, 0.0F};
            giant.steer_bias = -giant.steer_bias;
            giant.steer_commit_timer = 0.45F;
        }

        // Anti-stuck progress watchdog: flips obstacle-avoidance bias if blocked on a corner.
        giant.stuck_timer += dt;
        if (giant.stuck_timer >= 0.45F) {
            const wope::f32 pdx = giant.sim_pos.x - giant.last_progress_pos.x;
            const wope::f32 pdy = giant.sim_pos.y - giant.last_progress_pos.y;
            if (pdx * pdx + pdy * pdy < 12.0F) {
                giant.steer_bias = -giant.steer_bias;
                giant.steer_commit_timer = 0.55F;
            }
            giant.last_progress_pos = giant.sim_pos;
            giant.stuck_timer = 0.0F;
        }

        // Smoothly rotate Giant facing toward actual heading (local forward is -Z -> atan2(-vx, -vz)).
        const wope::f32 target_yaw = std::atan2(-chosen_dir.x, -chosen_dir.y);
        const wope::f32 diff = wrap_angle_rad(target_yaw - giant.yaw_rad);
        const wope::f32 max_turn = 7.2F * dt;
        giant.yaw_rad = wrap_angle_rad(giant.yaw_rad + std::clamp(diff, -max_turn, max_turn));

        // Smash straight through destructible Brick walls in the Giant's path!
        if (map != nullptr) {
            const wope::f32 smash_r = giant.radius + 3.5F;
            const wope::i32 min_tx = std::max<wope::i32>(
                0, static_cast<wope::i32>(std::floor((giant.sim_pos.x - smash_r) / 8.0F)));
            const wope::i32 max_tx = std::min<wope::i32>(
                static_cast<wope::i32>(kGridSize) - 1,
                static_cast<wope::i32>(std::floor((giant.sim_pos.x + smash_r) / 8.0F)));
            const wope::i32 min_ty = std::max<wope::i32>(
                0, static_cast<wope::i32>(std::floor((giant.sim_pos.y - smash_r) / 8.0F)));
            const wope::i32 max_ty = std::min<wope::i32>(
                static_cast<wope::i32>(kGridSize) - 1,
                static_cast<wope::i32>(std::floor((giant.sim_pos.y + smash_r) / 8.0F)));
            for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
                for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
                    if (static_cast<TileType>(map->tile_at(tx, ty)) != TileType::Brick) {
                        continue;
                    }
                    const wope::Vec2 tcenter{
                        static_cast<wope::f32>(tx * 8) + 4.0F,
                        static_cast<wope::f32>(ty * 8) + 4.0F,
                    };
                    const wope::f32 dx = tcenter.x - giant.sim_pos.x;
                    const wope::f32 dy = tcenter.y - giant.sim_pos.y;
                    if (dx * dx + dy * dy <= (smash_r + 3.5F) * (smash_r + 3.5F)) {
                        const wope::usize idx =
                            static_cast<wope::usize>(ty) * map->width +
                            static_cast<wope::usize>(tx);
                        if (idx < map->tiles.size()) {
                            map->tiles[idx] = static_cast<wope::u16>(TileType::Empty);
                            ++state->map_revision;
                            emit_event(*state, sim_events_,
                                       SimEvent{.kind = SimEventKind::BrickDestroyed,
                                                .sim_pos = tcenter,
                                                .hit_dir = chosen_dir});
                        }
                    }
                }
            }
        }

        // Smash straight through destructible environment props in the Giant's path!
        for (wope::usize pi = 0U; pi < state->props.size(); ++pi) {
            if (!giant.alive || giant.dying) {
                break;
            }
            const auto& prop = state->props[pi];
            if (!prop.alive) {
                continue;
            }
            const wope::f32 dx = prop.sim_pos.x - giant.sim_pos.x;
            const wope::f32 dy = prop.sim_pos.y - giant.sim_pos.y;
            const wope::f32 reach = giant.radius + prop.half_size + 1.5F;
            if (dx * dx + dy * dy <= reach * reach) {
                const wope::i32 smash_dmg = std::max(prop.hp, 1);
                damage_prop(registry, *state, pi, smash_dmg, chosen_dir, 0U, false, sim_events_);
            }
        }

        // Advance bipedal running gait & emit heavy footstep shockwave events.
        const wope::f32 actual_sim_speed =
            std::sqrt(giant.sim_vel.x * giant.sim_vel.x + giant.sim_vel.y * giant.sim_vel.y);
        const wope::f32 world_speed = sim_to_world(actual_sim_speed);
        wope::GaitCycle gait{
            .phase = giant.gait_phase,
            .speed = giant.gait_speed,
            .foot_side = giant.last_foot_side,
        };
        wope::i32 step_side = 0;
        if (gait.advance(world_speed, 3.2F, dt, &step_side)) {
            const wope::Vec2 right_vec{-chosen_dir.y, chosen_dir.x};
            const wope::f32 lat = static_cast<wope::f32>(step_side) * 4.2F;
            const wope::Vec2 foot_pos{
                giant.sim_pos.x + right_vec.x * lat,
                giant.sim_pos.y + right_vec.y * lat,
            };
            emit_event(*state, sim_events_,
                       SimEvent{.kind = SimEventKind::GiantFootstep,
                                .sim_pos = foot_pos,
                                .tank_sim_id = giant.sim_id,
                                .value = (step_side < 0) ? 0U : 1U,
                                .hit_dir = chosen_dir});
        }
        giant.gait_phase = gait.phase;
        giant.gait_speed = gait.speed;
        giant.last_foot_side = gait.foot_side;
    } else {
        giant.sim_vel = {0.0F, 0.0F};
        giant.gait_speed *= 0.85F;
    }

    // Catch-up stomp damage against alive player tanks!
    // Prioritize unshielded teammates in reach so a shielded lower-index player never absorbs
    // the stomp cooldown for an adjacent unshielded ally, and avoid firing a full crimson
    // GiantStomp slam when only shielded player(s) are in reach.
    if (giant.alive && !giant.dying && giant.stomp_cooldown <= 0.0F && giant.stagger_timer <= 0.0F) {
        const wope::f32 stomp_reach = giant.radius + 9.5F;
        const wope::f32 stomp_reach_sq = stomp_reach * stomp_reach;
        std::array<entt::entity, kMaxPlayers> dead_players{};
        wope::usize dead_count = 0U;
        wope::usize unshielded_idx = kMaxPlayers;
        wope::usize shielded_idx = kMaxPlayers;

        for (wope::usize i = 0U; i < player_count; ++i) {
            const auto& pt = players[i];
            if (!registry.valid(pt.entity)) {
                continue;
            }
            const auto& tank = registry.get<TankComponent>(pt.entity);
            if (!tank.alive) {
                continue;
            }
            const wope::f32 dx = pt.center.x - giant.sim_pos.x;
            const wope::f32 dy = pt.center.y - giant.sim_pos.y;
            if (dx * dx + dy * dy > stomp_reach_sq) {
                continue;
            }
            if (tank.shield_timer <= 0.0F) {
                unshielded_idx = i;
                break;
            }
            if (shielded_idx == kMaxPlayers) {
                shielded_idx = i;
            }
        }

        if (unshielded_idx < player_count) {
            const auto& pt = players[unshielded_idx];
            auto& tank = registry.get<TankComponent>(pt.entity);
            const wope::f32 dx = pt.center.x - giant.sim_pos.x;
            const wope::f32 dy = pt.center.y - giant.sim_pos.y;

            giant.stomp_anim_timer = 0.45F;
            giant.stomp_cooldown = 1.05F;
            emit_event(*state, sim_events_,
                       SimEvent{.kind = SimEventKind::GiantStomp,
                                .sim_pos = pt.center,
                                .tank_sim_id = tank.sim_id,
                                .is_player = true,
                                .hit_dir = safe_normalize_2d({dx, dy})});
            destroy_player_tank(registry, *state, pt.entity, tank, pt.center, sim_events_);
            if (dead_count < kMaxPlayers) {
                dead_players[dead_count++] = pt.entity;
            }
        } else if (shielded_idx < player_count) {
            // Mild shield-deflect bounce without full crimson GiantStomp screen flash/trauma.
            const auto& pt = players[shielded_idx];
            giant.stomp_anim_timer = 0.25F;
            giant.stomp_cooldown = 0.45F;
            spawn_explosion(registry, *state, pt.center, false);
            emit_event(*state, sim_events_,
                       SimEvent{.kind = SimEventKind::SteelHit, .sim_pos = pt.center});
        }

        for (wope::usize di = 0U; di < dead_count; ++di) {
            if (registry.valid(dead_players[di])) {
                registry.destroy(dead_players[di]);
            }
        }
    }
}

BulletSystem::BulletSystem(std::vector<SimEvent>& sim_events) : sim_events_(sim_events) {}

void BulletSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = find_state(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    wope::components::TilemapComponent* map =
        registry.valid(state->tilemap_entity)
            ? registry.try_get<wope::components::TilemapComponent>(state->tilemap_entity)
            : nullptr;

    std::vector<SortedEntity> bullet_items{};
    auto bullet_view = registry.view<BulletComponent, wope::components::TransformComponent>();
    for (auto entity : bullet_view) {
        bullet_items.push_back(SortedEntity{
            .key = bullet_view.get<BulletComponent>(entity).sim_id,
            .entity = entity,
        });
    }
    sort_by_key(bullet_items);

    std::vector<SortedEntity> tank_items{};
    auto tank_view = registry.view<TankComponent, wope::components::TransformComponent>();
    for (auto entity : tank_view) {
        tank_items.push_back(SortedEntity{
            .key = tank_view.get<TankComponent>(entity).sim_id,
            .entity = entity,
        });
    }
    sort_by_key(tank_items);

    // 1. Move bullets and resolve bounds / tilemap / Eagle collisions.
    for (const auto& item : bullet_items) {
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
            const wope::Vec2 clamped{
                std::clamp(cx, 0.0F, static_cast<wope::f32>(kPlayfieldSize)),
                std::clamp(cy, 0.0F, static_cast<wope::f32>(kPlayfieldSize)),
            };
            spawn_explosion(registry, *state, clamped, false);
            emit_event(*state, sim_events_,
                       SimEvent{.kind = SimEventKind::SteelHit, .sim_pos = clamped, .dir = b.dir});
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
            bool broke_brick = false;
            bool broke_steel = false;
            bool bounced_steel = false;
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
                                ++state->map_revision;
                                if (tt == TileType::Brick) {
                                    broke_brick = true;
                                } else {
                                    broke_steel = true;
                                }
                            }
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
                                        ++state->map_revision;
                                        if (nt == TileType::Brick) {
                                            broke_brick = true;
                                        } else {
                                            broke_steel = true;
                                        }
                                    }
                                }
                            }
                        } else if (tt == TileType::Steel) {
                            bounced_steel = true;
                        }
                    }
                }
            }

            if (hit_eagle && registry.valid(state->eagle_entity)) {
                auto& eagle = registry.get<EagleComponent>(state->eagle_entity);
                if (!eagle.destroyed) {
                    eagle.destroyed = true;
                    spawn_explosion(registry, *state, {104.0F, 200.0F}, true);
                    emit_event(*state, sim_events_,
                               SimEvent{.kind = SimEventKind::EagleDestroyed,
                                        .sim_pos = {104.0F, 200.0F}});
                    trigger_game_over(*state, sim_events_);
                }
                b.alive = false;
                continue;
            }
            if (hit_tile) {
                b.alive = false;
                spawn_explosion(registry, *state, {cx, cy}, false);
                if (broke_brick) {
                    emit_event(*state, sim_events_,
                               SimEvent{.kind = SimEventKind::BrickDestroyed,
                                        .sim_pos = {cx, cy},
                                        .dir = b.dir,
                                        .hit_dir = dvec});
                } else if (broke_steel) {
                    emit_event(*state, sim_events_,
                               SimEvent{.kind = SimEventKind::SteelDestroyed,
                                        .sim_pos = {cx, cy},
                                        .dir = b.dir,
                                        .hit_dir = dvec});
                } else if (bounced_steel) {
                    emit_event(*state, sim_events_,
                               SimEvent{.kind = SimEventKind::SteelHit,
                                        .sim_pos = {cx, cy},
                                        .dir = b.dir,
                                        .hit_dir = dvec});
                }
                continue;
            }
        }

        // 1.5. Bullet vs. destructible environment props.
        const wope::RectF brect_prop{tf.position.x, tf.position.y, 4.0F, 4.0F};
        for (wope::usize pi = 0U; pi < state->props.size(); ++pi) {
            const auto& prop = state->props[pi];
            if (!prop.alive) {
                continue;
            }
            const wope::RectF prect{
                prop.sim_pos.x - prop.half_size,
                prop.sim_pos.y - prop.half_size,
                prop.half_size * 2.0F,
                prop.half_size * 2.0F,
            };
            if (!wope::components::rects_overlap(brect_prop, prect)) {
                continue;
            }
            b.alive = false;
            const wope::i32 prop_dmg = b.steel_piercing ? 2 : 1;
            damage_prop(registry, *state, pi, prop_dmg, dvec, b.owner_player_index, b.from_player,
                        sim_events_);
            break;
        }
    }

    // 2. Bullet vs. opposing bullet cancellation.
    for (wope::usize i = 0U; i < bullet_items.size(); ++i) {
        auto& bi = registry.get<BulletComponent>(bullet_items[i].entity);
        if (!bi.alive) {
            continue;
        }
        const auto& tfi =
            registry.get<wope::components::TransformComponent>(bullet_items[i].entity);
        const wope::RectF ri{tfi.position.x, tfi.position.y, 4.0F, 4.0F};

        for (wope::usize j = i + 1U; j < bullet_items.size(); ++j) {
            auto& bj = registry.get<BulletComponent>(bullet_items[j].entity);
            if (!bj.alive || bi.from_player == bj.from_player) {
                continue;
            }
            const auto& tfj =
                registry.get<wope::components::TransformComponent>(bullet_items[j].entity);
            const wope::RectF rj{tfj.position.x, tfj.position.y, 4.0F, 4.0F};
            if (wope::components::rects_overlap(ri, rj)) {
                bi.alive = false;
                bj.alive = false;
                spawn_explosion(registry, *state,
                                {tfi.position.x + 2.0F, tfi.position.y + 2.0F}, false);
                break;
            }
        }
    }

    // 2.5. Player bullets vs. Giant Enemy Colossus.
    if (state->giant.active && state->giant.alive && !state->giant.dying) {
        const wope::RectF grect{
            state->giant.sim_pos.x - state->giant.radius,
            state->giant.sim_pos.y - state->giant.radius,
            state->giant.radius * 2.0F,
            state->giant.radius * 2.0F,
        };
        for (const auto& bitem : bullet_items) {
            if (!state->giant.alive || state->giant.dying) {
                break;
            }
            auto& b = registry.get<BulletComponent>(bitem.entity);
            if (!b.alive || !b.from_player) {
                continue;
            }
            const auto& btf = registry.get<wope::components::TransformComponent>(bitem.entity);
            const wope::RectF brect{btf.position.x, btf.position.y, 4.0F, 4.0F};
            if (!wope::components::rects_overlap(brect, grect)) {
                continue;
            }
            b.alive = false;
            const wope::i32 dmg = b.steel_piercing ? 2 : 1;
            damage_giant_enemy(registry, *state, dmg, 0.08F,
                               {btf.position.x + 2.0F, btf.position.y + 2.0F},
                               direction_to_vec(b.dir), b.owner_player_index, true, sim_events_);
        }
    }

    // 3. Bullet vs. opposing tank hits.
    for (const auto& bitem : bullet_items) {
        auto& b = registry.get<BulletComponent>(bitem.entity);
        if (!b.alive) {
            continue;
        }
        const auto& btf = registry.get<wope::components::TransformComponent>(bitem.entity);
        const wope::RectF brect{btf.position.x, btf.position.y, 4.0F, 4.0F};

        for (const auto& titem : tank_items) {
            if (!registry.valid(titem.entity) || !registry.all_of<TankComponent>(titem.entity)) {
                continue;
            }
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
                spawn_explosion(registry, *state,
                                {btf.position.x + 2.0F, btf.position.y + 2.0F}, false);
                emit_event(*state, sim_events_,
                           SimEvent{.kind = SimEventKind::SteelHit,
                                    .sim_pos = {btf.position.x + 2.0F, btf.position.y + 2.0F}});
                break;
            }

            if (tank.is_bonus) {
                tank.is_bonus = false;
                spawn_random_powerup(registry, *state, sim_events_);
            }

            --tank.hp;
            if (tank.hp <= 0) {
                const wope::Vec2 center{ttf.position.x + 8.0F, ttf.position.y + 8.0F};
                if (tank.is_player) {
                    destroy_player_tank(registry, *state, titem.entity, tank, center, sim_events_);
                } else {
                    tank.alive = false;
                    spawn_explosion(registry, *state, center, true);
                    emit_event(*state, sim_events_,
                               SimEvent{.kind = SimEventKind::TankDestroyed,
                                        .sim_pos = center,
                                        .tank_sim_id = tank.sim_id,
                                        .is_player = false});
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
                    check_stage_clear(*state, sim_events_);
                }
            } else {
                const wope::Vec2 hit_pos{btf.position.x + 2.0F, btf.position.y + 2.0F};
                spawn_explosion(registry, *state, hit_pos, false);
                emit_event(*state, sim_events_,
                           SimEvent{.kind = SimEventKind::TankHit,
                                    .sim_pos = hit_pos,
                                    .tank_sim_id = tank.sim_id,
                                    .is_player = tank.is_player});
            }
            break;
        }
    }

    // 4. Destroy dead bullets and tanks after iteration completes.
    for (const auto& bitem : bullet_items) {
        if (!registry.valid(bitem.entity)) {
            continue;
        }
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

    for (const auto& titem : tank_items) {
        if (!registry.valid(titem.entity) || !registry.all_of<TankComponent>(titem.entity)) {
            continue;
        }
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

PowerUpSystem::PowerUpSystem(std::vector<SimEvent>& sim_events) : sim_events_(sim_events) {}

void PowerUpSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = find_state(registry);
    if (state == nullptr || state->phase != GamePhase::Playing) {
        return;
    }

    std::vector<SortedEntity> pu_items{};
    auto pu_view = registry.view<PowerUpComponent, wope::components::TransformComponent>();
    for (auto entity : pu_view) {
        pu_items.push_back(SortedEntity{
            .key = pu_view.get<PowerUpComponent>(entity).sim_id,
            .entity = entity,
        });
    }
    sort_by_key(pu_items);

    std::vector<SortedEntity> player_items{};
    auto player_view = registry.view<PlayerTankComponent, TankComponent,
                                     wope::components::TransformComponent>();
    for (auto pe : player_view) {
        player_items.push_back(SortedEntity{
            .key = player_view.get<PlayerTankComponent>(pe).player_index,
            .entity = pe,
        });
    }
    sort_by_key(player_items);

    std::vector<entt::entity> to_destroy{};
    for (const auto& item : pu_items) {
        const auto entity = item.entity;
        auto& pu = registry.get<PowerUpComponent>(entity);
        const auto& ptf = registry.get<wope::components::TransformComponent>(entity);

        pu.lifetime -= dt;
        pu.blink_timer += dt;
        if (pu.lifetime <= 0.0F) {
            to_destroy.push_back(entity);
            continue;
        }

        entt::entity picker = entt::null;
        wope::Vec3 picker_pos{};
        const wope::RectF pu_rect{ptf.position.x, ptf.position.y, 16.0F, 16.0F};
        for (const auto& pitem : player_items) {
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
        to_destroy.push_back(entity);

        emit_event(*state, sim_events_,
                   SimEvent{
                       .kind = SimEventKind::PowerUpCollected,
                       .sim_pos = {ptf.position.x + 8.0F, ptf.position.y + 8.0F},
                       .value = static_cast<wope::u32>(pu.kind),
                       .is_player = true,
                   });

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
                    spawn_shield_ring(registry, *state, tank, picker_pos);
                }
                break;
            }
            case PowerUpKind::Shovel:
                if (registry.valid(state->tilemap_entity)) {
                    auto& map =
                        registry.get<wope::components::TilemapComponent>(state->tilemap_entity);
                    set_eagle_fortress_tiles(map, TileType::Steel);
                    state->shovel_timer = 12.0F;
                    ++state->map_revision;
                }
                break;
            case PowerUpKind::Clock:
                state->freeze_timer = 8.0F;
                break;
            case PowerUpKind::Grenade: {
                std::vector<SortedEntity> enemies{};
                auto eview = registry.view<EnemyTankComponent, TankComponent,
                                           wope::components::TransformComponent>();
                for (auto ee : eview) {
                    if (eview.get<TankComponent>(ee).alive) {
                        enemies.push_back(SortedEntity{
                            .key = eview.get<TankComponent>(ee).sim_id,
                            .entity = ee,
                        });
                    }
                }
                sort_by_key(enemies);
                for (const auto& eitem : enemies) {
                    const auto ee = eitem.entity;
                    const auto& etf = registry.get<wope::components::TransformComponent>(ee);
                    const auto& enemy = registry.get<EnemyTankComponent>(ee);
                    state->score += enemy.points;
                    state->player_scores[p_idx] += enemy.points;
                    ++state->stage_kills;
                    ++state->player_kills[p_idx];
                    if (state->enemies_alive > 0U) {
                        --state->enemies_alive;
                    }
                    const wope::Vec2 ec{etf.position.x + 8.0F, etf.position.y + 8.0F};
                    spawn_explosion(registry, *state, ec, true);
                    emit_event(*state, sim_events_,
                               SimEvent{.kind = SimEventKind::TankDestroyed, .sim_pos = ec});
                    registry.destroy(ee);
                }
                if (state->giant.active && state->giant.alive && !state->giant.dying) {
                    damage_giant_enemy(registry, *state, 4, 0.70F, state->giant.sim_pos,
                                       {0.0F, -1.0F}, p_idx, true, sim_events_);
                }
                check_stage_clear(*state, sim_events_);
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

    for (auto entity : to_destroy) {
        if (registry.valid(entity)) {
            registry.destroy(entity);
        }
    }
}

}  // namespace tank_u_3d
