/**
 * @file fpc_simulation.cpp
 * @brief Headless deterministic ECS gameplay simulation and ISystem implementations for
 *        Florida Phone Call (Hotline Miami-style top-down shooter in WOPE).
 */

#include "fpc_simulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "wope/ecs/spatial_query.hpp"
#include "wope/ecs/steering2d.hpp"

namespace florida_phone_call {

namespace {

/// Private per-enemy steering state kept local to the simulation TU.
struct EnemySteerComponent {
    wope::ai::ObstacleSteerState steer{};
    wope::f32 patrol_pause_timer{0.0F};
};

/// Private boss arena resupply & reinforcement tracker.
struct BossSupportComponent {
    wope::f32 resupply_cooldown{0.0F};
    wope::u32 reinforcements_spawned{0U};
};

[[nodiscard]] inline wope::f32 rng_range_f32(wope::DeterministicRng& rng, wope::f32 lo,
                                             wope::f32 hi) noexcept {
    if (hi <= lo) {
        return lo;
    }
    return lo + (hi - lo) * rng.next_unit_f32();
}

[[nodiscard]] inline wope::f32 door_base_angle(const DoorEntityComponent& door) noexcept {
    return door.horizontal ? 0.0F : (wope::kPi * 0.5F);
}

[[nodiscard]] inline wope::Vec2 door_closed_end(const DoorEntityComponent& door) noexcept {
    const wope::Vec2 dir = wope::angle_to_vec2(door_base_angle(door));
    return door.hinge_world_pos + dir * door.door_length;
}

[[nodiscard]] inline wope::Vec2 closest_point_on_segment(wope::Vec2 p, wope::Vec2 a,
                                                         wope::Vec2 b) noexcept {
    const wope::Vec2 ab = b - a;
    const wope::f32 len_sq = wope::length_sq(ab);
    if (len_sq <= 1.0e-6F) {
        return a;
    }
    const wope::f32 t = std::clamp(wope::dot(p - a, ab) / len_sq, 0.0F, 1.0F);
    return a + ab * t;
}

[[nodiscard]] inline wope::f32 point_to_segment_dist_sq(wope::Vec2 p, wope::Vec2 a,
                                                        wope::Vec2 b,
                                                        wope::Vec2* out_closest = nullptr) noexcept {
    const wope::Vec2 c = closest_point_on_segment(p, a, b);
    if (out_closest != nullptr) {
        *out_closest = c;
    }
    return wope::distance_sq(p, c);
}

/// Returns parametric t in [0, 1] along segment p0->p1 where it comes closest to circle center,
/// and whether the swept segment intersects the circle of radius `r`.
[[nodiscard]] inline bool segment_hits_circle(wope::Vec2 p0, wope::Vec2 p1, wope::Vec2 center,
                                              wope::f32 radius, wope::f32& out_t,
                                              wope::Vec2& out_point) noexcept {
    const wope::Vec2 d = p1 - p0;
    const wope::f32 len_sq = wope::length_sq(d);
    if (len_sq <= 1.0e-6F) {
        if (wope::distance_sq(p0, center) <= radius * radius) {
            out_t = 0.0F;
            out_point = p0;
            return true;
        }
        return false;
    }
    const wope::Vec2 f = p0 - center;
    const wope::f32 b = 2.0F * wope::dot(f, d);
    const wope::f32 c = wope::dot(f, f) - radius * radius;
    if (c <= 0.0F) {
        out_t = 0.0F;
        out_point = p0;
        return true;
    }
    const wope::f32 disc = b * b - 4.0F * len_sq * c;
    if (disc < 0.0F) {
        return false;
    }
    const wope::f32 sqrt_disc = std::sqrt(disc);
    const wope::f32 t = (-b - sqrt_disc) / (2.0F * len_sq);
    if (t >= 0.0F && t <= 1.0F) {
        out_t = t;
        out_point = p0 + d * t;
        return true;
    }
    return false;
}

/// Tests whether segment a0->a1 intersects segment b0->b1, returning parametric t along a0->a1.
[[nodiscard]] inline bool segment_intersects_segment(wope::Vec2 a0, wope::Vec2 a1, wope::Vec2 b0,
                                                     wope::Vec2 b1, wope::f32& out_t,
                                                     wope::Vec2& out_point) noexcept {
    const wope::Vec2 r = a1 - a0;
    const wope::Vec2 s = b1 - b0;
    const wope::f32 denom = r.x * s.y - r.y * s.x;
    if (std::abs(denom) <= 1.0e-6F) {
        return false;
    }
    const wope::Vec2 qp = b0 - a0;
    const wope::f32 t = (qp.x * s.y - qp.y * s.x) / denom;
    const wope::f32 u = (qp.x * r.y - qp.y * r.x) / denom;
    if (t >= 0.0F && t <= 1.0F && u >= -0.05F && u <= 1.05F) {
        out_t = t;
        out_point = a0 + r * t;
        return true;
    }
    return false;
}

[[nodiscard]] inline bool is_door_blocking(const DoorEntityComponent& door) noexcept {
    return !door.is_open && !door.blown_off && door.open_amount < 0.45F;
}

/// Checks if any closed intact door intersects segment a -> b.
[[nodiscard]] entt::entity find_blocking_door_on_segment(const entt::registry& registry,
                                                         wope::Vec2 a, wope::Vec2 b,
                                                         wope::f32& out_t,
                                                         wope::Vec2& out_point,
                                                         wope::Vec2& out_normal) noexcept {
    entt::entity best = entt::null;
    wope::f32 best_t = 2.0F;
    wope::Vec2 best_pt = b;
    wope::Vec2 best_norm{0.0F, 1.0F};

    const auto view = registry.view<const DoorEntityComponent>();
    for (const entt::entity e : view) {
        const auto& door = view.get<const DoorEntityComponent>(e);
        if (!is_door_blocking(door)) {
            continue;
        }
        const wope::Vec2 d0 = door.hinge_world_pos;
        const wope::Vec2 d1 = door_closed_end(door);
        wope::f32 t = 0.0F;
        wope::Vec2 pt{};
        if (segment_intersects_segment(a, b, d0, d1, t, pt) && t < best_t) {
            best = e;
            best_t = t;
            best_pt = pt;
            const wope::Vec2 seg_dir = wope::normalized_or(d1 - d0, wope::Vec2{1.0F, 0.0F});
            wope::Vec2 n{-seg_dir.y, seg_dir.x};
            if (wope::dot(n, a - pt) < 0.0F) {
                n = -n;
            }
            best_norm = n;
        }
    }

    if (best != entt::null) {
        out_t = best_t;
        out_point = best_pt;
        out_normal = best_norm;
    }
    return best;
}

/// Resolves a circle against all closed intact doors.
[[nodiscard]] wope::Vec2 resolve_circle_against_doors(const entt::registry& registry,
                                                      wope::Vec2 center, wope::f32 radius,
                                                      entt::entity* out_hit_door = nullptr,
                                                      wope::Vec2* out_hit_normal = nullptr) noexcept {
    constexpr wope::f32 kDoorHalfThickness = 2.6F;
    const wope::f32 min_dist = radius + kDoorHalfThickness;
    const wope::f32 min_dist_sq = min_dist * min_dist;

    wope::Vec2 resolved = center;
    entt::entity hit_door = entt::null;
    wope::Vec2 hit_normal{0.0F, 0.0F};

    const auto view = registry.view<const DoorEntityComponent>();
    for (const entt::entity e : view) {
        const auto& door = view.get<const DoorEntityComponent>(e);
        if (!is_door_blocking(door)) {
            continue;
        }
        const wope::Vec2 d0 = door.hinge_world_pos;
        const wope::Vec2 d1 = door_closed_end(door);
        wope::Vec2 closest{};
        const wope::f32 dsq = point_to_segment_dist_sq(resolved, d0, d1, &closest);
        if (dsq < min_dist_sq) {
            wope::Vec2 push_dir{};
            wope::f32 dist = 0.0F;
            if (dsq > 1.0e-6F) {
                dist = std::sqrt(dsq);
                push_dir = (resolved - closest) / dist;
            } else {
                const wope::Vec2 seg_dir = wope::normalized_or(d1 - d0, wope::Vec2{1.0F, 0.0F});
                push_dir = wope::Vec2{-seg_dir.y, seg_dir.x};
            }
            const wope::f32 pen = min_dist - dist;
            resolved += push_dir * pen;
            hit_door = e;
            hit_normal = push_dir;
        }
    }

    if (out_hit_door != nullptr) {
        *out_hit_door = hit_door;
    }
    if (out_hit_normal != nullptr && hit_door != entt::null) {
        *out_hit_normal = hit_normal;
    }
    return resolved;
}

[[nodiscard]] bool has_clear_sight_with_doors(const FpcSimulation& sim, wope::Vec2 from,
                                              wope::Vec2 to) noexcept {
    if (!has_line_of_sight(sim.level(), from, to)) {
        return false;
    }
    wope::f32 t = 0.0F;
    wope::Vec2 pt{};
    wope::Vec2 n{};
    return find_blocking_door_on_segment(sim.registry(), from, to, t, pt, n) == entt::null;
}

[[nodiscard]] bool is_circle_blocked_for_ai(const FpcSimulation& sim, wope::Vec2 candidate,
                                            wope::f32 radius, bool doors_block) noexcept {
    bool hit_wall = false;
    (void)resolve_circle_against_level(sim.level(), candidate, radius, &hit_wall, nullptr);
    if (hit_wall) {
        return true;
    }
    if (doors_block && sim.find_blocking_door_at(candidate, radius) != entt::null) {
        return true;
    }
    return false;
}

/// Computes a muzzle/throw spawn point offset from `actor_pos` along `dir` that never clips past
/// a wall, glass tile, or closed door when the actor is pressed flush against an obstacle.
[[nodiscard]] wope::Vec2 safe_muzzle_origin(const FpcSimulation& sim, wope::Vec2 actor_pos,
                                            wope::Vec2 dir, wope::f32 desired_offset,
                                            RaycastChannel channel) noexcept {
    const wope::Vec2 n_dir = wope::normalized_or(dir, wope::Vec2{1.0F, 0.0F});
    wope::f32 max_off = desired_offset;

    const LevelRaycastHit hit =
        raycast_level(sim.level(), actor_pos, n_dir, desired_offset + 1.5F, channel);
    if (hit.hit) {
        max_off = std::min(max_off, std::max(0.0F, hit.distance - 1.5F));
    }

    wope::f32 door_t = 0.0F;
    wope::Vec2 door_pt{};
    wope::Vec2 door_norm{};
    const wope::Vec2 target = actor_pos + n_dir * max_off;
    if (find_blocking_door_on_segment(sim.registry(), actor_pos, target, door_t, door_pt,
                                      door_norm) != entt::null) {
        max_off = std::max(0.0F, max_off * door_t - 1.5F);
    }

    return actor_pos + n_dir * max_off;
}

[[nodiscard]] DecalKind corpse_decal_for_archetype(EnemyArchetype arch) noexcept {
    switch (arch) {
        case EnemyArchetype::BatThug:
            return DecalKind::CorpseBat;
        case EnemyArchetype::PistolMobster:
            return DecalKind::CorpsePistol;
        case EnemyArchetype::ShotgunEnforcer:
            return DecalKind::CorpseShotgun;
        case EnemyArchetype::RocketBoss:
            return DecalKind::CorpseBoss;
        default:
            return DecalKind::CorpseBat;
    }
}

[[nodiscard]] wope::u32 base_kill_points(EnemyArchetype arch) noexcept {
    switch (arch) {
        case EnemyArchetype::BatThug:
            return 400U;
        case EnemyArchetype::PistolMobster:
            return 500U;
        case EnemyArchetype::ShotgunEnforcer:
            return 650U;
        case EnemyArchetype::RocketBoss:
            return 3000U;
        default:
            return 400U;
    }
}

/// Finds a walkable tile center near `preferred` at least `min_dist_from_avoid` away from `avoid`.
[[nodiscard]] wope::Vec2 find_walkable_spawn_near(const LevelGrid& level,
                                                  wope::DeterministicRng& rng,
                                                  wope::Vec2 preferred, wope::Vec2 avoid,
                                                  wope::f32 min_dist_from_avoid,
                                                  wope::f32 actor_radius) noexcept {
    if (level.width_tiles < 3U || level.height_tiles < 3U) {
        return preferred;
    }
    const wope::f32 min_dist_sq = min_dist_from_avoid * min_dist_from_avoid;
    wope::Vec2 best = preferred;
    bool found = false;
    wope::f32 best_score = 1.0e12F;

    for (wope::u32 attempt = 0U; attempt < 48U; ++attempt) {
        const wope::i32 tx = static_cast<wope::i32>(1U + rng.next_range(level.width_tiles - 2U));
        const wope::i32 ty = static_cast<wope::i32>(1U + rng.next_range(level.height_tiles - 2U));
        if (level.is_tile_solid_for_movement(tx, ty)) {
            continue;
        }
        const TileType tt = level.tile_at(tx, ty);
        if (tt == TileType::Void || tt == TileType::DoorFrame || tt == TileType::PhoneBooth) {
            continue;
        }
        const wope::Vec2 c = level.tile_center(tx, ty);
        bool hit_wall = false;
        (void)resolve_circle_against_level(level, c, actor_radius, &hit_wall, nullptr);
        if (hit_wall) {
            continue;
        }
        if (wope::distance_sq(c, avoid) < min_dist_sq) {
            continue;
        }
        const wope::f32 d_pref = wope::distance_sq(c, preferred);
        if (!found || d_pref < best_score) {
            best_score = d_pref;
            best = c;
            found = true;
        }
    }
    return best;
}

}  // namespace

// ============================================================================
// System 1: MovementCollisionSystem
// ============================================================================

void MovementCollisionSystem::update(entt::registry& registry, wope::f32 dt) {
    // 1. Decay per-actor combat/animation timers.
    for (const entt::entity e : registry.view<HealthComponent>()) {
        auto& hp = registry.get<HealthComponent>(e);
        if (hp.invuln_timer > 0.0F) {
            hp.invuln_timer = std::max(0.0F, hp.invuln_timer - dt);
        }
        if (hp.hit_flash_timer > 0.0F) {
            hp.hit_flash_timer = std::max(0.0F, hp.hit_flash_timer - dt);
        }
    }
    for (const entt::entity e : registry.view<WeaponSlotComponent>()) {
        auto& slot = registry.get<WeaponSlotComponent>(e);
        if (slot.fire_cooldown > 0.0F) {
            slot.fire_cooldown = std::max(0.0F, slot.fire_cooldown - dt);
        }
        if (slot.attack_anim_timer > 0.0F) {
            slot.attack_anim_timer = std::max(0.0F, slot.attack_anim_timer - dt);
        }
    }

    // 2. Process Player input: lock-on, aim, movement, and door kick.
    const entt::entity player = sim_.player_entity();
    const FpcInputState& input = sim_.current_input();
    entt::entity door_to_kick = entt::null;
    wope::Vec2 door_kick_dir{1.0F, 0.0F};

    if (registry.valid(player)) {
        auto& p_pos = registry.get<PositionComponent>(player);
        auto& p_vel = registry.get<VelocityComponent>(player);
        auto& p_aim = registry.get<AimDirectionComponent>(player);
        auto& p_col = registry.get<CircleColliderComponent>(player);
        const auto& p_hp = registry.get<HealthComponent>(player);
        auto& p_state = registry.get<PlayerStateComponent>(player);

        if (p_state.grenade_cooldown > 0.0F) {
            p_state.grenade_cooldown = std::max(0.0F, p_state.grenade_cooldown - dt);
        }
        if (p_state.kick_cooldown > 0.0F) {
            p_state.kick_cooldown = std::max(0.0F, p_state.kick_cooldown - dt);
        }

        if (p_hp.alive) {
            // Validate existing lock-on target.
            if (p_state.lock_on_target != entt::null) {
                bool valid_lock = false;
                if (registry.valid(p_state.lock_on_target) &&
                    registry.all_of<PositionComponent, HealthComponent, EnemyAIComponent>(
                        p_state.lock_on_target)) {
                    const auto& thp = registry.get<HealthComponent>(p_state.lock_on_target);
                    const auto& tpos = registry.get<PositionComponent>(p_state.lock_on_target);
                    if (thp.alive &&
                        wope::distance(p_pos.pos, tpos.pos) <= kLockOnRange * 1.25F &&
                        has_clear_sight_with_doors(sim_, p_pos.pos, tpos.pos)) {
                        valid_lock = true;
                    }
                }
                if (!valid_lock) {
                    p_state.lock_on_target = entt::null;
                }
            }

            // Toggle lock-on.
            if (input.lock_on_pressed) {
                if (p_state.lock_on_target != entt::null) {
                    p_state.lock_on_target = entt::null;
                } else {
                    entt::entity best_target = entt::null;
                    wope::f32 best_score = 1.0e12F;
                    const auto e_view =
                        registry.view<const PositionComponent, const HealthComponent,
                                      const EnemyAIComponent>();
                    for (const entt::entity ee : e_view) {
                        const auto& ehp = e_view.get<const HealthComponent>(ee);
                        if (!ehp.alive) {
                            continue;
                        }
                        const auto& epos = e_view.get<const PositionComponent>(ee);
                        const wope::f32 dist = wope::distance(p_pos.pos, epos.pos);
                        if (dist > kLockOnRange) {
                            continue;
                        }
                        if (!has_clear_sight_with_doors(sim_, p_pos.pos, epos.pos)) {
                            continue;
                        }
                        const wope::Vec2 to_e = wope::normalized_or(epos.pos - p_pos.pos, p_aim.dir);
                        const wope::f32 align_penalty = (1.0F - wope::dot(to_e, p_aim.dir)) * 45.0F;
                        const wope::f32 score = dist + align_penalty;
                        if (score < best_score) {
                            best_score = score;
                            best_target = ee;
                        }
                    }
                    p_state.lock_on_target = best_target;
                }
            }

            // Aiming: Lock-on > Cursor World Pos > Analog/Keyboard Aim Dir > Previous Aim.
            if (p_state.lock_on_target != entt::null && registry.valid(p_state.lock_on_target)) {
                const wope::Vec2 tpos =
                    registry.get<PositionComponent>(p_state.lock_on_target).pos;
                p_state.reticle_world_pos = tpos;
                p_aim.dir = wope::normalized_or(tpos - p_pos.pos, p_aim.dir);
            } else if (input.has_aim_world_pos && std::isfinite(input.aim_world_pos.x) &&
                       std::isfinite(input.aim_world_pos.y)) {
                p_state.reticle_world_pos = input.aim_world_pos;
                const wope::Vec2 delta = input.aim_world_pos - p_pos.pos;
                if (wope::length_sq(delta) > 4.0F) {
                    p_aim.dir = wope::normalized(delta);
                }
            } else if (wope::length_sq(input.aim_dir) > 0.04F) {
                p_aim.dir = wope::normalized(input.aim_dir);
                p_state.reticle_world_pos = p_pos.pos + p_aim.dir * 52.0F;
            } else {
                p_state.reticle_world_pos = p_pos.pos + p_aim.dir * 52.0F;
            }
            p_aim.angle_rad = std::atan2(p_aim.dir.y, p_aim.dir.x);

            // Responsive top-down movement.
            wope::Vec2 move = input.move_dir;
            if (!std::isfinite(move.x) || !std::isfinite(move.y)) {
                move = wope::Vec2{0.0F, 0.0F};
            }
            const wope::f32 mlen_sq = wope::length_sq(move);
            if (mlen_sq > 1.0F) {
                move /= std::sqrt(mlen_sq);
            }
            p_vel.vel = move * kPlayerMoveSpeed;
            p_state.is_moving = (mlen_sq > 0.01F);
            if (p_state.is_moving) {
                p_state.walk_cycle += dt * 11.0F;
            }

            // Explicit door kick via interact button, OR Hotline Miami sprint-into-door kick.
            if (p_state.kick_cooldown <= 0.0F) {
                if (input.interact_pressed) {
                    const entt::entity near_door =
                        sim_.find_blocking_door_at(p_pos.pos + p_aim.dir * 8.0F,
                                                   kDoorInteractRadius * 0.65F);
                    if (near_door != entt::null) {
                        door_to_kick = near_door;
                        door_kick_dir = p_aim.dir;
                        p_state.kick_cooldown = 0.22F;
                        sim_.set_door_kicked_this_tick(true);
                    }
                }
                if (door_to_kick == entt::null && p_state.is_moving) {
                    const wope::Vec2 move_dir = wope::normalized_or(move, p_aim.dir);
                    const entt::entity sprint_door = sim_.find_blocking_door_at(
                        p_pos.pos + move_dir * 6.0F, p_col.radius + 1.5F);
                    if (sprint_door != entt::null) {
                        const auto& dc = registry.get<DoorEntityComponent>(sprint_door);
                        if (!dc.locked) {
                            door_to_kick = sprint_door;
                            door_kick_dir = move_dir;
                            p_state.kick_cooldown = 0.25F;
                        }
                    }
                }
            }
        } else {
            p_vel.vel = wope::Vec2{0.0F, 0.0F};
            p_state.is_moving = false;
        }
    }

    if (door_to_kick != entt::null) {
        sim_.kick_door(door_to_kick, door_kick_dir, true);
    }

    // 3. Integrate actor movement & resolve circle-vs-level and circle-vs-door collisions.
    struct ActorRef {
        entt::entity entity;
        wope::f32 radius;
        bool is_boss;
    };
    std::vector<ActorRef> solid_actors{};
    solid_actors.reserve(32U);

    {
        const auto actor_view =
            registry.view<PositionComponent, VelocityComponent, CircleColliderComponent,
                          HealthComponent>();
        for (const entt::entity e : actor_view) {
            auto& pos = actor_view.get<PositionComponent>(e);
            auto& vel = actor_view.get<VelocityComponent>(e);
            const auto& col = actor_view.get<CircleColliderComponent>(e);
            const auto& hp = actor_view.get<HealthComponent>(e);

            if (!hp.alive) {
                continue;
            }

            pos.prev_pos = pos.pos;
            const wope::f32 kb_decay = 1.0F - wope::exp_decay_factor(vel.drag, dt);
            vel.knockback_vel *= kb_decay;
            if (wope::length_sq(vel.knockback_vel) < 1.0F) {
                vel.knockback_vel = wope::Vec2{0.0F, 0.0F};
            }

            const wope::Vec2 total_disp = (vel.vel + vel.knockback_vel) * dt;
            const wope::f32 disp_len = wope::length(total_disp);
            const wope::f32 max_step = std::max(2.0F, col.radius * 0.75F);
            const wope::u32 steps =
                (disp_len > max_step)
                    ? std::min(8U, static_cast<wope::u32>(std::ceil(disp_len / max_step)))
                    : 1U;
            const wope::Vec2 sub_disp = total_disp / static_cast<wope::f32>(steps);

            for (wope::u32 s = 0U; s < steps; ++s) {
                pos.pos += sub_disp;
                if (col.solid_to_walls) {
                    pos.pos = resolve_circle_against_level(sim_.level(), pos.pos, col.radius);
                    pos.pos = resolve_circle_against_doors(registry, pos.pos, col.radius);
                }
            }

            if (col.solid_to_actors) {
                const bool is_boss = (e == sim_.boss_entity());
                solid_actors.push_back(ActorRef{e, col.radius, is_boss});
            }
        }
    }

    // Soft actor-vs-actor separation (prevents stacking, re-clamped to walkable level space).
    for (wope::usize i = 0U; i < solid_actors.size(); ++i) {
        for (wope::usize j = i + 1U; j < solid_actors.size(); ++j) {
            auto& pa = registry.get<PositionComponent>(solid_actors[i].entity).pos;
            auto& pb = registry.get<PositionComponent>(solid_actors[j].entity).pos;
            const bool lock_a = solid_actors[i].is_boss && !solid_actors[j].is_boss;
            const bool lock_b = solid_actors[j].is_boss && !solid_actors[i].is_boss;
            if (wope::spatial::separate_circle_pair_2d(pa, solid_actors[i].radius, pb,
                                                       solid_actors[j].radius, 0.55F, lock_a,
                                                       lock_b)) {
                pa = resolve_circle_against_level(sim_.level(), pa, solid_actors[i].radius);
                pa = resolve_circle_against_doors(registry, pa, solid_actors[i].radius);
                pb = resolve_circle_against_level(sim_.level(), pb, solid_actors[j].radius);
                pb = resolve_circle_against_doors(registry, pb, solid_actors[j].radius);
            }
        }
    }

    // 4. Animate open doors swinging smoothly on their hinges.
    for (const entt::entity e : registry.view<DoorEntityComponent>()) {
        auto& door = registry.get<DoorEntityComponent>(e);
        if (door.is_open && !door.blown_off) {
            const wope::f32 base = door_base_angle(door);
            door.hinge_angle += door.angular_vel * dt;
            door.angular_vel *= (1.0F - wope::exp_decay_factor(11.0F, dt));
            door.hinge_angle = std::clamp(door.hinge_angle, base - 1.75F, base + 1.75F);
            door.open_amount = std::min(1.0F, door.open_amount + dt * 5.0F);
        }
    }

    // 5. Update ground pickups & thrown spinning weapons.
    struct ThrownHit {
        entt::entity weapon_entity;
        entt::entity victim;
        WeaponType weapon_type;
        wope::Vec2 vel_dir;
        wope::f32 speed;
    };
    std::vector<ThrownHit> thrown_hits{};
    std::vector<std::pair<wope::i32, wope::i32>> glass_tiles{};
    std::vector<wope::Vec2> glass_dirs{};
    std::vector<std::pair<entt::entity, wope::Vec2>> doors_to_bash{};

    {
        const auto gw_view =
            registry.view<PositionComponent, VelocityComponent, GroundWeaponComponent>();
        for (const entt::entity e : gw_view) {
            auto& pos = gw_view.get<PositionComponent>(e);
            auto& vel = gw_view.get<VelocityComponent>(e);
            auto& gw = gw_view.get<GroundWeaponComponent>(e);

            gw.bob_phase += dt * 4.2F;
            if (gw.pickup_delay > 0.0F) {
                gw.pickup_delay = std::max(0.0F, gw.pickup_delay - dt);
            }

            const wope::f32 speed_sq = wope::length_sq(vel.vel);
            if (!gw.thrown_active && speed_sq <= 1.0F) {
                vel.vel = wope::Vec2{0.0F, 0.0F};
                continue;
            }

            pos.prev_pos = pos.pos;
            const wope::f32 speed = std::sqrt(speed_sq);
            const wope::Vec2 dir = wope::normalized_or(vel.vel, wope::Vec2{1.0F, 0.0F});
            if (gw.thrown_active) {
                gw.spin_angle += (16.0F + speed * 0.06F) * dt;
            } else {
                gw.spin_angle += speed * 0.03F * dt;
            }

            wope::Vec2 next = pos.pos + vel.vel * dt;

            // Thrown weapon shatters glass!
            if (gw.thrown_active && speed > 75.0F) {
                const wope::i32 tx = sim_.level().world_to_tile_x(next.x);
                const wope::i32 ty = sim_.level().world_to_tile_y(next.y);
                if (sim_.level().is_tile_breakable_glass(tx, ty)) {
                    glass_tiles.emplace_back(tx, ty);
                    glass_dirs.push_back(dir);
                    vel.vel *= 0.82F;
                }
            }

            // Wall bounce.
            bool hit_wall = false;
            wope::Vec2 wall_normal{0.0F, 0.0F};
            next = resolve_circle_against_level(sim_.level(), next, 3.5F, &hit_wall, &wall_normal);
            if (hit_wall) {
                const wope::f32 vn = wope::dot(vel.vel, wall_normal);
                if (vn < 0.0F) {
                    vel.vel -= wall_normal * (1.55F * vn);
                }
                vel.vel *= 0.55F;
                if (gw.thrown_active) {
                    sim_.spawn_particles(next, palette::kWarmCream, palette::kMutedSlate, 4U, 25.0F,
                                         75.0F, 0.12F, 0.28F, 1U);
                }
            }

            // Closed door bounce or bash (bat).
            entt::entity hit_door = entt::null;
            wope::Vec2 door_normal{0.0F, 0.0F};
            next = resolve_circle_against_doors(registry, next, 3.5F, &hit_door, &door_normal);
            if (hit_door != entt::null) {
                if (gw.thrown_active && gw.weapon == WeaponType::Bat && speed > 130.0F) {
                    doors_to_bash.emplace_back(hit_door, dir);
                } else {
                    const wope::f32 vn = wope::dot(vel.vel, door_normal);
                    if (vn < 0.0F) {
                        vel.vel -= door_normal * (1.55F * vn);
                    }
                    vel.vel *= 0.50F;
                }
            }

            // Check thrown weapon hit against alive enemies (or player if thrown by enemy).
            if (gw.thrown_active && speed > 55.0F) {
                if (gw.thrown_by == player) {
                    const auto e_view =
                        registry.view<const PositionComponent, const CircleColliderComponent,
                                      const HealthComponent, const EnemyAIComponent>();
                    for (const entt::entity ee : e_view) {
                        const auto& ehp = e_view.get<const HealthComponent>(ee);
                        if (!ehp.alive) {
                            continue;
                        }
                        const auto& epos = e_view.get<const PositionComponent>(ee);
                        const auto& ecol = e_view.get<const CircleColliderComponent>(ee);
                        wope::f32 hit_t = 0.0F;
                        wope::Vec2 hit_pt{};
                        if (segment_hits_circle(pos.pos, next, epos.pos, ecol.radius + 4.5F, hit_t,
                                                hit_pt)) {
                            thrown_hits.push_back(ThrownHit{e, ee, gw.weapon, dir, speed});
                            next = hit_pt;
                            vel.vel = -dir * 48.0F + wope::Vec2{-dir.y, dir.x} * 22.0F;
                            gw.thrown_active = false;
                            gw.pickup_delay = 0.22F;
                            break;
                        }
                    }
                }
            }

            pos.pos = next;
            const wope::f32 drag_rate = gw.thrown_active ? 2.4F : 7.5F;
            vel.vel *= (1.0F - wope::exp_decay_factor(drag_rate, dt));
            if (wope::length_sq(vel.vel) < 32.0F * 32.0F) {
                gw.thrown_active = false;
                if (wope::length_sq(vel.vel) < 4.0F) {
                    vel.vel = wope::Vec2{0.0F, 0.0F};
                }
            }
        }
    }

    for (wope::usize i = 0U; i < glass_tiles.size(); ++i) {
        sim_.shatter_glass_tile(glass_tiles[i].first, glass_tiles[i].second, glass_dirs[i]);
    }
    for (const auto& [door_e, dir] : doors_to_bash) {
        sim_.kick_door(door_e, dir, true);
    }
    for (const ThrownHit& th : thrown_hits) {
        if (!registry.valid(th.victim)) {
            continue;
        }
        const auto* ehp = registry.try_get<HealthComponent>(th.victim);
        const auto* epos = registry.try_get<PositionComponent>(th.victim);
        const auto* eai = registry.try_get<EnemyAIComponent>(th.victim);
        if (ehp == nullptr || !ehp->alive || epos == nullptr || eai == nullptr) {
            continue;
        }
        const wope::f32 dmg = (th.weapon_type == WeaponType::Bat) ? 65.0F : 30.0F;
        if (!eai->is_boss) {
            sim_.stun_enemy(th.victim, kThrownWeaponStunSec, th.vel_dir * 165.0F);
            sim_.spawn_floating_text(epos->pos + wope::Vec2{0.0F, -12.0F},
                                     th.weapon_type == WeaponType::Bat ? "CRACK!" : "STUN!",
                                     palette::kNeonCyan, 0.65F);
        }
        sim_.damage_actor(th.victim, dmg, th.weapon_type, th.vel_dir * 130.0F,
                          epos->pos - th.vel_dir * 12.0F);
        sim_.add_hitstop(0.032F);
        sim_.add_screen_shake(0.10F, 2.8F);
    }

    // 6. Particle & FloatingText simulation and safe deferred destruction.
    std::vector<entt::entity> expired{};
    expired.reserve(32U);

    for (const entt::entity e :
         registry.view<PositionComponent, VelocityComponent, ParticleComponent>()) {
        auto& pos = registry.get<PositionComponent>(e);
        auto& vel = registry.get<VelocityComponent>(e);
        auto& pt = registry.get<ParticleComponent>(e);
        pt.life -= dt;
        if (pt.life <= 0.0F) {
            expired.push_back(e);
            continue;
        }
        pos.prev_pos = pos.pos;
        pos.pos += vel.vel * dt;
        vel.vel *= (1.0F - wope::exp_decay_factor(pt.drag, dt));
    }

    for (const entt::entity e :
         registry.view<PositionComponent, VelocityComponent, FloatingTextComponent>()) {
        auto& pos = registry.get<PositionComponent>(e);
        auto& vel = registry.get<VelocityComponent>(e);
        auto& ft = registry.get<FloatingTextComponent>(e);
        ft.life -= dt;
        if (ft.life <= 0.0F) {
            expired.push_back(e);
            continue;
        }
        pos.prev_pos = pos.pos;
        pos.pos += vel.vel * dt;
        vel.vel *= (1.0F - wope::exp_decay_factor(3.0F, dt));
    }

    for (const entt::entity e : expired) {
        if (registry.valid(e)) {
            registry.destroy(e);
        }
    }
}

// ============================================================================
// System 2: WeaponCombatSystem
// ============================================================================

void WeaponCombatSystem::update(entt::registry& registry, wope::f32 dt) {
    const entt::entity player = sim_.player_entity();
    const FpcInputState& input = sim_.current_input();

    // 1. Player weapon pickup / swap / throw, grenade throw, and primary attack.
    if (registry.valid(player) &&
        registry.all_of<PositionComponent, AimDirectionComponent, HealthComponent,
                        WeaponSlotComponent, PlayerStateComponent>(player)) {
        const auto& p_hp = registry.get<HealthComponent>(player);
        if (p_hp.alive) {
            const wope::Vec2 p_pos = registry.get<PositionComponent>(player).pos;
            const wope::Vec2 aim_dir = registry.get<AimDirectionComponent>(player).dir;
            auto& slot = registry.get<WeaponSlotComponent>(player);
            auto& p_state = registry.get<PlayerStateComponent>(player);

            // Pickup / Swap / Throw (RMB or E/F). Skip if interact_pressed just kicked a door.
            if (input.pickup_or_throw_pressed && !sim_.door_kicked_this_tick()) {
                entt::entity best_weapon_pickup = entt::null;
                wope::f32 best_weapon_dist_sq = kPickupRadius * kPickupRadius;
                entt::entity best_grenade_pickup = entt::null;
                wope::f32 best_grenade_dist_sq = kPickupRadius * kPickupRadius;

                {
                    const auto gw_view =
                        registry.view<const PositionComponent, const GroundWeaponComponent>();
                    for (const entt::entity ge : gw_view) {
                        const auto& gw = gw_view.get<const GroundWeaponComponent>(ge);
                        if (gw.thrown_active || gw.pickup_delay > 0.0F) {
                            continue;
                        }
                        const auto& gpos = gw_view.get<const PositionComponent>(ge);
                        const wope::f32 dsq = wope::distance_sq(p_pos, gpos.pos);
                        if (gw.is_grenade_pickup) {
                            if (p_state.grenades < p_state.max_grenades &&
                                dsq <= best_grenade_dist_sq) {
                                best_grenade_dist_sq = dsq;
                                best_grenade_pickup = ge;
                            }
                        } else if (dsq <= best_weapon_dist_sq) {
                            best_weapon_dist_sq = dsq;
                            best_weapon_pickup = ge;
                        }
                    }
                }

                // Prefer grenade refill if closer than weapon pickup, otherwise grab weapon.
                if (best_grenade_pickup != entt::null &&
                    (best_weapon_pickup == entt::null ||
                     best_grenade_dist_sq < best_weapon_dist_sq)) {
                    const auto& gw = registry.get<GroundWeaponComponent>(best_grenade_pickup);
                    const wope::i32 added =
                        std::min(gw.grenade_count, p_state.max_grenades - p_state.grenades);
                    p_state.grenades =
                        std::min(p_state.max_grenades, p_state.grenades + std::max(1, added));
                    registry.destroy(best_grenade_pickup);
                    sim_.events().enqueue<WeaponActionEvent>(
                        WeaponActionEvent{true, WeaponType::Grenade, WeaponActionKind::Pickup,
                                          p_pos});
                    sim_.spawn_floating_text(p_pos + wope::Vec2{0.0F, -12.0F}, "+FRAG",
                                             palette::kAcidYellow, 0.70F);
                } else if (best_weapon_pickup != entt::null) {
                    const GroundWeaponComponent picked =
                        registry.get<GroundWeaponComponent>(best_weapon_pickup);
                    registry.destroy(best_weapon_pickup);

                    // Drop previous weapon if holding one.
                    if (slot.weapon != WeaponType::Unarmed) {
                        const entt::entity dropped =
                            sim_.spawn_ground_weapon(p_pos, slot.weapon, slot.ammo);
                        if (registry.valid(dropped)) {
                            registry.get<GroundWeaponComponent>(dropped).pickup_delay = 0.35F;
                            registry.get<VelocityComponent>(dropped).vel = -aim_dir * 45.0F;
                        }
                        sim_.events().enqueue<WeaponActionEvent>(
                            WeaponActionEvent{true, slot.weapon, WeaponActionKind::Drop, p_pos});
                    }

                    const WeaponSpec& new_spec = weapon_spec(picked.weapon);
                    slot.weapon = picked.weapon;
                    slot.max_ammo = new_spec.max_ammo;
                    slot.ammo = new_spec.is_melee ? 0 : std::max(0, picked.ammo);
                    slot.fire_cooldown = 0.08F;

                    sim_.events().enqueue<WeaponActionEvent>(
                        WeaponActionEvent{true, slot.weapon, WeaponActionKind::Pickup, p_pos});
                    sim_.spawn_floating_text(p_pos + wope::Vec2{0.0F, -12.0F},
                                             new_spec.short_label, new_spec.accent_color, 0.70F);
                } else if (slot.weapon != WeaponType::Unarmed) {
                    // Throw current weapon spinning!
                    const WeaponType thrown_type = slot.weapon;
                    const wope::i32 thrown_ammo = slot.ammo;
                    const wope::Vec2 throw_origin =
                        safe_muzzle_origin(sim_, p_pos, aim_dir, 7.0F, RaycastChannel::Movement);
                    (void)sim_.spawn_thrown_weapon(throw_origin, aim_dir, thrown_type, thrown_ammo,
                                                   player);
                    slot.weapon = WeaponType::Unarmed;
                    slot.ammo = 0;
                    slot.max_ammo = 0;
                    slot.fire_cooldown = 0.12F;
                    sim_.events().enqueue<WeaponActionEvent>(
                        WeaponActionEvent{true, thrown_type, WeaponActionKind::Throw, p_pos});
                }
            }

            // Frag Grenade throw (G / Q).
            if (input.grenade_pressed && p_state.grenade_cooldown <= 0.0F) {
                if (p_state.grenades > 0) {
                    const wope::Vec2 g_origin =
                        safe_muzzle_origin(sim_, p_pos, aim_dir, 7.0F, RaycastChannel::Movement);
                    if (sim_.throw_grenade(player, true, g_origin, aim_dir)) {
                        --p_state.grenades;
                        p_state.grenade_cooldown = weapon_spec(WeaponType::Grenade).fire_cooldown;
                    }
                } else {
                    sim_.events().enqueue<WeaponActionEvent>(
                        WeaponActionEvent{true, WeaponType::Grenade, WeaponActionKind::DryFire,
                                          p_pos});
                    sim_.spawn_floating_text(p_pos + wope::Vec2{0.0F, -12.0F}, "NO FRAG",
                                             palette::kMutedSlate, 0.55F);
                    p_state.grenade_cooldown = 0.20F;
                }
            }

            // Primary attack (LMB / Space / Z).
            if ((input.attack_pressed || input.attack_held) && slot.fire_cooldown <= 0.0F) {
                const WeaponSpec& spec = weapon_spec(slot.weapon);
                if (spec.is_melee) {
                    sim_.fire_weapon(player, true, slot.weapon, p_pos, aim_dir);
                    slot.swing_side = -slot.swing_side;
                    slot.fire_cooldown = spec.fire_cooldown;
                    slot.attack_anim_timer = 0.16F;
                } else if (slot.ammo > 0) {
                    --slot.ammo;
                    const wope::Vec2 muzzle =
                        safe_muzzle_origin(sim_, p_pos, aim_dir, 7.0F, RaycastChannel::Bullet);
                    sim_.fire_weapon(player, true, slot.weapon, muzzle, aim_dir);
                    slot.fire_cooldown = spec.fire_cooldown;
                    slot.attack_anim_timer = 0.12F;
                } else if (input.attack_pressed) {
                    slot.fire_cooldown = 0.22F;
                    sim_.events().enqueue<WeaponActionEvent>(
                        WeaponActionEvent{true, slot.weapon, WeaponActionKind::DryFire, p_pos});
                    sim_.spawn_floating_text(p_pos + wope::Vec2{0.0F, -12.0F}, "EMPTY!",
                                             palette::kMutedSlate, 0.50F);
                }
            }
        }
    }

    // 2. Process active MeleeSwingComponent hitboxes (snapshot first for safe mutation).
    std::vector<entt::entity> swings{};
    for (const entt::entity se : registry.view<MeleeSwingComponent, PositionComponent>()) {
        swings.push_back(se);
    }

    std::vector<entt::entity> expired_swings{};
    for (const entt::entity se : swings) {
        if (!registry.valid(se)) {
            continue;
        }
        auto& swing = registry.get<MeleeSwingComponent>(se);
        auto& spos = registry.get<PositionComponent>(se);

        if (registry.valid(swing.owner) && registry.all_of<PositionComponent>(swing.owner)) {
            spos.pos = registry.get<PositionComponent>(swing.owner).pos;
        }

        if (!swing.has_applied_hit) {
            swing.has_applied_hit = true;
            const wope::Vec2 origin = spos.pos;
            const wope::Vec2 aim = wope::normalized_or(swing.aim_dir, wope::Vec2{1.0F, 0.0F});
            const wope::f32 cos_half = std::cos(swing.half_arc_rad);

            // Shatter glass tiles within melee arc.
            const wope::f32 base_ang = std::atan2(aim.y, aim.x);
            constexpr std::array<wope::f32, 5> kArcSamples = {-0.8F, -0.4F, 0.0F, 0.4F, 0.8F};
            for (const wope::f32 frac : kArcSamples) {
                const wope::Vec2 sdir = wope::angle_to_vec2(base_ang + frac * swing.half_arc_rad);
                for (wope::f32 r = 10.0F; r <= swing.range + 4.0F; r += 8.0F) {
                    const wope::Vec2 probe = origin + sdir * r;
                    const wope::i32 tx = sim_.level().world_to_tile_x(probe.x);
                    const wope::i32 ty = sim_.level().world_to_tile_y(probe.y);
                    if (sim_.level().is_tile_breakable_glass(tx, ty)) {
                        sim_.shatter_glass_tile(tx, ty, sdir);
                    }
                }
            }

            // Bash closed doors open in melee swing path.
            std::vector<entt::entity> hit_doors{};
            for (const entt::entity de :
                 registry.view<const DoorEntityComponent, const PositionComponent>()) {
                const auto& door = registry.get<const DoorEntityComponent>(de);
                if (!is_door_blocking(door)) {
                    continue;
                }
                const wope::Vec2 dpos = registry.get<const PositionComponent>(de).pos;
                const wope::Vec2 to_d = dpos - origin;
                const wope::f32 dlen = wope::length(to_d);
                if (dlen <= swing.range + 9.0F &&
                    (dlen <= 8.0F || wope::dot(to_d / dlen, aim) >= 0.05F)) {
                    hit_doors.push_back(de);
                }
            }
            for (const entt::entity de : hit_doors) {
                sim_.kick_door(de, aim, swing.from_player);
            }

            // Apply melee hit to enemies or player.
            if (swing.from_player) {
                std::vector<entt::entity> victims{};
                const auto e_view =
                    registry.view<const PositionComponent, const CircleColliderComponent,
                                  const HealthComponent, const EnemyAIComponent>();
                for (const entt::entity ee : e_view) {
                    const auto& ehp = e_view.get<const HealthComponent>(ee);
                    if (!ehp.alive) {
                        continue;
                    }
                    const auto& epos = e_view.get<const PositionComponent>(ee);
                    const auto& ecol = e_view.get<const CircleColliderComponent>(ee);
                    const wope::Vec2 delta = epos.pos - origin;
                    const wope::f32 dist = wope::length(delta);
                    if (dist > swing.range + ecol.radius) {
                        continue;
                    }
                    if (dist > ecol.radius + 6.0F) {
                        const wope::Vec2 to_e = delta / dist;
                        if (wope::dot(to_e, aim) < cos_half) {
                            continue;
                        }
                    }
                    if (!has_line_of_sight(sim_.level(), origin, epos.pos)) {
                        continue;
                    }
                    victims.push_back(ee);
                }

                bool hit_any = false;
                for (const entt::entity ee : victims) {
                    if (!registry.valid(ee)) {
                        continue;
                    }
                    const auto& eai = registry.get<EnemyAIComponent>(ee);
                    const auto& epos = registry.get<PositionComponent>(ee);
                    const wope::Vec2 hit_dir = wope::normalized_or(epos.pos - origin, aim);

                    if (swing.weapon == WeaponType::Unarmed) {
                        if (!eai.is_boss && eai.state == EnemyAIState::Stunned) {
                            // Ground finisher on knocked-down enemy!
                            sim_.spawn_floating_text(epos.pos + wope::Vec2{0.0F, -12.0F}, "KO!",
                                                     palette::kNeonPink, 0.75F);
                            sim_.damage_actor(ee, 140.0F, WeaponType::Unarmed,
                                              hit_dir * swing.knockback, origin);
                        } else if (!eai.is_boss) {
                            sim_.stun_enemy(ee, 1.85F, hit_dir * swing.knockback);
                            sim_.spawn_floating_text(epos.pos + wope::Vec2{0.0F, -12.0F}, "STUN!",
                                                     palette::kWarmCream, 0.60F);
                            sim_.damage_actor(ee, swing.damage, WeaponType::Unarmed,
                                              hit_dir * (swing.knockback * 0.5F), origin);
                        } else {
                            sim_.damage_actor(ee, swing.damage * 0.75F, WeaponType::Unarmed,
                                              hit_dir * 60.0F, origin);
                        }
                    } else {
                        // Baseball Bat: brutal instant kill on regular enemies, solid wallop on Boss.
                        sim_.damage_actor(ee, swing.damage, swing.weapon,
                                          hit_dir * swing.knockback, origin);
                    }
                    hit_any = true;
                }

                if (hit_any) {
                    const WeaponSpec& sp = weapon_spec(swing.weapon);
                    sim_.add_hitstop(swing.weapon == WeaponType::Bat ? 0.045F : 0.030F);
                    sim_.add_screen_shake(sp.shake_duration, sp.shake_intensity);
                }
            } else if (registry.valid(player) &&
                       registry.all_of<PositionComponent, CircleColliderComponent,
                                       HealthComponent>(player)) {
                const auto& php = registry.get<HealthComponent>(player);
                if (php.alive) {
                    const auto& ppos = registry.get<PositionComponent>(player);
                    const auto& pcol = registry.get<CircleColliderComponent>(player);
                    const wope::Vec2 delta = ppos.pos - origin;
                    const wope::f32 dist = wope::length(delta);
                    if (dist <= swing.range + pcol.radius &&
                        (dist <= pcol.radius + 5.0F ||
                         wope::dot(delta / dist, aim) >= cos_half) &&
                        has_line_of_sight(sim_.level(), origin, ppos.pos)) {
                        const wope::Vec2 hit_dir = wope::normalized_or(delta, aim);
                        sim_.damage_actor(player, swing.damage, swing.weapon,
                                          hit_dir * swing.knockback, origin);
                    }
                }
            }
        }

        swing.lifetime -= dt;
        if (swing.lifetime <= 0.0F) {
            expired_swings.push_back(se);
        }
    }

    for (const entt::entity se : expired_swings) {
        if (registry.valid(se)) {
            registry.destroy(se);
        }
    }

    // 3. Process ProjectileComponent (Pistol bullets, Shotgun pellets, Shrapnel).
    std::vector<entt::entity> projectiles{};
    for (const entt::entity pe :
         registry.view<PositionComponent, VelocityComponent, ProjectileComponent>()) {
        projectiles.push_back(pe);
    }

    std::vector<entt::entity> destroy_projectiles{};
    destroy_projectiles.reserve(projectiles.size());

    for (const entt::entity pe : projectiles) {
        if (!registry.valid(pe)) {
            continue;
        }
        auto& pos = registry.get<PositionComponent>(pe);
        const auto& vel = registry.get<VelocityComponent>(pe);
        auto& proj = registry.get<ProjectileComponent>(pe);

        proj.lifetime -= dt;
        if (proj.lifetime <= 0.0F) {
            destroy_projectiles.push_back(pe);
            continue;
        }

        const wope::Vec2 prev = pos.pos;
        const wope::Vec2 step_vec = vel.vel * dt;
        const wope::f32 step_len = wope::length(step_vec);
        const wope::Vec2 dir = wope::normalized_or(step_vec, wope::Vec2{1.0F, 0.0F});
        wope::f32 max_dist = step_len;
        bool hit_wall = false;
        wope::Vec2 wall_hit_pt = prev + step_vec;

        // Raycast against tiles, allowing bullets to shatter GlassWindow and keep flying!
        if (step_len > 1.0e-4F) {
            wope::Vec2 ray_origin = prev;
            wope::f32 traveled = 0.0F;
            for (wope::u32 pass = 0U; pass < 3U && traveled < step_len; ++pass) {
                const LevelRaycastHit hit = raycast_level(sim_.level(), ray_origin, dir,
                                                          step_len - traveled,
                                                          RaycastChannel::Bullet);
                if (!hit.hit) {
                    break;
                }
                if (sim_.level().is_tile_breakable_glass(hit.tile_x, hit.tile_y)) {
                    sim_.shatter_glass_tile(hit.tile_x, hit.tile_y, dir);
                    traveled += hit.distance + 1.0F;
                    ray_origin = prev + dir * traveled;
                    continue;
                }
                max_dist = traveled + hit.distance;
                hit_wall = true;
                wall_hit_pt = hit.point;
                break;
            }
        }

        // Check closed doors along [prev, prev + dir * max_dist].
        bool hit_door_stop = false;
        {
            wope::f32 door_t = 0.0F;
            wope::Vec2 door_pt{};
            wope::Vec2 door_norm{};
            const wope::Vec2 seg_end = prev + dir * max_dist;
            const entt::entity door_e = find_blocking_door_on_segment(registry, prev, seg_end,
                                                                      door_t, door_pt, door_norm);
            if (door_e != entt::null) {
                if (proj.source_weapon == WeaponType::Shotgun) {
                    // Shotgun blasts doors wide open!
                    sim_.kick_door(door_e, dir, proj.from_player);
                    sim_.spawn_particles(door_pt, palette::kWoodBrown, palette::kWarmCream, 6U,
                                         40.0F, 130.0F, 0.14F, 0.34F, 2U);
                } else {
                    max_dist *= door_t;
                    hit_door_stop = true;
                    wall_hit_pt = door_pt;
                    sim_.spawn_particles(door_pt, palette::kWoodBrown, palette::kAcidYellow, 4U,
                                         30.0F, 95.0F, 0.10F, 0.24F, 1U);
                }
            }
        }

        const wope::Vec2 clamped_end = prev + dir * max_dist;

        // Swept circle-vs-segment actor hit detection.
        entt::entity hit_actor = entt::null;
        wope::f32 best_t = 2.0F;
        wope::Vec2 best_hit_pt = clamped_end;

        if (proj.from_player) {
            const auto e_view =
                registry.view<const PositionComponent, const CircleColliderComponent,
                              const HealthComponent, const EnemyAIComponent>();
            for (const entt::entity ee : e_view) {
                if (ee == proj.owner) {
                    continue;
                }
                const auto& ehp = e_view.get<const HealthComponent>(ee);
                if (!ehp.alive) {
                    continue;
                }
                const auto& epos = e_view.get<const PositionComponent>(ee);
                const auto& ecol = e_view.get<const CircleColliderComponent>(ee);
                wope::f32 t = 0.0F;
                wope::Vec2 pt{};
                if (segment_hits_circle(prev, clamped_end, epos.pos, ecol.radius + proj.radius, t,
                                        pt) &&
                    t < best_t) {
                    best_t = t;
                    hit_actor = ee;
                    best_hit_pt = pt;
                }
            }
        } else if (registry.valid(player) &&
                   registry.all_of<PositionComponent, CircleColliderComponent, HealthComponent>(
                       player)) {
            const auto& php = registry.get<HealthComponent>(player);
            if (php.alive && player != proj.owner) {
                const auto& ppos = registry.get<PositionComponent>(player);
                const auto& pcol = registry.get<CircleColliderComponent>(player);
                wope::f32 t = 0.0F;
                wope::Vec2 pt{};
                if (segment_hits_circle(prev, clamped_end, ppos.pos, pcol.radius + proj.radius, t,
                                        pt)) {
                    hit_actor = player;
                    best_hit_pt = pt;
                }
            }
        }

        if (hit_actor != entt::null) {
            if (proj.from_player) {
                ++sim_.score_state_mut().shots_hit;
            }
            sim_.emit_tracer(prev, best_hit_pt, weapon_spec(proj.source_weapon).accent_color,
                             0.055F);
            sim_.damage_actor(hit_actor, proj.damage, proj.source_weapon, dir * proj.knockback,
                              proj.origin);
            destroy_projectiles.push_back(pe);
            continue;
        }

        if (hit_wall || hit_door_stop) {
            sim_.emit_tracer(prev, wall_hit_pt, palette::kWarmCream, 0.05F);
            if (hit_wall) {
                sim_.spawn_particles(wall_hit_pt, palette::kAcidYellow, palette::kWarmCream, 4U,
                                     35.0F, 110.0F, 0.08F, 0.22F, 1U);
            }
            destroy_projectiles.push_back(pe);
            continue;
        }

        pos.prev_pos = prev;
        pos.pos = clamped_end;
    }

    for (const entt::entity pe : destroy_projectiles) {
        if (registry.valid(pe)) {
            registry.destroy(pe);
        }
    }
}

// ============================================================================
// System 3: ExplosiveSystem
// ============================================================================

void ExplosiveSystem::update(entt::registry& registry, wope::f32 dt) {
    // 1. Update Frag Grenades (bounce cleanly off walls & closed doors, ticking fuse -> blast!).
    std::vector<entt::entity> grenades{};
    for (const entt::entity ge :
         registry.view<PositionComponent, VelocityComponent, GrenadeEntityComponent>()) {
        grenades.push_back(ge);
    }

    std::vector<entt::entity> detonated_grenades{};
    for (const entt::entity ge : grenades) {
        if (!registry.valid(ge)) {
            continue;
        }
        auto& pos = registry.get<PositionComponent>(ge);
        auto& vel = registry.get<VelocityComponent>(ge);
        auto& g = registry.get<GrenadeEntityComponent>(ge);

        pos.prev_pos = pos.pos;
        g.fuse_timer -= dt;
        g.spin_angle += (4.0F + wope::length(vel.vel) * 0.08F) * dt;

        // Vertical hop physics (gives crisp Hotline Miami bounce arcs).
        g.z_vel -= 220.0F * dt;
        g.z_height += g.z_vel * dt;
        if (g.z_height <= 0.0F) {
            g.z_height = 0.0F;
            if (std::abs(g.z_vel) > 20.0F) {
                g.z_vel = -g.z_vel * 0.48F;
                vel.vel *= 0.72F;
                ++g.bounce_count;
                sim_.events().enqueue<WeaponActionEvent>(
                    WeaponActionEvent{g.from_player, WeaponType::Grenade,
                                      WeaponActionKind::GrenadeBounce, pos.pos});
            } else {
                g.z_vel = 0.0F;
                vel.vel *= (1.0F - wope::exp_decay_factor(5.2F, dt));
            }
        }

        // Horizontal motion with wall / glass / closed-door bounces.
        wope::Vec2 next = pos.pos + vel.vel * dt;
        const wope::f32 speed = wope::length(vel.vel);
        const wope::Vec2 dir = wope::normalized_or(vel.vel, wope::Vec2{1.0F, 0.0F});

        // Fast airborne grenade shatters glass windows!
        if (speed > 65.0F && g.z_height >= 1.5F) {
            const wope::i32 tx = sim_.level().world_to_tile_x(next.x);
            const wope::i32 ty = sim_.level().world_to_tile_y(next.y);
            if (sim_.level().is_tile_breakable_glass(tx, ty)) {
                sim_.shatter_glass_tile(tx, ty, dir);
                vel.vel *= 0.84F;
            }
        }

        bool hit_wall = false;
        wope::Vec2 wall_normal{0.0F, 0.0F};
        next = resolve_circle_against_level(sim_.level(), next, 3.5F, &hit_wall, &wall_normal);
        if (hit_wall) {
            const wope::f32 vn = wope::dot(vel.vel, wall_normal);
            if (vn < 0.0F) {
                vel.vel -= wall_normal * (1.62F * vn);
            }
            vel.vel *= 0.62F;
            ++g.bounce_count;
            sim_.events().enqueue<WeaponActionEvent>(
                WeaponActionEvent{g.from_player, WeaponType::Grenade,
                                  WeaponActionKind::GrenadeBounce, next});
        }

        entt::entity hit_door = entt::null;
        wope::Vec2 door_normal{0.0F, 0.0F};
        next = resolve_circle_against_doors(registry, next, 3.5F, &hit_door, &door_normal);
        if (hit_door != entt::null) {
            const wope::f32 vn = wope::dot(vel.vel, door_normal);
            if (vn < 0.0F) {
                vel.vel -= door_normal * (1.62F * vn);
            }
            vel.vel *= 0.60F;
            ++g.bounce_count;
            sim_.events().enqueue<WeaponActionEvent>(
                WeaponActionEvent{g.from_player, WeaponType::Grenade,
                                  WeaponActionKind::GrenadeBounce, next});
        }

        pos.pos = next;

        if (g.fuse_timer <= 0.0F) {
            const wope::Vec2 blast_origin = pos.pos;
            const wope::f32 blast_radius = g.blast_radius;
            const wope::f32 blast_damage = g.damage;
            const entt::entity owner = g.owner;
            detonated_grenades.push_back(ge);
            sim_.trigger_explosion(blast_origin, blast_radius, blast_damage, false, owner);
        }
    }

    for (const entt::entity ge : detonated_grenades) {
        if (registry.valid(ge)) {
            registry.destroy(ge);
        }
    }

    // 2. Update Boss Rockets (high-speed explosive ordnance with smoke trail).
    std::vector<entt::entity> rockets{};
    for (const entt::entity re :
         registry.view<PositionComponent, VelocityComponent, RocketEntityComponent>()) {
        rockets.push_back(re);
    }

    const entt::entity player = sim_.player_entity();
    std::vector<entt::entity> detonated_rockets{};

    for (const entt::entity re : rockets) {
        if (!registry.valid(re)) {
            continue;
        }
        auto& pos = registry.get<PositionComponent>(re);
        const auto& vel = registry.get<VelocityComponent>(re);
        auto& r = registry.get<RocketEntityComponent>(re);

        const wope::Vec2 prev = pos.pos;
        const wope::Vec2 step_vec = vel.vel * dt;
        const wope::f32 step_len = wope::length(step_vec);
        const wope::Vec2 dir = wope::normalized_or(vel.vel, r.direction);
        r.direction = dir;
        r.lifetime -= dt;

        // Smoke trail & hot exhaust sparks.
        r.smoke_timer -= dt;
        if (r.smoke_timer <= 0.0F) {
            r.smoke_timer = 0.026F;
            const wope::Vec2 jitter{rng_range_f32(sim_.rng(), -8.0F, 8.0F),
                                    rng_range_f32(sim_.rng(), -8.0F, 8.0F)};
            sim_.emit_smoke_puff(prev - dir * 5.0F, -dir * 18.0F + jitter, palette::kConcreteDark,
                                 palette::kMutedSlate, palette::kWarmCream);
            sim_.spawn_particles(prev - dir * 6.0F, palette::kSunsetOrange, palette::kAcidYellow,
                                 1U, 15.0F, 45.0F, 0.06F, 0.14F, 2U);
        }

        bool detonate = (r.lifetime <= 0.0F);
        wope::Vec2 detonate_pos = prev + step_vec;

        // Detonate on solid walls, glass, OR LowCover pillars (gives player real cover lanes!).
        if (!detonate && step_len > 1.0e-4F) {
            const LevelRaycastHit hit =
                raycast_level(sim_.level(), prev, dir, step_len + r.radius * 0.5F,
                              RaycastChannel::Movement);
            if (hit.hit) {
                if (sim_.level().is_tile_breakable_glass(hit.tile_x, hit.tile_y)) {
                    sim_.shatter_glass_tile(hit.tile_x, hit.tile_y, dir);
                }
                detonate = true;
                detonate_pos = hit.point + hit.normal * 1.5F;
            }
        }

        // Detonate on closed doors.
        if (!detonate) {
            wope::f32 door_t = 0.0F;
            wope::Vec2 door_pt{};
            wope::Vec2 door_norm{};
            const entt::entity door_e =
                find_blocking_door_on_segment(registry, prev, detonate_pos, door_t, door_pt,
                                              door_norm);
            if (door_e != entt::null) {
                detonate = true;
                detonate_pos = door_pt + door_norm * 1.5F;
            }
        }

        // Detonate on direct hit with player (or enemy if non-boss rocket).
        if (!detonate && r.from_boss && registry.valid(player) &&
            registry.all_of<PositionComponent, CircleColliderComponent, HealthComponent>(player)) {
            const auto& php = registry.get<HealthComponent>(player);
            if (php.alive) {
                const auto& ppos = registry.get<PositionComponent>(player);
                const auto& pcol = registry.get<CircleColliderComponent>(player);
                wope::f32 t = 0.0F;
                wope::Vec2 pt{};
                if (segment_hits_circle(prev, detonate_pos, ppos.pos, pcol.radius + r.radius, t,
                                        pt)) {
                    detonate = true;
                    detonate_pos = pt;
                }
            }
        } else if (!detonate && !r.from_boss) {
            const auto e_view =
                registry.view<const PositionComponent, const CircleColliderComponent,
                              const HealthComponent, const EnemyAIComponent>();
            for (const entt::entity ee : e_view) {
                if (ee == r.owner) {
                    continue;
                }
                const auto& ehp = e_view.get<const HealthComponent>(ee);
                if (!ehp.alive) {
                    continue;
                }
                const auto& epos = e_view.get<const PositionComponent>(ee);
                const auto& ecol = e_view.get<const CircleColliderComponent>(ee);
                wope::f32 t = 0.0F;
                wope::Vec2 pt{};
                if (segment_hits_circle(prev, detonate_pos, epos.pos, ecol.radius + r.radius, t,
                                        pt)) {
                    detonate = true;
                    detonate_pos = pt;
                    break;
                }
            }
        }

        if (detonate) {
            const wope::f32 blast_r = r.blast_radius;
            const wope::f32 blast_dmg = r.damage;
            const bool from_boss = r.from_boss;
            const entt::entity owner = r.owner;
            detonated_rockets.push_back(re);
            sim_.trigger_explosion(detonate_pos, blast_r, blast_dmg, from_boss, owner);
        } else {
            pos.prev_pos = prev;
            pos.pos = detonate_pos;
        }
    }

    for (const entt::entity re : detonated_rockets) {
        if (registry.valid(re)) {
            registry.destroy(re);
        }
    }
}

// ============================================================================
// System 4: EnemyAISystem
// ============================================================================

void EnemyAISystem::update(entt::registry& registry, wope::f32 dt) {
    const entt::entity player = sim_.player_entity();
    bool player_alive = false;
    wope::Vec2 player_pos{0.0F, 0.0F};
    if (registry.valid(player) && registry.all_of<PositionComponent, HealthComponent>(player)) {
        const auto& php = registry.get<HealthComponent>(player);
        player_alive = php.alive;
        player_pos = registry.get<PositionComponent>(player).pos;
    }

    std::vector<entt::entity> enemies{};
    for (const entt::entity ee :
         registry.view<EnemyAIComponent, PositionComponent, VelocityComponent,
                       AimDirectionComponent, HealthComponent, WeaponSlotComponent>()) {
        enemies.push_back(ee);
    }

    const wope::ai::ObstacleSteerConfig steer_cfg{};

    for (const entt::entity ee : enemies) {
        if (!registry.valid(ee)) {
            continue;
        }
        auto& ai = registry.get<EnemyAIComponent>(ee);
        if (ai.is_boss) {
            continue;
        }
        const auto& hp = registry.get<HealthComponent>(ee);
        auto& pos = registry.get<PositionComponent>(ee);
        auto& vel = registry.get<VelocityComponent>(ee);
        auto& aim = registry.get<AimDirectionComponent>(ee);
        auto& slot = registry.get<WeaponSlotComponent>(ee);
        const auto& col = registry.get<CircleColliderComponent>(ee);
        auto& steer_comp = registry.get_or_emplace<EnemySteerComponent>(ee);

        if (!hp.alive) {
            vel.vel = wope::Vec2{0.0F, 0.0F};
            ai.state = EnemyAIState::Dead;
            continue;
        }

        // 1. Stunned / knocked down state.
        if (ai.state == EnemyAIState::Stunned) {
            vel.vel = wope::Vec2{0.0F, 0.0F};
            ai.stun_timer -= dt;
            if (ai.stun_timer <= 0.0F) {
                ai.stun_timer = 0.0F;
                ai.state = player_alive ? EnemyAIState::Alert : EnemyAIState::Idle;
                ai.reaction_timer = 0.35F;

                // Try grabbing an adjacent dropped weapon if disarmed.
                if (slot.weapon == WeaponType::Unarmed) {
                    entt::entity near_wep = entt::null;
                    wope::f32 best_dsq = 24.0F * 24.0F;
                    for (const entt::entity ge :
                         registry.view<const PositionComponent, const GroundWeaponComponent>()) {
                        const auto& gw = registry.get<const GroundWeaponComponent>(ge);
                        if (gw.is_grenade_pickup || gw.thrown_active) {
                            continue;
                        }
                        const wope::f32 dsq =
                            wope::distance_sq(pos.pos, registry.get<const PositionComponent>(ge).pos);
                        if (dsq < best_dsq) {
                            best_dsq = dsq;
                            near_wep = ge;
                        }
                    }
                    if (near_wep != entt::null) {
                        const GroundWeaponComponent picked =
                            registry.get<GroundWeaponComponent>(near_wep);
                        registry.destroy(near_wep);
                        slot.weapon = picked.weapon;
                        slot.max_ammo = weapon_spec(picked.weapon).max_ammo;
                        slot.ammo = picked.ammo;
                    }
                }
            }
            continue;
        }

        // 2. Vision perception (cone + proximity + line of sight + closed doors).
        bool sees_player = false;
        wope::f32 dist_to_player = 1.0e6F;
        wope::Vec2 to_player_dir{1.0F, 0.0F};

        if (player_alive) {
            const wope::Vec2 to_player = player_pos - pos.pos;
            dist_to_player = wope::length(to_player);
            to_player_dir = wope::normalized_or(to_player, aim.dir);

            const bool in_range = (dist_to_player <= ai.vision_range);
            const bool in_cone =
                (dist_to_player <= 26.0F) ||
                (wope::dot(to_player_dir, aim.dir) >= std::cos(ai.vision_half_angle_rad));
            const bool already_alert =
                (ai.state == EnemyAIState::Alert || ai.state == EnemyAIState::Attack);

            if (in_range && (in_cone || already_alert) &&
                has_clear_sight_with_doors(sim_, pos.pos, player_pos)) {
                sees_player = true;
                ai.last_known_player_pos = player_pos;
                if (!already_alert) {
                    ai.state = EnemyAIState::Alert;
                    switch (ai.archetype) {
                        case EnemyArchetype::BatThug:
                            ai.reaction_timer = 0.22F;
                            break;
                        case EnemyArchetype::PistolMobster:
                            ai.reaction_timer = 0.30F;
                            break;
                        case EnemyArchetype::ShotgunEnforcer:
                            ai.reaction_timer = 0.36F;
                            break;
                        default:
                            ai.reaction_timer = 0.30F;
                            break;
                    }
                    sim_.spawn_floating_text(pos.pos + wope::Vec2{0.0F, -11.0F}, "!",
                                             palette::kDangerRed, 0.55F);
                }
            }
        }

        // Helper to steer toward a target and optionally open closed doors in the way.
        auto steer_toward = [&](wope::Vec2 target, wope::f32 speed, bool can_open_doors) {
            const wope::f32 step_dist = speed * dt;
            const auto res = wope::ai::step_obstacle_steer(
                steer_comp.steer, pos.pos, target, step_dist, dt, steer_cfg,
                [&](wope::Vec2 cand) {
                    return is_circle_blocked_for_ai(sim_, cand, col.radius, !can_open_doors);
                });
            if (res.moved) {
                vel.vel = res.dir * speed;
                ai.walk_cycle += dt * (speed * 0.13F);
            } else {
                vel.vel = wope::Vec2{0.0F, 0.0F};
            }

            if (can_open_doors) {
                const wope::Vec2 look_dir =
                    res.moved ? res.dir : wope::normalized_or(target - pos.pos, aim.dir);
                const entt::entity door_e =
                    sim_.find_blocking_door_at(pos.pos + look_dir * 8.0F, col.radius + 2.0F);
                if (door_e != entt::null && !registry.get<DoorEntityComponent>(door_e).locked) {
                    sim_.kick_door(door_e, look_dir, false);
                }
            }
        };

        // 3. State execution.
        switch (ai.state) {
            case EnemyAIState::Idle: {
                vel.vel = wope::Vec2{0.0F, 0.0F};
                if (ai.has_patrol_target) {
                    ai.state = EnemyAIState::Patrol;
                }
                break;
            }

            case EnemyAIState::Patrol: {
                if (!ai.has_patrol_target) {
                    ai.state = EnemyAIState::Idle;
                    vel.vel = wope::Vec2{0.0F, 0.0F};
                    break;
                }
                if (steer_comp.patrol_pause_timer > 0.0F) {
                    steer_comp.patrol_pause_timer -= dt;
                    vel.vel = wope::Vec2{0.0F, 0.0F};
                    break;
                }
                const wope::Vec2 wp = ai.patrol_heading_to_target ? ai.patrol_target : ai.home_pos;
                if (wope::distance_sq(pos.pos, wp) <= 64.0F) {
                    ai.patrol_heading_to_target = !ai.patrol_heading_to_target;
                    steer_comp.patrol_pause_timer = 0.75F;
                    vel.vel = wope::Vec2{0.0F, 0.0F};
                } else {
                    steer_toward(wp, ai.move_speed * 0.55F, false);
                    if (wope::length_sq(vel.vel) > 1.0F) {
                        const wope::f32 desired_ang = std::atan2(vel.vel.y, vel.vel.x);
                        aim.angle_rad = wope::move_toward_angle(aim.angle_rad, desired_ang, 5.5F * dt);
                        aim.dir = wope::angle_to_vec2(aim.angle_rad);
                    }
                }
                break;
            }

            case EnemyAIState::Investigate: {
                ai.state_timer -= dt;
                if (wope::distance_sq(pos.pos, ai.last_known_player_pos) <= 196.0F ||
                    ai.state_timer <= 0.0F) {
                    ai.has_heard_sound = false;
                    ai.state = ai.has_patrol_target ? EnemyAIState::Patrol : EnemyAIState::Idle;
                    vel.vel = wope::Vec2{0.0F, 0.0F};
                } else {
                    steer_toward(ai.last_known_player_pos, ai.move_speed * 0.84F, true);
                    if (wope::length_sq(vel.vel) > 1.0F) {
                        const wope::f32 desired_ang = std::atan2(vel.vel.y, vel.vel.x);
                        aim.angle_rad = wope::move_toward_angle(aim.angle_rad, desired_ang, 7.5F * dt);
                        aim.dir = wope::angle_to_vec2(aim.angle_rad);
                    }
                }
                break;
            }

            case EnemyAIState::Alert:
            case EnemyAIState::Attack: {
                if (!player_alive) {
                    ai.state = EnemyAIState::Idle;
                    vel.vel = wope::Vec2{0.0F, 0.0F};
                    break;
                }

                if (ai.reaction_timer > 0.0F) {
                    ai.reaction_timer = std::max(0.0F, ai.reaction_timer - dt);
                }

                const WeaponSpec& spec = weapon_spec(slot.weapon);

                if (sees_player) {
                    ai.state = EnemyAIState::Attack;
                    const wope::f32 target_ang = std::atan2(to_player_dir.y, to_player_dir.x);
                    aim.angle_rad = wope::move_toward_angle(aim.angle_rad, target_ang, 11.0F * dt);
                    aim.dir = wope::angle_to_vec2(aim.angle_rad);

                    if (spec.is_melee) {
                        const wope::f32 attack_dist = spec.range + kPlayerRadius - 2.0F;
                        if (dist_to_player > attack_dist * 0.85F) {
                            steer_toward(player_pos, ai.move_speed, true);
                        } else {
                            vel.vel = wope::Vec2{0.0F, 0.0F};
                        }
                        if (dist_to_player <= attack_dist && ai.reaction_timer <= 0.0F &&
                            slot.fire_cooldown <= 0.0F) {
                            sim_.fire_weapon(ee, false, slot.weapon, pos.pos, aim.dir);
                            slot.swing_side = -slot.swing_side;
                            slot.fire_cooldown = spec.fire_cooldown * 1.45F;
                            slot.attack_anim_timer = 0.16F;
                        }
                    } else {
                        // Ranged enemy (PistolMobster / ShotgunEnforcer).
                        const wope::f32 ideal_max =
                            (slot.weapon == WeaponType::Shotgun) ? 104.0F : 152.0F;
                        const wope::f32 ideal_min =
                            (slot.weapon == WeaponType::Shotgun) ? 56.0F : 76.0F;

                        if (dist_to_player > ideal_max) {
                            steer_toward(player_pos, ai.move_speed * 0.90F, true);
                        } else if (dist_to_player < ideal_min) {
                            const wope::Vec2 back_target = pos.pos - to_player_dir * 32.0F;
                            steer_toward(back_target, ai.move_speed * 0.55F, false);
                        } else {
                            vel.vel = wope::Vec2{0.0F, 0.0F};
                        }

                        const bool aimed = (wope::dot(aim.dir, to_player_dir) >= 0.92F);
                        if (aimed && ai.reaction_timer <= 0.0F && slot.fire_cooldown <= 0.0F &&
                            dist_to_player <= spec.range * 0.92F) {
                            if (slot.ammo <= 0) {
                                slot.ammo = spec.max_ammo;
                                slot.fire_cooldown = 1.05F;
                                sim_.spawn_floating_text(pos.pos + wope::Vec2{0.0F, -11.0F},
                                                         "RELOAD", palette::kMutedSlate, 0.55F);
                            } else {
                                --slot.ammo;
                                const wope::Vec2 muzzle = safe_muzzle_origin(
                                    sim_, pos.pos, aim.dir, 7.0F, RaycastChannel::Bullet);
                                sim_.fire_weapon(ee, false, slot.weapon, muzzle, aim.dir);
                                const wope::f32 enemy_cadence_mul =
                                    (slot.weapon == WeaponType::Shotgun) ? 1.95F : 2.25F;
                                slot.fire_cooldown = spec.fire_cooldown * enemy_cadence_mul;
                                slot.attack_anim_timer = 0.14F;
                            }
                        }
                    }
                } else {
                    // Lost sight: aggressively pursue last known player position.
                    if (wope::distance_sq(pos.pos, ai.last_known_player_pos) <= 144.0F) {
                        ai.state = EnemyAIState::Investigate;
                        ai.state_timer = 2.6F;
                        vel.vel = wope::Vec2{0.0F, 0.0F};
                    } else {
                        steer_toward(ai.last_known_player_pos, ai.move_speed, true);
                        if (wope::length_sq(vel.vel) > 1.0F) {
                            const wope::f32 desired_ang = std::atan2(vel.vel.y, vel.vel.x);
                            aim.angle_rad =
                                wope::move_toward_angle(aim.angle_rad, desired_ang, 8.5F * dt);
                            aim.dir = wope::angle_to_vec2(aim.angle_rad);
                        }
                    }
                }
                break;
            }

            case EnemyAIState::Stunned:
            case EnemyAIState::Dead:
            default:
                break;
        }
    }
}

// ============================================================================
// System 5: BossAISystem
// ============================================================================

void BossAISystem::update(entt::registry& registry, wope::f32 dt) {
    const entt::entity boss_e = sim_.boss_entity();
    if (!registry.valid(boss_e) ||
        !registry.all_of<BossAIComponent, EnemyAIComponent, PositionComponent, VelocityComponent,
                         AimDirectionComponent, HealthComponent, WeaponSlotComponent,
                         CircleColliderComponent>(boss_e)) {
        return;
    }

    auto& boss = registry.get<BossAIComponent>(boss_e);
    auto& ai = registry.get<EnemyAIComponent>(boss_e);
    const auto& hp = registry.get<HealthComponent>(boss_e);
    const auto& pos = registry.get<PositionComponent>(boss_e);
    auto& vel = registry.get<VelocityComponent>(boss_e);
    auto& aim = registry.get<AimDirectionComponent>(boss_e);
    auto& slot = registry.get<WeaponSlotComponent>(boss_e);
    const auto& col = registry.get<CircleColliderComponent>(boss_e);
    auto& steer_comp = registry.get_or_emplace<EnemySteerComponent>(boss_e);
    auto& support = registry.get_or_emplace<BossSupportComponent>(boss_e);

    if (!hp.alive) {
        vel.vel = wope::Vec2{0.0F, 0.0F};
        return;
    }

    const entt::entity player = sim_.player_entity();
    if (!registry.valid(player) || !registry.all_of<PositionComponent, HealthComponent>(player) ||
        !registry.get<HealthComponent>(player).alive) {
        vel.vel = wope::Vec2{0.0F, 0.0F};
        return;
    }

    const wope::Vec2 player_pos = registry.get<PositionComponent>(player).pos;
    const wope::Vec2 to_player = player_pos - pos.pos;
    const wope::f32 dist_to_player = wope::length(to_player);
    const wope::Vec2 to_player_dir = wope::normalized_or(to_player, aim.dir);
    ai.state = EnemyAIState::Attack;
    ai.last_known_player_pos = player_pos;

    if (support.resupply_cooldown > 0.0F) {
        support.resupply_cooldown = std::max(0.0F, support.resupply_cooldown - dt);
    }

    // Helper: ensure arena never starves the player of weapons/grenades during the 900 HP fight.
    auto maybe_resupply_arena = [&](bool force) {
        if (!force && support.resupply_cooldown > 0.0F) {
            return;
        }
        wope::u32 pickup_count = 0U;
        for (const entt::entity ge : registry.view<const GroundWeaponComponent>()) {
            if (!registry.get<const GroundWeaponComponent>(ge).thrown_active) {
                ++pickup_count;
            }
        }
        if (force || pickup_count < 2U) {
            const wope::Vec2 drop_wep = find_walkable_spawn_near(
                sim_.level(), sim_.rng(), player_pos + wope::Vec2{48.0F, -32.0F}, pos.pos, 48.0F,
                6.0F);
            const WeaponType wt =
                (sim_.rng().next_range(2U) == 0U) ? WeaponType::Shotgun : WeaponType::Pistol;
            (void)sim_.spawn_ground_weapon(drop_wep, wt, -1);

            const wope::Vec2 drop_frag = find_walkable_spawn_near(
                sim_.level(), sim_.rng(), player_pos + wope::Vec2{-48.0F, 32.0F}, pos.pos, 48.0F,
                6.0F);
            (void)sim_.spawn_grenade_pickup(drop_frag, 2);
            sim_.spawn_floating_text(drop_wep + wope::Vec2{0.0F, -10.0F}, "SUPPLY!",
                                     palette::kNeonCyan, 0.90F);
            support.resupply_cooldown = 9.0F;
        }
    };

    // 1. Check 3-Phase Boss HP Thresholds (100%->66%->33%).
    const wope::f32 hp_ratio = (hp.max_hp > 0.0F) ? (hp.hp / hp.max_hp) : 0.0F;

    if (hp_ratio <= 0.66F && !boss.phase2_triggered) {
        boss.phase2_triggered = true;
        boss.phase = BossPhase::Phase2;
        boss.pattern = BossAttackPattern::ShockwaveRecover;
        boss.pattern_timer = 0.65F;
        boss.salvo_remaining = 0U;
        boss.telegraph_timer = 0.0F;

        sim_.add_screen_shake(0.32F, 6.2F);
        sim_.add_hitstop(0.05F);
        sim_.spawn_particles(pos.pos, palette::kNeonMagenta, palette::kAcidYellow, 22U, 45.0F,
                             170.0F, 0.22F, 0.55F, 2U);
        sim_.show_banner("PHASE 2 - ROCKET SALVO!", 2.2F, palette::kNeonMagenta);
        sim_.events().enqueue<BossPhaseEvent>(
            BossPhaseEvent{boss_e, BossPhase::Phase2, pos.pos, hp_ratio});
        maybe_resupply_arena(true);
    }

    if (hp_ratio <= 0.33F && !boss.phase3_triggered) {
        boss.phase3_triggered = true;
        boss.phase = BossPhase::Phase3;
        boss.pattern = BossAttackPattern::ShockwaveRecover;
        boss.pattern_timer = 0.72F;
        boss.salvo_remaining = 0U;
        boss.telegraph_timer = 0.0F;

        sim_.add_screen_shake(0.40F, 7.8F);
        sim_.add_hitstop(0.06F);
        sim_.spawn_particles(pos.pos, palette::kDangerRed, palette::kAcidYellow, 28U, 55.0F,
                             200.0F, 0.25F, 0.62F, 2U);
        sim_.show_banner("PHASE 3 - OVERDRIVE!", 2.4F, palette::kDangerRed);
        sim_.events().enqueue<BossPhaseEvent>(
            BossPhaseEvent{boss_e, BossPhase::Phase3, pos.pos, hp_ratio});

        // Call backup thugs (sensibly capped to at most 2 alive non-boss guards).
        const wope::u32 current_guards =
            (sim_.alive_enemy_count() > 1U) ? (sim_.alive_enemy_count() - 1U) : 0U;
        if (current_guards < 2U && support.reinforcements_spawned < 4U) {
            const wope::u32 to_spawn = std::min(2U - current_guards, 2U);
            for (wope::u32 i = 0U; i < to_spawn; ++i) {
                const wope::Vec2 sp = find_walkable_spawn_near(
                    sim_.level(), sim_.rng(), pos.pos + wope::Vec2{i == 0U ? -56.0F : 56.0F, 0.0F},
                    player_pos, 72.0F, kEnemyRadius);
                EnemySpawnSpec spec{};
                spec.tile_x = sim_.level().world_to_tile_x(sp.x);
                spec.tile_y = sim_.level().world_to_tile_y(sp.y);
                spec.archetype =
                    (i == 0U) ? EnemyArchetype::BatThug : EnemyArchetype::PistolMobster;
                spec.weapon = (i == 0U) ? WeaponType::Bat : WeaponType::Pistol;
                spec.facing_angle_rad = std::atan2(player_pos.y - sp.y, player_pos.x - sp.x);
                const entt::entity guard = sim_.spawn_enemy(spec);
                if (registry.valid(guard)) {
                    auto& gai = registry.get<EnemyAIComponent>(guard);
                    gai.state = EnemyAIState::Alert;
                    gai.last_known_player_pos = player_pos;
                    gai.reaction_timer = 0.45F;
                    ++support.reinforcements_spawned;
                    ++sim_.score_state_mut().total_enemies_in_stage;
                }
            }
        }
        maybe_resupply_arena(true);
    }

    // Periodic ammo resupply check in Phase 2 & Phase 3.
    if (boss.phase != BossPhase::Phase1) {
        maybe_resupply_arena(false);
    }

    // 2. Anti-hug melee shockwave knockback in Phase 2 & Phase 3.
    if (boss.phase != BossPhase::Phase1 && dist_to_player < 34.0F &&
        boss.pattern != BossAttackPattern::ShockwaveRecover && slot.fire_cooldown <= 0.0F) {
        boss.pattern = BossAttackPattern::ShockwaveRecover;
        boss.pattern_timer = 0.55F;
        boss.salvo_remaining = 0U;
        boss.telegraph_timer = 0.0F;
        slot.fire_cooldown = 1.80F;

        sim_.add_screen_shake(0.20F, 5.2F);
        sim_.spawn_particles(pos.pos, palette::kDangerRed, palette::kSunsetOrange, 16U, 60.0F,
                             170.0F, 0.16F, 0.36F, 2U);
        sim_.spawn_floating_text(pos.pos + wope::Vec2{0.0F, -16.0F}, "SHOCKWAVE!",
                                 palette::kDangerRed, 0.70F);
        sim_.damage_actor(player, 35.0F, WeaponType::Unarmed, to_player_dir * 260.0F, pos.pos);
        return;
    }

    // 3. Boss Attack Pattern State Machine.
    const wope::ai::ObstacleSteerConfig steer_cfg{};
    const wope::f32 boss_speed = (boss.phase == BossPhase::Phase3)
                                     ? (ai.move_speed * 1.25F)
                                     : ((boss.phase == BossPhase::Phase2)
                                            ? (ai.move_speed * 1.10F)
                                            : ai.move_speed);

    auto emit_telegraph_line = [&]() {
        const LevelRaycastHit ray =
            raycast_level(sim_.level(), pos.pos, aim.dir, 360.0F, RaycastChannel::Movement);
        const wope::Vec2 end_pt = ray.hit ? ray.point : (pos.pos + aim.dir * 360.0F);
        const wope::f32 charge_progress =
            (boss.telegraph_duration > 1.0e-4F)
                ? std::clamp(1.0F - boss.telegraph_timer / boss.telegraph_duration, 0.0F, 1.0F)
                : 1.0F;
        sim_.emit_rocket_telegraph(pos.pos + aim.dir * 10.0F, end_pt, 16.0F, 0.08F,
                                   charge_progress);
    };

    switch (boss.pattern) {
        case BossAttackPattern::Reposition: {
            const wope::f32 target_ang = std::atan2(to_player_dir.y, to_player_dir.x);
            aim.angle_rad = wope::move_toward_angle(aim.angle_rad, target_ang, 7.5F * dt);
            aim.dir = wope::angle_to_vec2(aim.angle_rad);

            // Strafe perpendicular while maintaining ideal medium-long rocket distance.
            const wope::Vec2 perp{-to_player_dir.y * boss.strafe_dir,
                                  to_player_dir.x * boss.strafe_dir};
            wope::Vec2 desired = perp;
            if (dist_to_player > 165.0F) {
                desired = wope::normalized_or(desired + to_player_dir * 0.85F, to_player_dir);
            } else if (dist_to_player < 78.0F) {
                desired = wope::normalized_or(desired - to_player_dir * 0.85F, -to_player_dir);
            }
            const wope::Vec2 move_target = pos.pos + desired * 48.0F;
            const auto res = wope::ai::step_obstacle_steer(
                steer_comp.steer, pos.pos, move_target, boss_speed * dt, dt, steer_cfg,
                [&](wope::Vec2 cand) {
                    return is_circle_blocked_for_ai(sim_, cand, col.radius, true);
                });
            if (res.moved) {
                vel.vel = res.dir * boss_speed;
                ai.walk_cycle += dt * 7.5F;
            } else {
                boss.strafe_dir = -boss.strafe_dir;
                vel.vel = wope::Vec2{0.0F, 0.0F};
            }

            boss.pattern_timer -= dt;
            if (boss.pattern_timer <= 0.0F) {
                boss.locked_target_pos = player_pos;
                boss.strafe_dir = -boss.strafe_dir;

                if (boss.phase == BossPhase::Phase1) {
                    boss.pattern = BossAttackPattern::AimRocket;
                    boss.telegraph_duration = 0.85F;
                    boss.telegraph_timer = boss.telegraph_duration;
                    boss.salvo_remaining = 1U;
                } else if (boss.phase == BossPhase::Phase2) {
                    boss.pattern = BossAttackPattern::BarrageTelegraph;
                    boss.telegraph_duration = 0.65F;
                    boss.telegraph_timer = boss.telegraph_duration;
                    boss.salvo_remaining = 2U + sim_.rng().next_range(2U);  // 2-3 rockets
                } else {
                    boss.pattern = BossAttackPattern::BarrageTelegraph;
                    boss.telegraph_duration = 0.46F;
                    boss.telegraph_timer = boss.telegraph_duration;
                    boss.salvo_remaining = 3U + sim_.rng().next_range(2U);  // 3-4 rockets
                }
                emit_telegraph_line();
                sim_.events().enqueue<WeaponActionEvent>(WeaponActionEvent{
                    .is_player = false,
                    .weapon = WeaponType::BossRocketLauncher,
                    .action = WeaponActionKind::BossTelegraph,
                    .position = pos.pos,
                });
            }
            break;
        }

        case BossAttackPattern::AimRocket:
        case BossAttackPattern::BarrageTelegraph: {
            vel.vel = wope::Vec2{0.0F, 0.0F};
            const wope::f32 progress =
                (boss.telegraph_duration > 1.0e-4F)
                    ? (1.0F - boss.telegraph_timer / boss.telegraph_duration)
                    : 1.0F;

            // Track player during first 60% of charge, then lock final vector so player can dodge!
            if (progress < 0.60F) {
                boss.locked_target_pos = player_pos;
                const wope::f32 target_ang = std::atan2(to_player_dir.y, to_player_dir.x);
                aim.angle_rad = wope::move_toward_angle(aim.angle_rad, target_ang, 8.5F * dt);
                aim.dir = wope::angle_to_vec2(aim.angle_rad);
            }

            emit_telegraph_line();

            boss.telegraph_timer -= dt;
            if (boss.telegraph_timer <= 0.0F) {
                boss.telegraph_timer = 0.0F;
                if (boss.pattern == BossAttackPattern::AimRocket) {
                    boss.pattern = BossAttackPattern::FireRocket;
                } else {
                    boss.pattern = BossAttackPattern::BarrageFire;
                    boss.salvo_interval_timer = 0.0F;
                }
            }
            break;
        }

        case BossAttackPattern::FireRocket: {
            vel.vel = wope::Vec2{0.0F, 0.0F};
            const wope::Vec2 r_origin = safe_muzzle_origin(
                sim_, pos.pos, aim.dir, col.radius + 4.0F, RaycastChannel::Movement);
            (void)sim_.spawn_boss_rocket(boss_e, r_origin, aim.dir);
            vel.knockback_vel -= aim.dir * 50.0F;
            slot.attack_anim_timer = 0.22F;
            boss.pattern = BossAttackPattern::Reposition;
            boss.pattern_timer = 1.25F;
            break;
        }

        case BossAttackPattern::BarrageFire: {
            vel.vel = wope::Vec2{0.0F, 0.0F};
            boss.salvo_interval_timer -= dt;
            if (boss.salvo_interval_timer <= 0.0F && boss.salvo_remaining > 0U) {
                // Slight fan spread on multi-rocket salvos.
                wope::f32 spread = 0.0F;
                if (boss.phase == BossPhase::Phase2) {
                    const wope::i32 idx = static_cast<wope::i32>(boss.salvo_remaining % 3U) - 1;
                    spread = static_cast<wope::f32>(idx) * 0.16F;
                } else {
                    // Phase 3 re-acquires gently between rockets with narrow aggressive spread.
                    const wope::f32 target_ang = std::atan2(to_player_dir.y, to_player_dir.x);
                    aim.angle_rad = wope::move_toward_angle(aim.angle_rad, target_ang, 0.28F);
                    aim.dir = wope::angle_to_vec2(aim.angle_rad);
                    spread = rng_range_f32(sim_.rng(), -0.11F, 0.11F);
                }

                const wope::Vec2 fire_dir = wope::rotate_vec2(aim.dir, spread);
                const wope::Vec2 r_origin = safe_muzzle_origin(
                    sim_, pos.pos, fire_dir, col.radius + 4.0F, RaycastChannel::Movement);
                (void)sim_.spawn_boss_rocket(boss_e, r_origin, fire_dir);
                vel.knockback_vel -= fire_dir * 38.0F;
                slot.attack_anim_timer = 0.18F;
                --boss.salvo_remaining;
                boss.salvo_interval_timer = (boss.phase == BossPhase::Phase3) ? 0.22F : 0.30F;
            }

            if (boss.salvo_remaining == 0U) {
                boss.pattern = BossAttackPattern::Reposition;
                boss.pattern_timer = (boss.phase == BossPhase::Phase3) ? 0.72F : 1.05F;
            }
            break;
        }

        case BossAttackPattern::ShockwaveRecover: {
            vel.vel = wope::Vec2{0.0F, 0.0F};
            boss.pattern_timer -= dt;
            if (boss.pattern_timer <= 0.0F) {
                boss.pattern = BossAttackPattern::Reposition;
                boss.pattern_timer = (boss.phase == BossPhase::Phase3) ? 0.45F : 0.65F;
            }
            break;
        }
    }
}

// ============================================================================
// System 6: ProgressionScoreSystem
// ============================================================================

void ProgressionScoreSystem::update(entt::registry& registry, wope::f32 dt) {
    (void)registry;
    if (sim_.game_state() != GameState::Playing) {
        return;
    }

    auto& score = sim_.score_state_mut();
    score.stage_elapsed_sec += dt;

    // Combo window decay.
    if (score.combo_count > 0U) {
        score.combo_timer -= dt;
        if (score.combo_timer <= 0.0F) {
            score.combo_timer = 0.0F;
            score.combo_count = 0U;
        }
    }

    // Check if all hostiles in the stage have been eliminated.
    const wope::u32 remaining = sim_.alive_enemy_count();
    if (remaining == 0U && !sim_.stage_enemies_cleared()) {
        sim_.mark_stage_enemies_cleared(true);

        // Award time par bonus and max-combo style bonus.
        const LevelMetadata& meta = sim_.level().metadata;
        wope::u32 bonus = score.max_combo * 250U;
        if (score.stage_elapsed_sec < meta.par_time_sec) {
            bonus += static_cast<wope::u32>((meta.par_time_sec - score.stage_elapsed_sec) * 35.0F);
        }
        score.stage_score += bonus;
        score.total_score += bonus;

        sim_.show_banner("STAGE CLEAR - GET TO CAR!", 4.0F, palette::kNeonCyan);
    }

    // Once all hostiles are dead, reaching the ExitZone (getaway car) finishes the stage.
    if (sim_.stage_enemies_cleared() && sim_.is_player_in_exit_zone()) {
        const StageRank rank = compute_stage_rank(score.stage_score, sim_.level().metadata);
        const bool is_final = (sim_.current_level_index() + 1U >= level_count());
        sim_.events().enqueue<LevelClearedEvent>(LevelClearedEvent{
            .level_index = sim_.current_level_index(),
            .stage_score = score.stage_score,
            .max_combo = score.max_combo,
            .clear_time_sec = score.stage_elapsed_sec,
            .rank = rank,
            .is_final_level = is_final,
        });
        sim_.set_game_state(is_final ? GameState::Victory : GameState::StageClear);
    }
}

// ============================================================================
// FpcSimulation Lifecycle & Core Methods
// ============================================================================

FpcSimulation::FpcSimulation(wope::u64 rng_seed) : rng_(rng_seed) {
    systems_.reserve(6U);
    systems_.push_back(std::make_unique<MovementCollisionSystem>(*this));
    systems_.push_back(std::make_unique<WeaponCombatSystem>(*this));
    systems_.push_back(std::make_unique<ExplosiveSystem>(*this));
    systems_.push_back(std::make_unique<EnemyAISystem>(*this));
    systems_.push_back(std::make_unique<BossAISystem>(*this));
    systems_.push_back(std::make_unique<ProgressionScoreSystem>(*this));

    load_level(0U, false);
    game_state_ = GameState::Title;
}

void FpcSimulation::start_new_game(wope::u64 rng_seed) {
    rng_ = wope::DeterministicRng(rng_seed);
    score_ = ComboScoreState{};
    tick_count_ = 0U;
    load_level(0U, true);
}

void FpcSimulation::load_level(wope::u32 level_index, bool show_briefing) {
    const wope::u32 count = level_count();
    level_index_ = (count > 0U) ? std::min(level_index, count - 1U) : 0U;
    level_ = build_level(level_index_);

    registry_.clear();
    events_.dispatcher().clear();

    tracers_.clear();
    melee_arcs_.clear();
    rocket_telegraphs_.clear();
    muzzle_flashes_.clear();
    pulse_rings_.clear();
    explosions_.clear();
    smoke_puffs_.clear();
    banner_.clear();

    player_entity_ = entt::null;
    boss_entity_ = entt::null;
    stage_enemies_cleared_ = false;
    door_kicked_this_tick_ = false;
    hitstop_timer_ = 0.0F;
    damage_flash_timer_ = 0.0F;
    shake_timer_ = 0.0F;
    shake_max_duration_ = 0.0F;
    shake_intensity_ = 0.0F;
    camera_shake_offset_ = wope::Vec2{0.0F, 0.0F};
    camera_look_offset_ = wope::Vec2{0.0F, 0.0F};
    stage_clear_pulse_ = 0.0F;
    next_decal_order_ = 0;

    const wope::u32 carry_total_score = score_.total_score;
    score_ = ComboScoreState{};
    score_.total_score = carry_total_score;

    populate_level_entities();

    // Immediately snap camera onto player spawn.
    const wope::f32 world_w = level_.world_width();
    const wope::f32 world_h = level_.world_height();
    const wope::f32 view_w = static_cast<wope::f32>(kScreenWidth);
    const wope::f32 view_h = static_cast<wope::f32>(kPlayfieldHeight);
    wope::Vec2 cam_tl{level_.player_spawn.x - view_w * 0.5F,
                      level_.player_spawn.y - view_h * 0.5F};
    if (world_w <= view_w) {
        cam_tl.x = (world_w - view_w) * 0.5F;
    } else {
        cam_tl.x = std::clamp(cam_tl.x, 0.0F, world_w - view_w);
    }
    if (world_h <= view_h) {
        cam_tl.y = (world_h - view_h) * 0.5F;
    } else {
        cam_tl.y = std::clamp(cam_tl.y, 0.0F, world_h - view_h);
    }
    camera_top_left_ = cam_tl;

    game_state_ = show_briefing ? GameState::PhoneBriefing : GameState::Playing;
    if (!show_briefing) {
        show_banner(level_.metadata.code_name, 2.0F, level_.metadata.accent_primary);
    }
}

void FpcSimulation::restart_current_level(bool show_briefing) {
    const wope::u32 deaths = score_.deaths_in_stage;
    const wope::u32 total_before =
        (score_.total_score >= score_.stage_score) ? (score_.total_score - score_.stage_score) : 0U;
    score_.total_score = total_before;
    load_level(level_index_, show_briefing);
    score_.deaths_in_stage = deaths;
}

void FpcSimulation::begin_playing_from_briefing() {
    if (game_state_ == GameState::PhoneBriefing) {
        game_state_ = GameState::Playing;
        show_banner(level_.metadata.code_name, 2.0F, level_.metadata.accent_primary);
    }
}

void FpcSimulation::advance_to_next_level() {
    if (level_index_ + 1U < level_count()) {
        load_level(level_index_ + 1U, true);
    } else {
        game_state_ = GameState::Victory;
    }
}

void FpcSimulation::toggle_pause() {
    if (game_state_ == GameState::Playing) {
        game_state_ = GameState::Paused;
    } else if (game_state_ == GameState::Paused) {
        game_state_ = GameState::Playing;
    }
}

void FpcSimulation::return_to_title() {
    score_ = ComboScoreState{};
    load_level(0U, false);
    game_state_ = GameState::Title;
}

void FpcSimulation::step(const FpcInputState& input, wope::f32 dt) {
    const wope::f32 safe_dt =
        (std::isfinite(dt) && dt > 0.0F) ? std::min(dt, 0.1F) : 0.0F;
    current_input_ = input;
    door_kicked_this_tick_ = false;

    switch (game_state_) {
        case GameState::Title: {
            if (input.confirm_pressed || input.attack_pressed) {
                score_ = ComboScoreState{};
                tick_count_ = 0U;
                load_level(0U, true);
            }
            update_camera_and_fx(safe_dt);
            events_.flush();
            return;
        }

        case GameState::PhoneBriefing: {
            if (input.confirm_pressed || input.attack_pressed || input.interact_pressed) {
                begin_playing_from_briefing();
            }
            update_camera_and_fx(safe_dt);
            events_.flush();
            return;
        }

        case GameState::Paused: {
            if (input.pause_pressed) {
                toggle_pause();
            } else if (input.restart_pressed) {
                restart_current_level(false);
            }
            events_.flush();
            return;
        }

        case GameState::Dead: {
            if (input.restart_pressed || input.confirm_pressed) {
                restart_current_level(false);
                events_.flush();
                return;
            }
            if (hitstop_timer_ > 0.0F) {
                hitstop_timer_ = std::max(0.0F, hitstop_timer_ - safe_dt);
            }
            update_camera_and_fx(safe_dt);
            events_.flush();
            return;
        }

        case GameState::StageClear: {
            stage_clear_pulse_ += safe_dt;
            if (input.confirm_pressed || input.attack_pressed) {
                advance_to_next_level();
            } else if (input.restart_pressed) {
                restart_current_level(false);
            }
            update_camera_and_fx(safe_dt);
            events_.flush();
            return;
        }

        case GameState::Victory: {
            stage_clear_pulse_ += safe_dt;
            if (input.confirm_pressed || input.restart_pressed) {
                score_ = ComboScoreState{};
                tick_count_ = 0U;
                load_level(0U, true);
            }
            update_camera_and_fx(safe_dt);
            events_.flush();
            return;
        }

        case GameState::Playing:
        default:
            break;
    }

    // Playing state shortcuts.
    if (input.pause_pressed) {
        toggle_pause();
        events_.flush();
        return;
    }
    if (input.restart_pressed) {
        restart_current_level(false);
        events_.flush();
        return;
    }

    ++tick_count_;

    // Crisp impact hitstop freeze-frame while letting camera shake vibrate and stage clear register.
    if (hitstop_timer_ > 0.0F) {
        hitstop_timer_ = std::max(0.0F, hitstop_timer_ - safe_dt);
        if (!systems_.empty()) {
            systems_.back()->update(registry_, 0.0F);
        }
        update_camera_and_fx(safe_dt);
        events_.flush();
        return;
    }

    for (auto& sys : systems_) {
        sys->update(registry_, safe_dt);
    }

    if (stage_enemies_cleared_) {
        stage_clear_pulse_ += safe_dt;
    }

    update_camera_and_fx(safe_dt);

    // Flush EventBus strictly AFTER all ECS view iterations complete.
    events_.flush();
}

HudSnapshot FpcSimulation::hud_snapshot() const noexcept {
    HudSnapshot snap{};
    snap.game_state = game_state_;
    snap.level_index = level_index_;
    snap.level_name = level_.metadata.code_name;

    if (registry_.valid(player_entity_)) {
        if (const auto* hp = registry_.try_get<HealthComponent>(player_entity_)) {
            snap.player_hp = hp->hp;
            snap.player_max_hp = hp->max_hp;
            snap.player_alive = hp->alive;
        }
        if (const auto* slot = registry_.try_get<WeaponSlotComponent>(player_entity_)) {
            snap.equipped_weapon = slot->weapon;
            snap.ammo = slot->ammo;
            snap.max_ammo = slot->max_ammo;
        }
        if (const auto* ps = registry_.try_get<PlayerStateComponent>(player_entity_)) {
            snap.grenades = ps->grenades;
            snap.max_grenades = ps->max_grenades;
            snap.lock_on_active = (ps->lock_on_target != entt::null);
        }
    }

    snap.total_score = score_.total_score;
    snap.stage_score = score_.stage_score;
    snap.combo_count = score_.combo_count;
    snap.max_combo = score_.max_combo;
    snap.combo_timer = score_.combo_timer;
    snap.combo_window = kComboWindowSec;
    snap.enemies_remaining = alive_enemy_count();
    snap.enemies_total = score_.total_enemies_in_stage;
    snap.stage_cleared = stage_enemies_cleared_;
    snap.at_exit_car = is_player_in_exit_zone();
    snap.rank = compute_stage_rank(score_.stage_score, level_.metadata);
    snap.stage_elapsed_sec = score_.stage_elapsed_sec;
    snap.deaths = score_.deaths_in_stage;

    if (registry_.valid(boss_entity_)) {
        const auto* bhp = registry_.try_get<HealthComponent>(boss_entity_);
        const auto* bai = registry_.try_get<BossAIComponent>(boss_entity_);
        if (bhp != nullptr && bai != nullptr && bhp->alive) {
            snap.boss.active = true;
            snap.boss.hp = bhp->hp;
            snap.boss.max_hp = bhp->max_hp;
            snap.boss.phase = bai->phase;
            snap.boss.telegraphing = (bai->pattern == BossAttackPattern::AimRocket ||
                                      bai->pattern == BossAttackPattern::BarrageTelegraph);
            if (snap.boss.telegraphing && bai->telegraph_duration > 1.0e-4F) {
                snap.boss.telegraph_progress =
                    std::clamp(1.0F - bai->telegraph_timer / bai->telegraph_duration, 0.0F, 1.0F);
            } else {
                snap.boss.telegraph_progress = 0.0F;
            }
        }
    }

    return snap;
}

wope::u32 FpcSimulation::alive_enemy_count() const noexcept {
    wope::u32 count = 0U;
    const auto view = registry_.view<const EnemyAIComponent, const HealthComponent>();
    for (const entt::entity e : view) {
        if (view.get<const HealthComponent>(e).alive) {
            ++count;
        }
    }
    return count;
}

void FpcSimulation::show_banner(std::string_view text, wope::f32 duration, wope::Color color) {
    banner_.show(text, duration, color);
}

void FpcSimulation::alert_enemies_in_radius(wope::Vec2 origin, wope::f32 radius) {
    if (radius <= 0.0F || !std::isfinite(radius)) {
        return;
    }
    std::vector<wope::Vec2> question_popups{};
    const auto view =
        registry_.view<const PositionComponent, const HealthComponent, EnemyAIComponent>();
    for (const entt::entity e : view) {
        const auto& hp = view.get<const HealthComponent>(e);
        auto& ai = view.get<EnemyAIComponent>(e);
        if (!hp.alive || ai.is_boss || ai.state == EnemyAIState::Stunned) {
            continue;
        }
        const auto& pos = view.get<const PositionComponent>(e);
        const wope::f32 eff_r = radius * ai.hearing_multiplier;
        if (wope::distance_sq(origin, pos.pos) <= eff_r * eff_r) {
            ai.last_known_player_pos = origin;
            ai.has_heard_sound = true;
            if (ai.state == EnemyAIState::Idle || ai.state == EnemyAIState::Patrol) {
                ai.state = EnemyAIState::Investigate;
                ai.state_timer = 4.8F;
                question_popups.push_back(pos.pos + wope::Vec2{0.0F, -11.0F});
            }
        }
    }
    for (const wope::Vec2& p : question_popups) {
        spawn_floating_text(p, "?", palette::kAcidYellow, 0.50F);
    }
}

void FpcSimulation::trigger_explosion(wope::Vec2 origin, wope::f32 radius, wope::f32 damage,
                                      bool from_boss, entt::entity source) {
    if (radius <= 0.0F || !std::isfinite(radius)) {
        return;
    }

    // 1. Shatter nearby glass windows.
    const wope::i32 min_tx = level_.world_to_tile_x(origin.x - radius);
    const wope::i32 max_tx = level_.world_to_tile_x(origin.x + radius);
    const wope::i32 min_ty = level_.world_to_tile_y(origin.y - radius);
    const wope::i32 max_ty = level_.world_to_tile_y(origin.y + radius);
    for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
        for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
            if (!level_.is_tile_breakable_glass(tx, ty)) {
                continue;
            }
            const wope::Vec2 tc = level_.tile_center(tx, ty);
            if (wope::distance(origin, tc) <= radius + kTileSizeF * 0.5F) {
                shatter_glass_tile(tx, ty, wope::normalized_or(tc - origin, wope::Vec2{1.0F, 0.0F}));
            }
        }
    }

    // 2. Blow off nearby doors.
    for (const entt::entity de : registry_.view<DoorEntityComponent, const PositionComponent>()) {
        auto& door = registry_.get<DoorEntityComponent>(de);
        if (door.blown_off) {
            continue;
        }
        const wope::Vec2 dpos = registry_.get<const PositionComponent>(de).pos;
        if (wope::distance(origin, dpos) <= radius + 8.0F) {
            door.blown_off = true;
            door.is_open = true;
            door.locked = false;
            door.open_amount = 1.0F;
            spawn_particles(dpos, palette::kWoodBrown, palette::kSunsetOrange, 10U, 50.0F, 165.0F,
                            0.18F, 0.44F, 2U);
        }
    }

    // 3. Snapshot all alive actors and apply splash AoE damage + knockback.
    struct BlastVictim {
        entt::entity entity;
        wope::f32 dmg;
        wope::Vec2 knockback;
    };
    std::vector<BlastVictim> victims{};
    {
        const auto view =
            registry_.view<const PositionComponent, const CircleColliderComponent,
                           const HealthComponent>();
        for (const entt::entity e : view) {
            const auto& hp = view.get<const HealthComponent>(e);
            if (!hp.alive) {
                continue;
            }
            // Prevent Boss from instantly suiciding on its own rocket against a pillar.
            if (from_boss && e == source) {
                continue;
            }
            const auto& pos = view.get<const PositionComponent>(e);
            const auto& col = view.get<const CircleColliderComponent>(e);
            const wope::f32 dist = std::max(0.0F, wope::distance(origin, pos.pos) - col.radius);
            if (dist > radius) {
                continue;
            }
            // Solid walls and LowCover barriers shield actors from explosions outside point-blank
            // range (breakable glass within the blast radius was already shattered in step 1).
            if (dist > 10.0F) {
                const wope::Vec2 to_actor = pos.pos - origin;
                const wope::f32 to_len = wope::length(to_actor);
                if (to_len > 1.0e-4F) {
                    const LevelRaycastHit blast_ray = raycast_level(
                        level_, origin, to_actor / to_len, to_len, RaycastChannel::Movement);
                    if (blast_ray.hit) {
                        continue;
                    }
                }
            }
            const wope::f32 falloff = std::clamp(1.0F - (dist / radius) * 0.55F, 0.35F, 1.0F);
            const wope::Vec2 push =
                wope::normalized_or(pos.pos - origin, wope::Vec2{1.0F, 0.0F}) *
                (250.0F * falloff);
            victims.push_back(BlastVictim{e, damage * falloff, push});
        }
    }

    const WeaponType blast_weapon =
        from_boss ? WeaponType::BossRocketLauncher : WeaponType::Grenade;
    for (const BlastVictim& v : victims) {
        damage_actor(v.entity, v.dmg, blast_weapon, v.knockback, origin);
    }

    // 4. Spawn radial shrapnel fragments.
    const wope::u32 shrapnel_count = weapon_spec(WeaponType::Grenade).projectile_count;
    const wope::f32 base_angle = rng_range_f32(rng_, 0.0F, wope::kTwoPi);
    for (wope::u32 i = 0U; i < shrapnel_count; ++i) {
        const wope::f32 ang = base_angle +
                              (wope::kTwoPi * static_cast<wope::f32>(i)) /
                                  static_cast<wope::f32>(shrapnel_count) +
                              rng_range_f32(rng_, -0.14F, 0.14F);
        const wope::Vec2 sdir = wope::angle_to_vec2(ang);
        const entt::entity p = registry_.create();
        registry_.emplace<PositionComponent>(p, PositionComponent{origin, origin});
        registry_.emplace<VelocityComponent>(p, VelocityComponent{sdir * 265.0F, {0.0F, 0.0F}, 0.0F});
        registry_.emplace<ProjectileComponent>(p, ProjectileComponent{
                                                      .source_weapon = blast_weapon,
                                                      .owner = source,
                                                      .from_player = !from_boss,
                                                      .damage = from_boss ? 35.0F : 48.0F,
                                                      .radius = 2.0F,
                                                      .knockback = 120.0F,
                                                      .lifetime = 0.24F,
                                                      .origin = origin,
                                                  });
    }

    // 5. Explosion decals, fireballs, shockwave rings, smoke, sparks, shake, and alert.
    spawn_decal(origin, DecalKind::ScorchMark, rng_range_f32(rng_, 0.0F, wope::kTwoPi),
                from_boss ? 1.30F : 1.15F);

    explosions_.emit(wope::fx::Fireball2D{
        .center = origin,
        .max_radius = radius * 0.72F,
        .spin = rng_range_f32(rng_, 0.0F, wope::kTwoPi),
        .spin_rate = 4.2F,
        .life = 0.52F,
        .max_life = 0.52F,
        .colors = wope::fx::FireballColors{
            .smoke_rim = palette::kDeepViolet,
            .outer = from_boss ? palette::kDangerRed : palette::kNeonPink,
            .mid = palette::kSunsetOrange,
            .inner = palette::kAcidYellow,
            .core = palette::kWhite,
        },
    });

    pulse_rings_.emit(wope::fx::PulseRing2D{
        .center = origin,
        .max_radius = radius * 1.15F,
        .outer = from_boss ? palette::kDangerRed : palette::kNeonPink,
        .inner = palette::kAcidYellow,
        .life = 0.32F,
        .max_life = 0.32F,
    });

    for (wope::u32 i = 0U; i < 5U; ++i) {
        const wope::Vec2 off{rng_range_f32(rng_, -8.0F, 8.0F), rng_range_f32(rng_, -8.0F, 8.0F)};
        const wope::Vec2 svel{rng_range_f32(rng_, -16.0F, 16.0F),
                              rng_range_f32(rng_, -24.0F, -8.0F)};
        emit_smoke_puff(origin + off, svel, palette::kConcreteDark, palette::kMutedSlate,
                        palette::kWarmCream);
    }

    spawn_particles(origin, palette::kSunsetOrange, palette::kAcidYellow, 22U, 65.0F, 220.0F, 0.18F,
                    0.50F, 2U);

    const WeaponSpec& sp = weapon_spec(blast_weapon);
    add_screen_shake(sp.shake_duration, sp.shake_intensity);
    add_hitstop(0.042F);
    alert_enemies_in_radius(origin, sp.noise_radius);

    events_.enqueue<ExplosionEvent>(ExplosionEvent{
        .origin = origin,
        .radius = radius,
        .damage = damage,
        .from_boss = from_boss,
        .source = source,
    });
}

void FpcSimulation::damage_actor(entt::entity target, wope::f32 amount, WeaponType weapon,
                                 wope::Vec2 knockback, wope::Vec2 source_pos) {
    if (!registry_.valid(target) || amount <= 0.0F || !std::isfinite(amount)) {
        return;
    }
    auto* hp = registry_.try_get<HealthComponent>(target);
    auto* pos = registry_.try_get<PositionComponent>(target);
    if (hp == nullptr || pos == nullptr || !hp->alive || hp->invuln_timer > 0.0F) {
        return;
    }

    const wope::Vec2 target_pos = pos->pos;
    if (auto* vel = registry_.try_get<VelocityComponent>(target)) {
        vel->knockback_vel += knockback;
    }

    hp->hp = std::max(0.0F, hp->hp - amount);
    hp->hit_flash_timer = 0.10F;

    const wope::Vec2 spray_dir = wope::normalized_or(target_pos - source_pos, wope::Vec2{1.0F, 0.0F});
    spawn_particles(target_pos, palette::kBloodBright, palette::kBloodDark, 8U, 35.0F, 120.0F,
                    0.14F, 0.36F, 2U);

    // Player damaged / killed.
    if (target == player_entity_) {
        const bool lethal = (hp->hp <= 0.0F);
        set_damage_flash(lethal ? 0.45F : 0.22F);
        add_screen_shake(lethal ? 0.30F : 0.14F, lethal ? 6.5F : 3.4F);

        if (lethal) {
            hp->alive = false;
            ++score_.deaths_in_stage;
            spawn_decal(target_pos, DecalKind::BloodPool, rng_range_f32(rng_, 0.0F, wope::kTwoPi),
                        1.25F);
            spawn_particles(target_pos, palette::kBloodBright, palette::kBloodDark, 18U, 35.0F,
                            140.0F, 0.22F, 0.55F, 2U);
            add_hitstop(0.055F);
            game_state_ = GameState::Dead;
            show_banner("WASTED - PRESS R TO RESTART", 3.0F, palette::kDangerRed);
        }

        events_.enqueue<PlayerDamagedEvent>(PlayerDamagedEvent{
            .damage = amount,
            .remaining_hp = hp->hp,
            .lethal = lethal,
            .source_pos = source_pos,
            .weapon = weapon,
        });
        return;
    }

    // Enemy / Boss damaged / killed.
    auto* ai = registry_.try_get<EnemyAIComponent>(target);
    if (ai == nullptr) {
        return;
    }

    // Alert enemy immediately when struck.
    if (!ai->is_boss && ai->state != EnemyAIState::Stunned) {
        ai->last_known_player_pos = source_pos;
        if (ai->state == EnemyAIState::Idle || ai->state == EnemyAIState::Patrol ||
            ai->state == EnemyAIState::Investigate) {
            ai->state = EnemyAIState::Alert;
            ai->reaction_timer = 0.20F;
        }
    }

    if (hp->hp <= 0.0F) {
        hp->alive = false;
        ai->state = EnemyAIState::Dead;
        if (auto* vel = registry_.try_get<VelocityComponent>(target)) {
            vel->vel = wope::Vec2{0.0F, 0.0F};
        }

        // Update combo & score.
        ++score_.combo_count;
        score_.max_combo = std::max(score_.max_combo, score_.combo_count);
        score_.combo_timer = kComboWindowSec;
        ++score_.kills_in_stage;

        const wope::u32 base_pts = base_kill_points(ai->archetype);
        const wope::u32 style_bonus =
            (weapon == WeaponType::Bat || weapon == WeaponType::Unarmed ||
             weapon == WeaponType::Grenade)
                ? 150U
                : 0U;
        const wope::u32 mult_num = 2U + std::min(score_.combo_count - 1U, 10U);
        const wope::u32 points = ((base_pts + style_bonus) * mult_num) / 2U;
        score_.stage_score += points;
        score_.total_score += points;

        // Drop equipped weapon (if regular firearm or bat).
        if (auto* slot = registry_.try_get<WeaponSlotComponent>(target)) {
            if (slot->weapon != WeaponType::Unarmed &&
                slot->weapon != WeaponType::BossRocketLauncher) {
                const wope::i32 drop_ammo =
                    weapon_spec(slot->weapon).is_melee
                        ? 0
                        : std::max(slot->ammo, weapon_spec(slot->weapon).max_ammo / 2);
                const entt::entity drop = spawn_ground_weapon(target_pos, slot->weapon, drop_ammo);
                if (registry_.valid(drop)) {
                    registry_.get<VelocityComponent>(drop).vel =
                        spray_dir * 45.0F + wope::Vec2{rng_range_f32(rng_, -20.0F, 20.0F),
                                                       rng_range_f32(rng_, -20.0F, 20.0F)};
                }
            }
        }

        // Corpse + blood splatter decals.
        const wope::f32 death_rot = std::atan2(spray_dir.y, spray_dir.x);
        spawn_decal(target_pos, DecalKind::BloodPool, rng_range_f32(rng_, 0.0F, wope::kTwoPi),
                    ai->is_boss ? 1.55F : 1.05F);
        spawn_decal(target_pos + spray_dir * 6.0F, DecalKind::BloodSplatter, death_rot, 1.0F);
        spawn_decal(target_pos + spray_dir * 12.0F, DecalKind::BloodSplatter, death_rot + 0.35F,
                    0.85F);
        spawn_decal(target_pos, corpse_decal_for_archetype(ai->archetype), death_rot, 1.0F);

        spawn_particles(target_pos, palette::kBloodBright, palette::kBloodDark,
                        ai->is_boss ? 30U : 16U, 45.0F, 165.0F, 0.18F, 0.50F, 2U);

        std::string popup = "+" + std::to_string(points);
        wope::Color popup_col = palette::kAcidYellow;
        if (score_.combo_count >= 2U) {
            popup = "x" + std::to_string(score_.combo_count) + " +" + std::to_string(points);
            popup_col = (score_.combo_count >= 4U) ? palette::kNeonPink : palette::kNeonCyan;
        }
        spawn_floating_text(target_pos + wope::Vec2{0.0F, -12.0F}, popup, popup_col, 0.80F);

        add_hitstop(ai->is_boss ? 0.080F : 0.032F);
        if (ai->is_boss) {
            add_screen_shake(0.45F, 8.5F);
            explosions_.emit(wope::fx::Fireball2D{
                .center = target_pos,
                .max_radius = 44.0F,
                .spin = 0.0F,
                .spin_rate = 5.0F,
                .life = 0.65F,
                .max_life = 0.65F,
                .colors = wope::fx::FireballColors{
                    .smoke_rim = palette::kDeepViolet,
                    .outer = palette::kNeonPink,
                    .mid = palette::kSunsetOrange,
                    .inner = palette::kAcidYellow,
                    .core = palette::kWhite,
                },
            });
            pulse_rings_.emit(wope::fx::PulseRing2D{
                .center = target_pos,
                .max_radius = 72.0F,
                .outer = palette::kNeonCyan,
                .inner = palette::kAcidYellow,
                .life = 0.42F,
                .max_life = 0.42F,
            });
        }

        events_.enqueue<EnemyKilledEvent>(EnemyKilledEvent{
            .enemy = target,
            .archetype = ai->archetype,
            .position = target_pos,
            .killed_by = weapon,
            .combo_count = score_.combo_count,
            .points_awarded = points,
            .is_boss = ai->is_boss,
        });
    } else {
        spawn_decal(target_pos + spray_dir * 4.0F, DecalKind::BloodSplatter,
                    rng_range_f32(rng_, 0.0F, wope::kTwoPi), 0.75F);
        if (ai->is_boss) {
            const wope::i32 dmg_int = static_cast<wope::i32>(std::round(amount));
            spawn_floating_text(target_pos + wope::Vec2{0.0F, -14.0F},
                                "-" + std::to_string(dmg_int), palette::kSunsetOrange, 0.55F);
        }
    }
}

void FpcSimulation::stun_enemy(entt::entity enemy, wope::f32 duration, wope::Vec2 knockback) {
    if (!registry_.valid(enemy) || duration <= 0.0F) {
        return;
    }
    auto* ai = registry_.try_get<EnemyAIComponent>(enemy);
    auto* hp = registry_.try_get<HealthComponent>(enemy);
    auto* pos = registry_.try_get<PositionComponent>(enemy);
    if (ai == nullptr || hp == nullptr || pos == nullptr || !hp->alive) {
        return;
    }

    if (ai->is_boss) {
        if (auto* vel = registry_.try_get<VelocityComponent>(enemy)) {
            vel->knockback_vel += knockback * 0.45F;
        }
        spawn_particles(pos->pos, palette::kAcidYellow, palette::kWhite, 6U, 30.0F, 95.0F, 0.12F,
                        0.28F, 2U);
        return;
    }

    ai->state = EnemyAIState::Stunned;
    ai->stun_timer = std::max(ai->stun_timer, duration);
    if (auto* vel = registry_.try_get<VelocityComponent>(enemy)) {
        vel->vel = wope::Vec2{0.0F, 0.0F};
        vel->knockback_vel += knockback;
    }

    // Disarm stunned enemy onto the floor!
    if (auto* slot = registry_.try_get<WeaponSlotComponent>(enemy)) {
        if (slot->weapon != WeaponType::Unarmed &&
            slot->weapon != WeaponType::BossRocketLauncher) {
            const entt::entity dropped = spawn_ground_weapon(pos->pos, slot->weapon, slot->ammo);
            if (registry_.valid(dropped)) {
                registry_.get<VelocityComponent>(dropped).vel =
                    wope::normalized_or(knockback, wope::Vec2{1.0F, 0.0F}) * 55.0F;
            }
            slot->weapon = WeaponType::Unarmed;
            slot->ammo = 0;
            slot->max_ammo = 0;
        }
    }

    spawn_particles(pos->pos, palette::kAcidYellow, palette::kWarmCream, 7U, 25.0F, 85.0F, 0.15F,
                    0.35F, 1U);
}

void FpcSimulation::kick_door(entt::entity door_entity, wope::Vec2 kick_dir, bool by_player) {
    if (!registry_.valid(door_entity) ||
        !registry_.all_of<DoorEntityComponent, PositionComponent>(door_entity)) {
        return;
    }
    auto& door = registry_.get<DoorEntityComponent>(door_entity);
    if (door.blown_off) {
        return;
    }

    const wope::Vec2 dpos = registry_.get<PositionComponent>(door_entity).pos;
    const wope::Vec2 dir = wope::normalized_or(kick_dir, wope::Vec2{1.0F, 0.0F});

    const wope::f32 swing_sign = door.horizontal ? (dir.y < 0.0F ? -1.0F : 1.0F)
                                                 : (dir.x < 0.0F ? 1.0F : -1.0F);
    door.is_open = true;
    door.locked = false;
    door.open_amount = 1.0F;
    door.angular_vel = swing_sign * 15.0F;

    // Stun/knock down any enemy directly behind the door when kicked open!
    wope::u32 stunned_count = 0U;
    std::vector<entt::entity> hit_enemies{};
    {
        const wope::Vec2 sweep_center = dpos + dir * 9.0F;
        const auto e_view =
            registry_.view<const PositionComponent, const HealthComponent, const EnemyAIComponent>();
        for (const entt::entity ee : e_view) {
            const auto& ehp = e_view.get<const HealthComponent>(ee);
            if (!ehp.alive) {
                continue;
            }
            const auto& epos = e_view.get<const PositionComponent>(ee);
            if (wope::distance(sweep_center, epos.pos) <= 26.0F &&
                wope::dot(epos.pos - dpos, dir) >= -6.0F) {
                hit_enemies.push_back(ee);
            }
        }
    }

    for (const entt::entity ee : hit_enemies) {
        if (!registry_.valid(ee)) {
            continue;
        }
        const wope::Vec2 epos = registry_.get<PositionComponent>(ee).pos;
        stun_enemy(ee, 2.20F, dir * 195.0F);
        spawn_floating_text(epos + wope::Vec2{0.0F, -12.0F}, "SLAM!", palette::kNeonCyan, 0.70F);
        ++stunned_count;
    }

    spawn_particles(dpos, palette::kWoodBrown, palette::kWarmCream, 8U, 35.0F, 120.0F, 0.14F, 0.34F,
                    2U);
    if (by_player) {
        add_screen_shake(0.11F, stunned_count > 0U ? 3.8F : 2.4F);
        if (stunned_count > 0U) {
            add_hitstop(0.036F);
        }
    }
    alert_enemies_in_radius(dpos, 96.0F);

    events_.enqueue<DoorKickedEvent>(DoorKickedEvent{
        .door = door_entity,
        .position = dpos,
        .kick_dir = dir,
        .by_player = by_player,
        .stunned_count = stunned_count,
    });
}

void FpcSimulation::shatter_glass_tile(wope::i32 tx, wope::i32 ty, wope::Vec2 impact_dir) {
    if (!level_.shatter_glass_at(tx, ty)) {
        return;
    }
    const wope::Vec2 center = level_.tile_center(tx, ty);
    const wope::Vec2 dir = wope::normalized_or(impact_dir, wope::Vec2{1.0F, 0.0F});

    spawn_decal(center, DecalKind::GlassShards, rng_range_f32(rng_, 0.0F, wope::kTwoPi), 1.0F);
    spawn_particles(center, palette::kGlassCyan, palette::kWhite, 14U, 45.0F, 160.0F, 0.16F, 0.44F,
                    2U);
    alert_enemies_in_radius(center, 130.0F);

    events_.enqueue<GlassShatteredEvent>(GlassShatteredEvent{
        .tile_x = tx,
        .tile_y = ty,
        .world_pos = center,
        .impact_dir = dir,
    });
}

void FpcSimulation::fire_weapon(entt::entity shooter, bool is_player, WeaponType weapon,
                                wope::Vec2 origin, wope::Vec2 dir) {
    const wope::Vec2 aim = wope::normalized_or(dir, wope::Vec2{1.0F, 0.0F});
    const WeaponSpec& spec = weapon_spec(weapon);

    if (spec.is_melee) {
        const entt::entity swing = registry_.create();
        registry_.emplace<PositionComponent>(swing, PositionComponent{origin, origin});
        registry_.emplace<MeleeSwingComponent>(swing, MeleeSwingComponent{
                                                          .owner = shooter,
                                                          .from_player = is_player,
                                                          .weapon = weapon,
                                                          .aim_dir = aim,
                                                          .range = spec.range,
                                                          .half_arc_rad = spec.melee_arc_rad,
                                                          .damage = spec.damage,
                                                          .knockback = spec.knockback,
                                                          .lifetime = 0.12F,
                                                          .max_lifetime = 0.12F,
                                                          .has_applied_hit = false,
                                                      });
        emit_melee_arc(origin, std::atan2(aim.y, aim.x), spec.melee_arc_rad, spec.range,
                       spec.accent_color, weapon == WeaponType::Bat);
        if (is_player) {
            alert_enemies_in_radius(origin, spec.noise_radius);
        }
        events_.enqueue<WeaponActionEvent>(
            WeaponActionEvent{is_player, weapon, WeaponActionKind::MeleeSwing, origin});
        return;
    }

    if (weapon == WeaponType::BossRocketLauncher) {
        (void)spawn_boss_rocket(shooter, origin, aim);
        return;
    }

    if (weapon == WeaponType::Grenade) {
        (void)throw_grenade(shooter, is_player, origin, aim);
        return;
    }

    // Ballistic firearms: Pistol and Shotgun.
    const wope::u32 count = std::max(1U, spec.projectile_count);
    const wope::f32 speed = std::max(40.0F, spec.projectile_speed);
    const wope::f32 lifetime = std::max(0.15F, spec.range / speed);
    const wope::f32 spread_scale = is_player ? 1.0F : 1.45F;

    for (wope::u32 i = 0U; i < count; ++i) {
        wope::f32 offset = 0.0F;
        if (count == 1U) {
            offset = rng_range_f32(rng_, -spec.spread_rad, spec.spread_rad) * spread_scale;
        } else {
            const wope::f32 t =
                static_cast<wope::f32>(i) / static_cast<wope::f32>(count - 1U) - 0.5F;
            offset = t * spec.spread_rad * spread_scale +
                     rng_range_f32(rng_, -0.035F, 0.035F);
        }
        const wope::Vec2 shot_dir = wope::rotate_vec2(aim, offset);
        const entt::entity proj = registry_.create();
        registry_.emplace<PositionComponent>(proj, PositionComponent{origin, origin});
        registry_.emplace<VelocityComponent>(proj,
                                             VelocityComponent{shot_dir * speed, {0.0F, 0.0F}, 0.0F});
        registry_.emplace<ProjectileComponent>(
            proj, ProjectileComponent{
                      .source_weapon = weapon,
                      .owner = shooter,
                      .from_player = is_player,
                      .damage = spec.damage,
                      .radius = (weapon == WeaponType::Shotgun) ? 2.2F : 2.5F,
                      .knockback = spec.knockback,
                      .lifetime = lifetime,
                      .origin = origin,
                  });
        emit_tracer(origin, origin + shot_dir * 18.0F, spec.accent_color, 0.055F);
    }

    // Muzzle flash, shell casing decal, gunsmoke puff, shake, and noise alert.
    emit_muzzle_flash(origin + aim * 3.0F, aim, weapon == WeaponType::Shotgun ? 10.5F : 6.8F,
                      palette::kAcidYellow);

    const wope::Vec2 side{-aim.y, aim.x};
    spawn_decal(origin + side * rng_range_f32(rng_, 3.0F, 8.0F) - aim * 3.0F,
                weapon == WeaponType::Shotgun ? DecalKind::ShotgunShell : DecalKind::ShellCasing,
                rng_range_f32(rng_, 0.0F, wope::kTwoPi), 1.0F);
    emit_smoke_puff(origin + aim * 4.0F, aim * 12.0F + side * 6.0F, palette::kConcreteDark,
                    palette::kMutedSlate, palette::kWarmCream);

    if (is_player) {
        ++score_.shots_fired;
        add_screen_shake(spec.shake_duration, spec.shake_intensity);
        alert_enemies_in_radius(origin, spec.noise_radius);
    } else {
        add_screen_shake(spec.shake_duration * 0.45F, spec.shake_intensity * 0.45F);
    }

    events_.enqueue<ShotFiredEvent>(ShotFiredEvent{
        .shooter = shooter,
        .is_player = is_player,
        .weapon = weapon,
        .origin = origin,
        .direction = aim,
        .noise_radius = spec.noise_radius,
    });
}

bool FpcSimulation::throw_grenade(entt::entity thrower, bool is_player, wope::Vec2 origin,
                                  wope::Vec2 dir) {
    const wope::Vec2 aim = wope::normalized_or(dir, wope::Vec2{1.0F, 0.0F});
    const WeaponSpec& spec = weapon_spec(WeaponType::Grenade);

    wope::f32 speed = spec.projectile_speed;
    if (is_player && current_input_.has_aim_world_pos) {
        const wope::f32 dist = wope::distance(origin, current_input_.aim_world_pos);
        speed = std::clamp(dist * 1.45F, 95.0F, spec.projectile_speed);
    }

    const entt::entity g = registry_.create();
    registry_.emplace<PositionComponent>(g, PositionComponent{origin, origin});
    registry_.emplace<VelocityComponent>(g, VelocityComponent{aim * speed, {0.0F, 0.0F}, 0.0F});
    registry_.emplace<GrenadeEntityComponent>(g, GrenadeEntityComponent{
                                                     .owner = thrower,
                                                     .from_player = is_player,
                                                     .fuse_timer = spec.fuse_sec,
                                                     .max_fuse = spec.fuse_sec,
                                                     .blast_radius = spec.blast_radius,
                                                     .damage = spec.damage,
                                                     .z_height = 6.0F,
                                                     .z_vel = 52.0F,
                                                     .bounce_count = 0U,
                                                     .spin_angle = 0.0F,
                                                 });

    events_.enqueue<WeaponActionEvent>(
        WeaponActionEvent{is_player, WeaponType::Grenade, WeaponActionKind::GrenadeThrow, origin});
    return true;
}

entt::entity FpcSimulation::spawn_boss_rocket(entt::entity boss, wope::Vec2 origin,
                                              wope::Vec2 dir) {
    const wope::Vec2 aim = wope::normalized_or(dir, wope::Vec2{1.0F, 0.0F});
    const WeaponSpec& spec = weapon_spec(WeaponType::BossRocketLauncher);

    const entt::entity r = registry_.create();
    registry_.emplace<PositionComponent>(r, PositionComponent{origin, origin});
    registry_.emplace<VelocityComponent>(
        r, VelocityComponent{aim * spec.projectile_speed, {0.0F, 0.0F}, 0.0F});
    registry_.emplace<RocketEntityComponent>(r, RocketEntityComponent{
                                                    .owner = boss,
                                                    .from_boss = true,
                                                    .damage = spec.damage,
                                                    .blast_radius = spec.blast_radius,
                                                    .radius = 4.5F,
                                                    .lifetime = 3.5F,
                                                    .smoke_timer = 0.0F,
                                                    .direction = aim,
                                                });

    emit_muzzle_flash(origin, aim, 11.5F, palette::kSunsetOrange);
    emit_smoke_puff(origin - aim * 8.0F, -aim * 28.0F, palette::kConcreteDark, palette::kMutedSlate,
                    palette::kWarmCream);
    add_screen_shake(0.14F, 3.6F);

    events_.enqueue<ShotFiredEvent>(ShotFiredEvent{
        .shooter = boss,
        .is_player = false,
        .weapon = WeaponType::BossRocketLauncher,
        .origin = origin,
        .direction = aim,
        .noise_radius = spec.noise_radius,
    });
    return r;
}

entt::entity FpcSimulation::spawn_ground_weapon(wope::Vec2 pos, WeaponType weapon,
                                                wope::i32 ammo) {
    const WeaponSpec& spec = weapon_spec(weapon);
    const wope::i32 resolved_ammo =
        spec.is_melee ? 0 : (ammo >= 0 ? ammo : spec.max_ammo);

    const entt::entity e = registry_.create();
    registry_.emplace<PositionComponent>(e, PositionComponent{pos, pos});
    registry_.emplace<VelocityComponent>(e, VelocityComponent{{0.0F, 0.0F}, {0.0F, 0.0F}, 8.0F});
    registry_.emplace<GroundWeaponComponent>(e, GroundWeaponComponent{
                                                    .weapon = weapon,
                                                    .ammo = resolved_ammo,
                                                    .is_grenade_pickup = false,
                                                    .grenade_count = 0,
                                                    .spin_angle = rng_range_f32(rng_, 0.0F, wope::kTwoPi),
                                                    .bob_phase = rng_range_f32(rng_, 0.0F, wope::kTwoPi),
                                                    .thrown_active = false,
                                                    .thrown_by = entt::null,
                                                    .pickup_delay = 0.0F,
                                                });
    return e;
}

entt::entity FpcSimulation::spawn_thrown_weapon(wope::Vec2 pos, wope::Vec2 dir, WeaponType weapon,
                                                wope::i32 ammo, entt::entity thrower) {
    const wope::Vec2 aim = wope::normalized_or(dir, wope::Vec2{1.0F, 0.0F});
    const WeaponSpec& spec = weapon_spec(weapon);
    const wope::i32 resolved_ammo =
        spec.is_melee ? 0 : (ammo >= 0 ? ammo : spec.max_ammo);

    const entt::entity e = registry_.create();
    registry_.emplace<PositionComponent>(e, PositionComponent{pos, pos});
    registry_.emplace<VelocityComponent>(
        e, VelocityComponent{aim * kThrownWeaponSpeed, {0.0F, 0.0F}, 2.4F});
    registry_.emplace<GroundWeaponComponent>(e, GroundWeaponComponent{
                                                    .weapon = weapon,
                                                    .ammo = resolved_ammo,
                                                    .is_grenade_pickup = false,
                                                    .grenade_count = 0,
                                                    .spin_angle = std::atan2(aim.y, aim.x),
                                                    .bob_phase = 0.0F,
                                                    .thrown_active = true,
                                                    .thrown_by = thrower,
                                                    .pickup_delay = 0.16F,
                                                });
    return e;
}

entt::entity FpcSimulation::spawn_grenade_pickup(wope::Vec2 pos, wope::i32 count) {
    const entt::entity e = registry_.create();
    registry_.emplace<PositionComponent>(e, PositionComponent{pos, pos});
    registry_.emplace<VelocityComponent>(e, VelocityComponent{{0.0F, 0.0F}, {0.0F, 0.0F}, 8.0F});
    registry_.emplace<GroundWeaponComponent>(e, GroundWeaponComponent{
                                                    .weapon = WeaponType::Grenade,
                                                    .ammo = 0,
                                                    .is_grenade_pickup = true,
                                                    .grenade_count = std::max(1, count),
                                                    .spin_angle = 0.0F,
                                                    .bob_phase = rng_range_f32(rng_, 0.0F, wope::kTwoPi),
                                                    .thrown_active = false,
                                                    .thrown_by = entt::null,
                                                    .pickup_delay = 0.0F,
                                                });
    return e;
}

entt::entity FpcSimulation::spawn_enemy(const EnemySpawnSpec& spec) {
    const wope::Vec2 pos = level_.tile_center(spec.tile_x, spec.tile_y);
    const wope::Vec2 aim_dir = wope::angle_to_vec2(spec.facing_angle_rad);
    const bool is_boss = (spec.archetype == EnemyArchetype::RocketBoss);

    wope::f32 max_hp = kStandardEnemyHp;
    wope::f32 move_speed = 70.0F;
    wope::f32 vision_range = 156.0F;
    wope::f32 vision_half_angle = 1.00F;
    wope::f32 hearing_mul = 1.0F;
    wope::f32 radius = kEnemyRadius;
    WeaponType weapon = spec.weapon;

    switch (spec.archetype) {
        case EnemyArchetype::BatThug:
            max_hp = kStandardEnemyHp;
            move_speed = 84.0F;
            vision_range = 148.0F;
            vision_half_angle = 1.08F;
            hearing_mul = 1.00F;
            if (weapon == WeaponType::Unarmed) {
                weapon = WeaponType::Bat;
            }
            break;
        case EnemyArchetype::PistolMobster:
            max_hp = kStandardEnemyHp;
            move_speed = 66.0F;
            vision_range = 186.0F;
            vision_half_angle = 0.96F;
            hearing_mul = 1.10F;
            break;
        case EnemyArchetype::ShotgunEnforcer:
            max_hp = kShotgunEnemyHp;
            move_speed = 58.0F;
            vision_range = 168.0F;
            vision_half_angle = 0.92F;
            hearing_mul = 1.05F;
            break;
        case EnemyArchetype::RocketBoss:
            max_hp = kBossMaxHp;
            move_speed = 56.0F;
            vision_range = 360.0F;
            vision_half_angle = wope::kPi;
            hearing_mul = 2.0F;
            radius = kBossRadius;
            weapon = WeaponType::BossRocketLauncher;
            break;
        default:
            break;
    }

    const WeaponSpec& wspec = weapon_spec(weapon);
    const entt::entity e = registry_.create();
    registry_.emplace<PositionComponent>(e, PositionComponent{pos, pos});
    registry_.emplace<VelocityComponent>(e, VelocityComponent{{0.0F, 0.0F}, {0.0F, 0.0F}, 10.0F});
    registry_.emplace<AimDirectionComponent>(
        e, AimDirectionComponent{aim_dir, spec.facing_angle_rad});
    registry_.emplace<CircleColliderComponent>(e, CircleColliderComponent{radius, true, true});
    registry_.emplace<HealthComponent>(e, HealthComponent{max_hp, max_hp, 0.0F, 0.0F, true});
    registry_.emplace<WeaponSlotComponent>(
        e, WeaponSlotComponent{
               .weapon = weapon,
               .ammo = wspec.is_melee ? 0 : wspec.max_ammo,
               .max_ammo = wspec.max_ammo,
               .fire_cooldown = 0.0F,
               .attack_anim_timer = 0.0F,
               .swing_side = 1.0F,
           });

    const wope::Vec2 patrol_world =
        spec.has_patrol ? level_.tile_center(spec.patrol_tile_x, spec.patrol_tile_y) : pos;

    registry_.emplace<EnemyAIComponent>(
        e, EnemyAIComponent{
               .archetype = spec.archetype,
               .state = spec.has_patrol ? EnemyAIState::Patrol : EnemyAIState::Idle,
               .move_speed = move_speed,
               .vision_range = vision_range,
               .vision_half_angle_rad = vision_half_angle,
               .hearing_multiplier = hearing_mul,
               .reaction_timer = 0.0F,
               .state_timer = 0.0F,
               .stun_timer = 0.0F,
               .walk_cycle = 0.0F,
               .home_pos = pos,
               .patrol_target = patrol_world,
               .last_known_player_pos = pos,
               .has_patrol_target = spec.has_patrol,
               .patrol_heading_to_target = true,
               .has_heard_sound = false,
               .is_boss = is_boss,
           });

    auto& steer_comp = registry_.emplace<EnemySteerComponent>(e);
    steer_comp.steer.last_progress_pos = pos;
    steer_comp.steer.bias = (rng_.next_range(2U) == 0U) ? wope::i8{1} : wope::i8{-1};

    if (is_boss) {
        boss_entity_ = e;
        registry_.emplace<BossAIComponent>(e, BossAIComponent{
                                                  .phase = BossPhase::Phase1,
                                                  .pattern = BossAttackPattern::Reposition,
                                                  .pattern_timer = 1.15F,
                                                  .telegraph_timer = 0.0F,
                                                  .telegraph_duration = 0.85F,
                                                  .salvo_remaining = 0U,
                                                  .salvo_interval_timer = 0.0F,
                                                  .locked_target_pos = level_.player_spawn,
                                                  .strafe_target = pos,
                                                  .strafe_dir = 1.0F,
                                                  .phase2_triggered = false,
                                                  .phase3_triggered = false,
                                              });
        registry_.emplace<BossSupportComponent>(e);
    }

    return e;
}

entt::entity FpcSimulation::spawn_door(const DoorSpawnSpec& spec) {
    const wope::Vec2 center = level_.tile_center(spec.tile_x, spec.tile_y);
    const wope::Vec2 hinge = spec.horizontal
                                 ? wope::Vec2{center.x - kTileSizeF * 0.5F, center.y}
                                 : wope::Vec2{center.x, center.y - kTileSizeF * 0.5F};
    const wope::f32 base_ang = spec.horizontal ? 0.0F : (wope::kPi * 0.5F);

    const entt::entity e = registry_.create();
    registry_.emplace<PositionComponent>(e, PositionComponent{center, center});
    registry_.emplace<DoorEntityComponent>(e, DoorEntityComponent{
                                                  .tile_x = spec.tile_x,
                                                  .tile_y = spec.tile_y,
                                                  .horizontal = spec.horizontal,
                                                  .hinge_angle = base_ang,
                                                  .angular_vel = 0.0F,
                                                  .open_amount = 0.0F,
                                                  .is_open = false,
                                                  .locked = spec.locked,
                                                  .blown_off = false,
                                                  .hinge_world_pos = hinge,
                                                  .door_length = kTileSizeF,
                                              });
    return e;
}

void FpcSimulation::spawn_decal(wope::Vec2 pos, DecalKind kind, wope::f32 rotation_rad,
                                wope::f32 scale) {
    wope::Color tint = palette::kBloodBright;
    switch (kind) {
        case DecalKind::BloodPool:
            tint = palette::kBloodDark;
            break;
        case DecalKind::BloodSplatter:
            tint = palette::kBloodBright;
            break;
        case DecalKind::ShellCasing:
            tint = palette::kAcidYellow;
            break;
        case DecalKind::ShotgunShell:
            tint = palette::kDangerRed;
            break;
        case DecalKind::ScorchMark:
            tint = palette::kShadowInk;
            break;
        case DecalKind::GlassShards:
            tint = palette::kGlassCyan;
            break;
        case DecalKind::CorpseBat:
        case DecalKind::CorpsePistol:
        case DecalKind::CorpseShotgun:
        case DecalKind::CorpseBoss:
            tint = palette::kWhite;
            break;
    }

    const entt::entity e = registry_.create();
    registry_.emplace<PositionComponent>(e, PositionComponent{pos, pos});
    registry_.emplace<DecalComponent>(e, DecalComponent{
                                             .kind = kind,
                                             .rotation_rad = rotation_rad,
                                             .scale = scale,
                                             .tint = tint,
                                             .variant = static_cast<wope::u8>(rng_.next_range(4U)),
                                             .sort_order = next_decal_order_++,
                                         });
    trim_excess_decals();
}

void FpcSimulation::spawn_particles(wope::Vec2 pos, wope::Color color_a, wope::Color color_b,
                                    wope::u32 count, wope::f32 speed_min, wope::f32 speed_max,
                                    wope::f32 life_min, wope::f32 life_max, wope::u8 max_size) {
    const wope::u8 clamped_max = std::max<wope::u8>(1U, max_size);
    for (wope::u32 i = 0U; i < count; ++i) {
        const wope::f32 ang = rng_range_f32(rng_, 0.0F, wope::kTwoPi);
        const wope::f32 spd = rng_range_f32(rng_, speed_min, speed_max);
        const wope::f32 life = rng_range_f32(rng_, life_min, life_max);
        const wope::Color col = (rng_.next_range(2U) == 0U) ? color_a : color_b;
        const wope::u8 sz =
            static_cast<wope::u8>(1U + rng_.next_range(static_cast<wope::u32>(clamped_max)));

        const entt::entity e = registry_.create();
        registry_.emplace<PositionComponent>(e, PositionComponent{pos, pos});
        registry_.emplace<VelocityComponent>(
            e, VelocityComponent{wope::angle_to_vec2(ang) * spd, {0.0F, 0.0F}, 0.0F});
        registry_.emplace<ParticleComponent>(e, ParticleComponent{
                                                    .color = col,
                                                    .life = life,
                                                    .max_life = life,
                                                    .size_px = sz,
                                                    .drag = 6.2F,
                                                });
    }
    trim_excess_particles();
}

void FpcSimulation::spawn_floating_text(wope::Vec2 pos, std::string_view text, wope::Color color,
                                        wope::f32 life) {
    if (text.empty()) {
        return;
    }

    // Cap active floating texts cleanly.
    const auto view = registry_.view<const FloatingTextComponent>();
    wope::u32 active_count = 0U;
    entt::entity oldest = entt::null;
    wope::f32 min_life = 1.0e9F;
    for (const entt::entity e : view) {
        ++active_count;
        const wope::f32 l = view.get<const FloatingTextComponent>(e).life;
        if (l < min_life) {
            min_life = l;
            oldest = e;
        }
    }
    if (active_count >= kMaxFloatingTexts && oldest != entt::null) {
        registry_.destroy(oldest);
    }

    const entt::entity e = registry_.create();
    registry_.emplace<PositionComponent>(e, PositionComponent{pos, pos});
    registry_.emplace<VelocityComponent>(
        e, VelocityComponent{wope::Vec2{rng_range_f32(rng_, -6.0F, 6.0F), -26.0F},
                             {0.0F, 0.0F},
                             3.0F});
    registry_.emplace<FloatingTextComponent>(e, FloatingTextComponent{
                                                    .text = std::string(text),
                                                    .color = color,
                                                    .shadow_color = palette::kShadowInk,
                                                    .life = life,
                                                    .max_life = life,
                                                    .scale = 1,
                                                });
}

void FpcSimulation::add_screen_shake(wope::f32 duration, wope::f32 intensity) noexcept {
    if (!std::isfinite(duration) || duration <= 0.0F || !std::isfinite(intensity) ||
        intensity <= 0.0F) {
        return;
    }
    if (intensity >= shake_intensity_ || shake_timer_ <= 0.0F) {
        shake_intensity_ = intensity;
        shake_max_duration_ = std::max(duration, shake_timer_);
        shake_timer_ = std::max(shake_timer_, duration);
    } else {
        shake_timer_ = std::max(shake_timer_, duration * 0.5F);
    }
}

void FpcSimulation::add_hitstop(wope::f32 duration) noexcept {
    if (std::isfinite(duration) && duration > 0.0F) {
        hitstop_timer_ = std::max(hitstop_timer_, std::min(duration, 0.09F));
    }
}

void FpcSimulation::set_damage_flash(wope::f32 duration) noexcept {
    if (std::isfinite(duration) && duration > 0.0F) {
        damage_flash_timer_ = std::max(damage_flash_timer_, duration);
    }
}

void FpcSimulation::update_camera_and_fx(wope::f32 dt) {
    tracers_.update(dt);
    melee_arcs_.update(dt);
    rocket_telegraphs_.update(dt);
    muzzle_flashes_.update(dt);
    pulse_rings_.update(dt);
    explosions_.update(dt);
    smoke_puffs_.update(dt);
    banner_.update(dt);

    if (damage_flash_timer_ > 0.0F) {
        damage_flash_timer_ = std::max(0.0F, damage_flash_timer_ - dt);
    }

    if (shake_timer_ > 0.0F) {
        shake_timer_ = std::max(0.0F, shake_timer_ - dt);
        const wope::f32 ratio =
            (shake_max_duration_ > 1.0e-4F) ? (shake_timer_ / shake_max_duration_) : 0.0F;
        const wope::f32 mag = shake_intensity_ * ratio;
        camera_shake_offset_ = wope::Vec2{(rng_.next_unit_f32() * 2.0F - 1.0F) * mag,
                                          (rng_.next_unit_f32() * 2.0F - 1.0F) * mag};
    } else {
        camera_shake_offset_ = wope::Vec2{0.0F, 0.0F};
        shake_intensity_ = 0.0F;
    }

    if (registry_.valid(player_entity_) &&
        registry_.all_of<PositionComponent, AimDirectionComponent, PlayerStateComponent>(
            player_entity_)) {
        const wope::Vec2 p_pos = registry_.get<PositionComponent>(player_entity_).pos;
        const wope::Vec2 aim_dir = registry_.get<AimDirectionComponent>(player_entity_).dir;
        const auto& ps = registry_.get<PlayerStateComponent>(player_entity_);

        wope::Vec2 desired_look = aim_dir * kCameraLookAheadPx;
        if (current_input_.has_aim_world_pos || ps.lock_on_target != entt::null) {
            const wope::Vec2 to_ret = ps.reticle_world_pos - p_pos;
            const wope::f32 rlen = wope::length(to_ret);
            if (rlen > 4.0F) {
                const wope::f32 look_len = std::min(kCameraLookAheadPx * 1.35F, rlen * 0.35F);
                desired_look = (to_ret / rlen) * look_len;
            }
        }
        const wope::f32 look_alpha = wope::exp_decay_factor(8.0F, dt);
        camera_look_offset_ = wope::lerp(camera_look_offset_, desired_look, look_alpha);

        const wope::f32 world_w = level_.world_width();
        const wope::f32 world_h = level_.world_height();
        const wope::f32 view_w = static_cast<wope::f32>(kScreenWidth);
        const wope::f32 view_h = static_cast<wope::f32>(kPlayfieldHeight);
        const wope::Vec2 focus = p_pos + camera_look_offset_;

        wope::Vec2 desired_tl{focus.x - view_w * 0.5F, focus.y - view_h * 0.5F};
        if (world_w <= view_w) {
            desired_tl.x = (world_w - view_w) * 0.5F;
        } else {
            desired_tl.x = std::clamp(desired_tl.x, 0.0F, world_w - view_w);
        }
        if (world_h <= view_h) {
            desired_tl.y = (world_h - view_h) * 0.5F;
        } else {
            desired_tl.y = std::clamp(desired_tl.y, 0.0F, world_h - view_h);
        }

        const wope::f32 cam_alpha = wope::exp_decay_factor(11.0F, dt);
        camera_top_left_ = wope::lerp(camera_top_left_, desired_tl, cam_alpha);
    }
}

void FpcSimulation::give_player_weapon(WeaponType weapon, wope::i32 ammo) {
    if (!registry_.valid(player_entity_) || !registry_.all_of<WeaponSlotComponent>(player_entity_)) {
        return;
    }
    const WeaponSpec& spec = weapon_spec(weapon);
    auto& slot = registry_.get<WeaponSlotComponent>(player_entity_);
    slot.weapon = weapon;
    slot.max_ammo = spec.max_ammo;
    slot.ammo = spec.is_melee ? 0 : (ammo >= 0 ? ammo : spec.max_ammo);
    slot.fire_cooldown = 0.0F;
}

void FpcSimulation::set_player_grenades(wope::i32 count) {
    if (!registry_.valid(player_entity_) ||
        !registry_.all_of<PlayerStateComponent>(player_entity_)) {
        return;
    }
    auto& ps = registry_.get<PlayerStateComponent>(player_entity_);
    ps.grenades = std::clamp(count, 0, ps.max_grenades);
}

void FpcSimulation::emit_tracer(wope::Vec2 start, wope::Vec2 end, wope::Color color,
                                wope::f32 life) {
    tracers_.emit(BulletTracerFx{start, end, color, life, life});
}

void FpcSimulation::emit_melee_arc(wope::Vec2 origin, wope::f32 aim_angle, wope::f32 half_arc,
                                   wope::f32 range, wope::Color color, bool is_bat) {
    melee_arcs_.emit(MeleeArcFx{origin, aim_angle, half_arc, range, color, is_bat, 0.14F, 0.14F});
}

void FpcSimulation::emit_rocket_telegraph(wope::Vec2 start, wope::Vec2 end, wope::f32 lock_radius,
                                          wope::f32 life, wope::f32 charge_progress) {
    rocket_telegraphs_.clear();
    rocket_telegraphs_.emit(RocketTelegraphFx{
        start, end, lock_radius, std::clamp(charge_progress, 0.0F, 1.0F), life, life});
}

void FpcSimulation::emit_muzzle_flash(wope::Vec2 pos, wope::Vec2 dir, wope::f32 radius,
                                      wope::Color color) {
    muzzle_flashes_.emit(MuzzleFlashFx{pos, dir, radius, color, 0.06F, 0.06F});
}

void FpcSimulation::emit_smoke_puff(wope::Vec2 pos, wope::Vec2 vel, wope::Color dark_col,
                                    wope::Color mid_col, wope::Color light_col) {
    smoke_puffs_.emit(wope::fx::SmokePuff2D{
        .pos = pos,
        .vel = vel,
        .age = 0.0F,
        .max_life = rng_range_f32(rng_, 0.55F, 1.05F),
        .sway_phase = rng_range_f32(rng_, 0.0F, wope::kTwoPi),
        .sway_amp = rng_range_f32(rng_, 2.0F, 4.5F),
        .radius = rng_range_f32(rng_, 3.0F, 5.5F),
        .palette_row = 0U,
        .flip_x = (rng_.next_range(2U) != 0U),
        .fallback_dark = dark_col,
        .fallback_mid = mid_col,
        .fallback_light = light_col,
    });
}

entt::entity FpcSimulation::find_blocking_door_at(wope::Vec2 pos,
                                                  wope::f32 radius) const noexcept {
    constexpr wope::f32 kDoorHalfThickness = 2.6F;
    const wope::f32 min_dist = radius + kDoorHalfThickness;
    const wope::f32 min_dist_sq = min_dist * min_dist;

    entt::entity best = entt::null;
    wope::f32 best_dsq = min_dist_sq;

    const auto view = registry_.view<const DoorEntityComponent>();
    for (const entt::entity e : view) {
        const auto& door = view.get<const DoorEntityComponent>(e);
        if (!is_door_blocking(door)) {
            continue;
        }
        const wope::f32 dsq =
            point_to_segment_dist_sq(pos, door.hinge_world_pos, door_closed_end(door));
        if (dsq <= best_dsq) {
            best_dsq = dsq;
            best = e;
        }
    }
    return best;
}

bool FpcSimulation::is_player_in_exit_zone() const noexcept {
    if (!registry_.valid(player_entity_)) {
        return false;
    }
    const auto* pos = registry_.try_get<PositionComponent>(player_entity_);
    if (pos == nullptr) {
        return false;
    }
    const auto& r = level_.exit_zone_rect;
    if (r.w > 0.0F && r.h > 0.0F && pos->pos.x >= r.x && pos->pos.x <= (r.x + r.w) &&
        pos->pos.y >= r.y && pos->pos.y <= (r.y + r.h)) {
        return true;
    }
    const wope::i32 tx = level_.world_to_tile_x(pos->pos.x);
    const wope::i32 ty = level_.world_to_tile_y(pos->pos.y);
    if (level_.tile_at(tx, ty) == TileType::ExitZone) {
        return true;
    }
    return wope::distance_sq(pos->pos, level_.exit_car_pos) <= (26.0F * 26.0F);
}

void FpcSimulation::populate_level_entities() {
    // 1. Spawn Player.
    const wope::Vec2 p_aim_dir = wope::angle_to_vec2(level_.player_facing_rad);
    const WeaponSpec& start_spec = weapon_spec(level_.player_starting_weapon);

    player_entity_ = registry_.create();
    registry_.emplace<PositionComponent>(
        player_entity_, PositionComponent{level_.player_spawn, level_.player_spawn});
    registry_.emplace<VelocityComponent>(
        player_entity_, VelocityComponent{{0.0F, 0.0F}, {0.0F, 0.0F}, 11.0F});
    registry_.emplace<AimDirectionComponent>(
        player_entity_, AimDirectionComponent{p_aim_dir, level_.player_facing_rad});
    registry_.emplace<CircleColliderComponent>(
        player_entity_, CircleColliderComponent{kPlayerRadius, true, true});
    registry_.emplace<HealthComponent>(
        player_entity_, HealthComponent{kPlayerMaxHp, kPlayerMaxHp, 0.0F, 0.0F, true});
    registry_.emplace<WeaponSlotComponent>(
        player_entity_,
        WeaponSlotComponent{
            .weapon = level_.player_starting_weapon,
            .ammo = start_spec.is_melee ? 0 : start_spec.max_ammo,
            .max_ammo = start_spec.max_ammo,
            .fire_cooldown = 0.0F,
            .attack_anim_timer = 0.0F,
            .swing_side = 1.0F,
        });
    registry_.emplace<PlayerStateComponent>(
        player_entity_,
        PlayerStateComponent{
            .grenades = std::clamp(level_.player_starting_grenades, 0, 3),
            .max_grenades = 3,
            .grenade_cooldown = 0.0F,
            .kick_cooldown = 0.0F,
            .walk_cycle = 0.0F,
            .is_moving = false,
            .lock_on_target = entt::null,
            .reticle_world_pos = level_.player_spawn + p_aim_dir * 48.0F,
        });

    // 2. Spawn Doors.
    for (const DoorSpawnSpec& dspec : level_.doors) {
        (void)spawn_door(dspec);
    }

    // 3. Spawn Ground Weapon & Grenade Pickups.
    for (const PickupSpawnSpec& pspec : level_.pickups) {
        const wope::Vec2 pos = level_.tile_center(pspec.tile_x, pspec.tile_y);
        if (pspec.is_grenade_pack || pspec.weapon == WeaponType::Grenade) {
            (void)spawn_grenade_pickup(pos, pspec.grenade_count);
        } else {
            (void)spawn_ground_weapon(pos, pspec.weapon, pspec.ammo_override);
        }
    }

    // 4. Spawn Enemies & Boss.
    for (const EnemySpawnSpec& espec : level_.enemies) {
        (void)spawn_enemy(espec);
    }

    score_.total_enemies_in_stage = alive_enemy_count();
}

void FpcSimulation::trim_excess_decals() {
    const auto view = registry_.view<const DecalComponent>();
    std::vector<std::pair<wope::i32, entt::entity>> decals{};
    for (const entt::entity e : view) {
        decals.emplace_back(view.get<const DecalComponent>(e).sort_order, e);
    }
    if (decals.size() <= kMaxDecals) {
        return;
    }
    const wope::usize excess = decals.size() - kMaxDecals;
    std::nth_element(decals.begin(),
                     decals.begin() + static_cast<std::ptrdiff_t>(excess), decals.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    for (wope::usize i = 0U; i < excess; ++i) {
        if (registry_.valid(decals[i].second)) {
            registry_.destroy(decals[i].second);
        }
    }
}

void FpcSimulation::trim_excess_particles() {
    const auto view = registry_.view<const ParticleComponent>();
    std::vector<std::pair<wope::f32, entt::entity>> particles{};
    for (const entt::entity e : view) {
        particles.emplace_back(view.get<const ParticleComponent>(e).life, e);
    }
    if (particles.size() <= kMaxParticles) {
        return;
    }
    const wope::usize excess = particles.size() - kMaxParticles;
    std::nth_element(particles.begin(),
                     particles.begin() + static_cast<std::ptrdiff_t>(excess), particles.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    for (wope::usize i = 0U; i < excess; ++i) {
        if (registry_.valid(particles[i].second)) {
            registry_.destroy(particles[i].second);
        }
    }
}

}  // namespace florida_phone_call
