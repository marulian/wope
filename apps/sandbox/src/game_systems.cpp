#include "game_systems.hpp"

#include <algorithm>
#include <cmath>
#include <entt/entity/registry.hpp>

#include "game_components.hpp"
#include "gb_art.hpp"
#include "wope/core/events.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/platform/input.hpp"

namespace sandbox {

namespace {

[[nodiscard]] bool is_any_camera_transitioning(const entt::registry& registry) {
    auto cam_view = registry.view<ScreenCameraComponent>();
    bool transitioning = false;
    for (auto cam_entity : cam_view) {
        if (cam_view.get<ScreenCameraComponent>(cam_entity).transitioning) {
            transitioning = true;
        }
    }
    return transitioning;
}

[[nodiscard]] wope::Vec2 direction_to_vec(FacingDirection dir) noexcept {
    switch (dir) {
        case FacingDirection::Down:
            return wope::Vec2{0.0F, 1.0F};
        case FacingDirection::Up:
            return wope::Vec2{0.0F, -1.0F};
        case FacingDirection::Left:
            return wope::Vec2{-1.0F, 0.0F};
        case FacingDirection::Right:
            return wope::Vec2{1.0F, 0.0F};
    }
    return wope::Vec2{0.0F, 1.0F};
}

[[nodiscard]] FacingDirection reverse_direction(FacingDirection dir) noexcept {
    switch (dir) {
        case FacingDirection::Down:
            return FacingDirection::Up;
        case FacingDirection::Up:
            return FacingDirection::Down;
        case FacingDirection::Left:
            return FacingDirection::Right;
        case FacingDirection::Right:
            return FacingDirection::Left;
    }
    return FacingDirection::Down;
}

[[nodiscard]] FacingDirection next_patrol_direction(FacingDirection dir) noexcept {
    switch (dir) {
        case FacingDirection::Left:
            return FacingDirection::Down;
        case FacingDirection::Down:
            return FacingDirection::Right;
        case FacingDirection::Right:
            return FacingDirection::Up;
        case FacingDirection::Up:
            return FacingDirection::Left;
    }
    return FacingDirection::Left;
}

void position_sword_for_facing(const wope::Vec3& player_pos, FacingDirection facing,
                               wope::components::TransformComponent& sword_tf,
                               wope::components::SpriteComponent& sword_sprite,
                               wope::components::HitboxComponent& sword_hitbox) {
    sword_sprite.source_rect = wope::RectF{
        0.0F,
        static_cast<wope::f32>(static_cast<wope::i32>(facing) * 16),
        16.0F,
        16.0F,
    };

    switch (facing) {
        case FacingDirection::Down:
            sword_tf.position = wope::Vec3{player_pos.x, player_pos.y + 13.0F, player_pos.z};
            sword_hitbox.bounds = wope::components::BoxBounds{
                .offset = {5.0F, 1.0F},
                .size = {6.0F, 14.0F},
            };
            break;
        case FacingDirection::Up:
            sword_tf.position = wope::Vec3{player_pos.x, player_pos.y - 13.0F, player_pos.z};
            sword_hitbox.bounds = wope::components::BoxBounds{
                .offset = {5.0F, 1.0F},
                .size = {6.0F, 14.0F},
            };
            break;
        case FacingDirection::Left:
            sword_tf.position = wope::Vec3{player_pos.x - 13.0F, player_pos.y, player_pos.z};
            sword_hitbox.bounds = wope::components::BoxBounds{
                .offset = {1.0F, 5.0F},
                .size = {14.0F, 6.0F},
            };
            break;
        case FacingDirection::Right:
            sword_tf.position = wope::Vec3{player_pos.x + 13.0F, player_pos.y, player_pos.z};
            sword_hitbox.bounds = wope::components::BoxBounds{
                .offset = {1.0F, 5.0F},
                .size = {14.0F, 6.0F},
            };
            break;
    }
}

}  // namespace

PlayerMovementSystem::PlayerMovementSystem(const wope::Input& input) : input_(input) {}

void PlayerMovementSystem::update(entt::registry& registry, [[maybe_unused]] wope::f32 dt) {
    const bool camera_transitioning = is_any_camera_transitioning(registry);

    auto view = registry.view<PlayerControllerComponent, wope::components::VelocityComponent,
                              wope::components::SpriteAnimationComponent>();

    for (auto entity : view) {
        auto& ctrl = view.get<PlayerControllerComponent>(entity);
        auto& vel = view.get<wope::components::VelocityComponent>(entity);
        auto& anim = view.get<wope::components::SpriteAnimationComponent>(entity);

        if (camera_transitioning) {
            ctrl.is_moving = false;
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            anim.playing = false;
            anim.current_frame = 0U;
            anim.timer = 0.0F;
            continue;
        }

        if (const auto* dmg = registry.try_get<DamageFeedbackComponent>(entity);
            dmg != nullptr && dmg->knockback_timer > 0.0F) {
            ctrl.is_moving = false;
            vel.velocity = dmg->knockback_velocity;
            anim.playing = false;
            continue;
        }

        if (const auto* action = registry.try_get<PlayerActionComponent>(entity);
            action != nullptr && action->attacking) {
            ctrl.is_moving = false;
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            anim.playing = false;
            anim.current_frame = 0U;
            anim.timer = 0.0F;
            continue;
        }

        wope::f32 move_x = 0.0F;
        wope::f32 move_y = 0.0F;

        if (input_.is_key_down(wope::KeyCode::Left) || input_.is_key_down(wope::KeyCode::A) ||
            input_.is_gamepad_down(0U, wope::GamepadButton::DPadLeft)) {
            move_x -= 1.0F;
        }
        if (input_.is_key_down(wope::KeyCode::Right) || input_.is_key_down(wope::KeyCode::D) ||
            input_.is_gamepad_down(0U, wope::GamepadButton::DPadRight)) {
            move_x += 1.0F;
        }
        if (input_.is_key_down(wope::KeyCode::Up) || input_.is_key_down(wope::KeyCode::W) ||
            input_.is_gamepad_down(0U, wope::GamepadButton::DPadUp)) {
            move_y -= 1.0F;
        }
        if (input_.is_key_down(wope::KeyCode::Down) || input_.is_key_down(wope::KeyCode::S) ||
            input_.is_gamepad_down(0U, wope::GamepadButton::DPadDown)) {
            move_y += 1.0F;
        }

        const wope::Vec2 stick = input_.gamepad_left_stick(0U, 0.20F);
        if (std::abs(stick.x) > std::abs(move_x)) {
            move_x = stick.x;
        }
        if (std::abs(stick.y) > std::abs(move_y)) {
            move_y = stick.y;
        }

        ctrl.is_moving = (move_x != 0.0F || move_y != 0.0F);

        if (ctrl.is_moving) {
            if (move_y < 0.0F && move_x == 0.0F) {
                ctrl.facing = FacingDirection::Up;
            } else if (move_y > 0.0F && move_x == 0.0F) {
                ctrl.facing = FacingDirection::Down;
            } else if (move_x < 0.0F && move_y == 0.0F) {
                ctrl.facing = FacingDirection::Left;
            } else if (move_x > 0.0F && move_y == 0.0F) {
                ctrl.facing = FacingDirection::Right;
            } else if (std::abs(move_x) > 0.0F) {
                ctrl.facing = move_x < 0.0F ? FacingDirection::Left : FacingDirection::Right;
            }

            const wope::f32 move_len = std::sqrt(move_x * move_x + move_y * move_y);
            if (move_len > 1.0F) {
                move_x /= move_len;
                move_y /= move_len;
            }

            vel.velocity = wope::Vec2{move_x * ctrl.move_speed, move_y * ctrl.move_speed};
            anim.row = static_cast<wope::i32>(ctrl.facing);
            anim.playing = true;
        } else {
            vel.velocity = wope::Vec2{0.0F, 0.0F};
            anim.row = static_cast<wope::i32>(ctrl.facing);
            anim.playing = false;
            anim.current_frame = 0U;
            anim.timer = 0.0F;
        }
    }
}

PlayerActionSystem::PlayerActionSystem(const wope::Input& input) : input_(input) {}

void PlayerActionSystem::update(entt::registry& registry, wope::f32 dt) {
    const bool camera_transitioning = is_any_camera_transitioning(registry);

    auto view = registry.view<PlayerControllerComponent, PlayerActionComponent,
                              wope::components::TransformComponent>();

    for (auto entity : view) {
        const auto& ctrl = view.get<PlayerControllerComponent>(entity);
        auto& action = view.get<PlayerActionComponent>(entity);
        const auto& player_tf = view.get<wope::components::TransformComponent>(entity);

        if (action.cooldown_timer > 0.0F) {
            action.cooldown_timer = std::max(0.0F, action.cooldown_timer - dt);
        }

        const bool attack_pressed =
            input_.is_key_pressed(wope::KeyCode::Space) ||
            input_.is_key_pressed(wope::KeyCode::Z) ||
            input_.is_gamepad_pressed(0U, wope::GamepadButton::South) ||
            input_.is_gamepad_pressed(0U, wope::GamepadButton::West);

        if (!camera_transitioning && !action.attacking && action.cooldown_timer <= 0.0F &&
            attack_pressed) {
            action.attacking = true;
            action.attack_timer = action.attack_duration;
        }

        if (!registry.valid(action.sword_entity)) {
            continue;
        }

        auto& sword_tf = registry.get<wope::components::TransformComponent>(action.sword_entity);
        auto& sword_sprite = registry.get<wope::components::SpriteComponent>(action.sword_entity);
        auto& sword_hitbox = registry.get<wope::components::HitboxComponent>(action.sword_entity);

        if (action.attacking) {
            action.attack_timer -= dt;
            if (action.attack_timer <= 0.0F) {
                action.attacking = false;
                action.attack_timer = 0.0F;
                action.cooldown_timer = action.attack_cooldown;
                sword_sprite.visible = false;
                sword_hitbox.active = false;
            } else {
                position_sword_for_facing(player_tf.position, ctrl.facing, sword_tf, sword_sprite,
                                          sword_hitbox);
                sword_sprite.visible = true;
                sword_hitbox.active = true;
            }
        } else {
            sword_sprite.visible = false;
            sword_hitbox.active = false;
        }
    }
}

EnemyAISystem::EnemyAISystem(entt::registry& registry, wope::EventBus& events)
    : registry_(registry), events_(events) {
    events_.dispatcher().sink<wope::WallHitEvent>().connect<&EnemyAISystem::on_wall_hit>(this);
}

EnemyAISystem::~EnemyAISystem() {
    events_.dispatcher().sink<wope::WallHitEvent>().disconnect(this);
}

void EnemyAISystem::on_wall_hit(const wope::WallHitEvent& event) {
    if (!registry_.valid(event.entity) || !registry_.all_of<EnemyAIComponent>(event.entity)) {
        return;
    }

    auto& ai = registry_.get<EnemyAIComponent>(event.entity);
    ai.direction = reverse_direction(ai.direction);
    ai.turn_timer = ai.turn_interval;
}

void EnemyAISystem::update(entt::registry& registry, wope::f32 dt) {
    auto view = registry.view<EnemyAIComponent, wope::components::VelocityComponent>();
    for (auto entity : view) {
        auto& ai = view.get<EnemyAIComponent>(entity);
        auto& vel = view.get<wope::components::VelocityComponent>(entity);

        if (const auto* dmg = registry.try_get<DamageFeedbackComponent>(entity);
            dmg != nullptr && dmg->knockback_timer > 0.0F) {
            vel.velocity = dmg->knockback_velocity;
            continue;
        }

        ai.turn_timer -= dt;
        if (ai.turn_timer <= 0.0F) {
            ai.direction = next_patrol_direction(ai.direction);
            ai.turn_timer = ai.turn_interval;
        }

        const wope::Vec2 dir = direction_to_vec(ai.direction);
        vel.velocity = wope::Vec2{dir.x * ai.move_speed, dir.y * ai.move_speed};
    }
}

CombatSystem::CombatSystem(entt::registry& registry, wope::EventBus& events)
    : registry_(registry), events_(events) {
    events_.dispatcher().sink<wope::HitEvent>().connect<&CombatSystem::on_hit>(this);
    events_.dispatcher().sink<wope::TriggerEvent>().connect<&CombatSystem::on_trigger>(this);
}

CombatSystem::~CombatSystem() {
    events_.dispatcher().sink<wope::HitEvent>().disconnect(this);
    events_.dispatcher().sink<wope::TriggerEvent>().disconnect(this);
}

void CombatSystem::on_hit(const wope::HitEvent& event) {
    if (!registry_.valid(event.hurtbox_entity) ||
        !registry_.all_of<HealthComponent, wope::components::HurtboxComponent>(
            event.hurtbox_entity)) {
        return;
    }

    auto& hurtbox = registry_.get<wope::components::HurtboxComponent>(event.hurtbox_entity);
    if (!hurtbox.active) {
        return;
    }

    auto& health = registry_.get<HealthComponent>(event.hurtbox_entity);
    health.current = std::max(0, health.current - event.damage);

    const bool is_player = registry_.all_of<PlayerControllerComponent>(event.hurtbox_entity);
    if (health.current <= 0) {
        if (is_player) {
            // Respawn player at Village Square cottage with full hearts.
            health.current = health.max;
            if (auto* tf = registry_.try_get<wope::components::TransformComponent>(
                    event.hurtbox_entity)) {
                tf->position = wope::Vec3{64.0F, 64.0F, 0.0F};
            }
            if (auto* dmg = registry_.try_get<DamageFeedbackComponent>(event.hurtbox_entity)) {
                dmg->knockback_timer = 0.0F;
                dmg->knockback_velocity = wope::Vec2{0.0F, 0.0F};
                dmg->invuln_timer = dmg->invuln_duration;
                dmg->blink_timer = 0.0F;
                hurtbox.active = false;
            }
            auto cam_view =
                registry_.view<ScreenCameraComponent, wope::components::TransformComponent>();
            for (auto cam_entity : cam_view) {
                auto& sc = cam_view.get<ScreenCameraComponent>(cam_entity);
                auto& cam_tf = cam_view.get<wope::components::TransformComponent>(cam_entity);
                sc.screen_x = 0;
                sc.screen_y = 0;
                sc.transitioning = false;
                sc.transition_timer = 0.0F;
                cam_tf.position = wope::Vec3{0.0F, 0.0F, 0.0F};
            }
        } else {
            registry_.destroy(event.hurtbox_entity);
        }
        return;
    }

    if (auto* dmg = registry_.try_get<DamageFeedbackComponent>(event.hurtbox_entity)) {
        dmg->invuln_timer = dmg->invuln_duration;
        dmg->knockback_timer = 0.14F;
        const wope::f32 scaled_kb = event.knockback_speed * dmg->knockback_scale;
        dmg->knockback_velocity = wope::Vec2{
            event.knockback_dir.x * scaled_kb,
            event.knockback_dir.y * scaled_kb,
        };
        dmg->blink_timer = 0.0F;
        hurtbox.active = false;
    }
}

void CombatSystem::on_trigger(const wope::TriggerEvent& event) {
    if (!registry_.valid(event.trigger_entity) || !registry_.valid(event.other_entity)) {
        return;
    }
    if (!registry_.all_of<HeartPickupComponent>(event.trigger_entity) ||
        !registry_.all_of<PlayerControllerComponent, HealthComponent>(event.other_entity)) {
        return;
    }

    auto& health = registry_.get<HealthComponent>(event.other_entity);
    if (health.current >= health.max) {
        return;
    }

    const auto& heart = registry_.get<HeartPickupComponent>(event.trigger_entity);
    health.current = std::min(health.max, health.current + heart.heal_amount);
    registry_.destroy(event.trigger_entity);
}

void CombatSystem::update(entt::registry& registry, wope::f32 dt) {
    auto view = registry.view<DamageFeedbackComponent, wope::components::HurtboxComponent,
                              wope::components::SpriteComponent>();

    for (auto entity : view) {
        auto& dmg = view.get<DamageFeedbackComponent>(entity);
        auto& hurtbox = view.get<wope::components::HurtboxComponent>(entity);
        auto& sprite = view.get<wope::components::SpriteComponent>(entity);

        if (dmg.knockback_timer > 0.0F) {
            dmg.knockback_timer = std::max(0.0F, dmg.knockback_timer - dt);
            if (dmg.knockback_timer <= 0.0F) {
                dmg.knockback_velocity = wope::Vec2{0.0F, 0.0F};
            }
        }

        if (dmg.invuln_timer > 0.0F) {
            dmg.invuln_timer = std::max(0.0F, dmg.invuln_timer - dt);
            dmg.blink_timer += dt;
            if (dmg.blink_timer >= 0.07F) {
                dmg.blink_timer = 0.0F;
                sprite.visible = !sprite.visible;
            }
            if (dmg.invuln_timer <= 0.0F) {
                hurtbox.active = true;
                sprite.visible = true;
            }
        }
    }
}

ScreenCameraSystem::ScreenCameraSystem(const wope::Input& input) : input_(input) {}

void CloudWindSystem::update(entt::registry& registry, wope::f32 dt) {
    const WindComponent* wind = nullptr;
    auto wind_view = registry.view<WindComponent>();
    for (auto wind_entity : wind_view) {
        if (wind == nullptr) {
            wind = &wind_view.get<WindComponent>(wind_entity);
        }
    }

    if (wind != nullptr && wind->speed != 0.0F) {
        const wope::f32 len =
            std::sqrt(wind->direction.x * wind->direction.x + wind->direction.y * wind->direction.y);
        if (len > 0.0001F) {
            const wope::f32 dir_x = wind->direction.x / len;
            const wope::f32 dir_y = wind->direction.y / len;

            auto cloud_view = registry.view<CloudComponent, wope::components::TransformComponent>();
            for (auto entity : cloud_view) {
                const auto& cloud = cloud_view.get<CloudComponent>(entity);
                auto& tf = cloud_view.get<wope::components::TransformComponent>(entity);

                const wope::f32 step = wind->speed * cloud.speed_multiplier * dt;
                tf.position.x += dir_x * step;
                tf.position.y += dir_y * step;

                const wope::RectF& b = cloud.wrap_bounds;
                if (b.w > 0.0F) {
                    tf.position.x = b.x + std::fmod(std::fmod(tf.position.x - b.x, b.w) + b.w, b.w);
                }
                if (b.h > 0.0F) {
                    tf.position.y = b.y + std::fmod(std::fmod(tf.position.y - b.y, b.h) + b.h, b.h);
                }
            }
        }
    }

    const auto cam = wope::components::resolve_primary_camera(registry);
    auto dither_view =
        registry.view<CloudComponent, wope::components::SpriteComponent,
                      wope::components::ZoomVisibilityComponent>();
    for (auto entity : dither_view) {
        const auto& cloud = dither_view.get<CloudComponent>(entity);
        auto& sprite = dither_view.get<wope::components::SpriteComponent>(entity);
        const auto& zoom_vis = dither_view.get<wope::components::ZoomVisibilityComponent>(entity);

        const wope::f32 raw_factor = zoom_vis.visibility_factor(cam.zoom);
        sprite.visible = raw_factor > 0.0F;
        if (raw_factor > 0.0F) {
            const wope::f32 eased = raw_factor * raw_factor * (3.0F - 2.0F * raw_factor);
            const wope::u32 level = std::clamp(
                static_cast<wope::u32>(std::ceil(eased * static_cast<wope::f32>(kCloudDitherLevels))),
                1U, kCloudDitherLevels);
            const wope::u32 row = level - 1U;
            sprite.source_rect = {static_cast<wope::f32>(cloud.variant * kCloudWidth),
                                  static_cast<wope::f32>(row * kCloudHeight),
                                  static_cast<wope::f32>(kCloudWidth),
                                  static_cast<wope::f32>(kCloudHeight)};
        }
    }
}

void ScreenCameraSystem::update(entt::registry& registry, wope::f32 dt) {
    auto cam_view = registry.view<ScreenCameraComponent, wope::components::TransformComponent,
                                  wope::components::CameraComponent>();
    auto player_view = registry.view<PlayerControllerComponent, wope::components::TransformComponent>();

    wope::components::TransformComponent* player_tf = nullptr;
    for (auto player_entity : player_view) {
        if (player_tf == nullptr) {
            player_tf = &player_view.get<wope::components::TransformComponent>(player_entity);
        }
    }

    if (player_tf == nullptr) {
        return;
    }

    auto compute_room_camera_pos = [](const ScreenCameraComponent& sc, wope::f32 zoom,
                                      wope::f32 focus_x, wope::f32 focus_y) -> wope::Vec2 {
        const wope::f32 room_left = static_cast<wope::f32>(sc.screen_x) * sc.screen_width;
        const wope::f32 room_top = static_cast<wope::f32>(sc.screen_y) * sc.screen_height;
        if (zoom <= 1.001F) {
            return wope::Vec2{room_left, room_top};
        }

        const wope::f32 room_right = room_left + sc.screen_width;
        const wope::f32 room_bottom = room_top + sc.screen_height;
        const wope::f32 vis_half_w = (sc.screen_width * 0.5F) / zoom;
        const wope::f32 vis_half_h = (sc.screen_height * 0.5F) / zoom;

        const wope::f32 clamped_cx =
            std::clamp(focus_x, room_left + vis_half_w, room_right - vis_half_w);
        const wope::f32 clamped_cy =
            std::clamp(focus_y, room_top + vis_half_h, room_bottom - vis_half_h);
        return wope::Vec2{
            clamped_cx - sc.screen_width * 0.5F,
            clamped_cy - sc.screen_height * 0.5F,
        };
    };

    for (auto cam_entity : cam_view) {
        auto& sc = cam_view.get<ScreenCameraComponent>(cam_entity);
        auto& cam_tf = cam_view.get<wope::components::TransformComponent>(cam_entity);
        auto& cam = cam_view.get<wope::components::CameraComponent>(cam_entity);

        // Handle zoom controls (+/-, numpad +/-, shoulders, 0/R3 reset, and mouse wheel).
        constexpr wope::f32 kZoomStep = 0.25F;
        if (input_.is_key_pressed(wope::KeyCode::Equals) ||
            input_.is_key_pressed(wope::KeyCode::KpPlus) ||
            input_.is_gamepad_pressed(0U, wope::GamepadButton::RightShoulder)) {
            sc.target_zoom = std::clamp(sc.target_zoom + kZoomStep, cam.min_zoom, cam.max_zoom);
        }
        if (input_.is_key_pressed(wope::KeyCode::Minus) ||
            input_.is_key_pressed(wope::KeyCode::KpMinus) ||
            input_.is_gamepad_pressed(0U, wope::GamepadButton::LeftShoulder)) {
            sc.target_zoom = std::clamp(sc.target_zoom - kZoomStep, cam.min_zoom, cam.max_zoom);
        }
        if (input_.scroll_delta() != 0.0F) {
            sc.scroll_accum += input_.scroll_delta();
            while (std::abs(sc.scroll_accum) >= 1.0F) {
                const wope::f32 step_dir = sc.scroll_accum > 0.0F ? 1.0F : -1.0F;
                sc.scroll_accum -= step_dir;
                const wope::f32 next_zoom =
                    std::clamp(sc.target_zoom + step_dir * kZoomStep, cam.min_zoom, cam.max_zoom);
                if (next_zoom == sc.target_zoom) {
                    sc.scroll_accum = 0.0F;
                    break;
                }
                sc.target_zoom = next_zoom;
            }
        }
        if (input_.is_key_pressed(wope::KeyCode::Num0) ||
            input_.is_gamepad_pressed(0U, wope::GamepadButton::RightStick)) {
            sc.target_zoom = 1.0F;
            sc.scroll_accum = 0.0F;
        }

        // Smoothly interpolate camera zoom toward target_zoom.
        sc.target_zoom = std::clamp(sc.target_zoom, cam.min_zoom, cam.max_zoom);
        const wope::f32 zoom_diff = sc.target_zoom - cam.zoom;
        if (std::abs(zoom_diff) < 0.002F) {
            cam.zoom = sc.target_zoom;
        } else {
            cam.zoom += zoom_diff * std::min(1.0F, dt * 12.0F);
        }

        if (sc.transitioning) {
            // Recompute target_pos against current zoom so zooming mid-pan never snaps at the end.
            sc.target_pos = compute_room_camera_pos(
                sc, cam.zoom, player_tf->position.x + 8.0F, player_tf->position.y + 8.0F);
            sc.transition_timer += dt;
            const wope::f32 t =
                std::clamp(sc.transition_timer / sc.transition_duration, 0.0F, 1.0F);
            const wope::f32 eased = t * t * (3.0F - 2.0F * t);
            cam_tf.position.x = sc.start_pos.x + (sc.target_pos.x - sc.start_pos.x) * eased;
            cam_tf.position.y = sc.start_pos.y + (sc.target_pos.y - sc.start_pos.y) * eased;

            if (t >= 1.0F) {
                cam_tf.position.x = sc.target_pos.x;
                cam_tf.position.y = sc.target_pos.y;
                sc.transitioning = false;
                sc.transition_timer = 0.0F;
            }
            continue;
        }

        const wope::f32 center_x = player_tf->position.x + 8.0F;
        const wope::f32 center_y = player_tf->position.y + 8.0F;
        const wope::f32 room_left = static_cast<wope::f32>(sc.screen_x) * sc.screen_width;
        const wope::f32 room_top = static_cast<wope::f32>(sc.screen_y) * sc.screen_height;
        const wope::f32 room_right = room_left + sc.screen_width;
        const wope::f32 room_bottom = room_top + sc.screen_height;

        wope::i32 next_sx = sc.screen_x;
        wope::i32 next_sy = sc.screen_y;

        if (center_x < room_left && sc.screen_x > 0) {
            --next_sx;
            player_tf->position.x = room_left - 12.0F;
        } else if (center_x >= room_right && sc.screen_x + 1 < sc.screen_cols) {
            ++next_sx;
            player_tf->position.x = room_right + 2.0F;
        } else if (center_y < room_top && sc.screen_y > 0) {
            --next_sy;
            player_tf->position.y = room_top - 12.0F;
        } else if (center_y >= room_bottom && sc.screen_y + 1 < sc.screen_rows) {
            ++next_sy;
            player_tf->position.y = room_bottom + 2.0F;
        }

        if (next_sx != sc.screen_x || next_sy != sc.screen_y) {
            sc.screen_x = next_sx;
            sc.screen_y = next_sy;
            sc.start_pos = wope::Vec2{cam_tf.position.x, cam_tf.position.y};
            sc.target_pos = compute_room_camera_pos(
                sc, cam.zoom, player_tf->position.x + 8.0F, player_tf->position.y + 8.0F);
            sc.transition_timer = 0.0F;
            sc.transitioning = true;
        } else {
            const wope::Vec2 desired = compute_room_camera_pos(sc, cam.zoom, center_x, center_y);
            cam_tf.position.x = desired.x;
            cam_tf.position.y = desired.y;
        }
    }
}

}  // namespace sandbox
