#include "mgs_systems.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <entt/entity/registry.hpp>
#include <queue>
#include <vector>

#include "mgs_art.hpp"
#include "mgs_stages.hpp"
#include "wope/core/events.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/ecs/spatial_query.hpp"
#include "wope/platform/input.hpp"
#include "wope/renderer/renderer.hpp"

namespace metal_gear {

namespace {

[[nodiscard]] MissionStateComponent* find_mission_state(entt::registry& registry) {
    auto view = registry.view<MissionStateComponent>();
    for (auto e : view) {
        return &view.get<MissionStateComponent>(e);
    }
    return nullptr;
}

[[nodiscard]] entt::entity find_snake(const entt::registry& registry) {
    auto view = registry.view<const SnakeComponent>();
    for (auto e : view) {
        return e;
    }
    return entt::null;
}

[[nodiscard]] entt::entity find_base_tilemap(const entt::registry& registry) {
    auto view = registry.view<const wope::components::TilemapComponent>();
    for (auto e : view) {
        if (!view.get<const wope::components::TilemapComponent>(e).solid_tiles.empty()) {
            return e;
        }
    }
    return entt::null;
}

[[nodiscard]] wope::Vec2 entity_center(const wope::components::TransformComponent& tf) noexcept {
    return wope::Vec2{tf.position.x + 8.0F, tf.position.y + 8.0F};
}

[[nodiscard]] bool has_solid_tile_in_dir(const entt::registry& registry,
                                         const wope::components::BoxBounds& bounds,
                                         const wope::Vec3& pos,
                                         FacingDirection dir,
                                         wope::f32 probe_dist = 2.0F) {
    const wope::Vec2 d = direction_to_vec(dir);
    const wope::Vec3 probe{pos.x + d.x * probe_dist, pos.y + d.y * probe_dist, pos.z};
    return wope::spatial::overlaps_tile_flags(registry, bounds, probe, wope::tile_flag::kSolid);
}

void spawn_ripple(entt::registry& registry, wope::Vec2 center, wope::f32 max_radius,
                  bool from_knock) {
    const auto e = registry.create();
    registry.emplace<NoiseRippleComponent>(e, NoiseRippleComponent{
                                                  .center = center,
                                                  .radius = 2.0F,
                                                  .max_radius = max_radius,
                                                  .speed = from_knock ? 130.0F : 90.0F,
                                                  .from_knock = from_knock,
                                              });
}

void spawn_projectile(entt::registry& registry, wope::TextureHandle icon_tex, wope::Vec2 start,
                      wope::Vec2 dir, wope::f32 speed, bool from_player) {
    const wope::Vec2 norm_dir = wope::normalized(dir);
    const auto e = registry.create();
    registry.emplace<wope::components::TransformComponent>(
        e, wope::components::TransformComponent{.position = {start.x - 4.0F, start.y - 4.0F, 0.0F}});
    registry.emplace<wope::components::SpriteComponent>(
        e, wope::components::SpriteComponent{
               .texture = icon_tex,
               .source_rect = {static_cast<wope::f32>(static_cast<wope::u32>(IconId::Bullet) *
                                                      kIconSize),
                               0.0F, static_cast<wope::f32>(kIconSize),
                               static_cast<wope::f32>(kIconSize)},
               .size = {8.0F, 8.0F},
               .sort_layer = 14,
               .visible = true,
           });
    registry.emplace<wope::components::HitboxComponent>(
        e, wope::components::HitboxComponent{
               .bounds = {.offset = {2.0F, 2.0F}, .size = {4.0F, 4.0F}},
               .layer = from_player ? wope::collision_layer::kPlayerAttack
                                    : wope::collision_layer::kEnemyAttack,
               .mask = from_player ? wope::collision_layer::kEnemy : wope::collision_layer::kPlayer,
               .damage = 1,
               .knockback = 0.0F,
               .owner = e,
               .active = true,
           });
    registry.emplace<ProjectileComponent>(
        e, ProjectileComponent{
               .velocity = norm_dir * speed,
               .life = 1.4F,
               .from_player = from_player,
           });
}

void set_camera_look(entt::registry& registry, wope::Vec2 offset) {
    auto cam_view = registry.view<wope::components::CameraFollow2DComponent>();
    for (auto e : cam_view) {
        cam_view.get<wope::components::CameraFollow2DComponent>(e).target_look_offset = offset;
    }
}

void trigger_camera_shake(entt::registry& registry, wope::f32 duration, wope::f32 intensity) {
    auto cam_view = registry.view<wope::components::CameraFollow2DComponent>();
    for (auto e : cam_view) {
        auto& follow = cam_view.get<wope::components::CameraFollow2DComponent>(e);
        follow.shake_timer = std::max(follow.shake_timer, duration);
        follow.shake_intensity = std::max(follow.shake_intensity, intensity);
    }
}

void compute_bfs_path(const wope::components::TilemapComponent& map, wope::Vec2 from_world,
                      wope::Vec2 to_world, std::vector<wope::Vec2>& out_path) {
    out_path.clear();
    if (map.width == 0U || map.height == 0U || map.tile_size == 0U) {
        return;
    }
    const wope::f32 tsz = static_cast<wope::f32>(map.tile_size);
    const wope::i32 sx =
        std::clamp(static_cast<wope::i32>(std::floor(from_world.x / tsz)), 0,
                   static_cast<wope::i32>(map.width) - 1);
    const wope::i32 sy =
        std::clamp(static_cast<wope::i32>(std::floor(from_world.y / tsz)), 0,
                   static_cast<wope::i32>(map.height) - 1);
    const wope::i32 gx =
        std::clamp(static_cast<wope::i32>(std::floor(to_world.x / tsz)), 0,
                   static_cast<wope::i32>(map.width) - 1);
    const wope::i32 gy =
        std::clamp(static_cast<wope::i32>(std::floor(to_world.y / tsz)), 0,
                   static_cast<wope::i32>(map.height) - 1);

    if (sx == gx && sy == gy) {
        return;
    }

    const wope::usize total = static_cast<wope::usize>(map.width) * static_cast<wope::usize>(map.height);
    const wope::i32 start_idx = sy * static_cast<wope::i32>(map.width) + sx;
    const wope::i32 goal_idx = gy * static_cast<wope::i32>(map.width) + gx;

    std::vector<wope::i32> parent(total, -1);
    std::queue<wope::i32> q{};
    q.push(start_idx);
    parent[static_cast<wope::usize>(start_idx)] = start_idx;

    constexpr std::array<std::pair<wope::i32, wope::i32>, 4> kDirs = {{
        {1, 0}, {-1, 0}, {0, 1}, {0, -1}
    }};

    const wope::u8 guard_block =
        static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kBlocksStanding);

    wope::i32 best_idx = start_idx;
    wope::i32 best_dist = std::abs(gx - sx) + std::abs(gy - sy);
    bool found = false;

    while (!q.empty()) {
        const wope::i32 cur = q.front();
        q.pop();
        if (cur == goal_idx) {
            best_idx = cur;
            found = true;
            break;
        }
        const wope::i32 cx = cur % static_cast<wope::i32>(map.width);
        const wope::i32 cy = cur / static_cast<wope::i32>(map.width);
        for (const auto& [dx, dy] : kDirs) {
            const wope::i32 nx = cx + dx;
            const wope::i32 ny = cy + dy;
            if (!map.in_bounds(nx, ny)) {
                continue;
            }
            const wope::i32 nidx = ny * static_cast<wope::i32>(map.width) + nx;
            if (parent[static_cast<wope::usize>(nidx)] != -1) {
                continue;
            }
            if (map.has_tile_flag(nx, ny, guard_block) && nidx != goal_idx) {
                continue;
            }
            if (nidx == goal_idx && map.has_tile_flag(nx, ny, guard_block)) {
                continue;
            }
            parent[static_cast<wope::usize>(nidx)] = cur;
            q.push(nidx);

            const wope::i32 manh = std::abs(gx - nx) + std::abs(gy - ny);
            if (manh < best_dist) {
                best_dist = manh;
                best_idx = nidx;
            }
        }
    }

    const wope::i32 target_idx = found ? goal_idx : best_idx;
    if (target_idx == start_idx) {
        return;
    }

    std::vector<wope::Vec2> rev{};
    wope::i32 cur = target_idx;
    while (cur != start_idx && cur != -1) {
        const wope::i32 cx = cur % static_cast<wope::i32>(map.width);
        const wope::i32 cy = cur / static_cast<wope::i32>(map.width);
        rev.push_back(wope::Vec2{static_cast<wope::f32>(cx) * tsz + tsz * 0.5F,
                                 static_cast<wope::f32>(cy) * tsz + tsz * 0.5F});
        cur = parent[static_cast<wope::usize>(cur)];
    }
    out_path.assign(rev.rbegin(), rev.rend());
}

[[nodiscard]] bool can_observer_see_snake(const entt::registry& registry,
                                          wope::Vec2 origin,
                                          wope::Vec2 forward,
                                          wope::f32 half_angle,
                                          wope::f32 range,
                                          wope::f32 blind_spot_radius,
                                          AlertPhase alert_phase,
                                          entt::entity snake_entity) {
    if (snake_entity == entt::null || !registry.valid(snake_entity)) {
        return false;
    }
    const auto& snake = registry.get<SnakeComponent>(snake_entity);
    const auto& tf = registry.get<wope::components::TransformComponent>(snake_entity);
    const wope::Vec2 target = entity_center(tf);

    const wope::f32 dist_sq = wope::distance_sq(origin, target);
    if (blind_spot_radius > 0.0F && dist_sq <= blind_spot_radius * blind_spot_radius) {
        return false;
    }

    // Low crates conceal Snake when crawling.
    wope::u8 mask =
        static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kBlocksVision);
    if (snake.posture == SnakePosture::Crawling) {
        mask = static_cast<wope::u8>(mask | wope::tile_flag::kLowCover);
    }

    if (!wope::spatial::is_point_in_vision_cone(registry, origin, forward, half_angle, range,
                                                target, mask)) {
        return false;
    }

    // Stationary Cardboard Box conceals Snake unless noticed or bumped very closely.
    if (snake.posture == SnakePosture::CardboardBox && !snake.box_noticed &&
        (alert_phase == AlertPhase::Infiltration || alert_phase == AlertPhase::Caution) &&
        dist_sq > 14.0F * 14.0F) {
        return false;
    }

    return true;
}

void trigger_alert(MissionStateComponent& state, wope::Vec2 player_pos, wope::EventBus& events,
                   entt::registry& registry) {
    const bool was_alert = (state.alert_phase == AlertPhase::Alert);
    state.alert_phase = AlertPhase::Alert;
    state.phase_timer = 10.0F;
    state.last_known_player_pos = player_pos;
    if (!was_alert) {
        state.alert_flash_timer = 0.35F;
        ++state.total_alerts;
        events.enqueue<SfxEvent>(SfxEvent{SfxId::Alert});
        trigger_camera_shake(registry, 0.22F, 2.0F);
    }
}

void update_snake_animation_row(const SnakeComponent& snake,
                                wope::components::SpriteAnimationComponent& anim) {
    if (snake.knock_timer > 0.0F || snake.posture == SnakePosture::Attacking) {
        anim.row = 12 + static_cast<wope::i32>(snake.wall_dir);
        if (snake.posture == SnakePosture::Attacking) {
            anim.row = 12 + static_cast<wope::i32>(snake.facing);
        }
        anim.playing = false;
        anim.current_frame = (snake.knock_timer > 0.08F || snake.attack_timer > 0.08F) ? 1U : 0U;
        anim.timer = 0.0F;
        return;
    }

    switch (snake.posture) {
        case SnakePosture::Standing:
            anim.row = static_cast<wope::i32>(snake.facing);
            anim.frame_duration = 0.14F;
            anim.playing = snake.is_moving;
            break;
        case SnakePosture::Crawling:
            anim.row = 4 + static_cast<wope::i32>(snake.facing);
            anim.frame_duration = 0.18F;
            anim.playing = snake.is_moving;
            break;
        case SnakePosture::WallPressed:
            anim.row = 8 + static_cast<wope::i32>(snake.wall_dir);
            anim.frame_duration = 0.17F;
            anim.playing = snake.is_moving;
            break;
        case SnakePosture::CardboardBox:
            anim.row = 16;
            anim.frame_duration = 0.16F;
            anim.playing = snake.is_moving;
            break;
        case SnakePosture::Attacking:
            anim.row = 12 + static_cast<wope::i32>(snake.facing);
            anim.playing = false;
            anim.current_frame = 1U;
            break;
    }

    if (!anim.playing) {
        anim.current_frame = 0U;
        anim.timer = 0.0F;
    }
}

void draw_vision_cone(wope::Renderer& renderer, const entt::registry& registry, wope::Vec2 origin,
                      wope::f32 center_angle, wope::f32 half_angle, wope::f32 range,
                      wope::Vec2 world_origin, wope::Color color) {
    constexpr wope::i32 kRays = 8;
    const wope::u8 block_mask =
        static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kBlocksVision);
    const wope::Vec2 canvas_origin = wope::components::snap_to_canvas_grid(origin, world_origin);

    std::array<wope::Vec2, kRays + 1> fan{};
    for (wope::i32 i = 0; i <= kRays; ++i) {
        const wope::f32 t = static_cast<wope::f32>(i) / static_cast<wope::f32>(kRays);
        const wope::f32 ang = center_angle - half_angle + t * (half_angle * 2.0F);
        const wope::Vec2 dir = wope::angle_to_vec2(ang);
        const auto hit = wope::spatial::raycast_tilemap(registry, origin, dir, range, block_mask);
        fan[static_cast<wope::usize>(i)] =
            wope::components::snap_to_canvas_grid(hit.point, world_origin);
    }

    for (wope::i32 i = 0; i < kRays; ++i) {
        renderer.draw_dithered_triangle(canvas_origin, fan[static_cast<wope::usize>(i)],
                                        fan[static_cast<wope::usize>(i + 1)], color, 2U);
    }
}

}  // namespace

SnakeMovementSystem::SnakeMovementSystem(const wope::Input& input, wope::EventBus& events)
    : input_(input), events_(events) {}

void SnakeMovementSystem::update(entt::registry& registry, wope::f32 dt) {
    const auto* state = find_mission_state(registry);
    if (state == nullptr || state->status != StageStatus::Playing) {
        return;
    }

    auto view = registry.view<SnakeComponent, wope::components::TransformComponent,
                              wope::components::VelocityComponent,
                              wope::components::WallColliderComponent,
                              wope::components::SpriteAnimationComponent>();

    for (auto entity : view) {
        auto& snake = view.get<SnakeComponent>(entity);
        auto& tf = view.get<wope::components::TransformComponent>(entity);
        auto& vel = view.get<wope::components::VelocityComponent>(entity);
        auto& wall = view.get<wope::components::WallColliderComponent>(entity);
        auto& anim = view.get<wope::components::SpriteAnimationComponent>(entity);

        if (snake.knock_timer > 0.0F) {
            snake.knock_timer = std::max(0.0F, snake.knock_timer - dt);
        }

        // Handle attack lock separately.
        if (snake.posture == SnakePosture::Attacking) {
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            snake.is_moving = false;
            set_camera_look(registry, wope::Vec2{0.0F, 0.0F});
            update_snake_animation_row(snake, anim);
            continue;
        }

        const bool up = input_.is_key_down(wope::KeyCode::Up) ||
                        input_.is_key_down(wope::KeyCode::W) ||
                        input_.is_gamepad_down(0U, wope::GamepadButton::DPadUp);
        const bool down = input_.is_key_down(wope::KeyCode::Down) ||
                          input_.is_key_down(wope::KeyCode::S) ||
                          input_.is_gamepad_down(0U, wope::GamepadButton::DPadDown);
        const bool left = input_.is_key_down(wope::KeyCode::Left) ||
                          input_.is_key_down(wope::KeyCode::A) ||
                          input_.is_gamepad_down(0U, wope::GamepadButton::DPadLeft);
        const bool right = input_.is_key_down(wope::KeyCode::Right) ||
                           input_.is_key_down(wope::KeyCode::D) ||
                           input_.is_gamepad_down(0U, wope::GamepadButton::DPadRight);

        // Newly-pressed axis gets priority (sharp GBC 4-way feel).
        if (up && !snake.held_up) snake.last_move_axis = FacingDirection::Up;
        if (down && !snake.held_down) snake.last_move_axis = FacingDirection::Down;
        if (left && !snake.held_left) snake.last_move_axis = FacingDirection::Left;
        if (right && !snake.held_right) snake.last_move_axis = FacingDirection::Right;

        snake.held_up = up;
        snake.held_down = down;
        snake.held_left = left;
        snake.held_right = right;

        // Pick active cardinal input direction honoring last_move_axis.
        const auto dir_is_held = [&](FacingDirection d) {
            switch (d) {
                case FacingDirection::Up: return up;
                case FacingDirection::Down: return down;
                case FacingDirection::Left: return left;
                case FacingDirection::Right: return right;
            }
            return false;
        };

        bool any_dir = up || down || left || right;
        FacingDirection move_dir = snake.facing;
        if (any_dir) {
            if (dir_is_held(snake.last_move_axis)) {
                move_dir = snake.last_move_axis;
            } else if (up) {
                move_dir = FacingDirection::Up;
            } else if (down) {
                move_dir = FacingDirection::Down;
            } else if (left) {
                move_dir = FacingDirection::Left;
            } else {
                move_dir = FacingDirection::Right;
            }
            snake.last_move_axis = move_dir;
        }

        // Toggle Crawl (C / X / LeftShift / Gamepad East).
        const bool crawl_pressed = input_.is_key_pressed(wope::KeyCode::C) ||
                                   input_.is_key_pressed(wope::KeyCode::X) ||
                                   input_.is_key_pressed(wope::KeyCode::LeftShift) ||
                                   input_.is_gamepad_pressed(0U, wope::GamepadButton::East);
        if (crawl_pressed) {
            if (snake.posture == SnakePosture::Crawling) {
                if (!wope::spatial::overlaps_tile_flags(registry, wall.bounds, tf.position,
                                                        wope::tile_flag::kBlocksStanding)) {
                    snake.posture = SnakePosture::Standing;
                    snake.wall_push_timer = 0.0F;
                }
            } else if (snake.posture == SnakePosture::Standing ||
                       snake.posture == SnakePosture::WallPressed ||
                       snake.posture == SnakePosture::CardboardBox) {
                snake.posture = SnakePosture::Crawling;
                snake.wall_push_timer = 0.0F;
                snake.box_noticed = false;
            }
        }

        // Toggle Cardboard Box (E / Gamepad West).
        const bool box_pressed = input_.is_key_pressed(wope::KeyCode::E) ||
                                 input_.is_gamepad_pressed(0U, wope::GamepadButton::West);
        if (box_pressed && snake.has_box) {
            if (snake.posture == SnakePosture::CardboardBox) {
                if (!wope::spatial::overlaps_tile_flags(registry, wall.bounds, tf.position,
                                                        wope::tile_flag::kBlocksStanding)) {
                    snake.posture = SnakePosture::Standing;
                }
            } else if (snake.posture == SnakePosture::Standing ||
                       snake.posture == SnakePosture::WallPressed) {
                snake.posture = SnakePosture::CardboardBox;
                snake.box_noticed = state->any_enemy_sees_player;
                snake.wall_push_timer = 0.0F;
            }
        }

        // Collision mask: standing blocked by vents, crawling slips right under them.
        if (snake.posture == SnakePosture::Crawling) {
            wall.tile_mask = wope::tile_flag::kSolid;
        } else {
            wall.tile_mask =
                static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kBlocksStanding);
        }

        const bool manual_peek = input_.is_key_down(wope::KeyCode::Q) ||
                                 input_.is_gamepad_down(0U, wope::GamepadButton::LeftShoulder);
        wope::Vec2 look_offset{0.0F, 0.0F};
        snake.peeking = false;

        if (snake.posture == SnakePosture::WallPressed) {
            const bool wall_still_there =
                has_solid_tile_in_dir(registry, wall.bounds, tf.position, snake.wall_dir, 3.0F);
            const FacingDirection away_dir = opposite_direction(snake.wall_dir);
            if (!wall_still_there || (any_dir && move_dir == away_dir)) {
                snake.posture = SnakePosture::Standing;
                snake.facing = away_dir;
                snake.wall_push_timer = 0.0F;
                vel.velocity = wope::Vec2{0.0F, 0.0F};
                snake.is_moving = false;
            } else {
                snake.facing = away_dir;
                wope::Vec2 shimmy_vel{0.0F, 0.0F};
                const bool wall_horiz = (snake.wall_dir == FacingDirection::Up ||
                                         snake.wall_dir == FacingDirection::Down);
                if (wall_horiz) {
                    if (left && !right) shimmy_vel.x = -snake.shimmy_speed;
                    if (right && !left) shimmy_vel.x = snake.shimmy_speed;
                } else {
                    if (up && !down) shimmy_vel.y = -snake.shimmy_speed;
                    if (down && !up) shimmy_vel.y = snake.shimmy_speed;
                }

                // Clamp shimmy at wall ends so Snake peeks instead of slipping past cover.
                if (shimmy_vel.x != 0.0F || shimmy_vel.y != 0.0F) {
                    const wope::Vec2 step = wope::normalized(shimmy_vel) * 5.0F;
                    const wope::Vec3 edge_pos{tf.position.x + step.x, tf.position.y + step.y,
                                              tf.position.z};
                    if (has_solid_tile_in_dir(registry, wall.bounds, edge_pos, snake.wall_dir,
                                              3.0F)) {
                        vel.velocity = shimmy_vel;
                        snake.is_moving = true;
                    } else {
                        vel.velocity = wope::Vec2{0.0F, 0.0F};
                        snake.is_moving = false;
                        // Near a corner edge: automatic Metal Gear corner peek!
                        look_offset = wope::normalized(shimmy_vel) * 44.0F;
                        snake.peeking = true;
                    }
                } else {
                    vel.velocity = wope::Vec2{0.0F, 0.0F};
                    snake.is_moving = false;
                }

                // Manual peek looks along facing or held tangent direction.
                if (manual_peek && !snake.peeking) {
                    look_offset = direction_to_vec(snake.facing) * 38.0F;
                    snake.peeking = true;
                }
            }
        } else {
            if (any_dir) {
                snake.facing = move_dir;
                const wope::Vec2 dir_vec = direction_to_vec(move_dir);
                const wope::f32 speed = (snake.posture == SnakePosture::Crawling)
                                            ? snake.crawl_speed
                                            : snake.stand_speed;
                vel.velocity = dir_vec * speed;
                snake.is_moving = true;

                if (snake.posture == SnakePosture::CardboardBox && state->any_enemy_sees_player) {
                    snake.box_noticed = true;
                }

                // Automatic wall-flatten after pushing continuously into a solid wall.
                if (snake.posture == SnakePosture::Standing &&
                    has_solid_tile_in_dir(registry, wall.bounds, tf.position, move_dir, 2.0F)) {
                    snake.wall_push_timer += dt;
                    if (snake.wall_push_timer >= 0.16F) {
                        snake.posture = SnakePosture::WallPressed;
                        snake.wall_dir = move_dir;
                        snake.facing = opposite_direction(move_dir);
                        snake.wall_push_timer = 0.0F;
                        vel.velocity = wope::Vec2{0.0F, 0.0F};
                        snake.is_moving = false;
                    }
                } else {
                    snake.wall_push_timer = 0.0F;
                }
            } else {
                vel.velocity = wope::Vec2{0.0F, 0.0F};
                snake.is_moving = false;
                snake.wall_push_timer = 0.0F;
            }

            if (manual_peek) {
                look_offset = direction_to_vec(snake.facing) * 44.0F;
                snake.peeking = true;
            }
        }

        // Noisy floor acoustics (MetalGrate / WaterPuddle): loud walking, silent crawling!
        if (snake.is_moving &&
            (snake.posture == SnakePosture::Standing ||
             snake.posture == SnakePosture::CardboardBox)) {
            const wope::Vec2 feet = entity_center(tf) + wope::Vec2{0.0F, 4.0F};
            const wope::u8 surface_flags = wope::spatial::sample_tile_flags_at_point(registry, feet);
            if ((surface_flags & wope::tile_flag::kNoisy) != 0U) {
                snake.noisy_step_timer -= dt;
                if (snake.noisy_step_timer <= 0.0F) {
                    snake.noisy_step_timer = 0.34F;
                    events_.enqueue<NoiseEvent>(NoiseEvent{
                        .position = feet,
                        .radius = 52.0F,
                        .from_wall_knock = false,
                    });
                    events_.enqueue<SfxEvent>(SfxEvent{SfxId::FootstepNoise});
                    spawn_ripple(registry, feet, 52.0F, false);
                }
            } else {
                snake.noisy_step_timer = 0.08F;
            }
        } else {
            snake.noisy_step_timer = 0.08F;
        }

        set_camera_look(registry, look_offset);
        update_snake_animation_row(snake, anim);
    }
}

SnakeActionSystem::SnakeActionSystem(const wope::Input& input, wope::EventBus& events,
                                     wope::TextureHandle icon_tex)
    : input_(input), events_(events), icon_tex_(icon_tex) {}

void SnakeActionSystem::update(entt::registry& registry, wope::f32 dt) {
    const auto* state = find_mission_state(registry);
    if (state == nullptr || state->status != StageStatus::Playing) {
        return;
    }

    auto view = registry.view<SnakeComponent, wope::components::TransformComponent>();
    for (auto entity : view) {
        auto& snake = view.get<SnakeComponent>(entity);
        const auto& tf = view.get<wope::components::TransformComponent>(entity);

        if (snake.attack_cooldown > 0.0F) {
            snake.attack_cooldown = std::max(0.0F, snake.attack_cooldown - dt);
        }

        // Toggle weapon Fist <-> SOCOM (Tab / F / Gamepad North).
        const bool switch_wpn = input_.is_key_pressed(wope::KeyCode::Tab) ||
                                input_.is_key_pressed(wope::KeyCode::F) ||
                                input_.is_gamepad_pressed(0U, wope::GamepadButton::North);
        if (switch_wpn && snake.has_socom) {
            snake.weapon = (snake.weapon == EquippedWeapon::Fist) ? EquippedWeapon::Socom
                                                                  : EquippedWeapon::Fist;
            events_.enqueue<SfxEvent>(SfxEvent{SfxId::Codec});
        }

        // Maintain active melee punch hitbox timer.
        if (snake.posture == SnakePosture::Attacking) {
            snake.attack_timer -= dt;
            if (snake.attack_timer <= 0.0F) {
                snake.attack_timer = 0.0F;
                snake.posture = SnakePosture::Standing;
                if (snake.punch_hitbox != entt::null && registry.valid(snake.punch_hitbox)) {
                    registry.get<wope::components::HitboxComponent>(snake.punch_hitbox).active =
                        false;
                }
            }
            continue;
        }

        const bool action_pressed = input_.is_key_pressed(wope::KeyCode::Space) ||
                                    input_.is_key_pressed(wope::KeyCode::Z) ||
                                    input_.is_gamepad_pressed(0U, wope::GamepadButton::South);
        if (!action_pressed || snake.attack_cooldown > 0.0F) {
            continue;
        }

        const wope::Vec2 center = entity_center(tf);

        // 1. Wall-pressed -> Wall Knock lure!
        if (snake.posture == SnakePosture::WallPressed) {
            const wope::Vec2 knock_pos = center + direction_to_vec(snake.wall_dir) * 8.0F;
            snake.knock_timer = 0.22F;
            snake.attack_cooldown = 0.35F;
            events_.enqueue<NoiseEvent>(NoiseEvent{
                .position = knock_pos,
                .radius = 76.0F,
                .from_wall_knock = true,
            });
            events_.enqueue<SfxEvent>(SfxEvent{SfxId::Knock});
            spawn_ripple(registry, knock_pos, 76.0F, true);
            continue;
        }

        // 2. SOCOM silenced shot (Standing or Crawling).
        if (snake.weapon == EquippedWeapon::Socom && snake.has_socom && snake.ammo > 0 &&
            (snake.posture == SnakePosture::Standing || snake.posture == SnakePosture::Crawling)) {
            --snake.ammo;
            snake.attack_cooldown = 0.28F;
            const wope::Vec2 dir = direction_to_vec(snake.facing);
            spawn_projectile(registry, icon_tex_, center + dir * 9.0F, dir, 150.0F, true);
            events_.enqueue<SfxEvent>(SfxEvent{SfxId::SocomShot});
            continue;
        }

        // 3. Standing unarmed -> Rear silent CQC takedown or quick punch.
        if (snake.posture == SnakePosture::Standing) {
            const wope::Vec2 facing_vec = direction_to_vec(snake.facing);
            bool did_takedown = false;
            auto guard_view = registry.view<GuardAIComponent, wope::components::TransformComponent,
                                            wope::components::SpriteAnimationComponent>();
            for (auto g_ent : guard_view) {
                auto& guard = guard_view.get<GuardAIComponent>(g_ent);
                if (guard.state == GuardState::Stunned || guard.state == GuardState::AlertChase) {
                    continue;
                }
                const auto& g_tf = guard_view.get<wope::components::TransformComponent>(g_ent);
                const wope::Vec2 to_guard = entity_center(g_tf) - center;
                const wope::f32 dist = wope::length(to_guard);
                if (dist <= 20.0F && wope::dot(wope::normalized(to_guard), facing_vec) > 0.4F) {
                    const wope::Vec2 guard_fwd = direction_to_vec(guard.facing);
                    if (wope::dot(facing_vec, guard_fwd) > 0.3F) {
                        guard.state = GuardState::Stunned;
                        guard.stun_timer = 18.0F;
                        guard.hp = 0;
                        auto& g_anim =
                            guard_view.get<wope::components::SpriteAnimationComponent>(g_ent);
                        g_anim.row = 4;
                        g_anim.playing = false;
                        g_anim.current_frame = 0U;
                        events_.enqueue<SfxEvent>(SfxEvent{SfxId::Takedown});
                        did_takedown = true;
                        break;
                    }
                }
            }

            if (did_takedown) {
                snake.attack_cooldown = 0.30F;
                continue;
            }

            // Regular CQC punch hitbox.
            snake.posture = SnakePosture::Attacking;
            snake.attack_timer = 0.16F;
            snake.attack_cooldown = 0.14F;
            if (snake.punch_hitbox != entt::null && registry.valid(snake.punch_hitbox)) {
                auto& hb_tf =
                    registry.get<wope::components::TransformComponent>(snake.punch_hitbox);
                auto& hb = registry.get<wope::components::HitboxComponent>(snake.punch_hitbox);
                hb_tf.position = wope::Vec3{tf.position.x + facing_vec.x * 11.0F,
                                            tf.position.y + facing_vec.y * 11.0F, tf.position.z};
                hb.bounds = wope::components::BoxBounds{.offset = {2.0F, 2.0F},
                                                        .size = {12.0F, 12.0F}};
                hb.damage = 1;
                hb.active = true;
            }
            events_.enqueue<SfxEvent>(SfxEvent{SfxId::Punch});
        }
    }
}

StealthAISystem::StealthAISystem(entt::registry& registry, wope::EventBus& events,
                                 wope::TextureHandle icon_tex)
    : registry_(registry), events_(events), icon_tex_(icon_tex) {
    events_.dispatcher().sink<NoiseEvent>().connect<&StealthAISystem::on_noise>(this);
}

StealthAISystem::~StealthAISystem() {
    events_.dispatcher().sink<NoiseEvent>().disconnect(this);
}

void StealthAISystem::on_noise(const NoiseEvent& event) {
    const auto map_ent = find_base_tilemap(registry_);
    const wope::components::TilemapComponent* map =
        (map_ent != entt::null)
            ? &registry_.get<wope::components::TilemapComponent>(map_ent)
            : nullptr;

    auto guard_view =
        registry_.view<GuardAIComponent, wope::components::TransformComponent>();
    for (auto g_ent : guard_view) {
        auto& guard = guard_view.get<GuardAIComponent>(g_ent);
        if (guard.state == GuardState::Stunned || guard.state == GuardState::AlertChase) {
            continue;
        }
        const auto& g_tf = guard_view.get<wope::components::TransformComponent>(g_ent);
        const wope::Vec2 g_pos = entity_center(g_tf);
        if (wope::distance(g_pos, event.position) <= event.radius) {
            guard.state = GuardState::Investigate;
            guard.investigate_pos = event.position;
            guard.state_timer = 5.0F;
            guard.question_timer = 2.0F;
            guard.wait_timer = 0.25F;
            if (map != nullptr) {
                compute_bfs_path(*map, g_pos, event.position, guard.path_points);
                guard.path_index = 0U;
            }
        }
    }
}

void StealthAISystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = find_mission_state(registry);
    if (state == nullptr || state->status != StageStatus::Playing) {
        return;
    }

    const entt::entity snake_ent = find_snake(registry);
    if (snake_ent == entt::null) {
        return;
    }
    const wope::Vec2 snake_pos =
        entity_center(registry.get<wope::components::TransformComponent>(snake_ent));

    const auto map_ent = find_base_tilemap(registry);
    const wope::components::TilemapComponent* map =
        (map_ent != entt::null) ? &registry.get<wope::components::TilemapComponent>(map_ent)
                                : nullptr;

    if (state->alert_flash_timer > 0.0F) {
        state->alert_flash_timer = std::max(0.0F, state->alert_flash_timer - dt);
    }

    bool anyone_sees = false;

    // 1. Update sweeping security cameras.
    auto cam_view = registry.view<SecurityCameraComponent, wope::components::TransformComponent,
                                  wope::components::SpriteComponent>();
    for (auto c_ent : cam_view) {
        auto& cam = cam_view.get<SecurityCameraComponent>(c_ent);
        auto& spr = cam_view.get<wope::components::SpriteComponent>(c_ent);
        const auto& c_tf = cam_view.get<wope::components::TransformComponent>(c_ent);

        if (cam.disabled_timer > 0.0F) {
            cam.disabled_timer = std::max(0.0F, cam.disabled_timer - dt);
            cam.sees_player = false;
            spr.source_rect.x = static_cast<wope::f32>(kTileSize);
            continue;
        }
        spr.source_rect.x = 0.0F;
        cam.phase += dt * cam.sweep_speed;
        cam.current_angle = cam.base_angle + std::sin(cam.phase) * cam.sweep_half_arc;

        const wope::Vec2 origin = entity_center(c_tf);
        const wope::Vec2 fwd = wope::angle_to_vec2(cam.current_angle);
        cam.sees_player = can_observer_see_snake(registry, origin, fwd, cam.half_angle, cam.range,
                                                 cam.blind_spot_radius, state->alert_phase,
                                                 snake_ent);
        if (cam.sees_player) {
            anyone_sees = true;
            trigger_alert(*state, snake_pos, events_, registry);
        }
    }

    // 2. Update guards.
    auto guard_view = registry.view<GuardAIComponent, wope::components::TransformComponent,
                                    wope::components::VelocityComponent,
                                    wope::components::SpriteAnimationComponent>();
    for (auto g_ent : guard_view) {
        auto& guard = guard_view.get<GuardAIComponent>(g_ent);
        auto& tf = guard_view.get<wope::components::TransformComponent>(g_ent);
        auto& vel = guard_view.get<wope::components::VelocityComponent>(g_ent);
        auto& anim = guard_view.get<wope::components::SpriteAnimationComponent>(g_ent);

        if (guard.invuln_timer > 0.0F) {
            guard.invuln_timer = std::max(0.0F, guard.invuln_timer - dt);
        }
        if (guard.question_timer > 0.0F) {
            guard.question_timer = std::max(0.0F, guard.question_timer - dt);
        }
        if (guard.alert_icon_timer > 0.0F) {
            guard.alert_icon_timer = std::max(0.0F, guard.alert_icon_timer - dt);
        }
        if (guard.shoot_cooldown > 0.0F) {
            guard.shoot_cooldown = std::max(0.0F, guard.shoot_cooldown - dt);
        }

        if (guard.state == GuardState::Stunned) {
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            anim.row = 4;
            anim.playing = false;
            anim.current_frame = 0U;
            guard.stun_timer -= dt;
            if (guard.stun_timer <= 0.0F) {
                guard.state = GuardState::Patrol;
                guard.hp = guard.max_hp;
                guard.question_timer = 1.2F;
            }
            continue;
        }

        const wope::Vec2 g_pos = entity_center(tf);
        const wope::Vec2 fwd = direction_to_vec(guard.facing);
        const wope::f32 effective_range =
            (state->alert_phase == AlertPhase::Caution) ? guard.vision_range * 1.15F
                                                        : guard.vision_range;

        const bool sees_now = can_observer_see_snake(registry, g_pos, fwd, guard.vision_half_angle,
                                                     effective_range, 0.0F, state->alert_phase,
                                                     snake_ent);
        if (sees_now) {
            anyone_sees = true;
            if (guard.state != GuardState::AlertChase) {
                guard.alert_icon_timer = 1.4F;
            }
            guard.state = GuardState::AlertChase;
            trigger_alert(*state, snake_pos, events_, registry);
        }

        // Sync patrol/investigate guards into alert chase during global Alert phase.
        if (state->alert_phase == AlertPhase::Alert && guard.state != GuardState::AlertChase) {
            guard.state = GuardState::AlertChase;
            guard.path_timer = 0.0F;
        } else if (state->alert_phase != AlertPhase::Alert &&
                   guard.state == GuardState::AlertChase) {
            guard.state = GuardState::Investigate;
            guard.investigate_pos = state->last_known_player_pos;
            guard.state_timer = 3.5F;
            guard.question_timer = 1.5F;
            guard.path_timer = 0.0F;
        }

        const auto follow_path = [&](wope::f32 speed) -> bool {
            while (guard.path_index < guard.path_points.size()) {
                const wope::Vec2 wp = guard.path_points[guard.path_index];
                const wope::Vec2 delta = wp - g_pos;
                const wope::f32 dist = wope::length(delta);
                if (dist <= 3.0F) {
                    ++guard.path_index;
                    continue;
                }
                const wope::Vec2 dir = delta / dist;
                vel.velocity = dir * speed;
                guard.facing = vec_to_direction(dir, guard.facing);
                guard.view_angle = direction_to_angle(guard.facing);
                anim.row = static_cast<wope::i32>(guard.facing);
                anim.playing = true;
                return false;
            }
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            anim.playing = false;
            anim.current_frame = 0U;
            return true;
        };

        switch (guard.state) {
            case GuardState::Patrol: {
                if (guard.patrol_points.empty()) {
                    vel.velocity = wope::Vec2{0.0F, 0.0F};
                    anim.playing = false;
                    anim.row = static_cast<wope::i32>(guard.facing);
                    guard.view_angle = direction_to_angle(guard.facing);
                    break;
                }
                const wope::Vec2 wp = guard.patrol_points[guard.patrol_index];
                const wope::Vec2 delta = wp - g_pos;
                const wope::f32 dist = wope::length(delta);
                if (dist <= 3.0F) {
                    guard.wait_timer += dt;
                    vel.velocity = wope::Vec2{0.0F, 0.0F};
                    anim.playing = false;
                    anim.current_frame = 0U;
                    if (guard.wait_timer >= 0.7F) {
                        guard.wait_timer = 0.0F;
                        guard.patrol_index =
                            (guard.patrol_index + 1U) % guard.patrol_points.size();
                    }
                } else {
                    const wope::Vec2 dir = delta / dist;
                    const wope::f32 spd = (state->alert_phase == AlertPhase::Caution)
                                              ? guard.patrol_speed * 1.15F
                                              : guard.patrol_speed;
                    vel.velocity = dir * spd;
                    guard.facing = vec_to_direction(dir, guard.facing);
                    guard.view_angle = direction_to_angle(guard.facing);
                    anim.row = static_cast<wope::i32>(guard.facing);
                    anim.playing = true;
                }
                break;
            }

            case GuardState::Investigate: {
                if (guard.wait_timer > 0.0F) {
                    guard.wait_timer = std::max(0.0F, guard.wait_timer - dt);
                    vel.velocity = wope::Vec2{0.0F, 0.0F};
                    anim.playing = false;
                    guard.facing = vec_to_direction(guard.investigate_pos - g_pos, guard.facing);
                    guard.view_angle = direction_to_angle(guard.facing);
                    anim.row = static_cast<wope::i32>(guard.facing);
                    break;
                }
                guard.state_timer -= dt;
                const bool reached = follow_path(guard.patrol_speed * 1.2F);
                if (reached) {
                    // Look around left/right while investigating.
                    guard.view_angle = direction_to_angle(guard.facing) +
                                       std::sin(guard.state_timer * 3.0F) * 0.7F;
                }
                if (guard.state_timer <= 0.0F) {
                    guard.state = GuardState::Patrol;
                    guard.path_points.clear();
                    guard.path_index = 0U;
                }
                break;
            }

            case GuardState::AlertChase: {
                guard.path_timer -= dt;
                if (guard.path_timer <= 0.0F && map != nullptr) {
                    guard.path_timer = 0.45F;
                    compute_bfs_path(*map, g_pos, state->last_known_player_pos, guard.path_points);
                    guard.path_index = 0U;
                }
                const wope::f32 dist_to_snake = wope::distance(g_pos, snake_pos);
                if (sees_now && dist_to_snake <= 68.0F) {
                    vel.velocity = wope::Vec2{0.0F, 0.0F};
                    anim.playing = false;
                    guard.facing = vec_to_direction(snake_pos - g_pos, guard.facing);
                    guard.view_angle = direction_to_angle(guard.facing);
                    anim.row = static_cast<wope::i32>(guard.facing);
                    if (guard.shoot_cooldown <= 0.0F) {
                        guard.shoot_cooldown = 0.95F;
                        spawn_projectile(registry, icon_tex_, g_pos, snake_pos - g_pos, 118.0F,
                                         false);
                        events_.enqueue<SfxEvent>(SfxEvent{SfxId::EnemyShot});
                    }
                } else {
                    (void)follow_path(guard.chase_speed);
                }
                break;
            }

            case GuardState::Stunned:
                break;
        }
    }

    state->any_enemy_sees_player = anyone_sees;

    // 3. Global MGS Alert -> Evasion -> Caution -> Infiltration state machine.
    switch (state->alert_phase) {
        case AlertPhase::Infiltration:
            break;
        case AlertPhase::Alert:
            if (anyone_sees) {
                state->last_known_player_pos = snake_pos;
                state->phase_timer = 10.0F;
            } else {
                state->phase_timer -= dt;
                if (state->phase_timer <= 0.0F) {
                    state->alert_phase = AlertPhase::Evasion;
                    state->phase_timer = 7.0F;
                }
            }
            break;
        case AlertPhase::Evasion:
            state->phase_timer -= dt;
            if (state->phase_timer <= 0.0F) {
                state->alert_phase = AlertPhase::Caution;
                state->phase_timer = 5.0F;
            }
            break;
        case AlertPhase::Caution:
            state->phase_timer -= dt;
            if (state->phase_timer <= 0.0F) {
                state->alert_phase = AlertPhase::Infiltration;
                state->phase_timer = 0.0F;
            }
            break;
    }
}

ProjectileAndInteractionSystem::ProjectileAndInteractionSystem(entt::registry& registry,
                                                               wope::EventBus& events)
    : registry_(registry), events_(events) {
    events_.dispatcher().sink<wope::HitEvent>().connect<&ProjectileAndInteractionSystem::on_hit>(
        this);
    events_.dispatcher()
        .sink<wope::TriggerEvent>()
        .connect<&ProjectileAndInteractionSystem::on_trigger>(this);
}

ProjectileAndInteractionSystem::~ProjectileAndInteractionSystem() {
    events_.dispatcher().sink<wope::HitEvent>().disconnect(this);
    events_.dispatcher().sink<wope::TriggerEvent>().disconnect(this);
}

void ProjectileAndInteractionSystem::on_hit(const wope::HitEvent& event) {
    auto* state = find_mission_state(registry_);
    if (state == nullptr || state->status != StageStatus::Playing) {
        return;
    }
    if (!registry_.valid(event.hurtbox_entity)) {
        return;
    }

    // Check player hit.
    if (auto* snake = registry_.try_get<SnakeComponent>(event.hurtbox_entity); snake != nullptr) {
        if (snake->invuln_timer <= 0.0F) {
            snake->hp -= event.damage;
            snake->invuln_timer = 1.0F;
            snake->blink_timer = 0.0F;
            trigger_camera_shake(registry_, 0.2F, 2.5F);
            events_.enqueue<SfxEvent>(SfxEvent{SfxId::PlayerHurt});
            if (snake->hp <= 0) {
                if (snake->rations > 0) {
                    // Classic MGS auto-ration save!
                    --snake->rations;
                    snake->hp = snake->max_hp;
                    events_.enqueue<SfxEvent>(SfxEvent{SfxId::Pickup});
                } else {
                    snake->hp = 0;
                    state->status = StageStatus::GameOver;
                }
            }
        }
    } else if (auto* guard = registry_.try_get<GuardAIComponent>(event.hurtbox_entity);
               guard != nullptr) {
        if (guard->state != GuardState::Stunned && guard->invuln_timer <= 0.0F) {
            const bool unaware_shot =
                registry_.valid(event.hitbox_entity) &&
                registry_.all_of<ProjectileComponent>(event.hitbox_entity) &&
                guard->state != GuardState::AlertChase;
            guard->hp -= unaware_shot ? guard->hp : event.damage;
            guard->invuln_timer = 0.16F;
            if (guard->hp <= 0) {
                guard->state = GuardState::Stunned;
                guard->stun_timer = 18.0F;
                events_.enqueue<SfxEvent>(SfxEvent{SfxId::Takedown});
            } else {
                guard->state = GuardState::AlertChase;
                if (const auto snake_ent = find_snake(registry_); snake_ent != entt::null) {
                    const auto& s_tf =
                        registry_.get<wope::components::TransformComponent>(snake_ent);
                    trigger_alert(*state, entity_center(s_tf), events_, registry_);
                }
            }
        }
    } else if (auto* cam = registry_.try_get<SecurityCameraComponent>(event.hurtbox_entity);
               cam != nullptr) {
        cam->disabled_timer = 10.0F;
        cam->sees_player = false;
        events_.enqueue<SfxEvent>(SfxEvent{SfxId::Takedown});
    }

    // Destroy projectile on hit.
    if (registry_.valid(event.hitbox_entity) &&
        registry_.all_of<ProjectileComponent>(event.hitbox_entity)) {
        registry_.destroy(event.hitbox_entity);
    }
}

void ProjectileAndInteractionSystem::on_trigger(const wope::TriggerEvent& event) {
    auto* state = find_mission_state(registry_);
    if (state == nullptr || state->status != StageStatus::Playing) {
        return;
    }
    if (!registry_.valid(event.trigger_entity) || !registry_.valid(event.other_entity)) {
        return;
    }
    auto* snake = registry_.try_get<SnakeComponent>(event.other_entity);
    if (snake == nullptr) {
        return;
    }

    if (const auto* pickup = registry_.try_get<PickupComponent>(event.trigger_entity);
        pickup != nullptr) {
        switch (pickup->kind) {
            case PickupKind::Keycard:
                state->has_keycard = true;
                break;
            case PickupKind::Ration:
                if (snake->hp < snake->max_hp) {
                    snake->hp = std::min(snake->max_hp, snake->hp + 2);
                } else {
                    ++snake->rations;
                }
                break;
            case PickupKind::Socom:
                snake->has_socom = true;
                snake->ammo += pickup->amount;
                snake->weapon = EquippedWeapon::Socom;
                break;
            case PickupKind::CardboardBox:
                snake->has_box = true;
                break;
            case PickupKind::Ammo:
                snake->ammo += pickup->amount;
                break;
        }
        events_.enqueue<SfxEvent>(SfxEvent{SfxId::Pickup});
        registry_.destroy(event.trigger_entity);
        return;
    }

    if (registry_.all_of<StageExitComponent>(event.trigger_entity)) {
        events_.enqueue<SfxEvent>(SfxEvent{SfxId::Elevator});
        if (state->stage_index + 1U >= get_stage_count()) {
            state->status = StageStatus::MissionComplete;
        } else {
            state->status = StageStatus::StageClear;
        }
    }
}

void ProjectileAndInteractionSystem::update(entt::registry& registry, wope::f32 dt) {
    auto* state = find_mission_state(registry);
    if (state == nullptr || state->status != StageStatus::Playing) {
        return;
    }
    state->mission_time += dt;

    // Snake invuln blink.
    auto snake_view =
        registry.view<SnakeComponent, wope::components::SpriteComponent,
                      wope::components::TransformComponent>();
    wope::Vec2 snake_center{0.0F, 0.0F};
    bool has_snake = false;
    for (auto e : snake_view) {
        auto& snake = snake_view.get<SnakeComponent>(e);
        auto& spr = snake_view.get<wope::components::SpriteComponent>(e);
        const auto& tf = snake_view.get<wope::components::TransformComponent>(e);
        snake_center = entity_center(tf);
        has_snake = true;
        if (snake.invuln_timer > 0.0F) {
            snake.invuln_timer = std::max(0.0F, snake.invuln_timer - dt);
            snake.blink_timer += dt;
            if (snake.blink_timer >= 0.07F) {
                snake.blink_timer = 0.0F;
                spr.visible = !spr.visible;
            }
            if (snake.invuln_timer <= 0.0F) {
                spr.visible = true;
            }
        }
    }

    // Unlock blast doors automatically when Snake approaches with Keycard LV.1.
    if (has_snake && state->has_keycard) {
        const auto map_ent = find_base_tilemap(registry);
        auto* map = (map_ent != entt::null)
                        ? &registry.get<wope::components::TilemapComponent>(map_ent)
                        : nullptr;
        auto door_view = registry.view<DoorTriggerComponent>();
        for (auto d_ent : door_view) {
            auto& door = door_view.get<DoorTriggerComponent>(d_ent);
            if (door.open) {
                continue;
            }
            const wope::Vec2 door_pos{
                static_cast<wope::f32>(door.tile_x * static_cast<wope::i32>(kTileSize)) + 8.0F,
                static_cast<wope::f32>(door.tile_y * static_cast<wope::i32>(kTileSize)) + 8.0F};
            if (wope::distance(snake_center, door_pos) <= 22.0F && map != nullptr &&
                map->in_bounds(door.tile_x, door.tile_y)) {
                const wope::usize idx =
                    static_cast<wope::usize>(door.tile_y) * map->width +
                    static_cast<wope::usize>(door.tile_x);
                map->tiles[idx] = static_cast<wope::u16>(TileId::OpenDoor);
                door.open = true;
                events_.enqueue<SfxEvent>(SfxEvent{SfxId::DoorOpen});
            }
        }
    }

    // Step projectiles and destroy on wall hit or expiration.
    std::vector<entt::entity> dead_projectiles{};
    auto proj_view =
        registry.view<ProjectileComponent, wope::components::TransformComponent>();
    for (auto p_ent : proj_view) {
        auto& proj = proj_view.get<ProjectileComponent>(p_ent);
        auto& tf = proj_view.get<wope::components::TransformComponent>(p_ent);
        tf.position.x += proj.velocity.x * dt;
        tf.position.y += proj.velocity.y * dt;
        proj.life -= dt;
        const wope::components::BoxBounds pt_bounds{.offset = {2.0F, 2.0F}, .size = {4.0F, 4.0F}};
        if (proj.life <= 0.0F ||
            wope::spatial::overlaps_tile_flags(registry, pt_bounds, tf.position,
                                               wope::tile_flag::kSolid)) {
            dead_projectiles.push_back(p_ent);
        }
    }
    for (auto p_ent : dead_projectiles) {
        if (registry.valid(p_ent)) {
            registry.destroy(p_ent);
        }
    }

    // Expand and destroy acoustic noise ripples.
    std::vector<entt::entity> dead_ripples{};
    auto rip_view = registry.view<NoiseRippleComponent>();
    for (auto r_ent : rip_view) {
        auto& rip = rip_view.get<NoiseRippleComponent>(r_ent);
        rip.radius += rip.speed * dt;
        if (rip.radius >= rip.max_radius) {
            dead_ripples.push_back(r_ent);
        }
    }
    for (auto r_ent : dead_ripples) {
        if (registry.valid(r_ent)) {
            registry.destroy(r_ent);
        }
    }
}

StealthOverlayRenderSystem::StealthOverlayRenderSystem(wope::Renderer& renderer,
                                                       wope::Vec2 viewport_size,
                                                       const MgsPalette* palette,
                                                       wope::TextureHandle icon_tex)
    : renderer_(renderer),
      viewport_size_(viewport_size),
      palette_(palette),
      icon_tex_(icon_tex) {}

void StealthOverlayRenderSystem::update(entt::registry& registry, [[maybe_unused]] wope::f32 dt) {
    if (palette_ == nullptr) {
        return;
    }

    const auto cam = wope::components::resolve_primary_camera(registry);
    const auto frame =
        wope::components::compute_world_canvas_frame(cam.position, viewport_size_, cam.zoom);

    const auto* state = find_mission_state(registry);
    const AlertPhase phase = state != nullptr ? state->alert_phase : AlertPhase::Infiltration;

    const wope::Color cone_color = (phase == AlertPhase::Alert)
                                       ? palette_->alert_red
                                       : ((phase == AlertPhase::Caution ||
                                           phase == AlertPhase::Evasion)
                                              ? palette_->caution_amber
                                              : palette_->accent);

    // 1. Raycasted guard & security camera vision cones (cutout-safe dithered triangles).
    auto cam_view =
        registry.view<SecurityCameraComponent, wope::components::TransformComponent>();
    for (auto c_ent : cam_view) {
        const auto& sc = cam_view.get<SecurityCameraComponent>(c_ent);
        if (sc.disabled_timer > 0.0F) {
            continue;
        }
        const auto& tf = cam_view.get<wope::components::TransformComponent>(c_ent);
        draw_vision_cone(renderer_, registry, entity_center(tf), sc.current_angle, sc.half_angle,
                         sc.range, frame.world_origin,
                         sc.sees_player ? palette_->alert_red : cone_color);
    }

    auto guard_view = registry.view<GuardAIComponent, wope::components::TransformComponent>();
    for (auto g_ent : guard_view) {
        const auto& guard = guard_view.get<GuardAIComponent>(g_ent);
        const auto& tf = guard_view.get<wope::components::TransformComponent>(g_ent);
        const wope::Vec2 g_center = entity_center(tf);

        if (guard.state != GuardState::Stunned) {
            const wope::Color g_col =
                (guard.state == GuardState::AlertChase)
                    ? palette_->alert_red
                    : (guard.state == GuardState::Investigate ? palette_->caution_amber
                                                              : cone_color);
            draw_vision_cone(renderer_, registry, g_center, guard.view_angle,
                             guard.vision_half_angle, guard.vision_range, frame.world_origin,
                             g_col);
        }

        // Overhead alert/suspicion/sleep icon.
        if (icon_tex_.valid()) {
            const wope::Vec2 icon_pos = wope::components::snap_to_canvas_grid(
                wope::Vec2{tf.position.x + 4.0F, tf.position.y - 9.0F}, frame.world_origin);
            const wope::RectF dst{icon_pos.x, icon_pos.y, 8.0F, 8.0F};
            if (guard.state == GuardState::Stunned) {
                renderer_.draw_texture(
                    icon_tex_,
                    wope::RectF{static_cast<wope::f32>(static_cast<wope::u32>(IconId::SleepZ) *
                                                       kIconSize),
                                0.0F, 8.0F, 8.0F},
                    dst);
            } else if (guard.alert_icon_timer > 0.0F || guard.state == GuardState::AlertChase) {
                renderer_.draw_texture(
                    icon_tex_,
                    wope::RectF{static_cast<wope::f32>(
                                    static_cast<wope::u32>(IconId::Exclamation) * kIconSize),
                                0.0F, 8.0F, 8.0F},
                    dst);
            } else if (guard.question_timer > 0.0F || guard.state == GuardState::Investigate) {
                renderer_.draw_texture(
                    icon_tex_,
                    wope::RectF{static_cast<wope::f32>(static_cast<wope::u32>(IconId::Question) *
                                                       kIconSize),
                                0.0F, 8.0F, 8.0F},
                    dst);
            }
        }
    }

    // 2. Acoustic sound ripples (wall knocks, metal grates, puddles).
    auto rip_view = registry.view<NoiseRippleComponent>();
    for (auto r_ent : rip_view) {
        const auto& rip = rip_view.get<NoiseRippleComponent>(r_ent);
        const wope::Vec2 sc =
            wope::components::snap_to_canvas_grid(rip.center, frame.world_origin);
        renderer_.draw_circle_outline(sc, static_cast<wope::i32>(std::lround(rip.radius)),
                                      rip.from_knock ? palette_->white : palette_->caution_amber);
    }

    // 3. Subtle corner-peek edge chevron when camera is peeking.
    auto snake_view = registry.view<const SnakeComponent>();
    for (auto s_ent : snake_view) {
        if (snake_view.get<const SnakeComponent>(s_ent).peeking) {
            renderer_.draw_rect_outline(
                wope::RectF{1.0F, 1.0F, viewport_size_.x - 2.0F, viewport_size_.y - 2.0F},
                palette_->accent);
            break;
        }
    }
}

}  // namespace metal_gear
