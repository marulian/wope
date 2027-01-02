#include "wope/wope.hpp"
#include "promo_2d_ecs_test.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

namespace {

struct TestEventRecorder {
    std::vector<wope::WallHitEvent> wall_hits{};
    std::vector<wope::HitEvent> hits{};
    std::vector<wope::TriggerEvent> triggers{};

    void on_wall_hit(const wope::WallHitEvent& e) { wall_hits.push_back(e); }
    void on_hit(const wope::HitEvent& e) { hits.push_back(e); }
    void on_trigger(const wope::TriggerEvent& e) { triggers.push_back(e); }
};

class DeterministicArenaSim final : public wope::net::ISimulation {
public:
    DeterministicArenaSim() : rng_(0xCAFEBABE12345678ULL) {
        for (wope::u32 i = 0U; i < wope::net::kDefaultMaxPlayers; ++i) {
            const auto e = world_.create_entity();
            players_[i] = e;
            world_.registry().emplace<wope::components::TransformComponent>(
                e, wope::components::TransformComponent{
                       .position = {static_cast<wope::f32>(i * 32U), 16.0F, 0.0F}});
            world_.registry().emplace<wope::components::VelocityComponent>(e);
        }
    }

    void advance_tick([[maybe_unused]] wope::u32 tick,
                      std::span<const wope::PlayerInputFrame> inputs) override {
        constexpr wope::f32 kDt = 1.0F / 60.0F;
        auto& reg = world_.registry();
        for (wope::u32 i = 0U; i < wope::net::kDefaultMaxPlayers; ++i) {
            const wope::PlayerInputFrame in =
                i < inputs.size() ? inputs[i] : wope::PlayerInputFrame{};
            auto& tf = reg.get<wope::components::TransformComponent>(players_[i]);
            auto& vel = reg.get<wope::components::VelocityComponent>(players_[i]);
            const wope::Vec2 move = in.move_vec();
            vel.velocity = wope::Vec2{move.x * 60.0F, move.y * 60.0F};
            tf.position.x += vel.velocity.x * kDt;
            tf.position.y += vel.velocity.y * kDt;
            if (in.has_button(1U)) {
                score_[i] += 10U + rng_.next_range(5U);
            }
        }
    }

    void save_state(wope::net::ByteWriter& writer) const override {
        writer.write_rng(rng_);
        const auto& reg = world_.registry();
        for (wope::u32 i = 0U; i < wope::net::kDefaultMaxPlayers; ++i) {
            const auto& tf = reg.get<wope::components::TransformComponent>(players_[i]);
            const auto& vel = reg.get<wope::components::VelocityComponent>(players_[i]);
            writer.write_vec3(tf.position);
            writer.write_vec2(vel.velocity);
            writer.write_u32(score_[i]);
        }
    }

    bool load_state(wope::net::ByteReader& reader) override {
        reader.read_rng(rng_);
        auto& reg = world_.registry();
        for (wope::u32 i = 0U; i < wope::net::kDefaultMaxPlayers; ++i) {
            auto& tf = reg.get<wope::components::TransformComponent>(players_[i]);
            auto& vel = reg.get<wope::components::VelocityComponent>(players_[i]);
            tf.position = reader.read_vec3();
            vel.velocity = reader.read_vec2();
            score_[i] = reader.read_u32();
        }
        return reader.ok();
    }

private:
    wope::ecs::World world_{};
    std::array<wope::ecs::Entity, wope::net::kDefaultMaxPlayers> players_{};
    std::array<wope::u32, wope::net::kDefaultMaxPlayers> score_{};
    wope::DeterministicRng rng_{};
};

}  // namespace

int main() {
    // 1. Entity creation & destruction
    wope::ecs::World world{};
    const auto entity = world.create_entity();
    world.registry().emplace<wope::components::TagComponent>(entity, "SmokeTestEntity");
    if (!world.registry().valid(entity)) {
        return 1;
    }
    world.destroy_entity(entity);
    if (world.registry().valid(entity)) {
        return 2;
    }

    // 2. World phase scheduler + SpriteAnimationSystem across 4-direction rows
    world.add_system<wope::systems::SpriteAnimationSystem>(wope::ecs::SystemPhase::Update);
    const auto actor = world.create_entity();
    world.registry().emplace<wope::components::SpriteComponent>(actor);
    world.registry().emplace<wope::components::SpriteAnimationComponent>(
        actor, wope::components::SpriteAnimationComponent{
                   .current_frame = 0U,
                   .frame_count = 2U,
                   .frame_duration = 0.1F,
                   .timer = 0.0F,
                   .playing = true,
                   .loop = true,
                   .frame_width = 16,
                   .frame_height = 16,
                   .row = 2,
               });

    world.run_phase(wope::ecs::SystemPhase::Update, 0.12F);
    const auto& sprite = world.registry().get<wope::components::SpriteComponent>(actor);
    if (sprite.source_rect.x != 16.0F || sprite.source_rect.y != 32.0F) {
        return 3;
    }

    // 3. Tilemap solid-tile & bounds checks
    wope::components::TilemapComponent map{};
    map.width = 2U;
    map.height = 2U;
    map.tile_size = 16U;
    map.tiles = {0U, 1U, 0U, 1U};
    map.solid_tiles = {0U, 1U};
    if (map.is_tile_solid(0, 0) || !map.is_tile_solid(1, 0) || !map.is_tile_solid(-1, 0) ||
        !map.is_tile_solid(2, 0)) {
        return 4;
    }

    // 4. CollisionSystem: wall collision, distinct hurtbox vs wall collider, owner exclusion, triggers
    wope::ecs::World col_world{};
    auto& reg = col_world.registry();
    wope::EventBus events{};
    TestEventRecorder recorder{};

    events.dispatcher().sink<wope::WallHitEvent>().connect<&TestEventRecorder::on_wall_hit>(
        &recorder);
    events.dispatcher().sink<wope::HitEvent>().connect<&TestEventRecorder::on_hit>(&recorder);
    events.dispatcher().sink<wope::TriggerEvent>().connect<&TestEventRecorder::on_trigger>(
        &recorder);

    col_world.add_system<wope::systems::CollisionSystem>(wope::ecs::SystemPhase::Update, events);

    const auto map_ent = col_world.create_entity();
    reg.emplace<wope::components::TransformComponent>(map_ent);
    reg.emplace<wope::components::TilemapComponent>(map_ent, map);

    // Player at (4, 0): WallCollider covers x=[4..14], y=[10..15] (feet),
    // Hurtbox covers x=[6..12], y=[2..8] (upper torso).
    const auto player = col_world.create_entity();
    reg.emplace<wope::components::TransformComponent>(
        player, wope::components::TransformComponent{.position = {4.0F, 0.0F, 0.0F}});
    reg.emplace<wope::components::VelocityComponent>(
        player, wope::components::VelocityComponent{.velocity = {64.0F, 0.0F}});
    reg.emplace<wope::components::WallColliderComponent>(
        player, wope::components::WallColliderComponent{
                    .bounds = {.offset = {0.0F, 10.0F}, .size = {10.0F, 5.0F}},
                    .corner_nudge = false,
                    .active = true,
                });
    reg.emplace<wope::components::HurtboxComponent>(
        player, wope::components::HurtboxComponent{
                    .bounds = {.offset = {2.0F, 2.0F}, .size = {6.0F, 6.0F}},
                    .layer = wope::collision_layer::kPlayer,
                    .mask = wope::collision_layer::kHazard | wope::collision_layer::kEnemyAttack,
                    .active = true,
                });

    // Hazard overlapping feet (WallCollider) ONLY, NOT torso (Hurtbox): should NOT trigger HitEvent.
    const auto feet_only_hazard = col_world.create_entity();
    reg.emplace<wope::components::TransformComponent>(
        feet_only_hazard, wope::components::TransformComponent{.position = {4.0F, 10.0F, 0.0F}});
    reg.emplace<wope::components::HitboxComponent>(
        feet_only_hazard, wope::components::HitboxComponent{
                              .bounds = {.offset = {0.0F, 0.0F}, .size = {8.0F, 5.0F}},
                              .layer = wope::collision_layer::kHazard,
                              .mask = wope::collision_layer::kPlayer,
                              .damage = 1,
                              .knockback = 100.0F,
                              .owner = feet_only_hazard,
                              .active = true,
                          });

    // Self-owned hitbox overlapping player's own hurtbox: should NOT self-hit.
    const auto own_sword = col_world.create_entity();
    reg.emplace<wope::components::TransformComponent>(
        own_sword, wope::components::TransformComponent{.position = {6.0F, 2.0F, 0.0F}});
    reg.emplace<wope::components::HitboxComponent>(
        own_sword, wope::components::HitboxComponent{
                       .bounds = {.offset = {0.0F, 0.0F}, .size = {6.0F, 6.0F}},
                       .layer = wope::collision_layer::kHazard,
                       .mask = wope::collision_layer::kPlayer,
                       .damage = 1,
                       .knockback = 100.0F,
                       .owner = player,
                       .active = true,
                   });

    // Step 0.1s -> dx = +6.4 px would cross x=16 solid tile (1,0), so wall collision blocks X.
    col_world.run_phase(wope::ecs::SystemPhase::Update, 0.1F);
    if (recorder.wall_hits.size() != 1U || !recorder.wall_hits[0].hit_x ||
        recorder.wall_hits[0].hit_y) {
        return 5;
    }
    if (std::abs(reg.get<wope::components::TransformComponent>(player).position.x - 4.0F) > 0.001F) {
        return 6;
    }
    if (!recorder.hits.empty()) {
        return 7;
    }

    // Now add an enemy attack overlapping player's Hurtbox (torso) + a Trigger pickup.
    const auto enemy_attack = col_world.create_entity();
    reg.emplace<wope::components::TransformComponent>(
        enemy_attack, wope::components::TransformComponent{.position = {6.0F, 2.0F, 0.0F}});
    reg.emplace<wope::components::HitboxComponent>(
        enemy_attack, wope::components::HitboxComponent{
                          .bounds = {.offset = {0.0F, 0.0F}, .size = {6.0F, 6.0F}},
                          .layer = wope::collision_layer::kEnemyAttack,
                          .mask = wope::collision_layer::kPlayer,
                          .damage = 2,
                          .knockback = 90.0F,
                          .owner = enemy_attack,
                          .active = true,
                      });

    const auto pickup = col_world.create_entity();
    reg.emplace<wope::components::TransformComponent>(
        pickup, wope::components::TransformComponent{.position = {6.0F, 2.0F, 0.0F}});
    reg.emplace<wope::components::TriggerColliderComponent>(
        pickup, wope::components::TriggerColliderComponent{
                    .bounds = {.offset = {0.0F, 0.0F}, .size = {6.0F, 6.0F}},
                    .layer = wope::collision_layer::kTrigger,
                    .mask = wope::collision_layer::kPlayer,
                    .active = true,
                });

    reg.get<wope::components::VelocityComponent>(player).velocity = wope::Vec2{0.0F, 0.0F};
    col_world.run_phase(wope::ecs::SystemPhase::Update, 0.016F);
    if (recorder.hits.size() != 1U || recorder.hits[0].hurtbox_entity != player ||
        recorder.hits[0].damage != 2 || recorder.triggers.size() != 1U ||
        recorder.triggers[0].trigger_entity != pickup) {
        return 8;
    }

    // Deactivating hurtbox (e.g. invulnerability frames) suppresses HitEvent.
    reg.get<wope::components::HurtboxComponent>(player).active = false;
    recorder.hits.clear();
    col_world.run_phase(wope::ecs::SystemPhase::Update, 0.016F);
    if (!recorder.hits.empty()) {
        return 9;
    }

    events.dispatcher().sink<wope::WallHitEvent>().disconnect(&recorder);
    events.dispatcher().sink<wope::HitEvent>().disconnect(&recorder);
    events.dispatcher().sink<wope::TriggerEvent>().disconnect(&recorder);

    // 5. Cutout-only transparency enforcement (no semi-transparent alpha blending)
    const std::vector<wope::u8> sample_rgba = {
        10, 20, 30, 0,    // transparent -> {0,0,0,0}
        40, 50, 60, 1,    // below 128   -> {0,0,0,0}
        70, 80, 90, 127,  // below 128   -> {0,0,0,0}
        11, 22, 33, 128,  // >= 128      -> {11,22,33,255}
        44, 55, 66, 200,  // >= 128      -> {44,55,66,255}
        77, 88, 99, 255,  // opaque      -> {77,88,99,255}
    };

    const auto cutout =
        wope::sanitize_texture_alpha_rgba(6U, 1U, sample_rgba.data(), wope::TextureAlphaMode::Cutout);
    if (cutout.size() != 24U) {
        return 10;
    }
    for (wope::usize p = 0U; p < 3U; ++p) {
        const wope::usize base = p * 4U;
        if (cutout[base] != 0U || cutout[base + 1U] != 0U || cutout[base + 2U] != 0U ||
            cutout[base + 3U] != 0U) {
            return 11;
        }
    }
    if (cutout[12] != 11U || cutout[15] != 255U || cutout[16] != 44U || cutout[19] != 255U ||
        cutout[20] != 77U || cutout[23] != 255U) {
        return 12;
    }

    const auto opaque =
        wope::sanitize_texture_alpha_rgba(6U, 1U, sample_rgba.data(), wope::TextureAlphaMode::Opaque);
    for (wope::usize p = 0U; p < 6U; ++p) {
        if (opaque[p * 4U + 3U] != 255U) {
            return 13;
        }
    }

    // 6. Unified 1:1 pixel-grid world canvas frame & letterbox presentation math
    const wope::Vec2 cam_pos{0.0F, 0.0F};
    const wope::Vec2 viewport{160.0F, 128.0F};

    // 1.0x zoom: origin = (0, 0), full 160x128 src
    const auto f1 = wope::components::compute_world_canvas_frame(cam_pos, viewport, 1.0F);
    if (f1.world_origin.x != 0.0F || f1.world_origin.y != 0.0F || f1.canvas_src.x != 0.0F ||
        f1.canvas_src.y != 0.0F || f1.canvas_src.w != 160.0F || f1.canvas_src.h != 128.0F) {
        return 14;
    }

    // 2.0x zoom: centered on (80, 64) -> visible 80x64 starting at (40, 32)
    const auto f2 = wope::components::compute_world_canvas_frame(cam_pos, viewport, 2.0F);
    if (f2.world_origin.x != 40.0F || f2.world_origin.y != 32.0F || f2.canvas_src.x != 0.0F ||
        f2.canvas_src.y != 0.0F || f2.canvas_src.w != 80.0F || f2.canvas_src.h != 64.0F) {
        return 15;
    }

    // 0.5x zoom: visible 320x256 starting at (-80, -64), fits within 322x258 world canvas
    const auto f_half = wope::components::compute_world_canvas_frame(cam_pos, viewport, 0.5F);
    if (f_half.world_origin.x != -80.0F || f_half.world_origin.y != -64.0F ||
        f_half.canvas_src.x != 0.0F || f_half.canvas_src.y != 0.0F ||
        (f_half.canvas_src.x + f_half.canvas_src.w) > 322.0F ||
        (f_half.canvas_src.y + f_half.canvas_src.h) > 258.0F) {
        return 16;
    }

    // Fractional zoom (1.3x) on panned camera: origin is integer floor, frac in [0, 1)
    const auto f_frac = wope::components::compute_world_canvas_frame(
        wope::Vec2{160.0F, 128.0F}, viewport, 1.3F);
    if (std::floor(f_frac.world_origin.x) != f_frac.world_origin.x ||
        std::floor(f_frac.world_origin.y) != f_frac.world_origin.y ||
        f_frac.canvas_src.x < 0.0F || f_frac.canvas_src.x >= 1.0F ||
        f_frac.canvas_src.y < 0.0F || f_frac.canvas_src.y >= 1.0F) {
        return 17;
    }

    // Tiles and sprites at the same world coords snap to identical 1:1 integer canvas grid coords
    const wope::Vec2 tile_grid =
        wope::components::snap_to_canvas_grid({112.0F, 64.0F}, f_frac.world_origin);
    const wope::Vec2 sprite_grid =
        wope::components::snap_to_canvas_grid({112.0F, 64.0F}, f_frac.world_origin);
    if (tile_grid.x != sprite_grid.x || tile_grid.y != sprite_grid.y ||
        std::floor(tile_grid.x) != tile_grid.x || std::floor(tile_grid.y) != tile_grid.y) {
        return 18;
    }

    // Letterboxed frame helper on 800x720 (exact 5x) and 1280x720 (widescreen pillarbox)
    const wope::RectF lb_exact =
        wope::compute_letterboxed_frame({800.0F, 720.0F}, {160.0F, 144.0F}, false);
    if (lb_exact.x != 0.0F || lb_exact.y != 0.0F || lb_exact.w != 800.0F ||
        lb_exact.h != 720.0F) {
        return 19;
    }
    const wope::RectF lb_wide =
        wope::compute_letterboxed_frame({1280.0F, 720.0F}, {160.0F, 144.0F}, false);
    if (lb_wide.x != 240.0F || lb_wide.y != 0.0F || lb_wide.w != 800.0F ||
        lb_wide.h != 720.0F) {
        return 20;
    }

    // resolve_primary_camera clamps out-of-range zoom values
    wope::ecs::World cam_world{};
    const auto cam_ent = cam_world.create_entity();
    cam_world.registry().emplace<wope::components::TransformComponent>(
        cam_ent, wope::components::TransformComponent{.position = {160.0F, 128.0F, 0.0F}});
    cam_world.registry().emplace<wope::components::CameraComponent>(
        cam_ent, wope::components::CameraComponent{
                     .zoom = 9.0F,
                     .min_zoom = 0.5F,
                     .max_zoom = 3.0F,
                     .is_primary = true,
                 });
    const auto resolved_cam = wope::components::resolve_primary_camera(cam_world.registry());
    if (resolved_cam.position.x != 160.0F || resolved_cam.position.y != 128.0F ||
        resolved_cam.zoom != 3.0F) {
        return 21;
    }

    // 7. Input scroll delta accumulation and per-frame begin_frame() reset
    wope::Input test_input{};
    test_input.add_scroll_delta(0.5F);
    test_input.add_scroll_delta(0.75F);
    if (std::abs(test_input.scroll_delta() - 1.25F) > 0.001F) {
        return 22;
    }
    test_input.begin_frame();
    if (test_input.scroll_delta() != 0.0F) {
        return 23;
    }

    // 8. Zoom-gated visibility with fade_margin (cloud layer) and 0.25x zoom fit
    const wope::components::ZoomVisibilityComponent cloud_vis{
        .min_zoom = 0.0F, .max_zoom = 0.50F, .fade_margin = 0.20F};
    if (!cloud_vis.is_visible_at(0.25F) || !cloud_vis.is_visible_at(0.50F) ||
        !cloud_vis.is_visible_at(0.60F) || cloud_vis.is_visible_at(0.75F) ||
        cloud_vis.is_visible_at(1.0F)) {
        return 24;
    }
    if (cloud_vis.visibility_factor(0.25F) != 1.0F || cloud_vis.visibility_factor(0.50F) != 1.0F ||
        std::abs(cloud_vis.visibility_factor(0.60F) - 0.50F) > 0.001F ||
        cloud_vis.visibility_factor(0.75F) != 0.0F || cloud_vis.visibility_factor(1.0F) != 0.0F) {
        return 26;
    }
    const auto f_far = wope::components::compute_world_canvas_frame(cam_pos, viewport, 0.25F);
    if ((f_far.canvas_src.x + f_far.canvas_src.w) > 642.0F ||
        (f_far.canvas_src.y + f_far.canvas_src.h) > 514.0F) {
        return 25;
    }

    // 9. Multi-tile (2x2 = 32x32) enemy wall collision
    wope::ecs::World big_world{};
    wope::EventBus big_events{};
    TestEventRecorder big_recorder{};
    big_events.dispatcher().sink<wope::WallHitEvent>().connect<&TestEventRecorder::on_wall_hit>(
        big_recorder);
    big_world.add_system<wope::systems::CollisionSystem>(wope::ecs::SystemPhase::Update,
                                                         big_events);

    const auto big_map = big_world.create_entity();
    big_world.registry().emplace<wope::components::TransformComponent>(big_map);
    big_world.registry().emplace<wope::components::TilemapComponent>(
        big_map, wope::components::TilemapComponent{
                     .width = 4U,
                     .height = 3U,
                     .tile_size = 16U,
                     .tiles =
                         {
                             0, 0, 0, 1,
                             0, 0, 0, 1,
                             0, 0, 0, 1,
                         },
                     .solid_tiles = {0U, 1U},
                 });

    const auto big_enemy = big_world.create_entity();
    big_world.registry().emplace<wope::components::TransformComponent>(
        big_enemy, wope::components::TransformComponent{.position = {0.0F, 0.0F, 0.0F}});
    big_world.registry().emplace<wope::components::VelocityComponent>(
        big_enemy, wope::components::VelocityComponent{.velocity = {16.0F, 0.0F}});
    big_world.registry().emplace<wope::components::WallColliderComponent>(
        big_enemy, wope::components::WallColliderComponent{
                       .bounds = {.offset = {4.0F, 14.0F}, .size = {24.0F, 15.0F}},
                       .corner_nudge = false,
                       .active = true,
                   });

    big_world.run_phase(wope::ecs::SystemPhase::Update, 0.5F);
    big_events.flush();
    const auto& big_tf = big_world.registry().get<wope::components::TransformComponent>(big_enemy);
    if (std::abs(big_tf.position.x - 8.0F) > 0.001F || !big_recorder.wall_hits.empty()) {
        return 27;
    }

    big_world.run_phase(wope::ecs::SystemPhase::Update, 1.0F);
    big_events.flush();
    if (std::abs(big_tf.position.x - 8.0F) > 0.001F || big_recorder.wall_hits.size() != 1U ||
        !big_recorder.wall_hits[0].hit_x) {
        return 28;
    }

    // 10. 4-slot Gamepad Input, radial deadzones, PlayerInputFrame, and InputActionMap
    wope::Input pad_input{};
    pad_input.set_gamepad_connected(0U, true);
    pad_input.set_gamepad_connected(2U, true);
    if (pad_input.connected_gamepad_count() != 2U || !pad_input.is_gamepad_connected(0U) ||
        pad_input.is_gamepad_connected(1U)) {
        return 29;
    }

    pad_input.set_gamepad_button(0U, wope::GamepadButton::South, true);
    if (!pad_input.is_gamepad_down(0U, wope::GamepadButton::South) ||
        !pad_input.is_gamepad_pressed(0U, wope::GamepadButton::South)) {
        return 30;
    }
    pad_input.begin_frame();
    if (!pad_input.is_gamepad_down(0U, wope::GamepadButton::South) ||
        pad_input.is_gamepad_pressed(0U, wope::GamepadButton::South)) {
        return 31;
    }
    pad_input.set_gamepad_button(0U, wope::GamepadButton::South, false);
    if (!pad_input.is_gamepad_released(0U, wope::GamepadButton::South)) {
        return 32;
    }

    // Radial deadzone check: inside deadzone -> 0, outside deadzone -> rescaled, clamped to 1.0
    pad_input.set_gamepad_axis(0U, wope::GamepadAxis::LeftX, 0.10F);
    pad_input.set_gamepad_axis(0U, wope::GamepadAxis::LeftY, 0.05F);
    const auto stick_inside = pad_input.gamepad_left_stick(0U, 0.20F);
    if (stick_inside.x != 0.0F || stick_inside.y != 0.0F) {
        return 33;
    }

    pad_input.set_gamepad_axis(0U, wope::GamepadAxis::LeftX, 0.60F);
    pad_input.set_gamepad_axis(0U, wope::GamepadAxis::LeftY, 0.0F);
    const auto stick_mid = pad_input.gamepad_left_stick(0U, 0.20F);
    if (std::abs(stick_mid.x - 0.50F) > 0.001F || std::abs(stick_mid.y) > 0.001F) {
        return 34;
    }

    wope::InputActionMap action_map{};
    constexpr wope::u16 kActionFire = 1U << 0U;
    action_map.bind_action(wope::ActionBinding{
        .button_mask = kActionFire,
        .primary_key = wope::KeyCode::Space,
        .primary_gamepad = wope::GamepadButton::South,
    });
    pad_input.set_gamepad_button(0U, wope::GamepadButton::South, true);
    const wope::PlayerInputFrame sampled = action_map.sample(pad_input, 0U, false);
    if (!sampled.has_button(kActionFire) || std::abs(sampled.move_vec().x - 0.50F) > 0.02F) {
        return 35;
    }

    pad_input.set_gamepad_connected(0U, false);
    if (pad_input.is_gamepad_down(0U, wope::GamepadButton::South) ||
        pad_input.connected_gamepad_count() != 1U) {
        return 36;
    }

    // 11. DeterministicRng, ByteWriter/ByteReader (-0.0F normalization), and SnapshotBuffer
    wope::DeterministicRng rng_a(42ULL);
    wope::DeterministicRng rng_b(42ULL);
    for (int i = 0; i < 8; ++i) {
        if (rng_a.next_u32() != rng_b.next_u32() || rng_a.next_range(7U) != rng_b.next_range(7U) ||
            rng_a.next_range(7U) >= 7U || rng_b.next_range(7U) >= 7U) {
            return 37;
        }
    }

    std::vector<wope::u8> buf_pos{};
    std::vector<wope::u8> buf_neg{};
    wope::net::ByteWriter w_pos(buf_pos);
    wope::net::ByteWriter w_neg(buf_neg);
    w_pos.write_f32(+0.0F);
    w_neg.write_f32(-0.0F);
    if (wope::net::fnv1a_64(buf_pos) != wope::net::fnv1a_64(buf_neg)) {
        return 38;
    }

    wope::net::ByteReader bad_reader(buf_pos);
    (void)bad_reader.read_u32();
    (void)bad_reader.read_u8();  // Out of bounds
    if (bad_reader.ok()) {
        return 39;
    }

    // 4-player ECS SnapshotBuffer save / rollback / resimulation determinism
    DeterministicArenaSim sim{};
    wope::net::SnapshotBuffer snapshots(16U);
    std::array<std::array<wope::PlayerInputFrame, 4>, 60> tape{};
    for (wope::u32 t = 0U; t < 60U; ++t) {
        for (wope::u32 p = 0U; p < 4U; ++p) {
            tape[t][p] = wope::PlayerInputFrame{
                .buttons = static_cast<wope::u16>((t + p) % 5U == 0U ? 1U : 0U),
                .move_x = static_cast<wope::i8>((p % 2U == 0U) ? 80 : -60),
                .move_y = static_cast<wope::i8>((t % 3U == 0U) ? 40 : -20),
            };
        }
        (void)snapshots.save(t, sim);
        sim.advance_tick(t, tape[t]);
    }
    const wope::u64 hash_at_60 = wope::net::compute_simulation_hash(sim);
    if (snapshots.has_tick(0U) || !snapshots.has_tick(52U)) {
        return 40;
    }

    if (!snapshots.load(52U, sim)) {
        return 41;
    }
    for (wope::u32 t = 52U; t < 60U; ++t) {
        sim.advance_tick(t, tape[t]);
    }
    if (wope::net::compute_simulation_hash(sim) != hash_at_60) {
        return 42;
    }

    if (!snapshots.load(52U, sim)) {
        return 43;
    }
    tape[53][1].buttons ^= 1U;
    for (wope::u32 t = 52U; t < 60U; ++t) {
        sim.advance_tick(t, tape[t]);
    }
    if (wope::net::compute_simulation_hash(sim) == hash_at_60) {
        return 44;
    }

    // 12. Wire protocol round-trip & 4-player 600-tick RollbackSession under 120ms RTT + 10% loss
    {
        wope::net::InputBundlePacket pkt{};
        pkt.player_index = 2U;
        pkt.newest_tick = 123U;
        pkt.ack_tick = 115U;
        pkt.frame_advantage_hint = -1;
        pkt.count = 3U;
        pkt.frames[0] = {.buttons = 3U, .move_x = 127, .move_y = -64};
        pkt.frames[1] = {.buttons = 1U, .move_x = 0, .move_y = 100};
        pkt.frames[2] = {.buttons = 0U, .move_x = -127, .move_y = 0};

        std::vector<wope::u8> wire{};
        wope::net::encode_input_bundle(pkt, wire);
        wope::net::InputBundlePacket decoded{};
        if (!wope::net::decode_input_bundle(wire, decoded) || decoded.player_index != 2U ||
            decoded.newest_tick != 123U || decoded.count != 3U ||
            !(decoded.frames[0] == pkt.frames[0]) || !(decoded.frames[2] == pkt.frames[2])) {
            return 45;
        }
        wire.pop_back();
        if (wope::net::decode_input_bundle(wire, decoded)) {
            return 46;
        }

        wope::net::PeerDisconnectPacket pd_pkt{
            .player_slot = 2U, .disconnect_tick = 219U, .ack_mask = 0x05U};
        wope::net::encode_peer_disconnect(pd_pkt, wire);
        wope::net::PeerDisconnectPacket pd_dec{};
        if (!wope::net::decode_peer_disconnect(wire, pd_dec) || pd_dec.player_slot != 2U ||
            pd_dec.disconnect_tick != 219U || pd_dec.ack_mask != 0x05U) {
            return 46;
        }
        wire.pop_back();
        if (wope::net::decode_peer_disconnect(wire, pd_dec)) {
            return 46;
        }

        constexpr wope::u32 kTotalTicks = 600U;
        constexpr wope::u32 kInputDelay = 2U;
        wope::net::LoopbackNetwork net(wope::net::SimulatedLinkConfig{
            .base_latency_ms = 60U,
            .jitter_ms = 15U,
            .packet_loss_rate = 0.10F,
            .rng_seed = 0x1337C0DEULL,
        });

        std::array<DeterministicArenaSim, 4> peer_sims{};
        std::array<wope::net::LoopbackTransport, 4> transports{{
            {net, 0U},
            {net, 1U},
            {net, 2U},
            {net, 3U},
        }};

        wope::net::RollbackConfig base_cfg{};
        base_cfg.player_count = 4U;
        base_cfg.player_peers = {0U, 1U, 2U, 3U, 0U, 0U, 0U, 0U};
        base_cfg.input_delay = kInputDelay;
        base_cfg.max_rollback_frames = 12U;
        base_cfg.checksum_interval = 30U;

        std::array<wope::net::RollbackConfig, 4> cfgs{base_cfg, base_cfg, base_cfg, base_cfg};
        for (wope::u32 p = 0U; p < 4U; ++p) {
            cfgs[p].local_player_index = p;
        }
        std::array<wope::net::RollbackSession, 4> sessions{{
            {peer_sims[0], transports[0], cfgs[0]},
            {peer_sims[1], transports[1], cfgs[1]},
            {peer_sims[2], transports[2], cfgs[2]},
            {peer_sims[3], transports[3], cfgs[3]},
        }};

        std::vector<std::array<wope::PlayerInputFrame, 4>> full_tape(kTotalTicks);
        wope::DeterministicRng tape_rng(0xABCDEF0123456789ULL);
        for (wope::u32 t = 0U; t < kTotalTicks; ++t) {
            for (wope::u32 p = 0U; p < 4U; ++p) {
                full_tape[t][p] = wope::PlayerInputFrame{
                    .buttons = static_cast<wope::u16>(tape_rng.next_range(4U) == 0U ? 1U : 0U),
                    .move_x = static_cast<wope::i8>(
                        static_cast<wope::i32>(tape_rng.next_range(255U)) - 127),
                    .move_y = static_cast<wope::i8>(
                        static_cast<wope::i32>(tape_rng.next_range(255U)) - 127),
                };
            }
        }

        for (wope::u32 step = 0U; step < 2000U; ++step) {
            bool all_done = true;
            for (wope::u32 p = 0U; p < 4U; ++p) {
                const wope::u32 tick = sessions[p].stats().current_tick;
                if (tick < kTotalTicks) {
                    all_done = false;
                    (void)sessions[p].advance_frame(full_tape[tick][p]);
                } else {
                    sessions[p].poll_network();
                }
            }
            if (all_done) {
                break;
            }
            net.advance_time_ms((step % 3U == 0U) ? 16U : 17U);
        }

        // Flush remaining in-flight packets & checksums.
        for (wope::u32 flush = 0U; flush < 30U; ++flush) {
            net.advance_time_ms(16U);
            for (wope::u32 p = 0U; p < 4U; ++p) {
                sessions[p].poll_network();
            }
        }

        DeterministicArenaSim ref_sim{};
        for (wope::u32 t = 0U; t < kTotalTicks; ++t) {
            std::array<wope::PlayerInputFrame, 4> ref_in{};
            if (t >= kInputDelay) {
                ref_in = full_tape[t - kInputDelay];
            }
            ref_sim.advance_tick(t, ref_in);
        }
        const wope::u64 ref_hash = wope::net::compute_simulation_hash(ref_sim);

        wope::u32 total_rollbacks = 0U;
        for (wope::u32 p = 0U; p < 4U; ++p) {
            const auto& st = sessions[p].stats();
            if (st.current_tick != kTotalTicks || st.confirmed_tick != kTotalTicks) {
                return 47;
            }
            if (st.desync_count != 0U) {
                return 48;
            }
            if (wope::net::compute_simulation_hash(peer_sims[p]) != ref_hash) {
                return 49;
            }
            total_rollbacks += st.rollback_count;
        }
        if (total_rollbacks == 0U) {
            return 50;
        }
    }

    // 13. Phase 4: 4-player SessionManager Lobby -> StartMatch -> RollbackSession + Native UDP
    {
        wope::net::LoopbackNetwork lobby_net(wope::net::SimulatedLinkConfig{
            .base_latency_ms = 20U,
            .jitter_ms = 5U,
            .packet_loss_rate = 0.0F,
            .rng_seed = 0x55555555ULL,
        });

        wope::net::LoopbackTransport lt0(lobby_net, 0U);
        wope::net::LoopbackTransport lt1(lobby_net, 1U);
        wope::net::LoopbackTransport lt2(lobby_net, 2U);
        wope::net::LoopbackTransport lt3(lobby_net, 3U);
        wope::net::LoopbackTransport lt4(lobby_net, 4U);

        wope::net::SessionConfig scfg{};
        scfg.max_players = 4U;
        scfg.input_delay = 2U;
        scfg.max_rollback_frames = 12U;
        scfg.checksum_interval = 30U;

        wope::net::SessionManager sm0(lt0, scfg);
        wope::net::SessionManager sm1(lt1, scfg);
        wope::net::SessionManager sm2(lt2, scfg);
        wope::net::SessionManager sm3(lt3, scfg);
        wope::net::SessionManager sm4(lt4, scfg);

        (void)sm0.create_room("wope");
        (void)sm4.join_room(0U, "NOPE");  // wrong room code
        for (int i = 0; i < 10; ++i) {
            lobby_net.advance_time_ms(16U);
            sm0.update(0.016F);
            sm4.update(0.016F);
        }
        if (sm4.state() != wope::net::SessionState::Disconnected ||
            sm4.last_reject_reason() != wope::net::JoinRejectReason::WrongCode) {
            return 51;
        }

        (void)sm1.join_room(0U, "WOPE");
        (void)sm2.join_room(0U, "WOPE");
        (void)sm3.join_room(0U, "WOPE");
        for (int i = 0; i < 12; ++i) {
            lobby_net.advance_time_ms(16U);
            sm0.update(0.016F);
            sm1.update(0.016F);
            sm2.update(0.016F);
            sm3.update(0.016F);
        }
        if (sm0.occupied_count() != 4U || sm1.state() != wope::net::SessionState::Lobby ||
            sm2.state() != wope::net::SessionState::Lobby ||
            sm3.state() != wope::net::SessionState::Lobby) {
            return 52;
        }

        (void)sm4.join_room(0U, "WOPE");  // room full
        for (int i = 0; i < 10; ++i) {
            lobby_net.advance_time_ms(16U);
            sm0.update(0.016F);
            sm4.update(0.016F);
        }
        if (sm4.state() != wope::net::SessionState::Disconnected ||
            sm4.last_reject_reason() != wope::net::JoinRejectReason::RoomFull) {
            return 53;
        }

        sm0.set_local_ready(true);
        sm1.set_local_ready(true);
        sm2.set_local_ready(true);
        sm3.set_local_ready(true);
        for (int i = 0; i < 10; ++i) {
            lobby_net.advance_time_ms(16U);
            sm0.update(0.016F);
            sm1.update(0.016F);
            sm2.update(0.016F);
            sm3.update(0.016F);
        }
        if (!sm0.all_ready() || !sm0.start_match(0x424242ULL)) {
            return 54;
        }
        for (int i = 0; i < 10; ++i) {
            lobby_net.advance_time_ms(16U);
            sm1.update(0.016F);
            sm2.update(0.016F);
            sm3.update(0.016F);
        }
        if (sm1.state() != wope::net::SessionState::InGame ||
            sm2.state() != wope::net::SessionState::InGame ||
            sm3.state() != wope::net::SessionState::InGame || sm1.match_seed() != 0x424242ULL) {
            return 55;
        }

        std::array<DeterministicArenaSim, 4> handoff_sims{};
        std::array<wope::net::RollbackSession, 4> handoff_sessions{{
            {handoff_sims[0], lt0, sm0.build_rollback_config()},
            {handoff_sims[1], lt1, sm1.build_rollback_config()},
            {handoff_sims[2], lt2, sm2.build_rollback_config()},
            {handoff_sims[3], lt3, sm3.build_rollback_config()},
        }};
        for (wope::u32 step = 0U; step < 120U; ++step) {
            for (wope::u32 p = 0U; p < 4U; ++p) {
                if (handoff_sessions[p].stats().current_tick < 60U) {
                    const wope::PlayerInputFrame in{
                        .buttons = static_cast<wope::u16>((step + p) % 3U == 0U ? 1U : 0U),
                        .move_x = 64,
                        .move_y = -32,
                    };
                    (void)handoff_sessions[p].advance_frame(in);
                } else {
                    handoff_sessions[p].poll_network();
                }
            }
            lobby_net.advance_time_ms(16U);
        }
        for (wope::u32 f = 0U; f < 10U; ++f) {
            lobby_net.advance_time_ms(16U);
            for (wope::u32 p = 0U; p < 4U; ++p) {
                handoff_sessions[p].poll_network();
            }
        }
        const wope::u64 h0 = wope::net::compute_simulation_hash(handoff_sims[0]);
        for (wope::u32 p = 0U; p < 4U; ++p) {
            if (handoff_sessions[p].stats().current_tick != 60U ||
                handoff_sessions[p].stats().desync_count != 0U ||
                wope::net::compute_simulation_hash(handoff_sims[p]) != h0) {
                return 56;
            }
        }

#if !defined(__EMSCRIPTEN__)
        wope::net::UdpTransport udp_a(0U);
        wope::net::UdpTransport udp_b(1U);
        if (!udp_a.bind(0U) || !udp_b.bind(0U) || udp_a.bound_port() == 0U ||
            udp_b.bound_port() == 0U) {
            return 57;
        }
        if (!udp_a.register_peer({.peer_id = 1U, .host = "127.0.0.1", .port = udp_b.bound_port()}) ||
            !udp_b.register_peer({.peer_id = 0U, .host = "127.0.0.1", .port = udp_a.bound_port()}) ||
            udp_a.register_peer({.peer_id = 99U, .host = "invalid-host", .port = 1234U})) {
            return 57;
        }

        wope::net::InputBundlePacket udp_pkt{};
        udp_pkt.player_index = 0U;
        udp_pkt.newest_tick = 77U;
        udp_pkt.count = 1U;
        udp_pkt.frames[0] = {.buttons = 2U, .move_x = 127, .move_y = -127};
        std::vector<wope::u8> udp_wire{};
        wope::net::encode_input_bundle(udp_pkt, udp_wire);
        if (!udp_a.send_unreliable(1U, udp_wire)) {
            return 58;
        }

        std::vector<wope::net::NetPacket> rx{};
        for (int tries = 0; tries < 50 && rx.empty(); ++tries) {
            udp_b.poll_packets(rx);
            if (rx.empty()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        wope::net::InputBundlePacket udp_decoded{};
        if (rx.size() != 1U || rx[0].from_peer != 0U ||
            !wope::net::decode_input_bundle(rx[0].payload, udp_decoded) ||
            udp_decoded.newest_tick != 77U || !(udp_decoded.frames[0] == udp_pkt.frames[0])) {
            return 59;
        }
#endif

        // 60. Sparse lobby slot compaction (peer 1 leaves before StartMatch).
        {
            wope::net::LoopbackNetwork sparse_net(wope::net::SimulatedLinkConfig{
                .base_latency_ms = 10U,
                .jitter_ms = 0U,
                .packet_loss_rate = 0.0F,
                .rng_seed = 0x11112222ULL,
            });
            wope::net::LoopbackTransport st0(sparse_net, 10U);
            wope::net::LoopbackTransport st1(sparse_net, 11U);
            wope::net::LoopbackTransport st2(sparse_net, 12U);
            wope::net::LoopbackTransport st3(sparse_net, 13U);

            wope::net::SessionManager s0(st0, scfg);
            wope::net::SessionManager s1(st1, scfg);
            wope::net::SessionManager s2(st2, scfg);
            wope::net::SessionManager s3(st3, scfg);

            (void)s0.create_room("SPAR");
            (void)s1.join_room(10U, "SPAR");
            (void)s2.join_room(10U, "SPAR");
            (void)s3.join_room(10U, "SPAR");
            for (int i = 0; i < 10; ++i) {
                sparse_net.advance_time_ms(16U);
                s0.update(0.016F);
                s1.update(0.016F);
                s2.update(0.016F);
                s3.update(0.016F);
            }
            s1.leave_room();
            for (int i = 0; i < 6; ++i) {
                sparse_net.advance_time_ms(16U);
                s0.update(0.016F);
                s2.update(0.016F);
                s3.update(0.016F);
            }
            if (!s0.start_match(0xABCDULL)) {
                return 60;
            }
            for (int i = 0; i < 8; ++i) {
                sparse_net.advance_time_ms(16U);
                s0.update(0.016F);
                s2.update(0.016F);
                s3.update(0.016F);
            }
            const auto rc0 = s0.build_rollback_config();
            const auto rc2 = s2.build_rollback_config();
            const auto rc3 = s3.build_rollback_config();
            if (rc0.player_count != 3U || rc0.local_player_index != 0U ||
                rc2.player_count != 3U || rc2.local_player_index != 1U ||
                rc3.player_count != 3U || rc3.local_player_index != 2U) {
                return 60;
            }

            std::array<DeterministicArenaSim, 3> sparse_sims{};
            std::array<wope::net::RollbackSession, 3> sparse_sessions{{
                {sparse_sims[0], st0, rc0},
                {sparse_sims[1], st2, rc2},
                {sparse_sims[2], st3, rc3},
            }};
            for (wope::u32 step = 0U; step < 60U; ++step) {
                for (wope::u32 p = 0U; p < 3U; ++p) {
                    if (sparse_sessions[p].stats().current_tick < 30U) {
                        (void)sparse_sessions[p].advance_frame(wope::PlayerInputFrame{
                            .buttons = static_cast<wope::u16>(p & 1U),
                            .move_x = 32,
                            .move_y = 0,
                        });
                    } else {
                        sparse_sessions[p].poll_network();
                    }
                }
                sparse_net.advance_time_ms(16U);
            }
            for (int i = 0; i < 6; ++i) {
                sparse_net.advance_time_ms(16U);
                for (wope::u32 p = 0U; p < 3U; ++p) {
                    sparse_sessions[p].poll_network();
                }
            }
            const wope::u64 sh0 = wope::net::compute_simulation_hash(sparse_sims[0]);
            for (wope::u32 p = 0U; p < 3U; ++p) {
                if (sparse_sessions[p].stats().desync_count != 0U ||
                    wope::net::compute_simulation_hash(sparse_sims[p]) != sh0) {
                    return 60;
                }
            }
        }

        // 61. Packet loss (25%) during ReadyToggle and StartMatch.
        {
            wope::net::LoopbackNetwork lossy_net(wope::net::SimulatedLinkConfig{
                .base_latency_ms = 15U,
                .jitter_ms = 5U,
                .packet_loss_rate = 0.25F,
                .rng_seed = 0x77778888ULL,
            });
            wope::net::LoopbackTransport lt_a(lossy_net, 0U);
            wope::net::LoopbackTransport lt_b(lossy_net, 1U);
            wope::net::LoopbackTransport lt_c(lossy_net, 2U);
            wope::net::SessionManager sa(lt_a, scfg);
            wope::net::SessionManager sb(lt_b, scfg);
            wope::net::SessionManager sc(lt_c, scfg);

            (void)sa.create_room("LOSS");
            (void)sb.join_room(0U, "LOSS");
            (void)sc.join_room(0U, "LOSS");
            for (int i = 0; i < 60 &&
                            (sb.state() != wope::net::SessionState::Lobby ||
                             sc.state() != wope::net::SessionState::Lobby);
                 ++i) {
                lossy_net.advance_time_ms(20U);
                sa.update(0.020F);
                sb.update(0.020F);
                sc.update(0.020F);
            }
            if (sb.state() != wope::net::SessionState::Lobby ||
                sc.state() != wope::net::SessionState::Lobby) {
                return 61;
            }
            sa.set_local_ready(true);
            sb.set_local_ready(true);
            sc.set_local_ready(true);
            for (int i = 0; i < 60 && !sa.all_ready(); ++i) {
                lossy_net.advance_time_ms(20U);
                sa.update(0.020F);
                sb.update(0.020F);
                sc.update(0.020F);
            }
            if (!sa.all_ready() || !sa.start_match(0x9999ULL)) {
                return 61;
            }
            for (int i = 0; i < 30 &&
                            (sb.state() != wope::net::SessionState::InGame ||
                             sc.state() != wope::net::SessionState::InGame);
                 ++i) {
                lossy_net.advance_time_ms(20U);
                sa.update(0.020F);
                sb.update(0.020F);
                sc.update(0.020F);
            }
            if (sb.state() != wope::net::SessionState::InGame ||
                sc.state() != wope::net::SessionState::InGame) {
                return 61;
            }
        }

        // 62. Reordered LobbyState arriving while client is Joining (JoinAccept dropped).
        {
            wope::net::LoopbackNetwork order_net(wope::net::SimulatedLinkConfig{
                .base_latency_ms = 0U,
                .jitter_ms = 0U,
                .packet_loss_rate = 0.0F,
                .rng_seed = 1ULL,
            });
            wope::net::LoopbackTransport ot0(order_net, 0U);
            wope::net::LoopbackTransport ot1(order_net, 1U);
            wope::net::SessionManager os0(ot0, scfg);
            wope::net::SessionManager os1(ot1, scfg);

            (void)os0.create_room("ORDR");
            (void)os1.join_room(0U, "ORDR");
            // Drop JoinRequest from wire so client stays in Joining, then inject LobbyState directly.
            std::vector<wope::net::NetPacket> drained{};
            ot0.poll_packets(drained);

            wope::net::LobbyStatePacket ls{};
            ls.room_code = {'O', 'R', 'D', 'R'};
            ls.max_players = 4U;
            ls.occupied_mask = 0b0011U;
            ls.ready_mask = 0U;
            ls.roster_peers = {0U, 1U, wope::net::kInvalidPeerId, wope::net::kInvalidPeerId};
            std::vector<wope::u8> ls_wire{};
            wope::net::encode_lobby_state(ls, ls_wire);
            (void)ot0.send_unreliable(1U, ls_wire);
            os1.update(0.016F);
            if (os1.state() != wope::net::SessionState::Lobby || os1.local_slot() != 1U) {
                return 62;
            }

            // 63. Client host heartbeat timeout transitions to Disconnected.
            for (int i = 0; i < 400 && os1.state() == wope::net::SessionState::Lobby; ++i) {
                os1.update(0.020F);
            }
            if (os1.state() != wope::net::SessionState::Disconnected) {
                return 63;
            }
        }

        // 64. Protocol bounds validation & kInvalidPeerId JoinRequest rejection.
        {
            wope::net::JoinAcceptPacket bad_acc{};
            bad_acc.max_players = 4U;
            bad_acc.assigned_slot = 4U;
            std::vector<wope::u8> bad_wire{};
            wope::net::encode_join_accept(bad_acc, bad_wire);
            wope::net::JoinAcceptPacket decoded{};
            if (wope::net::decode_join_accept(bad_wire, decoded)) {
                return 64;
            }

            bad_acc.max_players = 12U;
            bad_acc.assigned_slot = 0U;
            wope::net::encode_join_accept(bad_acc, bad_wire);
            if (wope::net::decode_join_accept(bad_wire, decoded)) {
                return 64;
            }

            class SpoofInvalidPeerTransport final : public wope::net::INetworkTransport {
            public:
                [[nodiscard]] wope::net::PeerId local_peer_id() const noexcept override {
                    return 0U;
                }
                bool send_unreliable(wope::net::PeerId, std::span<const wope::u8>) override {
                    return true;
                }
                void poll_packets(std::vector<wope::net::NetPacket>& out) override {
                    if (!sent_) {
                        sent_ = true;
                        wope::net::JoinRequestPacket req{.room_code = {'T', 'E', 'S', 'T'},
                                                         .client_peer = wope::net::kInvalidPeerId};
                        std::vector<wope::u8> wire{};
                        wope::net::encode_join_request(req, wire);
                        out.push_back({.from_peer = wope::net::kInvalidPeerId,
                                       .payload = std::move(wire)});
                    }
                }
                [[nodiscard]] wope::u32 peer_rtt_ms(wope::net::PeerId) const noexcept override {
                    return 0U;
                }

            private:
                bool sent_{false};
            } spoof_tp;

            wope::net::SessionManager host_sm(spoof_tp, scfg);
            (void)host_sm.create_room("TEST");
            host_sm.update(0.016F);
            if (host_sm.occupied_count() != 1U) {
                return 64;
            }
        }
    }

    // 65. Vec2 arithmetic and vector math helpers.
    {
        const wope::Vec2 a{3.0F, 4.0F};
        const wope::Vec2 b{1.0F, -2.0F};
        if ((a + b).x != 4.0F || (a + b).y != 2.0F || (a - b).x != 2.0F || (a - b).y != 6.0F) {
            return 65;
        }
        if ((-b).x != -1.0F || (-b).y != 2.0F || (b * 2.0F).x != 2.0F || (2.0F * b).y != -4.0F) {
            return 65;
        }
        if ((a / 2.0F).x != 1.5F || std::abs(wope::dot(a, b) - (-5.0F)) > 0.001F) {
            return 65;
        }
        if (std::abs(wope::length(a) - 5.0F) > 0.001F ||
            std::abs(wope::distance(a, {0.0F, 0.0F}) - 5.0F) > 0.001F) {
            return 65;
        }
        const wope::Vec2 na = wope::normalized(a);
        const wope::Vec2 nz = wope::normalized(wope::Vec2{0.0F, 0.0F});
        if (std::abs(na.x - 0.6F) > 0.001F || std::abs(na.y - 0.8F) > 0.001F ||
            nz.x != 0.0F || nz.y != 0.0F) {
            return 65;
        }
        const wope::Vec2 l = wope::lerp(wope::Vec2{0.0F, 0.0F}, wope::Vec2{10.0F, 20.0F}, 0.25F);
        if (std::abs(l.x - 2.5F) > 0.001F || std::abs(l.y - 5.0F) > 0.001F) {
            return 65;
        }
        const wope::Vec2 ang0 = wope::angle_to_vec2(0.0F);
        if (std::abs(ang0.x - 1.0F) > 0.001F || std::abs(ang0.y) > 0.001F) {
            return 65;
        }
    }

    // 66. Tilemap bitflags, WallColliderComponent::tile_mask, WallHitEvent::normal, snap_to_wall.
    {
        wope::ecs::World t_world{};
        auto& t_reg = t_world.registry();
        wope::EventBus t_events{};
        TestEventRecorder t_rec{};
        t_events.dispatcher().sink<wope::WallHitEvent>().connect<&TestEventRecorder::on_wall_hit>(
            &t_rec);
        t_world.add_system<wope::systems::CollisionSystem>(wope::ecs::SystemPhase::Update,
                                                           t_events);

        // Tile 0: floor, Tile 1: solid wall+vision, Tile 2: crawl vent, Tile 3: low cover, Tile 4: noisy
        wope::components::TilemapComponent tmap{};
        tmap.width = 4U;
        tmap.height = 1U;
        tmap.tile_size = 16U;
        tmap.tiles = {0U, 2U, 1U, 4U};
        tmap.solid_tiles = {
            wope::tile_flag::kNone,
            static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kBlocksVision),
            static_cast<wope::u8>(wope::tile_flag::kBlocksStanding | wope::tile_flag::kBlocksVision),
            static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kLowCover),
            wope::tile_flag::kNoisy,
        };
        if (!tmap.has_tile_flag(1, 0, wope::tile_flag::kBlocksStanding) ||
            tmap.is_tile_solid(1, 0) || !tmap.is_tile_solid(2, 0) ||
            !tmap.has_tile_flag(3, 0, wope::tile_flag::kNoisy)) {
            return 66;
        }

        const auto map_e = t_world.create_entity();
        t_reg.emplace<wope::components::TransformComponent>(map_e);
        t_reg.emplace<wope::components::TilemapComponent>(map_e, tmap);

        const auto crawler = t_world.create_entity();
        t_reg.emplace<wope::components::TransformComponent>(
            crawler, wope::components::TransformComponent{.position = {2.0F, 2.0F, 0.0F}});
        t_reg.emplace<wope::components::VelocityComponent>(
            crawler, wope::components::VelocityComponent{.velocity = {100.0F, 0.0F}});
        t_reg.emplace<wope::components::WallColliderComponent>(
            crawler, wope::components::WallColliderComponent{
                         .bounds = {.offset = {0.0F, 0.0F}, .size = {8.0F, 8.0F}},
                         .corner_nudge = false,
                         .active = true,
                         .tile_mask = static_cast<wope::u8>(wope::tile_flag::kSolid |
                                                            wope::tile_flag::kBlocksStanding),
                         .snap_to_wall = true,
                     });

        // Standing mask hits CrawlVent at x=16; binary-search snap should place x near 8.0.
        t_world.run_phase(wope::ecs::SystemPhase::Update, 0.1F);
        const wope::f32 snapped_x = t_reg.get<wope::components::TransformComponent>(crawler).position.x;
        if (t_rec.wall_hits.size() != 1U || !t_rec.wall_hits[0].hit_x ||
            t_rec.wall_hits[0].normal.x != -1.0F || snapped_x < 7.5F || snapped_x > 8.05F) {
            return 66;
        }

        // Crawling mask (kSolid only) passes right through CrawlVent at x=16..32.
        t_reg.get<wope::components::WallColliderComponent>(crawler).tile_mask =
            wope::tile_flag::kSolid;
        t_world.run_phase(wope::ecs::SystemPhase::Update, 0.1F);
        if (t_reg.get<wope::components::TransformComponent>(crawler).position.x <= 15.0F) {
            return 66;
        }
    }

    // 67. spatial::raycast_tilemap, has_line_of_sight, is_point_in_vision_cone, low cover & empty fg.
    {
        wope::ecs::World s_world{};
        auto& s_reg = s_world.registry();
        wope::components::TilemapComponent map{};
        map.width = 5U;
        map.height = 1U;
        map.tile_size = 16U;
        map.tiles = {0U, 0U, 2U, 0U, 1U};  // col 2 = low crate, col 4 = solid wall
        map.solid_tiles = {
            wope::tile_flag::kNone,
            static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kBlocksVision),
            static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kLowCover),
        };
        const auto m_e = s_world.create_entity();
        s_reg.emplace<wope::components::TransformComponent>(m_e);
        s_reg.emplace<wope::components::TilemapComponent>(m_e, map);

        // Foreground overlay tilemap with empty solid_tiles must NEVER block raycasts or overlaps.
        wope::components::TilemapComponent fg_map{};
        fg_map.width = 5U;
        fg_map.height = 1U;
        fg_map.tile_size = 16U;
        fg_map.tiles = {1U, 1U, 1U, 1U, 1U};
        fg_map.solid_tiles = {};
        const auto fg_e = s_world.create_entity();
        s_reg.emplace<wope::components::TransformComponent>(fg_e);
        s_reg.emplace<wope::components::TilemapComponent>(fg_e, fg_map);

        const wope::u8 stand_mask =
            static_cast<wope::u8>(wope::tile_flag::kSolid | wope::tile_flag::kBlocksVision);
        const wope::u8 crawl_mask =
            static_cast<wope::u8>(stand_mask | wope::tile_flag::kLowCover);

        // Standing sees across LowCrate? Note: kSolid is in stand_mask too, so test kBlocksVision
        // vs kBlocksVision|kLowCover for low-cover concealment raycasts!
        if (!wope::spatial::has_line_of_sight(s_reg, {8.0F, 8.0F}, {56.0F, 8.0F},
                                              wope::tile_flag::kBlocksVision)) {
            return 67;
        }
        if (wope::spatial::has_line_of_sight(
                s_reg, {8.0F, 8.0F}, {56.0F, 8.0F},
                static_cast<wope::u8>(wope::tile_flag::kBlocksVision |
                                      wope::tile_flag::kLowCover))) {
            return 67;
        }

        const auto hit = wope::spatial::raycast_tilemap(s_reg, {8.0F, 8.0F}, {1.0F, 0.0F}, 100.0F,
                                                        wope::tile_flag::kBlocksVision);
        if (!hit.hit || hit.tile_x != 4 || std::abs(hit.point.x - 64.0F) > 0.1F ||
            hit.normal.x != -1.0F) {
            return 67;
        }

        if (!wope::spatial::is_point_in_vision_cone(s_reg, {8.0F, 8.0F}, {1.0F, 0.0F}, 0.5F, 50.0F,
                                                    {40.0F, 8.0F},
                                                    wope::tile_flag::kBlocksVision)) {
            return 67;
        }
        if (wope::spatial::is_point_in_vision_cone(s_reg, {8.0F, 8.0F}, {1.0F, 0.0F}, 0.5F, 50.0F,
                                                   {40.0F, 8.0F}, crawl_mask)) {
            return 67;
        }
        if (wope::spatial::overlaps_tile_flags(
                s_reg, wope::components::BoxBounds{.offset = {0.0F, 0.0F}, .size = {4.0F, 4.0F}},
                wope::Vec3{4.0F, 4.0F, 0.0F}, stand_mask)) {
            return 67;
        }
    }

    // 68. Camera2DSystem smooth follow, look offset, bounds clamp, and non-drifting shake.
    {
        wope::ecs::World c_world{};
        auto& c_reg = c_world.registry();
        c_world.add_system<wope::systems::Camera2DSystem>(wope::ecs::SystemPhase::Update);

        const auto target = c_world.create_entity();
        c_reg.emplace<wope::components::TransformComponent>(
            target, wope::components::TransformComponent{.position = {20.0F, 20.0F, 0.0F}});

        const auto cam_e = c_world.create_entity();
        c_reg.emplace<wope::components::TransformComponent>(cam_e);
        c_reg.emplace<wope::components::CameraComponent>(
            cam_e, wope::components::CameraComponent{.zoom = 1.0F, .is_primary = true});
        c_reg.emplace<wope::components::CameraFollow2DComponent>(
            cam_e, wope::components::CameraFollow2DComponent{
                       .target = target,
                       .target_center_offset = {8.0F, 8.0F},
                       .viewport_size = {160.0F, 128.0F},
                       .world_bounds = {0.0F, 0.0F, 320.0F, 256.0F},
                       .target_look_offset = {0.0F, 0.0F},
                       .clamp_to_bounds = true,
                       .snap_next_frame = true,
                       .active = true,
                   });

        c_world.run_phase(wope::ecs::SystemPhase::Update, 0.016F);
        auto& cam_tf = c_reg.get<wope::components::TransformComponent>(cam_e);
        if (cam_tf.position.x != 0.0F || cam_tf.position.y != 0.0F) {
            return 68;
        }

        auto& follow = c_reg.get<wope::components::CameraFollow2DComponent>(cam_e);
        c_reg.get<wope::components::TransformComponent>(target).position = {160.0F, 128.0F, 0.0F};
        follow.target_look_offset = {40.0F, 0.0F};
        follow.shake_timer = 0.05F;
        follow.shake_intensity = 3.0F;
        for (int i = 0; i < 60; ++i) {
            c_world.run_phase(wope::ecs::SystemPhase::Update, 0.016F);
        }
        // After settling and shake ending, base position matches target+look-half_viewport cleanly.
        if (std::abs(cam_tf.position.x - 128.0F) > 1.0F ||
            std::abs(cam_tf.position.y - 72.0F) > 1.0F) {
            return 68;
        }
    }

    // 69. Expanded KeyCode entries state tracking.
    {
        wope::Input test_in{};
        const std::array<wope::KeyCode, 12> new_keys = {
            wope::KeyCode::C,         wope::KeyCode::E,    wope::KeyCode::Q,
            wope::KeyCode::F,         wope::KeyCode::K,    wope::KeyCode::M,
            wope::KeyCode::Tab,       wope::KeyCode::LeftShift,
            wope::KeyCode::Num1,      wope::KeyCode::Num2, wope::KeyCode::Num3,
            wope::KeyCode::Num4,
        };
        test_in.begin_frame();
        for (auto k : new_keys) {
            test_in.set_key_state(k, true);
        }
        for (auto k : new_keys) {
            if (!test_in.is_key_down(k) || !test_in.is_key_pressed(k)) {
                return 69;
            }
        }
    }

    // 70. measure_pixel_text dimensions at scale 1 and 2.
    {
        const wope::Vec2 s1 = wope::measure_pixel_text("SNAKE", 1);
        const wope::Vec2 s2 = wope::measure_pixel_text("SNAKE", 2);
        const wope::Vec2 ml = wope::measure_pixel_text("AB\nC", 1);
        if (s1.x != 19.0F || s1.y != 5.0F || s2.x != 38.0F || s2.y != 10.0F ||
            ml.x != 7.0F || ml.y != 11.0F) {
            return 70;
        }
    }

    // 71. AudioDevice::synthesize_tone_samples bounded [-1, 1], energy, and delay_sec.
    {
        std::array<wope::f32, 1024> buf{};
        const std::array<wope::SynthWaveform, 3> waves = {
            wope::SynthWaveform::Square,
            wope::SynthWaveform::Triangle,
            wope::SynthWaveform::Noise,
        };
        for (auto w : waves) {
            wope::AudioDevice::synthesize_tone_samples(
                wope::ToneParams{.freq_start_hz = 440.0F,
                                 .freq_end_hz = 880.0F,
                                 .duration_sec = 0.04F,
                                 .volume = 0.4F,
                                 .waveform = w,
                                 .delay_sec = 0.01F},
                22050U, buf.data(), buf.size());
            wope::f32 energy = 0.0F;
            for (wope::usize i = 0U; i < buf.size(); ++i) {
                if (buf[i] < -1.0F || buf[i] > 1.0F) {
                    return 71;
                }
                if (i < 100U && buf[i] != 0.0F) {
                    return 71;  // Must remain silent during delay_sec (220 samples).
                }
                energy += std::abs(buf[i]);
            }
            if (energy <= 1.0F) {
                return 71;
            }
        }
    }

    // 72. ClosedSpline2D Catmull-Rom resampling, orthogonality, curvature, and rotation.
    {
        const std::array<wope::Vec2, 4> ctrl = {{
            {100.0F, 100.0F},
            {300.0F, 100.0F},
            {300.0F, 260.0F},
            {100.0F, 260.0F},
        }};
        wope::ClosedSpline2D sp = wope::ClosedSpline2D::from_catmull_rom(ctrl, 64U);
        if (sp.samples().size() != 64U || sp.total_length() <= 600.0F) {
            return 72;
        }
        const auto s0 = sp.samples()[0];
        if (std::abs(wope::length(s0.tangent) - 1.0F) > 0.01F ||
            std::abs(wope::dot(s0.tangent, s0.normal)) > 0.01F) {
            return 72;
        }
        const wope::Vec2 old_pos16 = sp.samples()[16].pos;
        sp.rotate_start_index(16U);
        if (wope::distance(sp.samples()[0].pos, old_pos16) > 0.01F ||
            std::abs(sp.samples()[0].arc_s) > 0.001F) {
            return 72;
        }
        const auto wrapped = sp.sample_at_distance(sp.total_length() + 10.0F);
        const auto direct = sp.sample_at_distance(10.0F);
        if (wope::distance(wrapped.pos, direct.pos) > 0.01F) {
            return 72;
        }
    }

    // 73. wrap_angle, lerp_angle, and expanded bitmap font glyph measurements.
    {
        const wope::f32 w1 = wope::wrap_angle(wope::kTwoPi + 0.5F);
        const wope::f32 w2 = wope::wrap_angle(-wope::kTwoPi - 0.25F);
        if (std::abs(w1 - 0.5F) > 0.001F || std::abs(w2 - (-0.25F)) > 0.001F) {
            return 73;
        }
        const wope::f32 la = wope::lerp_angle(wope::kPi - 0.2F, -wope::kPi + 0.2F, 0.5F);
        if (std::abs(std::abs(la) - wope::kPi) > 0.01F) {
            return 73;
        }
        if (wope::measure_pixel_text(",_#=*", 1).x != 19.0F) {
            return 73;
        }
    }

    // 74. Protocol v2 roundtrip for stage_id, mode_flags, and ReturnToLobbyPacket.
    {
        std::vector<wope::u8> wire{};
        wope::net::JoinAcceptPacket ja{};
        ja.room_code = {'A', 'B', 'C', 'D'};
        ja.assigned_slot = 1U;
        ja.max_players = 6U;
        ja.host_peer = 10U;
        ja.stage_id = 2U;
        ja.mode_flags = 0x55AAU;
        wope::net::encode_join_accept(ja, wire);
        wope::net::JoinAcceptPacket ja_out{};
        if (!wope::net::decode_join_accept(wire, ja_out) || ja_out.stage_id != 2U ||
            ja_out.mode_flags != 0x55AAU) {
            return 74;
        }

        wope::net::LobbyStatePacket ls{};
        ls.room_code = {'A', 'B', 'C', 'D'};
        ls.max_players = 6U;
        ls.stage_id = 1U;
        ls.mode_flags = 7U;
        wope::net::encode_lobby_state(ls, wire);
        wope::net::LobbyStatePacket ls_out{};
        if (!wope::net::decode_lobby_state(wire, ls_out) || ls_out.stage_id != 1U ||
            ls_out.mode_flags != 7U) {
            return 74;
        }

        wope::net::StartMatchPacket sm{};
        sm.player_count = 2U;
        sm.stage_id = 2U;
        sm.mode_flags = 9U;
        wope::net::encode_start_match(sm, wire);
        wope::net::StartMatchPacket sm_out{};
        if (!wope::net::decode_start_match(wire, sm_out) || sm_out.stage_id != 2U ||
            sm_out.mode_flags != 9U) {
            return 74;
        }

        wope::net::ReturnToLobbyPacket rtl{.stage_id = 2U, .mode_flags = 3U};
        wope::net::encode_return_to_lobby(rtl, wire);
        wope::net::ReturnToLobbyPacket rtl_out{};
        if (!wope::net::decode_return_to_lobby(wire, rtl_out) || rtl_out.stage_id != 2U ||
            rtl_out.mode_flags != 3U) {
            return 74;
        }
    }

    // 75. SessionManager live stage sync and return-to-lobby rematch cycle.
    {
        wope::net::LoopbackNetwork rnet{wope::net::SimulatedLinkConfig{
            .base_latency_ms = 10U,
            .jitter_ms = 0U,
            .packet_loss_rate = 0.0F,
            .rng_seed = 42ULL,
        }};
        wope::net::LoopbackTransport rt0(rnet, 1U);
        wope::net::LoopbackTransport rt1(rnet, 2U);
        wope::net::SessionConfig cfg{.max_players = 4U, .disconnect_timeout_s = 5.0F};
        wope::net::SessionManager sm0(rt0, cfg);
        wope::net::SessionManager sm1(rt1, cfg);
        (void)sm0.create_room("SYNC");
        (void)sm1.join_room(1U, "SYNC");
        for (int i = 0; i < 15; ++i) {
            rnet.advance_time_ms(16U);
            sm0.update(0.016F);
            sm1.update(0.016F);
        }
        sm0.set_lobby_stage(2U, 0x12U);
        for (int i = 0; i < 10; ++i) {
            rnet.advance_time_ms(16U);
            sm0.update(0.016F);
            sm1.update(0.016F);
        }
        if (sm1.stage_id() != 2U || sm1.mode_flags() != 0x12U) {
            return 75;
        }
        if (!sm0.start_match(0xBEEFULL)) {
            return 75;
        }
        for (int i = 0; i < 10; ++i) {
            rnet.advance_time_ms(16U);
            sm0.update(0.016F);
            sm1.update(0.016F);
        }
        if (sm1.state() != wope::net::SessionState::InGame || sm1.stage_id() != 2U) {
            return 75;
        }
        if (!sm0.return_to_lobby() || !sm1.accept_return_to_lobby(2U, 0x12U)) {
            return 75;
        }
        if (sm0.state() != wope::net::SessionState::Lobby ||
            sm1.state() != wope::net::SessionState::Lobby) {
            return 75;
        }
    }

    // 76. RollbackSession disconnect (LeaveRoom & silence timeout) + TickContext reporting.
    {
        class ContextSpySim final : public wope::net::ISimulation {
        public:
            bool saw_resim{false};
            wope::u8 saw_dc_mask{0U};
            wope::u32 ticks{0U};

            void advance_tick(wope::u32, std::span<const wope::PlayerInputFrame>) override {
                ++ticks;
            }
            void advance_tick_with_context(const wope::net::TickContext& ctx,
                                           std::span<const wope::PlayerInputFrame>) override {
                if (ctx.is_resimulating) {
                    saw_resim = true;
                }
                saw_dc_mask |= ctx.disconnected_mask;
                ++ticks;
            }
            void save_state(wope::net::ByteWriter& w) const override { w.write_u32(ticks); }
            bool load_state(wope::net::ByteReader& r) override {
                ticks = r.read_u32();
                return r.ok();
            }
        } spy;

        wope::net::WebTransport tp{1U};
        wope::net::RollbackConfig rcfg{};
        rcfg.player_count = 2U;
        rcfg.local_player_index = 0U;
        rcfg.player_peers = {1U, 2U};
        rcfg.host_peer = 1U;
        rcfg.disconnect_timeout_s = 0.5F;
        wope::net::RollbackSession rb{spy, tp, rcfg};

        // LeaveRoom from peer 2 unblocks confirmation without stalling.
        std::vector<wope::u8> lv_wire{};
        wope::net::encode_leave_room(wope::net::LeaveRoomPacket{.player_slot = 1U}, lv_wire);
        tp.inject_incoming_packet(2U, lv_wire);
        for (int i = 0; i < 30; ++i) {
            (void)rb.advance_frame(wope::PlayerInputFrame{.buttons = 1U}, 1.0F / 60.0F);
        }
        if (rb.stats().current_tick != 30U || rb.stats().stall_frames != 0U ||
            rb.is_peer_connected(1U) || (spy.saw_dc_mask & 2U) == 0U) {
            return 76;
        }

        // Silence timeout marks unresponsive peer disconnected.
        ContextSpySim spy2{};
        wope::net::WebTransport tp2{1U};
        wope::net::RollbackSession rb2{spy2, tp2, rcfg};
        for (int i = 0; i < 40; ++i) {
            (void)rb2.advance_frame(wope::PlayerInputFrame{}, 0.02F);
        }
        if ((rb2.stats().disconnected_mask & 2U) == 0U || rb2.is_peer_connected(1U)) {
            return 76;
        }
    }

    // 77. OnlineController command routing and status JSON fields.
    {
        DeterministicArenaSim os_sim{};
        wope::net::WebTransport os_tp{1U};
        bool saw_stage = false;
        bool saw_match = false;
        bool saw_rematch = false;
        wope::net::OnlineController ctrl{
            os_tp, os_sim,
            wope::net::SessionConfig{.max_players = 4U},
            wope::net::OnlineCallbacks{
                .on_enter_lobby = [&](wope::u32, wope::u32, bool is_rematch) {
                    if (is_rematch) {
                        saw_rematch = true;
                    }
                },
                .on_stage_changed = [&](wope::u32 st, wope::u32) { saw_stage = (st == 2U); },
                .on_start_match = [&](const wope::net::OnlineMatchInfo& m) {
                    saw_match = (m.stage_id == 2U);
                },
            }};

        os_tp.inject_ui_command(wope::net::WebTransport::parse_command_line("HOST|1|0|CTRL|0|0"));
        os_tp.inject_ui_command(wope::net::WebTransport::parse_command_line("STAGE|1|0|CTRL|2|0"));
        os_tp.inject_ui_command(wope::net::WebTransport::parse_command_line("READY|1|0|CTRL|0|1"));
        ctrl.update(0.016F, 6U, 0U);
        const std::string lobby_json = ctrl.build_status_json(6U, 0U);
        if (!saw_stage || !ctrl.is_in_lobby() ||
            lobby_json.find("\"stageId\":2") == std::string::npos ||
            lobby_json.find("\"disconnectedMask\":0") == std::string::npos) {
            return 77;
        }
        os_tp.inject_ui_command(wope::net::WebTransport::parse_command_line("START|1|0|CTRL|0|0"));
        ctrl.update(0.016F, 1U, 0U);
        if (!saw_match || !ctrl.is_in_game()) {
            return 77;
        }
        os_tp.inject_ui_command(
            wope::net::WebTransport::parse_command_line("REMATCH|1|0|CTRL|0|0"));
        ctrl.update(0.016F, 5U, 10U);
        if (!saw_rematch || !ctrl.is_in_lobby()) {
            return 77;
        }
    }

    // Spatial hash, vector helpers, distance attenuation, camera shake decay, and canvas culling.
    {
        if (wope::hash_2d(4U, 9U) != wope::hash_2d(4U, 9U) ||
            wope::hash_2d(4U, 9U, 0U) == wope::hash_2d(4U, 9U, 1U) ||
            wope::hash_2d(4U, 9U) == wope::hash_2d(9U, 4U)) {
            return 78;
        }

        wope::Vec2 v{2.0F, 0.0F};
        v *= 3.0F;
        v /= 2.0F;
        const wope::Vec2 rot = wope::rotate_vec2(v, wope::kPi * 0.5F);
        if (std::abs(v.x - 3.0F) > 1.0e-4F || std::abs(rot.x) > 1.0e-4F ||
            std::abs(rot.y - 3.0F) > 1.0e-4F) {
            return 79;
        }

        const wope::f32 near_g = wope::compute_distance_attenuation({10.0F, 0.0F}, {0.0F, 0.0F},
                                                                   20.0F, 100.0F, 0.1F);
        const wope::f32 mid_g = wope::compute_distance_attenuation({60.0F, 0.0F}, {0.0F, 0.0F},
                                                                  20.0F, 100.0F, 0.0F);
        const wope::f32 far_g = wope::compute_distance_attenuation({200.0F, 0.0F}, {0.0F, 0.0F},
                                                                  20.0F, 100.0F, 0.15F);
        if (std::abs(near_g - 1.0F) > 1.0e-4F || std::abs(mid_g - 0.5F) > 1.0e-4F ||
            std::abs(far_g - 0.15F) > 1.0e-4F) {
            return 80;
        }

        if (!wope::components::is_visible_on_canvas({-2.0F, 10.0F}, {4.0F, 4.0F}, {100.0F, 80.0F}) ||
            wope::components::is_visible_on_canvas({-10.0F, 10.0F}, {4.0F, 4.0F}, {100.0F, 80.0F}) ||
            !wope::components::is_visible_on_canvas({-10.0F, 10.0F}, {4.0F, 4.0F}, {100.0F, 80.0F},
                                                    8.0F)) {
            return 81;
        }

        wope::ecs::World cam_world{};
        auto cam_e = cam_world.create_entity();
        cam_world.registry().emplace<wope::components::TransformComponent>(cam_e);
        auto& follow = cam_world.registry().emplace<wope::components::CameraFollow2DComponent>(
            cam_e, wope::components::CameraFollow2DComponent{
                       .viewport_size = {160.0F, 120.0F},
                       .clamp_to_bounds = false,
                       .snap_next_frame = true,
                       .active = true,
                   });
        wope::components::trigger_camera_shake(cam_world.registry(), 0.5F, 4.0F);
        if (std::abs(follow.shake_timer - 0.5F) > 1.0e-4F ||
            std::abs(follow.shake_max_duration - 0.5F) > 1.0e-4F ||
            std::abs(follow.shake_intensity - 4.0F) > 1.0e-4F) {
            return 82;
        }
        wope::systems::Camera2DSystem cam_sys{};
        cam_sys.update(cam_world.registry(), 0.25F);
        // Current decayed amplitude is 2.0; a weaker 1.0 shake must not inflate it or reset max duration.
        wope::components::trigger_camera_shake(cam_world.registry(), 0.4F, 1.0F);
        if (std::abs(follow.shake_timer - 0.25F) > 1.0e-4F ||
            std::abs(follow.shake_intensity - 4.0F) > 1.0e-4F) {
            return 83;
        }
        // A stronger 3.0 shake overrides amplitude cleanly.
        wope::components::trigger_camera_shake(cam_world.registry(), 0.35F, 3.0F);
        if (std::abs(follow.shake_timer - 0.35F) > 1.0e-4F ||
            std::abs(follow.shake_max_duration - 0.35F) > 1.0e-4F ||
            std::abs(follow.shake_intensity - 3.0F) > 1.0e-4F) {
            return 83;
        }
        cam_sys.update(cam_world.registry(), 0.35F);
        if (follow.shake_timer != 0.0F || follow.shake_max_duration != 0.0F ||
            follow.shake_intensity != 0.0F) {
            return 83;
        }
    }

    // wope::fx::ParticleBuffer O(1) ring eviction, oldest-to-newest ordering, and drag update.
    {
        wope::fx::ParticleBuffer buf{3U};
        buf.emit(wope::fx::Particle{.pos = {1.0F, 0.0F}, .vel = {10.0F, 0.0F}, .life = 1.0F});
        buf.emit(wope::fx::Particle{.pos = {2.0F, 0.0F}, .vel = {0.0F, 0.0F}, .life = 0.05F});
        buf.emit(wope::fx::Particle{.pos = {3.0F, 0.0F}, .vel = {0.0F, 0.0F}, .life = 2.0F});
        buf.emit(wope::fx::Particle{.pos = {4.0F, 0.0F}, .vel = {20.0F, 0.0F}, .life = 2.0F});
        if (buf.size() != 3U || std::abs(buf.at_oldest(0U).pos.x - 2.0F) > 1.0e-4F ||
            std::abs(buf.at_oldest(2U).pos.x - 4.0F) > 1.0e-4F) {
            return 84;
        }
        buf.update(0.1F, 2.0F);
        if (buf.size() != 2U || std::abs(buf.at_oldest(0U).pos.x - 3.0F) > 1.0e-4F ||
            buf.at_oldest(1U).pos.x <= 4.0F || buf.at_oldest(1U).vel.x >= 20.0F) {
            return 85;
        }
        buf.set_capacity(1U);
        if (buf.size() != 1U || buf.at_oldest(0U).pos.x <= 4.0F) {
            return 86;
        }
        buf.clear();
        if (!buf.empty()) {
            return 87;
        }
    }

    // 88-91. PeerDisconnect ack_mask retry/no-echo, stale tick rejection, and checksum filtering/flushing.
    {
        struct CaptureTransport final : public wope::net::INetworkTransport {
            struct SentPacket {
                wope::net::PeerId to_peer{0U};
                std::vector<wope::u8> payload{};
            };
            wope::net::PeerId local_id{10U};
            std::vector<wope::net::NetPacket> rx_queue{};
            std::vector<SentPacket> tx_log{};

            explicit CaptureTransport(wope::net::PeerId id) : local_id(id) {}
            [[nodiscard]] wope::net::PeerId local_peer_id() const noexcept override {
                return local_id;
            }
            bool send_unreliable(wope::net::PeerId to_peer,
                                 std::span<const wope::u8> payload) override {
                tx_log.push_back(SentPacket{
                    .to_peer = to_peer,
                    .payload = std::vector<wope::u8>(payload.begin(), payload.end()),
                });
                return true;
            }
            void poll_packets(std::vector<wope::net::NetPacket>& out_packets) override {
                out_packets.insert(out_packets.end(), rx_queue.begin(), rx_queue.end());
                rx_queue.clear();
            }
            [[nodiscard]] wope::u32 peer_rtt_ms(wope::net::PeerId) const noexcept override {
                return 0U;
            }
            void inject(wope::net::PeerId from_peer, const std::vector<wope::u8>& bytes) {
                rx_queue.push_back(wope::net::NetPacket{.from_peer = from_peer, .payload = bytes});
            }
            void inject_input(wope::net::PeerId from_peer, wope::u32 slot, wope::u32 tick) {
                wope::net::InputBundlePacket pkt{};
                pkt.player_index = slot;
                pkt.newest_tick = tick;
                pkt.count = 1U;
                pkt.frames[0] = wope::PlayerInputFrame{};
                std::vector<wope::u8> wire{};
                wope::net::encode_input_bundle(pkt, wire);
                inject(from_peer, wire);
            }
            void inject_peer_dc(wope::net::PeerId from_peer, wope::u32 slot, wope::u32 tick,
                                wope::u8 ack_mask) {
                std::vector<wope::u8> wire{};
                wope::net::encode_peer_disconnect(
                    wope::net::PeerDisconnectPacket{
                        .player_slot = slot, .disconnect_tick = tick, .ack_mask = ack_mask},
                    wire);
                inject(from_peer, wire);
            }
        };

        struct TickSim final : public wope::net::ISimulation {
            wope::u32 ticks{0U};
            void advance_tick(wope::u32, std::span<const wope::PlayerInputFrame>) override {
                ++ticks;
            }
            void save_state(wope::net::ByteWriter& w) const override { w.write_u32(ticks); }
            bool load_state(wope::net::ByteReader& r) override {
                ticks = r.read_u32();
                return r.ok();
            }
        };

        // 88 & 89: Lost PeerDisconnect reply is re-sent when reporter lacks local ack bit, and not echoed once acked.
        {
            TickSim sim{};
            CaptureTransport tp{10U};
            wope::net::RollbackConfig cfg{};
            cfg.player_count = 3U;
            cfg.local_player_index = 0U;
            cfg.player_peers = {10U, 20U, 30U};
            cfg.input_delay = 0U;
            cfg.max_rollback_frames = 12U;
            cfg.checksum_interval = 0U;
            cfg.disconnect_timeout_s = 0.0F;
            wope::net::RollbackSession rb{sim, tp, cfg};

            for (wope::u32 t = 0U; t < 5U; ++t) {
                tp.inject_input(20U, 1U, t);
                tp.inject_input(30U, 2U, t);
                (void)rb.advance_frame(wope::PlayerInputFrame{}, 1.0F / 60.0F);
            }

            tp.inject_peer_dc(30U, 1U, 2U, static_cast<wope::u8>(1U << 2U));
            rb.poll_network(0.0F);
            tp.tx_log.clear();  // Simulate lost reply from peer 10 -> peer 30.

            tp.inject_peer_dc(30U, 1U, 2U, static_cast<wope::u8>(1U << 2U));
            rb.poll_network(0.0F);
            bool saw_expected_reply = false;
            for (const auto& sent : tp.tx_log) {
                wope::net::PeerDisconnectPacket dec{};
                if (sent.to_peer == 30U &&
                    wope::net::decode_peer_disconnect(sent.payload, dec) &&
                    dec.player_slot == 1U && dec.disconnect_tick == 2U &&
                    dec.ack_mask == static_cast<wope::u8>((1U << 0U) | (1U << 2U))) {
                    saw_expected_reply = true;
                }
            }
            if (!saw_expected_reply) {
                return 88;
            }

            tp.tx_log.clear();
            tp.inject_peer_dc(30U, 1U, 2U,
                              static_cast<wope::u8>((1U << 0U) | (1U << 2U)));
            rb.poll_network(0.0F);
            for (const auto& sent : tp.tx_log) {
                if (wope::net::peek_packet_type(sent.payload) ==
                    wope::net::PacketType::PeerDisconnect) {
                    return 89;
                }
            }
        }

        // 90: Stale PeerDisconnect tick older than snapshot window is rejected without stalling.
        {
            TickSim sim{};
            CaptureTransport tp{10U};
            wope::net::RollbackConfig cfg{};
            cfg.player_count = 3U;
            cfg.local_player_index = 0U;
            cfg.player_peers = {10U, 20U, 30U};
            cfg.input_delay = 0U;
            cfg.max_rollback_frames = 4U;  // Snapshot capacity = 4*3+16 = 28.
            cfg.checksum_interval = 0U;
            cfg.disconnect_timeout_s = 0.0F;
            wope::net::RollbackSession rb{sim, tp, cfg};

            for (wope::u32 t = 0U; t < 40U; ++t) {
                tp.inject_input(20U, 1U, t);
                tp.inject_input(30U, 2U, t);
                (void)rb.advance_frame(wope::PlayerInputFrame{}, 1.0F / 60.0F);
            }
            if (rb.stats().confirmed_tick != 40U) {
                return 90;
            }

            tp.inject_peer_dc(30U, 1U, 5U, static_cast<wope::u8>(1U << 2U));
            rb.poll_network(0.0F);
            if (!rb.is_peer_connected(1U) || rb.stats().confirmed_tick != 40U) {
                return 90;
            }
            tp.inject_input(20U, 1U, 40U);
            tp.inject_input(30U, 2U, 40U);
            if (!rb.advance_frame(wope::PlayerInputFrame{}, 1.0F / 60.0F)) {
                return 90;
            }
        }

        // 91: Disconnected peer checksums are ignored and queued survivor checksums flush on convergence.
        {
            TickSim sim{};
            CaptureTransport tp{10U};
            wope::net::RollbackConfig cfg{};
            cfg.player_count = 3U;
            cfg.local_player_index = 0U;
            cfg.player_peers = {10U, 20U, 30U};
            cfg.input_delay = 0U;
            cfg.max_rollback_frames = 12U;
            cfg.checksum_interval = 10U;
            cfg.disconnect_timeout_s = 0.0F;
            wope::net::RollbackSession rb{sim, tp, cfg};

            for (wope::u32 t = 0U; t < 25U; ++t) {
                tp.inject_input(20U, 1U, t);
                tp.inject_input(30U, 2U, t);
                (void)rb.advance_frame(wope::PlayerInputFrame{}, 1.0F / 60.0F);
            }
            if (rb.stats().confirmed_tick != 25U) {
                return 91;
            }

            std::vector<wope::u8> wire{};
            wope::net::encode_leave_room(wope::net::LeaveRoomPacket{.player_slot = 1U}, wire);
            tp.inject(20U, wire);
            rb.poll_network(0.0F);

            wope::net::encode_checksum(
                wope::net::ChecksumPacket{.tick = 20U, .state_hash = 0xDEADULL}, wire);
            tp.inject(20U, wire);
            wope::net::encode_checksum(
                wope::net::ChecksumPacket{.tick = 10U, .state_hash = 0xBAD1ULL}, wire);
            tp.inject(30U, wire);
            rb.poll_network(0.0F);
            if (rb.stats().desync_count != 0U) {
                return 91;
            }

            tp.inject_peer_dc(30U, 1U, 25U,
                              static_cast<wope::u8>((1U << 0U) | (1U << 2U)));
            rb.poll_network(0.0F);
            if (rb.stats().desync_count != 1U) {
                return 91;
            }

            wope::net::encode_checksum(
                wope::net::ChecksumPacket{.tick = 20U, .state_hash = 0xDEADULL}, wire);
            tp.inject(20U, wire);
            rb.poll_network(0.0F);
            if (rb.stats().desync_count != 1U) {
                return 91;
            }
        }
    }

    // 92. AudioDevice::synthesize_ambient_samples: silence, gentle bounded rain bed, continuity, and lowpass shaping.
    {
        std::vector<wope::f32> silent_buf(512U, 1.0F);
        wope::AudioDevice::synthesize_ambient_samples(
            wope::AmbientNoiseParams{.volume = 0.0F}, 22050U, silent_buf.data(), silent_buf.size());
        for (const wope::f32 s : silent_buf) {
            if (s != 0.0F) {
                return 92;
            }
        }

        constexpr wope::usize kSamples = 11025U;  // 0.5 seconds at 22050 Hz.
        std::vector<wope::f32> rain_buf(kSamples, 0.0F);
        wope::AudioDevice::synthesize_ambient_samples(
            wope::AmbientNoiseParams{
                .volume = 0.095F,
                .lowpass_hz = 2250.0F,
                .highpass_hz = 380.0F,
                .modulation_hz = 0.16F,
                .modulation_depth = 0.15F,
                .droplet_rate = 0.45F,
            },
            22050U, rain_buf.data(), rain_buf.size());

        wope::f32 sum_sq = 0.0F;
        wope::f32 max_abs = 0.0F;
        wope::f32 rain_diff_sum = 0.0F;
        for (wope::usize i = 0U; i < rain_buf.size(); ++i) {
            const wope::f32 s = rain_buf[i];
            if (!std::isfinite(s)) {
                return 92;
            }
            const wope::f32 a = std::abs(s);
            max_abs = std::max(max_abs, a);
            sum_sq += s * s;
            if (i > 0U) {
                rain_diff_sum += std::abs(s - rain_buf[i - 1U]);
            }
        }
        const wope::f32 rain_rms = std::sqrt(sum_sq / static_cast<wope::f32>(rain_buf.size()));
        if (max_abs > 0.25F || rain_rms < 0.003F || rain_rms > 0.06F) {
            return 92;
        }

        // Verify continuous energy across five 100ms windows (no rhythmic pulsing drop-offs).
        constexpr wope::usize kWindows = 5U;
        const wope::usize win_len = rain_buf.size() / kWindows;
        wope::f32 min_win_rms = 1.0F;
        wope::f32 max_win_rms = 0.0F;
        for (wope::usize w = 0U; w < kWindows; ++w) {
            wope::f32 w_sq = 0.0F;
            for (wope::usize i = 0U; i < win_len; ++i) {
                const wope::f32 s = rain_buf[w * win_len + i];
                w_sq += s * s;
            }
            const wope::f32 w_rms = std::sqrt(w_sq / static_cast<wope::f32>(win_len));
            min_win_rms = std::min(min_win_rms, w_rms);
            max_win_rms = std::max(max_win_rms, w_rms);
        }
        if (max_win_rms <= 0.0F || (min_win_rms / max_win_rms) < 0.45F) {
            return 92;
        }

        // Lower lowpass cutoff (soft cloudy breeze) must yield smoother sample-to-sample transitions.
        std::vector<wope::f32> breeze_buf(kSamples, 0.0F);
        wope::AudioDevice::synthesize_ambient_samples(
            wope::AmbientNoiseParams{
                .volume = 0.040F,
                .lowpass_hz = 560.0F,
                .highpass_hz = 160.0F,
                .modulation_hz = 0.12F,
                .modulation_depth = 0.28F,
                .droplet_rate = 0.0F,
            },
            22050U, breeze_buf.data(), breeze_buf.size());

        wope::f32 breeze_sq = 0.0F;
        wope::f32 breeze_diff_sum = 0.0F;
        for (wope::usize i = 0U; i < breeze_buf.size(); ++i) {
            const wope::f32 s = breeze_buf[i];
            if (!std::isfinite(s) || std::abs(s) > 0.20F) {
                return 92;
            }
            breeze_sq += s * s;
            if (i > 0U) {
                breeze_diff_sum += std::abs(s - breeze_buf[i - 1U]);
            }
        }
        const wope::f32 breeze_rms =
            std::sqrt(breeze_sq / static_cast<wope::f32>(breeze_buf.size()));
        if (breeze_rms <= 0.0005F) {
            return 92;
        }
        const wope::f32 rain_roughness =
            (rain_diff_sum / static_cast<wope::f32>(rain_buf.size() - 1U)) / rain_rms;
        const wope::f32 breeze_roughness =
            (breeze_diff_sum / static_cast<wope::f32>(breeze_buf.size() - 1U)) / breeze_rms;
        if (breeze_roughness >= rain_roughness) {
            return 92;
        }
    }

    // 93. SignedDistanceField2D (Felzenszwalb-Huttenlocher EDT) and OrganicZone2D union SDF.
    {
        constexpr wope::u32 kW = 32U;
        constexpr wope::u32 kH = 32U;
        constexpr wope::f32 kCell = 2.0F;
        std::vector<wope::u8> mask(static_cast<wope::usize>(kW) * kH, 0U);
        // Solid square interior covering cells [8, 24) x [8, 24) -> world [16, 48) x [16, 48).
        for (wope::u32 y = 8U; y < 24U; ++y) {
            for (wope::u32 x = 8U; x < 24U; ++x) {
                mask[static_cast<wope::usize>(y) * kW + x] = 1U;
            }
        }
        const auto sdf = wope::SignedDistanceField2D::build_from_mask(kW, kH, kCell, mask);
        if (sdf.empty() || sdf.width() != kW || sdf.height() != kH || sdf.cell_size() != kCell) {
            return 93;
        }
        // Center of [16, 48) x [16, 48) is (32, 32): exact distance to nearest wall is 16 px.
        const auto center_q = sdf.sample({32.0F, 32.0F});
        if (std::abs(center_q.signed_distance - 16.0F) > 1.25F) {
            return 93;
        }
        // Point near left wall (x = 18, y = 32): inside (~2 px), inward normal must point +X.
        const auto left_q = sdf.sample({18.0F, 32.0F});
        if (left_q.signed_distance <= 0.5F || left_q.signed_distance >= 4.0F ||
            left_q.inward_normal.x < 0.90F || std::abs(left_q.inward_normal.y) > 0.25F) {
            return 93;
        }
        // Point outside right wall (x = 54, y = 32): negative (~-6 px), inward normal points -X.
        const auto right_q = sdf.sample({54.0F, 32.0F});
        if (right_q.signed_distance >= -3.0F || right_q.inward_normal.x > -0.90F) {
            return 93;
        }
        // Invalid/empty mask returns empty SDF safely.
        const auto bad_sdf = wope::SignedDistanceField2D::build_from_mask(4U, 4U, 1.0F, {});
        if (!bad_sdf.empty()) {
            return 93;
        }

        // OrganicZone2D union SDF checks.
        if (wope::evaluate_organic_zones_sdf({}, {0.0F, 0.0F}) < 999.0F) {
            return 93;
        }
        const std::array<wope::OrganicZone2D, 2> zones = {{
            {.center = {100.0F, 100.0F}, .radius_x = 40.0F, .radius_y = 30.0F, .wobble_phase = 0.4F},
            {.center = {220.0F, 100.0F}, .radius_x = 30.0F, .radius_y = 30.0F, .wobble_phase = 1.2F},
        }};
        if (wope::evaluate_organic_zones_sdf(zones, {100.0F, 100.0F}) >= -20.0F ||
            wope::evaluate_organic_zones_sdf(zones, {220.0F, 100.0F}) >= -20.0F ||
            wope::evaluate_organic_zones_sdf(zones, {165.0F, 100.0F}) <= 0.0F) {
            return 93;
        }
    }

    // 94. PixelBuffer bounds-checked drawing primitives and cutout alpha sanitization.
    {
        wope::PixelBuffer pb(16U, 16U);
        if (pb.empty() || pb.width() != 16U || pb.height() != 16U ||
            pb.bytes().size() != 16U * 16U * 4U) {
            return 94;
        }
        // Out-of-bounds writes must safely no-op.
        pb.set_pixel(-1, 0, {255U, 0U, 0U, 255U});
        pb.set_pixel(16, 16, {255U, 0U, 0U, 255U});
        pb.fill_rect(2, 2, 4, 4, {10U, 20U, 30U, 200U});
        pb.stroke_rect(8, 8, 5, 5, {200U, 100U, 50U, 255U});
        pb.fill_circle(12, 3, 2, {40U, 180U, 90U, 64U});  // Low alpha -> stripped by Cutout.
        pb.draw_line({0.0F, 15.0F}, {5.0F, 15.0F}, {250U, 250U, 250U, 255U}, 1);

        if (pb.get_pixel(3, 3) != wope::Color{10U, 20U, 30U, 200U} ||
            pb.get_pixel(8, 8) != wope::Color{200U, 100U, 50U, 255U} ||
            pb.get_pixel(10, 10) != wope::Color{0U, 0U, 0U, 0U} ||
            pb.get_pixel(2, 15) != wope::Color{250U, 250U, 250U, 255U}) {
            return 94;
        }

        const auto cutout = pb.take_sanitized(wope::TextureAlphaMode::Cutout);
        if (cutout.size() != 16U * 16U * 4U || !pb.empty()) {
            return 94;
        }
        // (3,3) had alpha 200 -> 255; (12,3) had alpha 64 -> cleared to {0,0,0,0}.
        const wope::usize idx_keep = (3U * 16U + 3U) * 4U;
        const wope::usize idx_drop = (3U * 16U + 12U) * 4U;
        if (cutout[idx_keep + 3U] != 255U || cutout[idx_drop + 3U] != 0U ||
            cutout[idx_drop + 0U] != 0U) {
            return 94;
        }
    }

    // 95. mix_seed_u64 deterministic avalanche and make_runtime_seed salt separation.
    {
        const wope::u64 m0 = wope::mix_seed_u64(0ULL);
        const wope::u64 m1 = wope::mix_seed_u64(1ULL);
        const wope::u64 m2 = wope::mix_seed_u64(2ULL);
        if (m0 != wope::mix_seed_u64(0ULL) || m0 == m1 || m1 == m2 || m0 == 0ULL) {
            return 95;
        }
        const wope::u64 r1 = wope::make_runtime_seed(0x1111ULL);
        const wope::u64 r2 = wope::make_runtime_seed(0x2222ULL);
        if (r1 == r2) {
            return 95;
        }
    }

    // 96. wope::fx::build_cloud_shadow_rgba cutout transparency invariant at 1x and 2x scale.
    {
        for (const wope::u32 scale : {1U, 2U}) {
            const wope::u32 cw = 128U * scale;
            const wope::u32 ch = 72U * scale;
            const auto cloud = wope::fx::build_cloud_shadow_rgba(cw, ch, static_cast<wope::f32>(scale));
            if (cloud.size() != static_cast<wope::usize>(cw) * ch * 4U) {
                return 96;
            }
            bool saw_zero = false;
            bool saw_full = false;
            for (wope::usize i = 3U; i < cloud.size(); i += 4U) {
                if (cloud[i] == 0U) {
                    saw_zero = true;
                } else if (cloud[i] == 255U) {
                    saw_full = true;
                } else {
                    return 96;
                }
            }
            if (!saw_zero || !saw_full) {
                return 96;
            }
        }
    }

    // 97. AmbientNoiseParams factory presets (silent, rain, overcast_wind).
    {
        const auto silent = wope::AmbientNoiseParams::silent();
        const auto rain = wope::AmbientNoiseParams::rain();
        const auto wind = wope::AmbientNoiseParams::overcast_wind();
        if (silent.volume != 0.0F || rain.volume <= 0.0F || wind.volume <= 0.0F ||
            wind.lowpass_hz >= rain.lowpass_hz || rain.droplet_rate <= 0.0F ||
            wind.droplet_rate != 0.0F) {
            return 97;
        }
    }

    // 98. apply_camera_zoom_input and ColliderDebugRenderSystem pixels_per_unit support.
    {
        wope::Input zoom_in{};
        wope::components::CameraComponent cam{
            .zoom = 1.0F,
            .min_zoom = 0.75F,
            .max_zoom = 1.25F,
            .is_primary = true,
        };
        zoom_in.begin_frame();
        zoom_in.set_key_state(wope::KeyCode::Equals, true);
        if (!wope::systems::apply_camera_zoom_input(zoom_in, cam, 1.0F, 0.125F, 0.08F) ||
            std::abs(cam.zoom - 1.125F) > 0.0001F) {
            return 98;
        }
        zoom_in.begin_frame();
        zoom_in.set_key_state(wope::KeyCode::Equals, false);
        zoom_in.add_scroll_delta(10.0F);
        if (!wope::systems::apply_camera_zoom_input(zoom_in, cam, 1.0F, 0.125F, 0.08F) ||
            std::abs(cam.zoom - 1.25F) > 0.0001F) {
            return 98;
        }
        zoom_in.begin_frame();
        zoom_in.set_key_state(wope::KeyCode::Num0, true);
        if (!wope::systems::apply_camera_zoom_input(zoom_in, cam, 1.0F, 0.125F, 0.08F) ||
            std::abs(cam.zoom - 1.0F) > 0.0001F) {
            return 98;
        }

        wope::Renderer dummy_renderer{};
        wope::systems::ColliderDebugRenderSystem dbg_2x(dummy_renderer, {320.0F, 220.0F}, 2.0F);
        wope::systems::ColliderDebugRenderSystem dbg_clamped(dummy_renderer, {320.0F, 220.0F}, 0.0F);
        if (dbg_2x.pixels_per_unit() != 2.0F || dbg_clamped.pixels_per_unit() != 1.0F) {
            return 98;
        }
    }

    // 99. Hardening edge cases: SDF NaN cell_size, PixelBuffer overflow/NaN, PixelCanvasStack guards, weather_fx bounds.
    {
        const std::array<wope::u8, 4> mask = {1U, 1U, 0U, 0U};
        const auto nan_sdf = wope::SignedDistanceField2D::build_from_mask(
            2U, 2U, std::numeric_limits<wope::f32>::quiet_NaN(), mask);
        const auto neg_sdf = wope::SignedDistanceField2D::build_from_mask(2U, 2U, -1.0F, mask);
        if (!nan_sdf.empty() || !neg_sdf.empty()) {
            return 99;
        }

        wope::PixelBuffer pb(8U, 8U);
        const wope::i32 kHuge = std::numeric_limits<wope::i32>::max();
        pb.fill_rect(6, 6, kHuge, kHuge, {10U, 20U, 30U, 255U});
        pb.stroke_rect(0, 0, kHuge, kHuge, {40U, 50U, 60U, 255U});
        pb.draw_line({std::numeric_limits<wope::f32>::quiet_NaN(), 0.0F}, {4.0F, 4.0F},
                     {255U, 0U, 0U, 255U}, 1);
        pb.draw_line({0.0F, 0.0F}, {std::numeric_limits<wope::f32>::infinity(), 0.0F},
                     {255U, 0U, 0U, 255U}, 1);
        if (pb.get_pixel(7, 7) != wope::Color{10U, 20U, 30U, 255U} ||
            pb.get_pixel(0, 0) != wope::Color{40U, 50U, 60U, 255U} ||
            pb.get_pixel(4, 4) != wope::Color{0U, 0U, 0U, 0U}) {
            return 99;
        }

        wope::Renderer dummy_renderer{};
        wope::PixelCanvasStack stack{};
        if (stack.begin_world(dummy_renderer, {0U, 0U, 0U, 255U}) ||
            stack.begin_hud(dummy_renderer) ||
            stack.begin_ui(dummy_renderer) ||
            stack.begin_screen(dummy_renderer, {0U, 0U, 0U, 255U})) {
            return 99;
        }
        stack.shutdown(dummy_renderer);
        if (stack.config().screen_width != 0U || stack.config().world_width != 0U) {
            return 99;
        }

        // Verify weather_fx helpers safely handle empty bounds and negative clocks.
        wope::fx::draw_parallax_rain(dummy_renderer, {0.0F, 0.0F}, {0.0F, 0.0F}, -5.0F);
        wope::fx::draw_parallax_wind_gusts(dummy_renderer, {0.0F, 0.0F}, {-10.0F, 10.0F}, -5.0F);
        wope::fx::draw_parallax_motes(dummy_renderer, {0.0F, 0.0F}, {0.0F, 100.0F}, -5.0F);
        wope::fx::draw_shooting_stars(dummy_renderer, {100.0F, 100.0F}, -3.5F);
        wope::fx::draw_screen_haze_fringe(dummy_renderer, {0.0F, 0.0F, 64.0F, 16.0F}, -7.25F);
        wope::fx::draw_screen_rain(dummy_renderer, {0.0F, 0.0F, 0.0F, 0.0F}, -2.0F);
        wope::fx::draw_screen_sunbeams(dummy_renderer, {0.0F, 0.0F, 0.0F, 0.0F}, -1.0F);
        wope::fx::draw_screen_lightning_flash(dummy_renderer, {0.0F, 0.0F, 0.0F, 0.0F}, 0.1F);
        wope::fx::draw_screen_impact_flash(dummy_renderer, {0.0F, 0.0F, 0.0F, 0.0F}, 0.1F);
    }

    // 100. PixelBuffer::outline_region & outline (4-way, 8-way, cell isolation, overflow clamping).
    {
        const wope::Color fg{200U, 50U, 60U, 255U};
        const wope::Color rim{10U, 12U, 16U, 255U};

        // 4-way outline: cardinal neighbors outlined, diagonal untouched.
        wope::PixelBuffer pb4(5U, 5U);
        pb4.set_pixel(2, 2, fg);
        pb4.outline(rim, false);
        if (pb4.get_pixel(2, 2) != fg || pb4.get_pixel(2, 1) != rim ||
            pb4.get_pixel(2, 3) != rim || pb4.get_pixel(1, 2) != rim ||
            pb4.get_pixel(3, 2) != rim || pb4.get_pixel(1, 1).a != 0U ||
            pb4.get_pixel(3, 3).a != 0U) {
            return 100;
        }

        // 8-way outline: diagonals also outlined.
        wope::PixelBuffer pb8(5U, 5U);
        pb8.set_pixel(2, 2, fg);
        pb8.outline(rim, true);
        if (pb8.get_pixel(1, 1) != rim || pb8.get_pixel(3, 1) != rim ||
            pb8.get_pixel(1, 3) != rim || pb8.get_pixel(3, 3) != rim ||
            pb8.get_pixel(0, 0).a != 0U) {
            return 100;
        }

        // Spritesheet cell isolation: pixel on right edge of cell 0 must not bleed into cell 1.
        wope::PixelBuffer atlas(8U, 4U);
        atlas.set_pixel(3, 2, fg);
        atlas.outline_region(0, 0, 4, 4, rim, true);
        if (atlas.get_pixel(2, 2) != rim || atlas.get_pixel(3, 1) != rim ||
            atlas.get_pixel(4, 2).a != 0U || atlas.get_pixel(4, 1).a != 0U) {
            return 100;
        }

        // Overflow & degenerate bounds safety.
        const wope::i32 kHuge = std::numeric_limits<wope::i32>::max();
        atlas.outline_region(6, 2, kHuge, kHuge, rim, false);
        atlas.outline_region(0, 0, 0, 4, rim, false);
        atlas.outline_region(0, 0, -5, -5, rim, false);
    }

    // 101. wope::spatial::resolve_circle_tilemap & UniformGrid2D.
    {
        wope::components::TilemapComponent circle_map{};
        circle_map.width = 4U;
        circle_map.height = 4U;
        circle_map.tile_size = 16U;
        circle_map.tiles.assign(16U, 0U);
        circle_map.solid_tiles = {0U, wope::tile_flag::kSolid};
        // Solid wall at tile (2, 1): world [32..48) x [16..32).
        circle_map.tiles[1U * 4U + 2U] = 1U;

        // Circle pressing into left side of solid tile (2,1) from x=29, y=24, radius=6.
        const wope::Vec2 pushed =
            wope::spatial::resolve_circle_tilemap(circle_map, {29.0F, 24.0F}, 6.0F);
        if (pushed.x > 26.01F || std::abs(pushed.y - 24.0F) > 0.01F) {
            return 101;
        }

        // Non-zero map_origin shifts solid tile to [132..148) x [66..82).
        const wope::Vec2 origin{100.0F, 50.0F};
        const wope::Vec2 pushed_origin = wope::spatial::resolve_circle_tilemap(
            circle_map, {129.0F, 74.0F}, 6.0F, wope::tile_flag::kSolid, true, origin);
        if (pushed_origin.x > 126.01F || std::abs(pushed_origin.y - 74.0F) > 0.01F) {
            return 101;
        }

        // NaN radius/center guard returns input without crashing; clamp_to_map clamps inside [r, size-r].
        const wope::Vec2 clamped =
            wope::spatial::resolve_circle_tilemap(circle_map, {-10.0F, 200.0F}, 6.0F);
        if (clamped.x < 5.99F || clamped.y > 58.01F) {
            return 101;
        }
        const wope::Vec2 bad_r = wope::spatial::resolve_circle_tilemap(
            circle_map, {20.0F, 20.0F}, std::numeric_limits<wope::f32>::quiet_NaN());
        if (std::abs(bad_r.x - 20.0F) > 0.01F) {
            return 101;
        }

        // UniformGrid2D basic insert, query_aabb, query_radius, clear, and invalid configure.
        wope::spatial::UniformGrid2D grid(256.0F, 256.0F, 32.0F);
        if (grid.empty() || grid.cols() != 8U || grid.rows() != 8U) {
            return 101;
        }
        grid.insert(10U, {16.0F, 16.0F});
        grid.insert(20U, {40.0F, 16.0F});
        grid.insert(30U, {200.0F, 200.0F});

        wope::u32 hit_mask = 0U;
        grid.query_radius({20.0F, 16.0F}, 24.0F, [&](wope::u32 id) { hit_mask |= (1U << (id / 10U)); });
        if ((hit_mask & (1U << 1U)) == 0U || (hit_mask & (1U << 2U)) == 0U ||
            (hit_mask & (1U << 3U)) != 0U) {
            return 101;
        }

        grid.clear();
        wope::u32 after_clear = 0U;
        grid.query_aabb({0.0F, 0.0F}, {256.0F, 256.0F}, [&](wope::u32) { ++after_clear; });
        if (after_clear != 0U) {
            return 101;
        }

        // Negative / NaN query_radius and invalid configure safety.
        grid.insert(1U, {10.0F, 10.0F});
        wope::u32 bad_hits = 0U;
        grid.query_radius({10.0F, 10.0F}, -5.0F, [&](wope::u32) { ++bad_hits; });
        grid.query_radius({10.0F, 10.0F}, std::numeric_limits<wope::f32>::quiet_NaN(),
                          [&](wope::u32) { ++bad_hits; });
        if (bad_hits != 0U) {
            return 101;
        }
        grid.configure(0.0F, 128.0F, 32.0F);
        if (!grid.empty()) {
            return 101;
        }
        grid.configure(128.0F, 128.0F, std::numeric_limits<wope::f32>::quiet_NaN());
        if (!grid.empty()) {
            return 101;
        }
    }

    // 102. wope::fx::FloatingTextBuffer & procedural FX helpers (dashed circle, pulse ring, lightning).
    {
        wope::fx::FloatingTextBuffer ftb(3U);
        if (!ftb.empty() || ftb.capacity() != 3U) {
            return 102;
        }
        // Empty text or non-positive life ignored.
        ftb.emit(wope::fx::FloatingText{.pos = {10.0F, 10.0F}, .text = "", .life = 0.5F});
        ftb.emit(wope::fx::FloatingText{.pos = {10.0F, 10.0F}, .text = "0", .life = 0.0F});
        if (!ftb.empty()) {
            return 102;
        }
        for (int i = 0; i < 5; ++i) {
            ftb.emit(wope::fx::FloatingText{
                .pos = {static_cast<wope::f32>(i * 10), 20.0F},
                .vel = {0.0F, -20.0F},
                .text = std::to_string(i + 1),
                .life = 0.5F,
            });
        }
        if (ftb.size() != 3U) {
            return 102;
        }
        ftb.update(0.25F);
        if (ftb.size() != 3U) {
            return 102;
        }

        wope::Renderer dummy_renderer{};
        ftb.render(dummy_renderer, {0.0F, 0.0F}, {320.0F, 240.0F}, 1.0F);

        ftb.update(0.5F);
        if (!ftb.empty()) {
            return 102;
        }
        ftb.set_capacity(0U);
        ftb.emit(wope::fx::FloatingText{.pos = {0.0F, 0.0F}, .text = "99", .life = 1.0F});
        if (!ftb.empty()) {
            return 102;
        }

        // Exercise procedural FX helpers with normal and degenerate inputs.
        wope::fx::draw_dashed_circle(dummy_renderer, {100.0F, 100.0F}, 24.0F,
                                     {255U, 255U, 255U, 255U}, 0.5F, 24U);
        wope::fx::draw_dashed_circle(dummy_renderer, {100.0F, 100.0F}, 0.0F,
                                     {255U, 255U, 255U, 255U}, 0.0F, 0U);
        wope::fx::draw_pulse_ring(dummy_renderer, {80.0F, 80.0F}, 32.0F, 0.5F,
                                  {200U, 40U, 60U, 255U});
        wope::fx::draw_pulse_ring(dummy_renderer, {80.0F, 80.0F}, -4.0F, 2.0F,
                                  {200U, 40U, 60U, 255U});
        wope::fx::draw_lightning_bolt(dummy_renderer, {50.0F, 0.0F}, {50.0F, 120.0F},
                                      {86U, 214U, 252U, 255U}, {255U, 255U, 255U, 255U}, 6U, 6.0F,
                                      42U);
        wope::fx::draw_lightning_bolt(dummy_renderer, {50.0F, 50.0F}, {50.0F, 50.0F},
                                      {86U, 214U, 252U, 255U});
    }

    // 103. wope::ui::BannerState, shadowed text, marked progress bar, and draw_banner.
    {
        wope::ui::BannerState banner{};
        if (banner.active()) {
            return 103;
        }
        banner.show("BOSS APPROACHING", 1.5F, {250U, 210U, 68U, 255U});
        if (!banner.active()) {
            return 103;
        }
        wope::Renderer dummy_renderer{};
        wope::ui::draw_banner(dummy_renderer, banner, 160.0F, 30.0F, 300.0F,
                              {16U, 14U, 24U, 255U});
        banner.update(1.0F);
        if (!banner.active()) {
            return 103;
        }
        banner.update(0.6F);
        if (banner.active()) {
            return 103;
        }
        banner.show("TEMP", 2.0F, {255U, 255U, 255U, 255U});
        banner.clear();
        if (banner.active()) {
            return 103;
        }

        wope::ui::draw_shadowed_text(dummy_renderer, {10.0F, 10.0F}, "HELLO",
                                     {255U, 255U, 255U, 255U});
        wope::ui::draw_centered_shadowed_text(dummy_renderer, 160.0F, 20.0F, "CENTER",
                                              {250U, 210U, 68U, 255U});
        const std::array<wope::f32, 4> markers{-0.1F, 0.30F, 0.65F, 1.5F};
        wope::ui::draw_marked_progress_bar(dummy_renderer, {20.0F, 200.0F, 200.0F, 8.0F}, 0.5F,
                                           {220U, 40U, 60U, 255U}, {20U, 20U, 30U, 255U},
                                           {80U, 80U, 100U, 255U}, markers,
                                           {250U, 210U, 68U, 255U});
    }

    // 104. wope::sample_menu_input & wope::ModalInputLock.
    {
        wope::Input menu_in{};
        menu_in.begin_frame();
        menu_in.set_key_state(wope::KeyCode::W, true);
        menu_in.set_key_state(wope::KeyCode::Enter, true);
        menu_in.set_key_state(wope::KeyCode::P, true);
        const auto nav1 = wope::sample_menu_input(menu_in, 0U);
        if (!nav1.up || nav1.down || !nav1.confirm || !nav1.pause || nav1.cancel) {
            return 104;
        }
        // Holding keys on next frame must not fire one-shot edges.
        menu_in.begin_frame();
        const auto nav2 = wope::sample_menu_input(menu_in, 0U);
        if (nav2.up || nav2.confirm || nav2.pause) {
            return 104;
        }
        // Gamepad edge detection.
        menu_in.set_gamepad_connected(0U, true);
        menu_in.set_gamepad_button(0U, wope::GamepadButton::DPadRight, true);
        menu_in.set_gamepad_button(0U, wope::GamepadButton::East, true);
        const auto nav3 = wope::sample_menu_input(menu_in, 0U);
        if (!nav3.right || !nav3.cancel || nav3.left) {
            return 104;
        }

        wope::ModalInputLock lock{};
        if (!lock.ready() || lock.remaining() != 0.0F) {
            return 104;
        }
        lock.lock(0.25F);
        if (lock.ready()) {
            return 104;
        }
        lock.update(0.10F);
        if (lock.ready() || lock.remaining() <= 0.10F) {
            return 104;
        }
        lock.update(0.20F);
        if (!lock.ready() || lock.remaining() != 0.0F) {
            return 104;
        }
        lock.lock(1.0F);
        lock.clear();
        if (!lock.ready()) {
            return 104;
        }
    }

    // 105. sprite_grid_rect & AudioDevice::play_sequence edge cases.
    {
        constexpr wope::RectF r0 = wope::components::sprite_grid_rect(5U, 4U, 16U, 16U);
        constexpr wope::RectF r_bad = wope::components::sprite_grid_rect(5U, 0U, 16U, 16U);
        if (r0.x != 16.0F || r0.y != 16.0F || r0.w != 16.0F || r0.h != 16.0F ||
            r_bad.w != 0.0F || r_bad.h != 0.0F) {
            return 105;
        }

        wope::AudioDevice uninit_audio{};
        const std::array<wope::ToneParams, 2> seq{{
            {440.0F, 440.0F, 0.05F, 0.2F, wope::SynthWaveform::Square, 0.0F},
            {660.0F, 660.0F, 0.05F, 0.2F, wope::SynthWaveform::Triangle, 0.05F},
        }};
        uninit_audio.play_sequence(seq, 1.0F);
        uninit_audio.play_sequence({}, 1.0F);
        uninit_audio.play_sequence(seq, std::numeric_limits<wope::f32>::quiet_NaN());
        uninit_audio.play_sequence(seq, -1.0F);
    }

    // 106. Review hardening regressions across UniformGrid2D, resolve_circle_tilemap, PixelBuffer,
    //      FloatingTextBuffer, BannerState, ModalInputLock, AudioDevice, and UI/FX helpers.
    {
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        const wope::f32 kInf = std::numeric_limits<wope::f32>::infinity();

        // 106a. UniformGrid2D: world_origin, out-of-bounds query early-exit, extreme float safety.
        wope::spatial::UniformGrid2D neg_grid(256.0F, 256.0F, 32.0F, {-128.0F, -128.0F});
        if (neg_grid.empty() || neg_grid.origin().x != -128.0F || neg_grid.origin().y != -128.0F) {
            return 106;
        }
        neg_grid.insert(7U, {-110.0F, -110.0F});
        neg_grid.insert(8U, {1.0e12F, -1.0e12F});
        wope::u32 oob_hits = 0U;
        neg_grid.query_aabb({-300.0F, -300.0F}, {-200.0F, -200.0F},
                            [&](wope::u32) { ++oob_hits; });
        if (oob_hits != 0U) {
            return 106;
        }
        bool found_neg = false;
        neg_grid.query_radius({-112.0F, -112.0F}, 8.0F, [&](wope::u32 id) {
            if (id == 7U) {
                found_neg = true;
            }
        });
        if (!found_neg) {
            return 106;
        }
        // Extreme grid size must fail safely to empty rather than overflowing u32.
        neg_grid.configure(1.0e12F, 1.0e12F, 1.0F);
        if (!neg_grid.empty()) {
            return 106;
        }

        // 106b. resolve_circle_tilemap: concave 2-tile L-corner & extreme unclamped coords.
        wope::components::TilemapComponent corner_map{};
        corner_map.width = 4U;
        corner_map.height = 4U;
        corner_map.tile_size = 16U;
        corner_map.tiles.assign(16U, 0U);
        corner_map.solid_tiles = {0U, wope::tile_flag::kSolid};
        // Solid tiles at (2, 1) and (1, 2) forming an inner L-corner around tile (1, 1) [16..32)^2.
        corner_map.tiles[1U * 4U + 2U] = 1U;
        corner_map.tiles[2U * 4U + 1U] = 1U;
        const wope::Vec2 resolved =
            wope::spatial::resolve_circle_tilemap(corner_map, {30.0F, 30.0F}, 6.0F);
        if (resolved.x > 26.01F || resolved.y > 26.01F) {
            return 106;
        }
        const wope::Vec2 far_pos = wope::spatial::resolve_circle_tilemap(
            corner_map, {1.0e12F, -1.0e12F}, 6.0F, wope::tile_flag::kSolid, false);
        if (!std::isfinite(far_pos.x) || !std::isfinite(far_pos.y)) {
            return 106;
        }

        // 106c. PixelBuffer::outline_region honors cutout alpha threshold (>= 128).
        wope::PixelBuffer cutout_pb(5U, 5U);
        cutout_pb.set_pixel(2, 2, {200U, 50U, 50U, 64U});  // below cutout threshold -> ignored
        cutout_pb.outline({10U, 10U, 10U, 255U}, false);
        if (cutout_pb.get_pixel(2, 1).a != 0U) {
            return 106;
        }
        cutout_pb.set_pixel(2, 2, {200U, 50U, 50U, 128U});  // at cutout threshold -> outlined
        cutout_pb.outline({10U, 10U, 10U, 255U}, false);
        if (cutout_pb.get_pixel(2, 1).a != 255U) {
            return 106;
        }

        // 106d. FloatingTextBuffer at_oldest/for_each ring order & NaN/Inf resilience.
        wope::fx::FloatingTextBuffer ftb(3U);
        ftb.emit({.pos = {kNaN, 0.0F}, .text = "BAD", .life = 1.0F});
        ftb.emit({.pos = {0.0F, 0.0F}, .text = "BAD", .life = kNaN});
        ftb.emit({.pos = {0.0F, 0.0F}, .text = "BAD", .life = kInf});
        if (!ftb.empty()) {
            return 106;
        }
        for (int i = 1; i <= 5; ++i) {
            ftb.emit({.pos = {static_cast<wope::f32>(i), 0.0F},
                      .vel = {kNaN, kInf},
                      .text = std::to_string(i),
                      .life = 1.0F});
        }
        if (ftb.size() != 3U || ftb.at_oldest(0U).text != "3" || ftb.at_oldest(2U).text != "5") {
            return 106;
        }
        wope::usize seen = 0U;
        ftb.for_each([&](const wope::fx::FloatingText& t) {
            if (std::isfinite(t.vel.x) && std::isfinite(t.vel.y)) {
                ++seen;
            }
        });
        if (seen != 3U) {
            return 106;
        }
        ftb.update(kNaN, kNaN);
        ftb.update(0.1F, kNaN);
        if (ftb.size() != 3U || !std::isfinite(ftb.at_oldest(0U).pos.x)) {
            return 106;
        }

        // 106e. BannerState & ModalInputLock reject +Inf / NaN durations.
        wope::ui::BannerState inf_banner{};
        inf_banner.show("INF", kInf, {255U, 255U, 255U, 255U});
        if (inf_banner.active()) {
            return 106;
        }
        wope::ModalInputLock inf_lock{};
        inf_lock.lock(kInf);
        if (!inf_lock.ready()) {
            return 106;
        }
        inf_lock.lock(0.5F);
        inf_lock.update(kNaN);
        if (inf_lock.ready()) {
            return 106;
        }

        // 106f. AudioDevice::synthesize_tone_samples produces finite samples for NaN/Inf inputs.
        std::array<wope::f32, 64> samples{};
        wope::AudioDevice::synthesize_tone_samples(
            wope::ToneParams{
                .freq_start_hz = kNaN,
                .freq_end_hz = kInf,
                .duration_sec = 0.05F,
                .volume = 0.5F,
                .waveform = wope::SynthWaveform::Square,
                .delay_sec = kNaN,
            },
            22050U, samples.data(), samples.size());
        for (wope::f32 s : samples) {
            if (!std::isfinite(s) || s < -1.0F || s > 1.0F) {
                return 106;
            }
        }

        // 106g. Extreme radius pulse ring & edge-clamped progress markers on dummy renderer.
        wope::Renderer dummy_renderer{};
        wope::fx::draw_pulse_ring(dummy_renderer, {100.0F, 100.0F}, 1.0e12F, 0.5F,
                                  {255U, 0U, 0U, 255U});
        const std::array<wope::f32, 2> edge_markers{0.0001F, 0.9999F};
        wope::ui::draw_marked_progress_bar(dummy_renderer, {0.0F, 0.0F, 40.0F, 8.0F}, 0.5F,
                                           {255U, 0U, 0U, 255U}, {0U, 0U, 0U, 255U},
                                           {255U, 255U, 255U, 255U}, edge_markers,
                                           {255U, 255U, 0U, 255U});
        wope::ui::BannerState ok_banner{};
        ok_banner.show("OK", 1.0F, {255U, 255U, 255U, 255U});
        wope::ui::draw_banner(dummy_renderer, ok_banner, kNaN, 10.0F, 100.0F, {0U, 0U, 0U, 255U});

        // 106h. resolve_circle_tilemap escapes inward from a solid perimeter wall column.
        wope::components::TilemapComponent wall_map{};
        wall_map.width = 4U;
        wall_map.height = 4U;
        wall_map.tile_size = 16U;
        wall_map.tiles.assign(16U, 0U);
        wall_map.solid_tiles = {0U, wope::tile_flag::kSolid};
        for (wope::u32 ty = 0U; ty < 4U; ++ty) {
            wall_map.tiles[ty * 4U + 0U] = 1U;  // solid left perimeter column
        }
        const wope::Vec2 escaped =
            wope::spatial::resolve_circle_tilemap(wall_map, {2.0F, 24.0F}, 6.0F);
        if (escaped.x < 21.99F || std::abs(escaped.y - 24.0F) > 0.01F) {
            return 106;
        }

        // 106i. UniformGrid2D exact max-boundary point query finds item placed on max edge.
        wope::spatial::UniformGrid2D edge_grid(256.0F, 256.0F, 32.0F, {-128.0F, -128.0F});
        edge_grid.insert(42U, {128.0F, 128.0F});
        bool found_edge = false;
        edge_grid.query_radius({128.0F, 128.0F}, 0.0F, [&](wope::u32 id) {
            if (id == 42U) {
                found_edge = true;
            }
        });
        if (!found_edge) {
            return 106;
        }

        // 106j. AudioDevice::synthesize_tone_samples handles huge sample_rate without u32 overflow.
        std::array<wope::f32, 16> huge_sr_samples{};
        wope::AudioDevice::synthesize_tone_samples(
            wope::ToneParams{
                .freq_start_hz = 440.0F,
                .freq_end_hz = 440.0F,
                .duration_sec = 30.0F,
                .volume = 0.25F,
                .waveform = wope::SynthWaveform::Triangle,
                .delay_sec = 30.0F,
            },
            1000000000U, huge_sr_samples.data(), huge_sr_samples.size());
        for (wope::f32 s : huge_sr_samples) {
            if (!std::isfinite(s) || s < -1.0F || s > 1.0F) {
                return 106;
            }
        }

        // 106k. draw_banner truncates long text cleanly on narrow max_width without crashing.
        wope::ui::BannerState long_banner{};
        long_banner.show("LORD MALAKOR HAS AWAKENED IN THE CRIMSON CITADEL", 2.0F,
                         {250U, 210U, 68U, 255U});
        wope::ui::draw_banner(dummy_renderer, long_banner, 160.0F, 30.0F, 48.0F,
                              {16U, 14U, 24U, 255U});
        wope::ui::draw_banner(dummy_renderer, long_banner, 160.0F, 30.0F, 6.0F,
                              {16U, 14U, 24U, 255U});
    }

    // 107. Engine 3D math & CPU Rasterizer3D (perspective foreshortening, Z-buffer occlusion, cutout textures)
    {
        const wope::Vec3 x_axis{1.0F, 0.0F, 0.0F};
        const wope::Vec3 y_axis{0.0F, 1.0F, 0.0F};
        const wope::Vec3 z_axis = wope::cross(x_axis, y_axis);
        if (std::abs(z_axis.x) > 1.0e-5F || std::abs(z_axis.y) > 1.0e-5F ||
            std::abs(z_axis.z - 1.0F) > 1.0e-5F) {
            return 107;
        }

        // Top-down perspective camera looking from South-Up toward origin.
        wope::Camera3D cam{};
        cam.eye = {0.0F, 12.0F, 10.0F};
        cam.target = {0.0F, 0.0F, 0.0F};
        cam.up = {0.0F, 1.0F, 0.0F};
        cam.fov_y_rad = 0.75F;
        cam.near_z = 0.5F;
        cam.far_z = 80.0F;

        // Near horizontal segment (z = +4) must project wider in pixels than far segment (z = -4).
        wope::Vec2 near_l{}, near_r{}, far_l{}, far_r{};
        if (!cam.project_to_screen({-2.0F, 0.0F, 4.0F}, 128U, 128U, near_l) ||
            !cam.project_to_screen({2.0F, 0.0F, 4.0F}, 128U, 128U, near_r) ||
            !cam.project_to_screen({-2.0F, 0.0F, -4.0F}, 128U, 128U, far_l) ||
            !cam.project_to_screen({2.0F, 0.0F, -4.0F}, 128U, 128U, far_r)) {
            return 107;
        }
        const wope::f32 near_span = near_r.x - near_l.x;
        const wope::f32 far_span = far_r.x - far_l.x;
        if (near_span <= far_span * 1.15F || near_l.y <= far_l.y) {
            return 107;
        }

        // Z-buffer occlusion: draw closer green box first, then farther red box behind it;
        // center pixel must remain green!
        wope::Rasterizer3D rast(96U, 96U);
        rast.set_camera(wope::Camera3D{
            .eye = {0.0F, 0.0F, 8.0F},
            .target = {0.0F, 0.0F, 0.0F},
            .up = {0.0F, 1.0F, 0.0F},
            .fov_y_rad = 0.80F,
            .near_z = 0.5F,
            .far_z = 50.0F,
        });
        rast.clear({10U, 12U, 16U, 255U});

        wope::Mesh3D box{};
        box.append_box({0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 1.0F}, {255U, 255U, 255U, 255U});

        rast.draw_mesh(box, wope::DrawParams3D{
                                .model = wope::mat4_translation({0.0F, 0.0F, 2.0F}),
                                .tint = {24U, 220U, 48U, 255U},
                                .unlit = true,
                            });
        rast.draw_mesh(box, wope::DrawParams3D{
                                .model = wope::mat4_translation({0.0F, 0.0F, -2.0F}) *
                                         wope::mat4_scale({2.5F, 2.5F, 1.0F}),
                                .tint = {230U, 30U, 30U, 255U},
                                .unlit = true,
                            });

        const wope::Color center_px = rast.color_buffer().get_pixel(48, 48);
        if (center_px.g < 180U || center_px.r > 60U) {
            return 107;
        }
        if (rast.stats().triangles_rasterized == 0U || rast.stats().pixels_shaded == 0U) {
            return 107;
        }

        // Degenerate mat4_look_at inputs (eye == target, or view direction parallel to up)
        // must produce finite, non-zero orthonormal basis matrices rather than NaNs.
        const auto check_finite_mat4 = [](const wope::Mat4& m) noexcept -> bool {
            for (wope::f32 v : m.elements) {
                if (!std::isfinite(v)) {
                    return false;
                }
            }
            const auto row_len = [&](wope::usize r) noexcept -> wope::f32 {
                const wope::f32 a = m.elements[0U * 4U + r];
                const wope::f32 b = m.elements[1U * 4U + r];
                const wope::f32 c = m.elements[2U * 4U + r];
                return std::sqrt(a * a + b * b + c * c);
            };
            return std::abs(row_len(0U) - 1.0F) < 1.0e-3F &&
                   std::abs(row_len(1U) - 1.0F) < 1.0e-3F &&
                   std::abs(row_len(2U) - 1.0F) < 1.0e-3F;
        };
        if (!check_finite_mat4(wope::mat4_look_at({1.0F, 2.0F, 3.0F}, {1.0F, 2.0F, 3.0F},
                                                  {0.0F, 1.0F, 0.0F})) ||
            !check_finite_mat4(wope::mat4_look_at({0.0F, 10.0F, 0.0F}, {0.0F, 0.0F, 0.0F},
                                                  {0.0F, 1.0F, 0.0F})) ||
            !check_finite_mat4(wope::mat4_look_at({0.0F, 0.0F, 5.0F}, {0.0F, 0.0F, 0.0F},
                                                  {0.0F, 0.0F, 0.0F}))) {
            return 107;
        }

        // Near-plane clipping: triangles straddling behind the camera (clip w < 0) must not be
        // falsely frustum-culled and must rasterize visible front portions accurately.
        rast.set_camera(wope::Camera3D{
            .eye = {0.0F, 0.0F, 5.0F},
            .target = {0.0F, 0.0F, 0.0F},
            .up = {0.0F, 1.0F, 0.0F},
            .fov_y_rad = 0.80F,
            .near_z = 1.0F,
            .far_z = 50.0F,
        });

        const auto make_v = [](wope::Vec3 pos, wope::Color col) noexcept -> wope::Vertex3D {
            return wope::Vertex3D{
                .position = pos,
                .normal = {0.0F, 0.0F, 1.0F},
                .uv = {0.0F, 0.0F},
                .color = col,
            };
        };

        // Case A: 1 vertex behind camera (z = 7 > eye.z = 5 -> clip w < 0), 2 vertices in front.
        rast.clear({10U, 12U, 16U, 255U});
        wope::Mesh3D straddle_one{};
        const wope::Color cyan_col{32U, 210U, 240U, 255U};
        straddle_one.append_triangle(make_v({-3.0F, -2.0F, 0.0F}, cyan_col),
                                     make_v({3.0F, -2.0F, 0.0F}, cyan_col),
                                     make_v({0.0F, 4.0F, 7.0F}, cyan_col));
        rast.draw_mesh(straddle_one, wope::DrawParams3D{.unlit = true});
        const wope::Color clip1_px = rast.color_buffer().get_pixel(48, 48);
        if (clip1_px.b < 180U || clip1_px.g < 160U || rast.stats().triangles_rasterized == 0U) {
            return 107;
        }

        // Case B: 2 vertices behind camera (z = 7 -> clip w < 0), 1 vertex in front.
        rast.clear({10U, 12U, 16U, 255U});
        wope::Mesh3D straddle_two{};
        const wope::Color gold_col{240U, 180U, 40U, 255U};
        straddle_two.append_triangle(make_v({0.0F, -3.0F, 0.0F}, gold_col),
                                     make_v({6.0F, 4.0F, 7.0F}, gold_col),
                                     make_v({-6.0F, 4.0F, 7.0F}, gold_col));
        rast.draw_mesh(straddle_two, wope::DrawParams3D{.unlit = true});
        const wope::Color clip2_px = rast.color_buffer().get_pixel(48, 48);
        if (clip2_px.r < 180U || clip2_px.g < 140U || rast.stats().triangles_rasterized == 0U) {
            return 107;
        }
    }

    // 108. Promoted 3D engine utilities (Texture3D, OrbitCameraRig3D, ParticleBuffer3D,
    //      tilemap3d extrusion, draw_contact_shadow, Viewport3D) & shared multiplayer lobby UI.
    {
        // 108a. Texture3D copy safety: copy owns independent PixelBuffer storage and valid view().
        wope::PixelBuffer tex_pb(4U, 4U, wope::Color{40U, 180U, 220U, 255U});
        wope::Texture3D tex_a{std::move(tex_pb), true};
        wope::Texture3D tex_b = tex_a;
        if (!tex_a.valid() || !tex_b.valid() || tex_a.view().rgba_pixels == tex_b.view().rgba_pixels ||
            !tex_b.view().valid() || tex_b.width() != 4U || tex_b.height() != 4U) {
            return 108;
        }

        // 108b. OrbitCameraRig3D preset blending, follow bias, trauma shake, and NaN guards.
        wope::OrbitCameraRig3D rig{};
        rig.set_anchor_focus({10.0F, 0.0F, 10.0F});
        rig.set_target_preset(wope::OrbitCameraPreset3D{
            .pitch_deg = 60.0F,
            .yaw_deg = 0.0F,
            .distance = 30.0F,
            .fov_deg = 40.0F,
            .follow_weight = 0.5F,
        });
        rig.snap_to_target();
        const wope::Camera3D cam_a = rig.build_camera();
        rig.set_target_preset(wope::OrbitCameraPreset3D{
            .pitch_deg = 45.0F,
            .yaw_deg = 15.0F,
            .distance = 22.0F,
            .fov_deg = 48.0F,
            .follow_weight = 0.5F,
        });
        const wope::Vec3 follow_pt{16.0F, 0.0F, 14.0F};
        rig.add_trauma(0.5F);
        rig.add_trauma(std::numeric_limits<wope::f32>::quiet_NaN());
        for (int i = 0; i < 30; ++i) {
            rig.update(1.0F / 60.0F, &follow_pt);
        }
        const wope::Camera3D cam_b = rig.build_camera();
        if (wope::distance(cam_a.eye, cam_b.eye) < 2.0F || rig.current_focus().x <= 10.5F ||
            rig.trauma() >= 0.5F) {
            return 108;
        }
        rig.clear_trauma();
        if (rig.trauma() != 0.0F) {
            return 108;
        }

        // 108c. ParticleBuffer3D O(1) ring cap, bounce physics, expiration, and Rasterizer3D render.
        wope::fx::ParticleBuffer3D pbuf(12U, 0x1234ULL);
        pbuf.emit_burst(wope::fx::ParticleBurstParams3D{
            .origin = {0.0F, 1.0F, 0.0F},
            .count = 20U,
            .speed = 3.0F,
            .size = 0.35F,
            .min_life = 0.25F,
            .max_life = 0.30F,
            .gravity = 12.0F,
            .unlit = true,
        });
        if (pbuf.size() != 12U) {
            return 108;
        }
        pbuf.update(0.05F);
        wope::Rasterizer3D rast(64U, 64U);
        rast.set_camera(wope::Camera3D{
            .eye = {0.0F, 5.0F, 6.0F},
            .target = {0.0F, 0.5F, 0.0F},
            .up = {0.0F, 1.0F, 0.0F},
            .fov_y_rad = 0.75F,
            .near_z = 0.5F,
            .far_z = 40.0F,
        });
        rast.clear({12U, 14U, 18U, 255U});

        // Ground plane via append_plane_xz + Bayer cutout contact shadow + 3D particles.
        wope::Mesh3D floor_mesh{};
        floor_mesh.append_plane_xz({0.0F, 0.0F, 0.0F}, {4.0F, 4.0F}, {220U, 220U, 220U, 255U});
        rast.draw_mesh(floor_mesh, wope::DrawParams3D{.unlit = true});
        const wope::u32 px_before_shadow = rast.stats().pixels_shaded;
        rast.draw_contact_shadow({0.0F, 0.0F, 0.0F}, 2.0F, 2.0F);
        rast.draw_contact_shadow({0.0F, 0.0F, 0.0F}, -1.0F, 1.0F);  // degenerate guard
        const wope::u32 px_after_shadow = rast.stats().pixels_shaded;
        pbuf.render(rast);
        if (px_after_shadow <= px_before_shadow || rast.stats().pixels_shaded <= px_after_shadow) {
            return 108;
        }
        for (int i = 0; i < 10; ++i) {
            pbuf.update(0.05F);
        }
        if (!pbuf.empty()) {
            return 108;
        }

        // 108d. tilemap3d neighbor-culled wall mask & recessed basin bank generation.
        wope::components::TilemapComponent tmap{};
        tmap.width = 3U;
        tmap.height = 3U;
        tmap.tile_size = 8U;
        tmap.tiles = {
            0U, 1U, 0U,
            1U, 1U, 1U,
            0U, 2U, 2U,
        };
        const auto is_wall = [](wope::u16 t) noexcept { return t == 1U; };
        const wope::u8 center_mask = wope::tilemap3d::compute_wall_face_mask(tmap, 1, 1, is_wall);
        // Center (1,1) has walls on N/W/E and water on S -> only Top + PosZ exposed.
        if (center_mask != (wope::box_face::kPosY | wope::box_face::kPosZ)) {
            return 108;
        }
        wope::Mesh3D water_surf{};
        wope::Mesh3D water_banks{};
        const auto is_water = [](wope::u16 t) noexcept { return t == 2U; };
        wope::tilemap3d::append_recessed_tile_surface(water_surf, 1, 2, -0.3F);
        wope::tilemap3d::append_recessed_tile_banks(water_banks, tmap, 1, 2, -0.4F, 0.0F,
                                                    is_water);
        // Cell (1,2) borders water only on East (2,2) -> 3 bank quads (N, S, W) = 18 indices.
        if (water_surf.indices.size() != 6U || water_banks.indices.size() != 18U) {
            return 108;
        }

        // 108e. Viewport3D safe guards on uninitialized Renderer.
        wope::Renderer dummy_renderer{};
        wope::Viewport3D vp3d{};
        if (vp3d.initialize(dummy_renderer, 64U, 64U) ||
            vp3d.present(dummy_renderer, rast, {0.0F, 0.0F, 64.0F, 64.0F}) || vp3d.valid()) {
            return 108;
        }
        vp3d.shutdown(dummy_renderer);

        // 108f. session_state_label & shared draw_multiplayer_lobby overlay.
        if (std::string_view(wope::net::session_state_label(wope::net::SessionState::Idle)) !=
                "IDLE" ||
            std::string_view(wope::net::session_state_label(wope::net::SessionState::Lobby)) !=
                "LOBBY" ||
            std::string_view(
                wope::net::session_state_label(wope::net::SessionState::Disconnected)) !=
                "DISCONNECTED") {
            return 108;
        }
        struct DummySim final : wope::net::ISimulation {
            void advance_tick(wope::u32, std::span<const wope::PlayerInputFrame>) override {}
            void save_state(wope::net::ByteWriter&) const override {}
            bool load_state(wope::net::ByteReader&) override { return true; }
        };
        DummySim dummy_sim{};
        wope::net::WebTransport dummy_tp{1U};
        wope::net::OnlineController dummy_online{dummy_tp, dummy_sim};
        (void)dummy_online.host_room("WOPE", 0U);
        const std::array<wope::Color, 4> lobby_accents = {{
            {238U, 174U, 46U, 255U},
            {88U, 218U, 94U, 255U},
            {66U, 198U, 252U, 255U},
            {228U, 88U, 174U, 255U},
        }};
        wope::ui::draw_multiplayer_lobby(
            dummy_renderer, dummy_online,
            wope::ui::LobbyOverlayConfig{
                .panel_rect = {24.0F, 32.0F, 240.0F, 180.0F},
                .title = "TEST LOBBY",
                .subtitle = "STAGE 1",
                .slot_count = 4U,
                .slot_accent_colors = lobby_accents,
            });
        // Degenerate panel rect safely no-ops; empty string_view labels (nullptr data) and 8-slot
        // compact panels must render cleanly without UB or footer overlap.
        wope::ui::draw_multiplayer_lobby(
            dummy_renderer, dummy_online,
            wope::ui::LobbyOverlayConfig{.panel_rect = {0.0F, 0.0F, 10.0F, 10.0F}});
        wope::ui::draw_multiplayer_lobby(
            dummy_renderer, dummy_online,
            wope::ui::LobbyOverlayConfig{
                .panel_rect = {24.0F, 32.0F, 208.0F, 174.0F},
                .slot_count = 8U,
                .occupied_label = {},
                .empty_label = {},
            });
        dummy_online.shutdown();

        // 108g. Regression checks: OrbitCameraRig3D shortest-arc yaw wrap & NaN preset safety,
        //       ParticleBuffer3D NaN rejection, and tilemap3d degenerate size/height guards.
        const wope::f32 kNaN3D = std::numeric_limits<wope::f32>::quiet_NaN();
        wope::OrbitCameraRig3D yaw_rig{};
        yaw_rig.set_anchor_focus({0.0F, 0.0F, 0.0F});
        yaw_rig.set_target_preset(wope::OrbitCameraPreset3D{.pitch_deg = 45.0F, .yaw_deg = 350.0F, .distance = 20.0F});
        yaw_rig.snap_to_target();
        yaw_rig.set_target_preset(wope::OrbitCameraPreset3D{.pitch_deg = 45.0F, .yaw_deg = 10.0F, .distance = 20.0F});
        yaw_rig.update(0.05F);
        const wope::Camera3D yaw_cam = yaw_rig.build_camera();
        // Crossing 350 -> 10 deg via shortest arc must keep eye.z positive (near 0 deg, not 180 deg).
        if (!std::isfinite(yaw_cam.eye.x) || !std::isfinite(yaw_cam.eye.z) || yaw_cam.eye.z <= 0.0F) {
            return 108;
        }
        yaw_rig.set_anchor_focus({kNaN3D, 0.0F, 0.0F});
        yaw_rig.set_target_preset(wope::OrbitCameraPreset3D{
            .pitch_deg = kNaN3D,
            .yaw_deg = kNaN3D,
            .distance = kNaN3D,
            .fov_deg = kNaN3D,
            .follow_weight = kNaN3D,
            .near_z = kNaN3D,
            .far_z = kNaN3D,
        });
        yaw_rig.update(0.016F);
        const wope::Camera3D nan_cam = yaw_rig.build_camera();
        if (!std::isfinite(nan_cam.eye.x) || !std::isfinite(nan_cam.eye.y) ||
            !std::isfinite(nan_cam.eye.z) || !std::isfinite(nan_cam.fov_y_rad) ||
            !std::isfinite(nan_cam.near_z) || !std::isfinite(nan_cam.far_z)) {
            return 108;
        }

        wope::fx::ParticleBuffer3D nan_pbuf(8U, 99ULL);
        nan_pbuf.emit(wope::fx::Particle3D{.life = kNaN3D, .max_life = 1.0F});
        nan_pbuf.emit(wope::fx::Particle3D{.pos = {kNaN3D, 0.0F, 0.0F}, .max_life = 1.0F});
        nan_pbuf.emit_burst(wope::fx::ParticleBurstParams3D{.origin = {kNaN3D, 0.0F, 0.0F}, .count = 4U});
        if (!nan_pbuf.empty()) {
            return 108;
        }
        nan_pbuf.emit(wope::fx::Particle3D{.pos = {0.0F, 0.1F, 0.0F}, .vel = {0.0F, -2.0F, 0.0F}, .size = 0.2F, .max_life = 0.2F});
        nan_pbuf.update(0.05F, kNaN3D, kNaN3D, kNaN3D);
        nan_pbuf.update(0.10F);
        nan_pbuf.update(0.10F);
        if (!nan_pbuf.empty()) {
            return 108;
        }

        wope::Mesh3D bad_mesh{};
        wope::tilemap3d::append_recessed_tile_surface(bad_mesh, 0, 0, 0.0F, {255U, 255U, 255U, 255U}, -1.0F);
        wope::tilemap3d::append_recessed_tile_banks(bad_mesh, tmap, 1, 2, 0.5F, 0.0F, is_water);
        wope::tilemap3d::append_recessed_tile_banks(bad_mesh, tmap, 1, 2, -0.4F, 0.0F, is_water,
                                                    {255U, 255U, 255U, 255U}, kNaN3D);
        if (!bad_mesh.empty()) {
            return 108;
        }
    }

    // 109. Periodic wrap helpers, layered ClosedSpline2D, LayeredParticleBuffer, and RenderSystem overlays.
    {
        // Periodic wrapped_delta & wrapped_distance
        if (std::abs(wope::wrapped_delta(9.5F, 0.5F, 10.0F) - 1.0F) > 1e-4F) {
            return 109;
        }
        if (std::abs(wope::wrapped_delta(0.5F, 9.5F, 10.0F) + 1.0F) > 1e-4F) {
            return 109;
        }
        if (std::abs(wope::wrapped_delta(2.0F, 33.0F, 10.0F) - 1.0F) > 1e-4F) {
            return 109;
        }
        if (std::abs(wope::wrapped_distance(9.5F, 0.5F, 10.0F) - 1.0F) > 1e-4F) {
            return 109;
        }
        if (std::abs(wope::wrapped_distance(0.0F, 5.0F, 10.0F) - 5.0F) > 1e-4F) {
            return 109;
        }
        if (std::abs(wope::wrapped_delta(2.0F, 5.0F, 0.0F) - 3.0F) > 1e-4F ||
            std::abs(wope::wrapped_distance(5.0F, 2.0F, -4.0F) - 3.0F) > 1e-4F) {
            return 109;
        }
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        const wope::f32 kInf = std::numeric_limits<wope::f32>::infinity();
        if (wope::wrapped_delta(kNaN, 1.0F, 10.0F) != 0.0F ||
            wope::wrapped_delta(1.0F, kInf, 10.0F) != 0.0F ||
            std::abs(wope::wrapped_delta(2.0F, 5.0F, kInf) - 3.0F) > 1e-4F ||
            wope::wrapped_distance(kNaN, 2.0F, 10.0F) != 0.0F) {
            return 109;
        }

        // Single-layer ClosedSpline2D (ground vs uniformly elevated).
        const std::array<wope::Vec2, 4U> flat_ctrl = {
            wope::Vec2{-40.0F, -40.0F},
            wope::Vec2{40.0F, -40.0F},
            wope::Vec2{40.0F, 40.0F},
            wope::Vec2{-40.0F, 40.0F},
        };
        const auto flat_spline = wope::ClosedSpline2D::from_catmull_rom(flat_ctrl, 64U);
        if (flat_spline.has_multiple_layers() || flat_spline.samples().size() != 64U) {
            return 109;
        }
        const std::array<wope::u8, 4U> all_elev_layers = {1U, 1U, 1U, 1U};
        const auto all_elev_spline =
            wope::ClosedSpline2D::from_catmull_rom(flat_ctrl, 16U, all_elev_layers, 32U);
        if (all_elev_spline.has_multiple_layers() || all_elev_spline.samples().size() != 16U ||
            std::abs(all_elev_spline.samples().front().elevation - 1.0F) > 1e-5F) {
            return 109;
        }

        // Layered figure-8 ClosedSpline2D crossing at origin (0, 0).
        const std::array<wope::Vec2, 8U> fig8_ctrl = {
            wope::Vec2{0.0F, 0.0F},      // ground pass through center
            wope::Vec2{50.0F, -50.0F},
            wope::Vec2{90.0F, 0.0F},
            wope::Vec2{50.0F, 50.0F},
            wope::Vec2{0.0F, 0.0F},      // overpass through center
            wope::Vec2{-50.0F, -50.0F},
            wope::Vec2{-90.0F, 0.0F},
            wope::Vec2{-50.0F, 50.0F},
        };
        const std::array<wope::u8, 8U> fig8_layers = {0U, 0U, 0U, 0U, 1U, 1U, 0U, 0U};
        auto layered_spline =
            wope::ClosedSpline2D::from_catmull_rom(fig8_ctrl, 128U, fig8_layers, 4U);
        if (!layered_spline.has_multiple_layers() || layered_spline.samples().size() != 128U) {
            return 109;
        }

        wope::usize layer0_count = 0U;
        wope::usize layer1_count = 0U;
        bool saw_ramp_elev = false;
        bool saw_full_elev = false;
        for (const auto& s : layered_spline.samples()) {
            if (s.layer == 0U) {
                ++layer0_count;
                if (s.elevation != 0.0F) {
                    return 109;
                }
            } else if (s.layer == 1U) {
                ++layer1_count;
                if (s.elevation > 0.0F && s.elevation < 1.0F) {
                    saw_ramp_elev = true;
                }
                if (std::abs(s.elevation - 1.0F) < 1e-4F) {
                    saw_full_elev = true;
                }
            } else {
                return 109;
            }
        }
        if (layer0_count == 0U || layer1_count == 0U || !saw_ramp_elev || !saw_full_elev) {
            return 109;
        }

        // O(log N) sample_at_distance accuracy, wrap-around consistency, and non-finite/boundary guards.
        const wope::f32 total_len = layered_spline.total_length();
        const auto mid_sample = layered_spline.sample_at_distance(total_len * 0.55F);
        const auto wrapped_pos = layered_spline.sample_at_distance(total_len * 1.55F);
        const auto wrapped_neg = layered_spline.sample_at_distance(total_len * -0.45F);
        const auto nan_sample = layered_spline.sample_at_distance(kNaN);
        const auto inf_sample = layered_spline.sample_at_distance(kInf);
        const auto tiny_neg_sample = layered_spline.sample_at_distance(-1e-9F);
        if (mid_sample.layer != 1U || mid_sample.elevation <= 0.0F ||
            wope::distance(mid_sample.pos, wrapped_pos.pos) > 1e-3F ||
            wope::distance(mid_sample.pos, wrapped_neg.pos) > 1e-3F ||
            std::abs(mid_sample.elevation - wrapped_pos.elevation) > 1e-4F ||
            !std::isfinite(nan_sample.pos.x) || !std::isfinite(inf_sample.pos.x) ||
            tiny_neg_sample.arc_s < 0.0F || tiny_neg_sample.arc_s >= total_len) {
            return 109;
        }

        // rotate_start_index preserves layer & elevation metadata.
        const auto before_rot = layered_spline.samples()[17U];
        layered_spline.rotate_start_index(17U);
        const auto& after_rot = layered_spline.samples()[0U];
        if (after_rot.layer != before_rot.layer ||
            std::abs(after_rot.elevation - before_rot.elevation) > 1e-5F ||
            wope::distance(after_rot.pos, before_rot.pos) > 1e-4F) {
            return 109;
        }

        // build_layer_segment_mask extends ramp overlap and strictly trims near crossings,
        // including on low-density splines (n = 32) and oversized ramp parameters (no underflow).
        const auto base_mask = layered_spline.build_layer_segment_mask(0U, 0U, 0.0F);
        const auto ramp_mask = layered_spline.build_layer_segment_mask(0U, 6U, 0.0F);
        const auto cleared_mask = layered_spline.build_layer_segment_mask(0U, 6U, 80.0F);
        wope::usize base_cnt = 0U;
        wope::usize ramp_cnt = 0U;
        wope::usize cleared_cnt = 0U;
        for (wope::usize i = 0U; i < base_mask.size(); ++i) {
            base_cnt += base_mask[i] != 0U ? 1U : 0U;
            ramp_cnt += ramp_mask[i] != 0U ? 1U : 0U;
            cleared_cnt += cleared_mask[i] != 0U ? 1U : 0U;
        }
        if (base_mask.size() != layered_spline.samples().size() || ramp_cnt <= base_cnt ||
            cleared_cnt >= ramp_cnt) {
            return 109;
        }

        const auto small_spline =
            wope::ClosedSpline2D::from_catmull_rom(fig8_ctrl, 32U, fig8_layers, 64U);
        const auto small_unclamped = small_spline.build_layer_segment_mask(0U, 3U, 0.0F);
        const auto small_cleared = small_spline.build_layer_segment_mask(0U, 3U, 80.0F);
        const auto small_huge_overlap = small_spline.build_layer_segment_mask(0U, 100U, 0.0F);
        wope::usize small_unclamped_cnt = 0U;
        wope::usize small_cleared_cnt = 0U;
        for (wope::usize i = 0U; i < small_unclamped.size(); ++i) {
            small_unclamped_cnt += small_unclamped[i] != 0U ? 1U : 0U;
            small_cleared_cnt += small_cleared[i] != 0U ? 1U : 0U;
        }
        if (small_huge_overlap.size() != 32U || small_cleared_cnt >= small_unclamped_cnt) {
            return 109;
        }

        // LayeredParticleBuffer per-layer ring isolation, update, and clear.
        wope::fx::LayeredParticleBuffer<2U> layered_fx(std::array<wope::usize, 2U>{3U, 2U});
        if (layered_fx.layer_count() != 2U || !layered_fx.empty() || layered_fx.total_size() != 0U) {
            return 109;
        }
        for (int i = 0; i < 5; ++i) {
            layered_fx.emit(0U, wope::fx::Particle{
                                    .pos = {static_cast<wope::f32>(i), 0.0F},
                                    .life = 0.5F,
                                });
        }
        for (int i = 0; i < 2; ++i) {
            layered_fx.emit(1U, wope::fx::Particle{
                                    .pos = {0.0F, static_cast<wope::f32>(i)},
                                    .life = 1.0F,
                                });
        }
        // Out-of-range layer index must be safely ignored.
        layered_fx.emit(2U, wope::fx::Particle{.life = 1.0F});
        if (layered_fx.layer(0U).size() != 3U || layered_fx.layer(1U).size() != 2U ||
            layered_fx.total_size() != 5U || layered_fx.empty()) {
            return 109;
        }
        // After 0.6s, layer 0 particles expire (life 0.5s), while layer 1 particles survive.
        layered_fx.update(0.6F);
        if (layered_fx.layer(0U).size() != 0U || layered_fx.layer(1U).size() != 2U ||
            layered_fx.total_size() != 2U) {
            return 109;
        }
        layered_fx.clear();
        if (!layered_fx.empty() || layered_fx.total_size() != 0U) {
            return 109;
        }

        // RenderSystem multi-overlay stable ordering, replacement, null callback ignore, & clear_overlays().
        wope::Renderer dummy_renderer{};
        wope::systems::RenderSystem render_sys(dummy_renderer, wope::Vec2{320.0F, 180.0F}, 1.0F);
        entt::registry reg{};
        const auto add_dummy_sprite = [&](wope::i32 sort_layer) {
            const auto e = reg.create();
            reg.emplace<wope::components::TransformComponent>(e);
            reg.emplace<wope::components::SpriteComponent>(
                e, wope::components::SpriteComponent{
                       .texture = wope::TextureHandle{.id = 1U},
                       .size = {8.0F, 8.0F},
                       .sort_layer = sort_layer,
                   });
        };
        add_dummy_sprite(-100);
        add_dummy_sprite(0);
        add_dummy_sprite(10);
        add_dummy_sprite(20);

        std::vector<int> fired_order{};
        render_sys.add_overlay_after_layer(5, nullptr);
        render_sys.add_overlay_after_layer(
            10, [&](entt::registry&, const wope::components::WorldCanvasFrame&) {
                fired_order.push_back(10);
            });
        render_sys.add_overlay_after_layer(
            -1, [&](entt::registry&, const wope::components::WorldCanvasFrame&) {
                fired_order.push_back(-1);
            });
        render_sys.add_overlay_after_layer(
            0, [&](entt::registry&, const wope::components::WorldCanvasFrame&) {
                fired_order.push_back(100);
            });
        render_sys.add_overlay_after_layer(
            0, [&](entt::registry&, const wope::components::WorldCanvasFrame&) {
                fired_order.push_back(101);
            });

        render_sys.update(reg, 0.0F);
        const std::vector<int> expected_order = {-1, 100, 101, 10};
        if (fired_order != expected_order) {
            return 109;
        }

        // set_overlay_after_layer replaces all previously registered overlays.
        fired_order.clear();
        render_sys.set_overlay_after_layer(
            5, [&](entt::registry&, const wope::components::WorldCanvasFrame&) {
                fired_order.push_back(555);
            });
        render_sys.update(reg, 0.0F);
        if (fired_order != std::vector<int>{555}) {
            return 109;
        }

        fired_order.clear();
        render_sys.clear_overlays();
        render_sys.update(reg, 0.0F);
        if (!fired_order.empty()) {
            return 109;
        }
    }

    // 110. ClosedSpline2D inverse projection (project_point & project_point_near).
    {
        // Empty spline safety.
        const wope::ClosedSpline2D empty_spline{};
        const auto empty_proj = empty_spline.project_point({10.0F, 20.0F});
        const auto empty_near = empty_spline.project_point_near({10.0F, 20.0F}, 5U, 3U);
        if (empty_proj.signed_offset != 0.0F || empty_near.signed_offset != 0.0F) {
            return 110;
        }

        // Smooth circular-like loop for exact signed lateral offset verification.
        const std::array<wope::Vec2, 8U> ring_ctrl = {
            wope::Vec2{100.0F, 0.0F},   wope::Vec2{70.7F, 70.7F},  wope::Vec2{0.0F, 100.0F},
            wope::Vec2{-70.7F, 70.7F},  wope::Vec2{-100.0F, 0.0F}, wope::Vec2{-70.7F, -70.7F},
            wope::Vec2{0.0F, -100.0F},  wope::Vec2{70.7F, -70.7F},
        };
        const auto ring = wope::ClosedSpline2D::from_catmull_rom(ring_ctrl, 64U);

        // On-spline query across the 0 <-> n-1 seam.
        const auto seam_pt =
            wope::lerp(ring.samples()[63U].pos, ring.samples()[0U].pos, 0.5F);
        const auto seam_global = ring.project_point(seam_pt);
        const auto seam_near = ring.project_point_near(seam_pt, 0U, 2U);
        if (seam_global.segment_index != 63U || seam_near.segment_index != 63U ||
            seam_global.distance_sq > 1e-4F ||
            std::abs(seam_global.segment_t - 0.5F) > 1e-2F ||
            std::abs(seam_global.signed_offset) > 1e-2F ||
            seam_near.sample.arc_s < 0.0F || seam_near.sample.arc_s >= ring.total_length()) {
            return 110;
        }

        // Positive and negative lateral offset along normal.
        const auto& ref_smp = ring.samples()[16U];
        const auto pos_proj = ring.project_point(ref_smp.pos + ref_smp.normal * 12.0F);
        const auto neg_proj = ring.project_point(ref_smp.pos - ref_smp.normal * 12.0F);
        const auto near_oversized =
            ring.project_point_near(ref_smp.pos + ref_smp.normal * 12.0F, 200U, 1000U);
        if (std::abs(pos_proj.signed_offset - 12.0F) > 0.35F ||
            std::abs(neg_proj.signed_offset + 12.0F) > 0.35F ||
            std::abs(near_oversized.signed_offset - pos_proj.signed_offset) > 1e-4F) {
            return 110;
        }

        // Non-finite query safety.
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        const auto nan_proj = ring.project_point({kNaN, 0.0F});
        const auto nan_near = ring.project_point_near({0.0F, kNaN}, 10U, 3U);
        if (!std::isfinite(nan_proj.sample.pos.x) || !std::isfinite(nan_near.sample.pos.y)) {
            return 110;
        }

        // Layered figure-8 crossing: seeded project_point_near disambiguates Layer 0 vs Layer 1
        // at the shared (0, 0) crossing point.
        const std::array<wope::Vec2, 8U> fig8_ctrl = {
            wope::Vec2{0.0F, 0.0F},     wope::Vec2{50.0F, -50.0F}, wope::Vec2{90.0F, 0.0F},
            wope::Vec2{50.0F, 50.0F},   wope::Vec2{0.0F, 0.0F},    wope::Vec2{-50.0F, -50.0F},
            wope::Vec2{-90.0F, 0.0F},   wope::Vec2{-50.0F, 50.0F},
        };
        const std::array<wope::u8, 8U> fig8_layers = {0U, 0U, 0U, 0U, 1U, 1U, 0U, 0U};
        const auto fig8 = wope::ClosedSpline2D::from_catmull_rom(fig8_ctrl, 128U, fig8_layers, 4U);
        const auto ground_cross = fig8.project_point_near({0.0F, 0.0F}, 0U, 4U);
        const auto over_cross = fig8.project_point_near({0.0F, 0.0F}, 64U, 4U);
        if (ground_cross.sample.layer != 0U || ground_cross.sample.elevation != 0.0F ||
            over_cross.sample.layer != 1U || over_cross.sample.elevation <= 0.5F ||
            ground_cross.distance_sq > 4.0F || over_cross.distance_sq > 4.0F) {
            return 110;
        }

        // Extreme finite coordinates & degenerate zero-length spline segments remain safe and finite.
        const auto far_proj = ring.project_point({1.0e16F, 0.0F});
        if (!std::isfinite(far_proj.signed_offset) || std::abs(far_proj.signed_offset) < 1.0e15F) {
            return 110;
        }
        const std::array<wope::Vec2, 4U> degen_ctrl = {
            wope::Vec2{5.0F, 5.0F},
            wope::Vec2{5.0F, 5.0F},
            wope::Vec2{5.0F, 5.0F},
            wope::Vec2{5.0F, 5.0F},
        };
        const auto degen_spline = wope::ClosedSpline2D::from_catmull_rom(degen_ctrl, 8U);
        const auto degen_proj = degen_spline.project_point({5.0F, 9.0F});
        if (!std::isfinite(degen_proj.signed_offset) ||
            std::abs(degen_proj.signed_offset - 4.0F) > 1e-3F) {
            return 110;
        }
    }

    // 111. High-FPS interpolation primitives (exp_decay_factor, TimeStep, World::time,
    //      Input fixed-tick edge latching, VSyncMode, OrbitCameraRig3D alpha interpolation).
    {
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        const wope::f32 kInf = std::numeric_limits<wope::f32>::infinity();

        // 111a. exp_decay_factor guards, exact value, clamping, and framerate invariance.
        if (wope::exp_decay_factor(0.0F, 0.016F) != 0.0F ||
            wope::exp_decay_factor(-5.0F, 0.016F) != 0.0F ||
            wope::exp_decay_factor(5.0F, 0.0F) != 0.0F ||
            wope::exp_decay_factor(5.0F, -0.016F) != 0.0F ||
            wope::exp_decay_factor(kNaN, 0.016F) != 0.0F ||
            wope::exp_decay_factor(5.0F, kNaN) != 0.0F ||
            wope::exp_decay_factor(kInf, 0.016F) != 0.0F ||
            wope::exp_decay_factor(5.0F, kInf) != 0.0F) {
            return 111;
        }
        const wope::f32 decay_full = wope::exp_decay_factor(8.0F, 1.0F / 60.0F);
        const wope::f32 decay_half = wope::exp_decay_factor(8.0F, 1.0F / 120.0F);
        const wope::f32 expected_full = 1.0F - std::exp(-8.0F / 60.0F);
        const wope::f32 composed_two_halves =
            1.0F - (1.0F - decay_half) * (1.0F - decay_half);
        if (std::abs(decay_full - expected_full) > 1e-5F ||
            std::abs(composed_two_halves - decay_full) > 1e-5F ||
            wope::exp_decay_factor(1.0e6F, 100.0F) != 1.0F) {
            return 111;
        }

        // 111b. TimeStep defaults & World::set_time / World::time backed by registry ctx.
        wope::TimeStep ts{};
        if (ts.raw_delta_seconds != 0.0F || ts.interpolation_alpha != 1.0F ||
            ts.accumulator_seconds != 0.0 || ts.fixed_tick_count != 0U ||
            ts.fixed_steps_this_frame != 0U) {
            return 111;
        }
        ts.delta_seconds = 1.0F / 240.0F;
        ts.raw_delta_seconds = 1.0F / 240.0F;
        ts.interpolation_alpha = 0.25F;
        ts.accumulator_seconds = 0.0041666667;
        ts.fixed_tick_count = 42U;
        ts.fixed_steps_this_frame = 0U;

        wope::ecs::World time_world{};
        time_world.set_time(ts);
        const auto& wt = time_world.time();
        const auto* ctx_ts = time_world.registry().ctx().find<wope::TimeStep>();
        if (ctx_ts == nullptr || std::abs(wt.interpolation_alpha - 0.25F) > 1e-6F ||
            wt.fixed_tick_count != 42U || ctx_ts->fixed_tick_count != 42U ||
            std::abs(ctx_ts->interpolation_alpha - 0.25F) > 1e-6F) {
            return 111;
        }

        // 111c. Input fixed-tick edge latching: 0-tick preservation & multi-tick single-fire.
        wope::Input latched_in{};
        latched_in.set_gamepad_connected(0U, true);

        // Render frame 1 (0 fixed ticks): press Space + South + scroll +1.0.
        latched_in.begin_frame();
        latched_in.set_key_state(wope::KeyCode::Space, true);
        latched_in.set_gamepad_button(0U, wope::GamepadButton::South, true);
        latched_in.add_scroll_delta(1.0F);
        if (!latched_in.is_key_pressed(wope::KeyCode::Space) ||
            !latched_in.is_key_pressed_fixed(wope::KeyCode::Space) ||
            !latched_in.is_gamepad_pressed_fixed(0U, wope::GamepadButton::South) ||
            std::abs(latched_in.scroll_delta_fixed() - 1.0F) > 1e-6F) {
            return 111;
        }

        // Render frame 2 (0 fixed ticks): begin_frame() clears render-rate edges, NOT fixed latches.
        // Releasing Space & South here latches released while preserving earlier pressed latch.
        latched_in.begin_frame();
        latched_in.set_key_state(wope::KeyCode::Space, false);
        latched_in.set_gamepad_button(0U, wope::GamepadButton::South, false);
        latched_in.add_scroll_delta(0.5F);
        if (latched_in.is_key_pressed(wope::KeyCode::Space) ||
            !latched_in.is_key_pressed_fixed(wope::KeyCode::Space) ||
            !latched_in.is_key_released_fixed(wope::KeyCode::Space) ||
            !latched_in.is_gamepad_pressed_fixed(0U, wope::GamepadButton::South) ||
            !latched_in.is_gamepad_released_fixed(0U, wope::GamepadButton::South) ||
            std::abs(latched_in.scroll_delta_fixed() - 1.5F) > 1e-6F) {
            return 111;
        }

        // Render frame 3 (2 catch-up fixed ticks): tick 1 consumes all latched edges; tick 2 sees none.
        latched_in.consume_fixed_tick();
        if (latched_in.is_key_pressed_fixed(wope::KeyCode::Space) ||
            latched_in.is_key_released_fixed(wope::KeyCode::Space) ||
            latched_in.is_gamepad_pressed_fixed(0U, wope::GamepadButton::South) ||
            latched_in.is_gamepad_released_fixed(0U, wope::GamepadButton::South) ||
            latched_in.scroll_delta_fixed() != 0.0F) {
            return 111;
        }

        // 111d. VSyncMode enum integer values & Renderer initial mode tracking.
        if (static_cast<wope::i8>(wope::VSyncMode::Disabled) != 0 ||
            static_cast<wope::i8>(wope::VSyncMode::Enabled) != 1 ||
            static_cast<wope::i8>(wope::VSyncMode::Adaptive) != -1) {
            return 111;
        }
        wope::Renderer r_off(wope::RendererConfig{.vsync = false});
        wope::Renderer r_on(wope::RendererConfig{.vsync = true});
        wope::Renderer r_adapt(wope::RendererConfig{.vsync = true, .adaptive_vsync = true});
        if (r_off.vsync_mode() != wope::VSyncMode::Disabled ||
            r_on.vsync_mode() != wope::VSyncMode::Enabled ||
            r_adapt.vsync_mode() != wope::VSyncMode::Adaptive) {
            return 111;
        }

        // 111e. OrbitCameraRig3D capture_previous(), shortest-arc 350->10 deg yaw wrap,
        //       alpha = 0 / 0.5 / 1, and snap_to_target().
        wope::OrbitCameraRig3D interp_rig{};
        interp_rig.set_blend_speed(1000.0F);
        interp_rig.set_anchor_focus({0.0F, 0.0F, 0.0F});
        interp_rig.set_target_preset(wope::OrbitCameraPreset3D{
            .pitch_deg = 40.0F,
            .yaw_deg = 350.0F,
            .distance = 20.0F,
            .fov_deg = 40.0F,
        });
        interp_rig.snap_to_target();
        // After snap_to_target(), prev == curr so alpha=0 and alpha=1 match.
        const wope::Camera3D snap_a0 = interp_rig.build_camera(0.0F);
        const wope::Camera3D snap_a1 = interp_rig.build_camera(1.0F);
        if (wope::distance(snap_a0.eye, snap_a1.eye) > 1e-4F ||
            wope::distance(snap_a0.target, snap_a1.target) > 1e-4F ||
            std::abs(snap_a0.fov_y_rad - snap_a1.fov_y_rad) > 1e-5F) {
            return 111;
        }

        // Snapshot prev at (focus=(0,0,0), yaw=350, pitch=40, dist=20, fov=40), then advance to
        // (focus=(10,0,0), yaw=10, pitch=60, dist=30, fov=60).
        interp_rig.capture_previous();
        interp_rig.set_anchor_focus({10.0F, 0.0F, 0.0F});
        interp_rig.set_target_preset(wope::OrbitCameraPreset3D{
            .pitch_deg = 60.0F,
            .yaw_deg = 10.0F,
            .distance = 30.0F,
            .fov_deg = 60.0F,
        });
        interp_rig.update(0.1F);

        const wope::Camera3D cam_0 = interp_rig.build_camera(0.0F);
        const wope::Camera3D cam_half = interp_rig.build_camera(0.5F);
        const wope::Camera3D cam_1 = interp_rig.build_camera(1.0F);
        const wope::Camera3D cam_default = interp_rig.build_camera();
        // At alpha=0 -> prev focus (0,0,0), yaw=350 (-10 deg -> eye.x < 0, eye.z > 0).
        // At alpha=0.5 -> midpoint focus (5,0,0), yaw=0 deg (shortest arc 350->10 -> eye.x ~= 5, eye.z > 0).
        // At alpha=1 -> curr focus (10,0,0), yaw=+10 deg (eye.x > 10, eye.z > 0), matching default build_camera().
        constexpr wope::f32 kDegToRad = wope::kPi / 180.0F;
        if (std::abs(cam_0.target.x - 0.0F) > 1e-3F ||
            std::abs(cam_half.target.x - 5.0F) > 1e-2F ||
            std::abs(cam_1.target.x - 10.0F) > 1e-2F ||
            std::abs(cam_half.eye.x - cam_half.target.x) > 0.05F ||
            cam_half.eye.z <= 0.0F ||
            std::abs(cam_half.fov_y_rad - 50.0F * kDegToRad) > 1e-3F ||
            wope::distance(cam_1.eye, cam_default.eye) > 1e-5F) {
            return 111;
        }

        // Trauma / screen shake interpolates smoothly across sub-tick alpha (120/240FPS).
        interp_rig.snap_to_target();
        interp_rig.add_trauma(0.9F);
        interp_rig.capture_previous();
        interp_rig.update(1.0F / 60.0F);
        const wope::Camera3D sh_0 = interp_rig.build_camera(0.0F);
        const wope::Camera3D sh_half = interp_rig.build_camera(0.5F);
        const wope::Camera3D sh_1 = interp_rig.build_camera(1.0F);
        if (wope::distance(sh_0.target, sh_half.target) < 1e-3F ||
            wope::distance(sh_half.target, sh_1.target) < 1e-3F) {
            return 111;
        }
    }

    // 112. wope::smoothstep, FramePacingPreset, FpsCounter, draw_fps_badge, PreviousTransformComponent,
    //      World transform snapshot helpers, and RenderSystem opt-in transform interpolation.
    {
        // 112a. smoothstep ascending, descending, degenerate edges, and NaN safety.
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        if (wope::smoothstep(0.0F, 10.0F, -2.0F) != 0.0F ||
            std::abs(wope::smoothstep(0.0F, 10.0F, 5.0F) - 0.5F) > 1e-5F ||
            wope::smoothstep(0.0F, 10.0F, 12.0F) != 1.0F ||
            std::abs(wope::smoothstep(10.0F, 0.0F, 2.5F) -
                     wope::smoothstep(0.0F, 10.0F, 7.5F)) > 1e-5F ||
            wope::smoothstep(5.0F, 5.0F, 5.0F) != 1.0F ||
            wope::smoothstep(5.0F, 5.0F, 4.9F) != 0.0F ||
            wope::smoothstep(0.0F, 1.0F, kNaN) != 0.0F) {
            return 112;
        }

        // 112b. FramePacingPreset labels & FpsCounter windowed averaging.
        if (std::string_view(wope::frame_pacing_label(wope::FramePacingPreset::Fps240)) != "240 FPS" ||
            std::string_view(wope::frame_pacing_short_label(wope::FramePacingPreset::Adaptive)) != "ADAPT" ||
            std::string_view(wope::frame_pacing_short_label(wope::FramePacingPreset::Uncapped)) != "UNCAP") {
            return 112;
        }

        wope::FpsCounter counter{};
        if (counter.sample(kNaN) != 0U || counter.sample(0.0F) != 0U || counter.sample(1.5F) != 0U) {
            return 112;
        }
        // First valid sample at 120Hz bootstraps immediately to 120 FPS.
        if (counter.sample(1.0F / 120.0F) != 120U) {
            return 112;
        }
        // Two full 0.25s windows at 240Hz flush the initial 120Hz sample and settle at 240 FPS.
        for (int i = 0; i < 125; ++i) {
            (void)counter.sample(1.0F / 240.0F, 0.25F);
        }
        if (counter.fps < 238U || counter.fps > 242U) {
            return 112;
        }
        counter.reset();
        if (counter.fps != 0U || counter.accum_frames != 0U) {
            return 112;
        }
        // Sub-microsecond dt must clamp cleanly without overflowing long / truncating u32.
        const wope::u32 clamped_fps = counter.sample(1.0e-9F);
        if (clamped_fps != 9999U) {
            return 112;
        }

        // Application pacing_preset_ stays synced with config and direct setters before run().
        {
            wope::Application app_120(wope::ApplicationConfig{
                .vsync = false,
                .target_fps = 120U,
            });
            if (app_120.frame_pacing_preset() != wope::FramePacingPreset::Fps120) {
                return 112;
            }
            app_120.set_target_fps(240U);
            if (app_120.frame_pacing_preset() != wope::FramePacingPreset::Fps240) {
                return 112;
            }
            (void)app_120.set_vsync(wope::VSyncMode::Enabled);
            if (app_120.frame_pacing_preset() != wope::FramePacingPreset::VSync) {
                return 112;
            }
            app_120.set_frame_pacing_preset(wope::FramePacingPreset::Adaptive);
            if (app_120.frame_pacing_preset() != wope::FramePacingPreset::Adaptive ||
                app_120.cycle_frame_pacing_preset() != wope::FramePacingPreset::Fps120) {
                return 112;
            }
        }

        // 112c. draw_fps_badge headless smoke check (0, 3-digit, 4-digit, empty label, non-finite pos).
        wope::Renderer dummy_renderer{};
        wope::ui::draw_fps_badge(dummy_renderer, {6.0F, 24.0F}, 0U, "VSYNC", {10U, 12U, 18U, 255U},
                                 {80U, 90U, 110U, 255U}, {200U, 210U, 220U, 255U});
        wope::ui::draw_fps_badge(dummy_renderer, {6.0F, 40.0F}, 1240U, "UNCAP", {10U, 12U, 18U, 255U},
                                 {80U, 90U, 110U, 255U}, {200U, 210U, 220U, 255U});
        wope::ui::draw_fps_badge(dummy_renderer, {6.0F, 56.0F}, 240U, "", {10U, 12U, 18U, 255U},
                                 {80U, 90U, 110U, 255U}, {200U, 210U, 220U, 255U});
        wope::ui::draw_fps_badge(dummy_renderer, {kNaN, 12.0F}, 60U, "VSYNC", {10U, 12U, 18U, 255U},
                                 {80U, 90U, 110U, 255U}, {200U, 210U, 220U, 255U});

        // 112d. PreviousTransformComponent, World capture/snap, heading wrap, teleport snap,
        //       interpolated resolve_primary_camera, and RenderSystem.
        wope::ecs::World interp_world{};
        const auto ent = interp_world.create_entity();
        auto& reg = interp_world.registry();
        auto& tf = reg.emplace<wope::components::TransformComponent>(
            ent, wope::components::TransformComponent{
                     .position = {10.0F, 20.0F, 0.0F},
                     .scale = {1.0F, 1.0F, 1.0F},
                 });
        auto& prev = reg.emplace<wope::components::PreviousTransformComponent>(
            ent, wope::components::PreviousTransformComponent{
                     .teleport_snap_dist_sq = 100.0F,
                 });
        reg.emplace<wope::components::SpriteComponent>(
            ent, wope::components::SpriteComponent{
                     .texture = wope::TextureHandle{.id = 1U},
                     .size = {8.0F, 8.0F},
                 });

        const auto cam_ent = interp_world.create_entity();
        auto& cam_tf = reg.emplace<wope::components::TransformComponent>(
            cam_ent, wope::components::TransformComponent{
                         .position = {100.0F, 50.0F, 0.0F},
                     });
        reg.emplace<wope::components::PreviousTransformComponent>(cam_ent);
        reg.emplace<wope::components::CameraComponent>(
            cam_ent, wope::components::CameraComponent{
                         .zoom = 1.0F,
                         .is_primary = true,
                     });

        // Initially snap == true -> returns curr position regardless of alpha.
        if (wope::distance(wope::components::interpolate_position(prev, tf, 0.0F), tf.position) > 1e-4F) {
            return 112;
        }

        // Capture previous, advance transform by (4, 0, 0), camera by (20, 0, 0), and scale to (2, 2, 1).
        interp_world.capture_previous_transforms();
        tf.position = {14.0F, 20.0F, 0.0F};
        tf.scale = {2.0F, 2.0F, 1.0F};
        cam_tf.position = {120.0F, 50.0F, 0.0F};
        const wope::Vec3 mid_pos = wope::components::interpolate_position(prev, tf, 0.5F);
        const wope::Vec3 mid_scl = wope::components::interpolate_scale(prev, tf, 0.5F);
        if (wope::distance(mid_pos, {12.0F, 20.0F, 0.0F}) > 1e-4F ||
            wope::distance(mid_scl, {1.5F, 1.5F, 1.0F}) > 1e-4F) {
            return 112;
        }

        // resolve_primary_camera interpolates when alpha < 1 and snaps to curr by default (alpha = 1).
        const auto cam_mid = wope::components::resolve_primary_camera(reg, 0.5F);
        const auto cam_end = wope::components::resolve_primary_camera(reg);
        if (std::abs(cam_mid.position.x - 110.0F) > 1e-4F ||
            std::abs(cam_mid.position.y - 50.0F) > 1e-4F ||
            std::abs(cam_end.position.x - 120.0F) > 1e-4F) {
            return 112;
        }

        // Shortest-arc heading wrap across +/-pi.
        const wope::f32 mid_heading = wope::components::interpolate_heading(
            wope::kPi - 0.1F, -wope::kPi + 0.1F, 0.5F);
        if (std::abs(std::abs(mid_heading) - wope::kPi) > 1e-3F) {
            return 112;
        }

        // Teleport exceeding teleport_snap_dist_sq (100 -> dist > 10) auto-snaps to curr.
        tf.position = {40.0F, 20.0F, 0.0F};
        if (wope::distance(wope::components::interpolate_position(prev, tf, 0.25F), tf.position) > 1e-4F) {
            return 112;
        }

        // snap_previous_transforms() sets snap = true and copies curr.
        interp_world.snap_previous_transforms();
        if (!prev.snap || wope::distance(prev.position, tf.position) > 1e-4F) {
            return 112;
        }

        // RenderSystem executes cleanly with PreviousTransformComponent + TimeStep in registry ctx.
        wope::TimeStep render_ts{};
        render_ts.interpolation_alpha = 0.5F;
        interp_world.set_time(render_ts);
        wope::systems::RenderSystem rsys(dummy_renderer, {320.0F, 180.0F}, 1.0F);
        rsys.update(reg, 0.0F);
    }

    // 113. 3D Renderer visual polish: point lights, rim/emissive, Mesh3D builders, CPU post-FX.
    {
        const auto assert_all_opaque = [](const wope::PixelBuffer& buf) -> bool {
            const wope::u8* px = buf.data();
            const wope::usize count =
                static_cast<wope::usize>(buf.width()) * static_cast<wope::usize>(buf.height());
            for (wope::usize i = 0U; i < count; ++i) {
                if (px[i * 4U + 3U] != 255U) {
                    return false;
                }
            }
            return true;
        };

        // 113a. Extra Mesh3D builders (cone, ring_xz, sphere, append_mesh).
        wope::Mesh3D cone{};
        cone.append_cone({0.0F, 0.0F, 0.0F}, 1.0F, 2.0F, 8, {220U, 140U, 60U, 255U});
        if (cone.vertices.empty() || cone.indices.size() != 8U * 2U * 3U) {
            return 113;
        }
        wope::Mesh3D ring{};
        ring.append_ring_xz({0.0F, 0.0F, 0.0F}, 0.5F, 1.0F, 12, {255U, 220U, 100U, 255U});
        if (ring.vertices.empty() || ring.indices.size() != 12U * 6U) {
            return 113;
        }
        wope::Mesh3D sphere{};
        sphere.append_sphere({0.0F, 0.0F, 0.0F}, 1.0F, 6, 8, {200U, 200U, 200U, 255U});
        if (sphere.vertices.empty() || sphere.indices.empty()) {
            return 113;
        }
        wope::Mesh3D combined{};
        combined.append_mesh(cone, wope::mat4_translation({2.0F, 1.0F, -1.0F}));
        if (combined.vertices.size() != cone.vertices.size() ||
            combined.indices.size() != cone.indices.size()) {
            return 113;
        }
        // Self-append + mirrored scale must not corrupt memory and must double vertex/index count.
        const wope::usize before_v = combined.vertices.size();
        const wope::usize before_i = combined.indices.size();
        combined.append_mesh(combined, wope::mat4_scale({-1.0F, 1.0F, 1.0F}));
        if (combined.vertices.size() != before_v * 2U ||
            combined.indices.size() != before_i * 2U) {
            return 113;
        }
        // Check transformed normal remains unit length.
        for (const auto& v : combined.vertices) {
            const wope::f32 nlen = wope::length(v.normal);
            if (!std::isfinite(nlen) || std::abs(nlen - 1.0F) > 0.02F) {
                return 113;
            }
        }

        // 113b. Dynamic point lights illuminate nearby dark geometry and respect kMaxPointLights.
        wope::Rasterizer3D rast(64U, 64U);
        const wope::Camera3D cam{
            .eye = {0.0F, 3.0F, 6.0F},
            .target = {0.0F, 0.0F, 0.0F},
            .up = {0.0F, 1.0F, 0.0F},
            .fov_y_rad = 0.8F,
            .near_z = 0.2F,
            .far_z = 50.0F,
        };
        rast.set_camera(cam);
        wope::DirectionalLight3D dark_light{};
        dark_light.ambient_strength = 0.12F;
        dark_light.diffuse_strength = 0.0F;
        rast.set_light(dark_light);

        wope::Mesh3D box{};
        box.append_box({0.0F, 0.0F, 0.0F}, {1.2F, 1.2F, 1.2F}, {200U, 200U, 200U, 255U});

        rast.clear({10U, 12U, 18U, 255U});
        rast.clear_point_lights();
        rast.draw_mesh(box);
        const wope::Color unlit_center = rast.color_buffer().get_pixel(32, 32);

        // Add warm bright point light right in front of the box.
        const bool added = rast.add_point_light(wope::PointLight3D{
            .position = {0.0F, 0.5F, 2.8F},
            .color = {255U, 180U, 80U, 255U},
            .radius = 8.0F,
            .intensity = 1.6F,
        });
        if (!added || rast.point_light_count() != 1U) {
            return 113;
        }
        rast.clear({10U, 12U, 18U, 255U});
        rast.draw_mesh(box);
        const wope::Color lit_center = rast.color_buffer().get_pixel(32, 32);
        if (lit_center.r <= unlit_center.r + 30U || lit_center.a != 255U) {
            return 113;
        }
        // Capacity clamp at kMaxPointLights + invalid light rejection.
        if (rast.add_point_light({.radius = 0.0F}) || rast.add_point_light({.intensity = -1.0F})) {
            return 113;
        }
        for (wope::usize i = 1U; i < wope::Rasterizer3D::kMaxPointLights; ++i) {
            if (!rast.add_point_light({.position = {0.0F, 2.0F, 2.0F}, .radius = 4.0F})) {
                return 113;
            }
        }
        if (rast.add_point_light({.position = {0.0F, 2.0F, 2.0F}, .radius = 4.0F})) {
            return 113;
        }
        rast.clear_point_lights();
        if (rast.point_light_count() != 0U) {
            return 113;
        }

        // 113c. Emissive & rim light boost brightness cleanly.
        rast.clear({10U, 12U, 18U, 255U});
        rast.draw_mesh(box, wope::DrawParams3D{.emissive = 0.9F});
        const wope::Color emissive_center = rast.color_buffer().get_pixel(32, 32);
        if (emissive_center.r <= unlit_center.r + 80U) {
            return 113;
        }

        wope::Mesh3D rim_sphere{};
        rim_sphere.append_sphere({0.0F, 0.0F, 0.0F}, 1.4F, 8, 12, {40U, 40U, 40U, 255U});
        rast.clear({10U, 12U, 18U, 255U});
        rast.draw_mesh(rim_sphere);
        const wope::PixelBuffer no_rim_copy = rast.color_buffer();

        rast.clear({10U, 12U, 18U, 255U});
        rast.draw_mesh(rim_sphere, wope::DrawParams3D{
                                       .rim_strength = 1.0F,
                                       .rim_color = {80U, 220U, 255U, 255U},
                                   });
        wope::u32 rim_brighter_pixels = 0U;
        for (wope::i32 y = 0; y < 64; ++y) {
            for (wope::i32 x = 0; x < 64; ++x) {
                const wope::Color a = no_rim_copy.get_pixel(x, y);
                const wope::Color b = rast.color_buffer().get_pixel(x, y);
                if (b.b > a.b + 20U) {
                    ++rim_brighter_pixels;
                }
            }
        }
        if (rim_brighter_pixels < 20U || !assert_all_opaque(rast.color_buffer())) {
            return 113;
        }
        // Degenerate zero-normal vertex must NOT trigger 100% rim highlight.
        wope::Mesh3D degen_quad{};
        degen_quad.append_quad({{-1.0F, -1.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, {0.0F, 0.0F}, {40U, 40U, 40U, 255U}},
                               {{1.0F, -1.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, {1.0F, 0.0F}, {40U, 40U, 40U, 255U}},
                               {{1.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F}, {40U, 40U, 40U, 255U}},
                               {{-1.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, {0.0F, 1.0F}, {40U, 40U, 40U, 255U}});
        rast.clear({10U, 12U, 18U, 255U});
        rast.draw_mesh(degen_quad, wope::DrawParams3D{
                                       .double_sided = true,
                                       .rim_strength = 1.0F,
                                       .rim_color = {0U, 255U, 255U, 255U},
                                   });
        if (rast.color_buffer().get_pixel(32, 32).b > 40U) {
            return 113;
        }

        // 113d. CPU Post-FX: apply_depth_outline darkens silhouette edges without touching sky.
        const wope::Color sky_col{120U, 160U, 210U, 255U};
        rast.clear(sky_col);
        rast.draw_mesh(box, wope::DrawParams3D{.unlit = true});
        const wope::PixelBuffer before_outline = rast.color_buffer();
        rast.apply_depth_outline(0.012F, {10U, 12U, 18U, 255U}, 0.995F);
        if (!assert_all_opaque(rast.color_buffer())) {
            return 113;
        }
        // Sky corner pixel must remain untouched.
        const wope::Color corner_after = rast.color_buffer().get_pixel(1, 1);
        if (corner_after.r != sky_col.r || corner_after.g != sky_col.g ||
            corner_after.b != sky_col.b) {
            return 113;
        }
        // Silhouette pixels of the bright box must have been darkened.
        wope::u32 outlined_pixels = 0U;
        for (wope::i32 y = 0; y < 64; ++y) {
            for (wope::i32 x = 0; x < 64; ++x) {
                const wope::Color before = before_outline.get_pixel(x, y);
                const wope::Color after = rast.color_buffer().get_pixel(x, y);
                if (before.r == 200U && after.r < 120U) {
                    ++outlined_pixels;
                }
            }
        }
        if (outlined_pixels < 20U) {
            return 113;
        }

        // 113e. apply_bayer_vignette leaves center untouched, darkens corners, keeps a == 255.
        rast.clear({180U, 180U, 180U, 255U});
        rast.apply_bayer_vignette(0.95F, {12U, 14U, 20U, 255U}, 0.50F);
        if (!assert_all_opaque(rast.color_buffer())) {
            return 113;
        }
        const wope::Color vig_center = rast.color_buffer().get_pixel(32, 32);
        if (vig_center.r != 180U || vig_center.g != 180U || vig_center.b != 180U) {
            return 113;
        }
        wope::u32 vig_corner_hits = 0U;
        for (wope::i32 y = 0; y < 8; ++y) {
            for (wope::i32 x = 0; x < 8; ++x) {
                if (rast.color_buffer().get_pixel(x, y).r == 12U) {
                    ++vig_corner_hits;
                }
            }
        }
        if (vig_corner_hits < 30U) {
            return 113;
        }

        // 113f. apply_color_flash Bayer-dithers at 50% and fully tints at 100%, keeping a == 255.
        rast.clear({40U, 40U, 40U, 255U});
        rast.apply_color_flash({250U, 240U, 200U, 255U}, 0.5F);
        if (!assert_all_opaque(rast.color_buffer())) {
            return 113;
        }
        wope::u32 flash_half = 0U;
        for (wope::i32 y = 0; y < 64; ++y) {
            for (wope::i32 x = 0; x < 64; ++x) {
                if (rast.color_buffer().get_pixel(x, y).r == 250U) {
                    ++flash_half;
                }
            }
        }
        if (flash_half != 64U * 32U) {
            return 113;
        }
        rast.apply_color_flash({255U, 100U, 50U, 255U}, 1.0F);
        if (!assert_all_opaque(rast.color_buffer()) ||
            rast.color_buffer().get_pixel(17, 29).r != 255U) {
            return 113;
        }
    }

    // 114. Upgraded 3D Visual SFX: ParticleBuffer3D (smoke/sparks/destruction), ShockwaveBuffer3D,
    //      DecalBuffer3D, SparkStreakBuffer3D.
    {
        const auto assert_all_opaque = [](const wope::PixelBuffer& buf) -> bool {
            const wope::u8* px = buf.data();
            const wope::usize count =
                static_cast<wope::usize>(buf.width()) * static_cast<wope::usize>(buf.height());
            for (wope::usize i = 0U; i < count; ++i) {
                if (px[i * 4U + 3U] != 255U) {
                    return false;
                }
            }
            return true;
        };

        wope::Rasterizer3D rast(64U, 64U);
        rast.set_camera(wope::Camera3D{
            .eye = {0.0F, 6.0F, 8.0F},
            .target = {0.0F, 0.5F, 0.0F},
            .up = {0.0F, 1.0F, 0.0F},
            .fov_y_rad = 0.8F,
            .near_z = 0.2F,
            .far_z = 60.0F,
        });

        // 114a. Progressive Bayer smoke plume + sparks + destruction burst.
        wope::fx::ParticleBuffer3D pbuf(120U, 12345ULL);
        pbuf.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
            .origin = {0.0F, 0.4F, 0.0F},
            .count = 6U,
        });
        if (pbuf.size() != 6U) {
            return 114;
        }
        // Verify smoke rises (positive y velocity + upward buoyancy) and fades via progressive_dither.
        const wope::f32 start_y = pbuf.particles().front().pos.y;
        pbuf.update(0.05F);
        if (pbuf.empty() || pbuf.particles().front().pos.y <= start_y ||
            !pbuf.particles().front().progressive_dither ||
            pbuf.particles().front().mesh_kind != wope::fx::particle_mesh::kPuff) {
            return 114;
        }

        // Progressive dither smoke renders more pixels early than near end-of-life.
        wope::fx::ParticleBuffer3D fade_buf(4U, 1ULL);
        fade_buf.emit(wope::fx::Particle3D{
            .pos = {0.0F, 0.5F, 0.0F},
            .color = {220U, 220U, 220U, 255U},
            .size = 2.0F,
            .life = 0.0F,
            .max_life = 1.0F,
            .gravity = 0.0F,
            .unlit = true,
            .end_size = 2.0F,
            .progressive_dither = true,
            .mesh_kind = wope::fx::particle_mesh::kPuff,
        });
        rast.clear({0U, 0U, 0U, 255U});
        fade_buf.render(rast);
        const wope::u32 early_px = rast.stats().pixels_shaded;

        fade_buf.update(0.08F);
        fade_buf.update(0.08F);
        fade_buf.update(0.08F);
        fade_buf.update(0.08F);
        fade_buf.update(0.08F);
        fade_buf.update(0.08F);
        fade_buf.update(0.08F);
        fade_buf.update(0.08F);  // life = 0.64 -> ~36% Bayer coverage
        rast.clear({0U, 0U, 0U, 255U});
        fade_buf.render(rast);
        const wope::u32 late_px = rast.stats().pixels_shaded;
        if (early_px < 40U || late_px == 0U || late_px >= early_px ||
            !assert_all_opaque(rast.color_buffer())) {
            return 114;
        }

        pbuf.clear();
        pbuf.emit_sparks(wope::fx::SparkBurstParams3D{.origin = {0.0F, 0.5F, 0.0F}, .count = 8U});
        if (pbuf.size() != 8U) {
            return 114;
        }
        pbuf.emit_destruction_burst(wope::fx::DestructionBurstParams3D{
            .origin = {0.0F, 0.3F, 0.0F},
            .impact_dir = {1.0F, 0.0F, 0.0F},
            .debris_count = 6U,
            .smoke_count = 4U,
            .spark_count = 4U,
        });
        if (pbuf.size() != 8U + 2U + 6U + 4U + 4U) {
            return 114;
        }
        rast.clear({12U, 14U, 20U, 255U});
        pbuf.render(rast);
        if (rast.stats().pixels_shaded == 0U || !assert_all_opaque(rast.color_buffer())) {
            return 114;
        }

        // 114b. ShockwaveBuffer3D: ring eviction, expansion, progressive fade, pixel output.
        wope::fx::ShockwaveBuffer3D waves(2U);
        waves.emit(wope::fx::Shockwave3D{
            .center = {0.0F, 0.1F, 0.0F},
            .start_radius = 0.8F,
            .end_radius = 3.2F,
            .max_life = 0.4F,
        });
        waves.emit(wope::fx::Shockwave3D{
            .center = {0.0F, 0.1F, 0.0F},
            .start_radius = 1.0F,
            .end_radius = 3.5F,
            .max_life = 0.4F,
        });
        waves.emit(wope::fx::Shockwave3D{
            .center = {0.0F, 0.1F, 0.0F},
            .start_radius = 1.2F,
            .end_radius = 4.0F,
            .max_life = 0.4F,
        });
        if (waves.size() != 2U) {
            return 114;
        }
        rast.clear({12U, 14U, 20U, 255U});
        waves.render(rast);
        if (rast.stats().pixels_shaded == 0U || !assert_all_opaque(rast.color_buffer())) {
            return 114;
        }
        for (int i = 0; i < 6; ++i) {
            waves.update(0.1F);
        }
        if (!waves.empty()) {
            return 114;
        }

        // 114c. DecalBuffer3D: FIFO ring eviction, lifetime fade, pixel output, opaque alpha.
        wope::fx::DecalBuffer3D decals(3U);
        for (int i = 0; i < 5; ++i) {
            decals.emit(wope::fx::Decal3D{
                .center = {0.0F, 0.05F, 0.0F},
                .half_extents = {1.5F, 1.5F},
                .color = {200U, 60U, 40U, 255U},
                .max_life = 0.3F,
                .base_dither_level = 16U,
                .shape = static_cast<wope::fx::DecalShape3D>(i % 3),
            });
        }
        if (decals.size() != 3U) {
            return 114;
        }
        rast.clear({12U, 14U, 20U, 255U});
        decals.render(rast);
        if (rast.stats().pixels_shaded == 0U || !assert_all_opaque(rast.color_buffer())) {
            return 114;
        }
        for (int i = 0; i < 5; ++i) {
            decals.update(0.1F);
        }
        if (!decals.empty()) {
            return 114;
        }

        // 114c-2. DecalBuffer3D::set_capacity on wrapped ring (head_ != 0) preserves newest decals,
        //         and permanent decals (max_life <= 0) survive updates indefinitely.
        wope::fx::DecalBuffer3D wrap_decals(4U);
        // Emit 6 decals so head_ wraps to 2; oldest surviving are #2, #3, newest are #4, #5.
        for (int i = 0; i < 4; ++i) {
            wrap_decals.emit(wope::fx::Decal3D{
                .center = {0.0F, 0.05F, 0.0F},
                .half_extents = {2.0F, 2.0F},
                .color = {20U, 40U, 220U, 255U},  // Blue (older, should be dropped on shrink)
                .max_life = 0.25F,
                .base_dither_level = 16U,
                .shape = wope::fx::DecalShape3D::Quad,
            });
        }
        // #4: finite green decal (kept as oldest of the 2 newest)
        wrap_decals.emit(wope::fx::Decal3D{
            .center = {0.0F, 0.05F, 0.0F},
            .half_extents = {2.0F, 2.0F},
            .color = {30U, 210U, 40U, 255U},
            .max_life = 0.25F,
            .base_dither_level = 16U,
            .shape = wope::fx::DecalShape3D::Quad,
        });
        // #5: permanent red decal (max_life == 0 -> never expires, drawn on top of #4)
        wrap_decals.emit(wope::fx::Decal3D{
            .center = {0.0F, 0.05F, 0.0F},
            .half_extents = {2.0F, 2.0F},
            .color = {225U, 30U, 30U, 255U},
            .max_life = 0.0F,
            .base_dither_level = 16U,
            .shape = wope::fx::DecalShape3D::Quad,
        });
        if (wrap_decals.size() != 4U) {
            return 114;
        }
        wrap_decals.set_capacity(2U);
        if (wrap_decals.size() != 2U || wrap_decals.capacity() != 2U) {
            return 114;
        }
        rast.clear({12U, 14U, 20U, 255U});
        wrap_decals.render(rast);
        const wope::Color center_decal_px = rast.color_buffer().get_pixel(32, 32);
        // Newest decal (#5, red) must be drawn last on top; no blue older decal may remain.
        if (center_decal_px.r < 180U || center_decal_px.g > 80U || center_decal_px.b > 80U) {
            return 114;
        }
        // Advance past #4's lifetime: #4 expires, permanent #5 (max_life == 0) survives.
        for (int i = 0; i < 6; ++i) {
            wrap_decals.update(0.1F);
        }
        if (wrap_decals.size() != 1U) {
            return 114;
        }
        // Also verify negative max_life permanent decals survive long update loops.
        wrap_decals.emit(wope::fx::Decal3D{
            .center = {0.0F, 0.05F, 0.0F},
            .half_extents = {1.5F, 1.5F},
            .color = {220U, 200U, 40U, 255U},
            .max_life = -1.0F,
            .base_dither_level = 16U,
            .shape = wope::fx::DecalShape3D::Disc,
        });
        for (int i = 0; i < 12; ++i) {
            wrap_decals.update(0.1F);
        }
        if (wrap_decals.size() != 2U) {
            return 114;
        }
        wrap_decals.set_capacity(0U);
        if (!wrap_decals.empty() || wrap_decals.capacity() != 0U) {
            return 114;
        }

        // 114c-3. Camera-culling rejects far/behind-camera particles, shockwaves, and decals cleanly.
        {
            wope::fx::ParticleBuffer3D far_p(8U, 7ULL);
            far_p.emit(wope::fx::Particle3D{
                .pos = {0.0F, 6.0F, 24.0F},  // strictly behind eye (0, 6, 8)
                .size = 0.5F,
                .max_life = 1.0F,
                .mesh_kind = wope::fx::particle_mesh::kPuff,
            });
            far_p.emit(wope::fx::Particle3D{
                .pos = {0.0F, 0.0F, -120.0F},  // strictly beyond far_z = 60
                .size = 0.5F,
                .max_life = 1.0F,
                .mesh_kind = wope::fx::particle_mesh::kCube,
            });
            wope::fx::ShockwaveBuffer3D far_w(4U);
            far_w.emit(wope::fx::Shockwave3D{
                .center = {0.0F, 0.1F, -120.0F},
                .start_radius = 1.0F,
                .end_radius = 2.0F,
                .max_life = 0.5F,
            });
            wope::fx::DecalBuffer3D far_d(4U);
            far_d.emit(wope::fx::Decal3D{
                .center = {0.0F, 0.05F, 25.0F},
                .half_extents = {1.0F, 1.0F},
                .max_life = 1.0F,
            });
            rast.clear({12U, 14U, 20U, 255U});
            far_p.render(rast);
            far_w.render(rast);
            far_d.render(rast);
            if (rast.stats().triangles_submitted != 0U) {
                return 114;
            }
        }

        // 114d. SparkStreakBuffer3D: burst, bounce, draw_line_3d rendering (write_depth=false), expiration.
        wope::fx::SparkStreakBuffer3D streaks(16U, 999ULL);
        streaks.emit_burst({0.0F, 0.5F, 0.0F}, {0.0F, 0.5F, 0.0F}, 10U, 12.0F);
        if (streaks.size() != 10U) {
            return 114;
        }
        rast.clear({10U, 10U, 14U, 255U});
        streaks.render(rast);
        wope::u32 lit_streak_px = 0U;
        for (wope::i32 y = 0; y < 64; ++y) {
            for (wope::i32 x = 0; x < 64; ++x) {
                if (rast.color_buffer().get_pixel(x, y).r > 100U) {
                    ++lit_streak_px;
                }
            }
        }
        // Depth buffer must remain untouched (1.0F everywhere) since streaks render with write_depth = false.
        for (const wope::f32 d : rast.depth_buffer()) {
            if (d != 1.0F) {
                return 114;
            }
        }
        if (lit_streak_px == 0U || !assert_all_opaque(rast.color_buffer())) {
            return 114;
        }
        for (int i = 0; i < 10; ++i) {
            streaks.update(0.08F);
        }
        if (!streaks.empty()) {
            return 114;
        }
    }

    // 115. Deterministic 3D animation/destruction math (anim3d.hpp) & 2D screen speedlines/danger vignette.
    {
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();

        // 115a. mat4_trs transforms points accurately with non-zero Euler rotation and non-uniform scale.
        const wope::Mat4 trs = wope::mat4_trs({3.0F, 4.0F, 5.0F}, {0.0F, wope::kPi * 0.5F, 0.0F},
                                              {2.0F, 3.0F, 4.0F});
        // Scale (1, 1, 0) -> (2, 3, 0), rotate +90deg around Y -> (0, 3, -2), translate +(3, 4, 5) -> (3, 7, 3).
        const wope::Vec3 pt = wope::transform_point(trs, {1.0F, 1.0F, 0.0F});
        if (wope::distance(pt, {3.0F, 7.0F, 3.0F}) > 1.0e-3F) {
            return 115;
        }

        // 115b. Spring1D converges deterministically, accepts impulses, and handles dt<=0 / NaN / huge stiffness.
        wope::Spring1D spr{};
        spr.reset(0.0F);
        if (spr.step(1.0F, 100.0F, 10.0F, 0.0F) != 0.0F ||
            spr.step(1.0F, 100.0F, 10.0F, -0.05F) != 0.0F) {
            return 115;
        }
        spr.impulse(2.0F);
        for (int i = 0; i < 120; ++i) {
            (void)spr.step(1.0F, 120.0F, 18.0F, 1.0F / 60.0F);
        }
        if (!std::isfinite(spr.value) || std::abs(spr.value - 1.0F) > 0.01F) {
            return 115;
        }
        // Extreme stiffness and dual-NaN value/target must sanitize cleanly.
        (void)spr.step(0.0F, 1.0e6F, 10.0F, 0.05F);
        if (!std::isfinite(spr.value) || std::abs(spr.value) > 2.0F) {
            return 115;
        }
        spr.value = kNaN;
        spr.velocity = kNaN;
        (void)spr.step(kNaN, 50.0F, 10.0F, 1.0F / 60.0F);
        if (!std::isfinite(spr.value) || !std::isfinite(spr.velocity)) {
            return 115;
        }

        // 115c. GaitCycle triggers alternating left/right footsteps and guards non-positive inputs.
        wope::GaitCycle gait{};
        if (gait.advance(4.0F, 2.0F, 0.0F) || gait.advance(4.0F, 0.0F, 0.02F) ||
            gait.advance(4.0F, -1.0F, 0.02F) || gait.advance(-3.0F, 2.0F, 0.02F) ||
            gait.advance(0.0F, 2.0F, 0.02F)) {
            return 115;
        }
        wope::u32 left_steps = 0U;
        wope::u32 right_steps = 0U;
        bool saw_counter_swing = false;
        for (int i = 0; i < 120; ++i) {
            wope::i32 side = 0;
            if (gait.advance(4.0F, 2.0F, 1.0F / 60.0F, &side)) {
                if (side == -1) {
                    ++left_steps;
                } else if (side == 1) {
                    ++right_steps;
                }
            }
            if (gait.left_leg_angle() * gait.right_leg_angle() < -0.01F &&
                gait.left_leg_angle() * gait.left_arm_angle() < -0.01F &&
                gait.body_bob() >= 0.0F && gait.forward_lean() > 0.0F) {
                saw_counter_swing = true;
            }
        }
        if (left_steps < 3U || right_steps < 3U || !saw_counter_swing) {
            return 115;
        }

        // 115d. DestructionAnimState collapses, emits periodic smoke ticks, deactivates, and guards NaN.
        wope::DestructionAnimState dest{};
        dest.collapse_t = kNaN;
        if (!std::isfinite(dest.tilt_angle()) || !std::isfinite(dest.squash_y()) ||
            !std::isfinite(dest.offset_y())) {
            return 115;
        }
        dest.trigger(3.0F, 4.0F, 0.80F);
        if (!dest.active || !dest.destroyed || std::abs(dest.fall_dir_x - 0.6F) > 1.0e-4F ||
            std::abs(dest.fall_dir_z - 0.8F) > 1.0e-4F) {
            return 115;
        }
        wope::u32 smoke_ticks = 0U;
        wope::f32 max_tilt = 0.0F;
        wope::f32 min_squash = 1.0F;
        for (int i = 0; i < 60; ++i) {
            if (dest.update(1.0F / 30.0F)) {
                ++smoke_ticks;
            }
            max_tilt = std::max(max_tilt, dest.tilt_angle());
            min_squash = std::min(min_squash, dest.squash_y());
        }
        if (dest.active || !dest.destroyed || smoke_ticks < 3U || max_tilt < 1.2F ||
            min_squash > 0.25F) {
            return 115;
        }
        // NaN smoke_timer / smoke_emit_acc must sanitize to 0 and allow active to clear cleanly.
        dest.trigger(1.0F, 0.0F, 1.0F);
        dest.smoke_timer = kNaN;
        dest.smoke_emit_acc = kNaN;
        for (int i = 0; i < 12; ++i) {
            (void)dest.update(0.08F);
        }
        if (dest.active || !std::isfinite(dest.smoke_timer) ||
            !std::isfinite(dest.smoke_emit_acc) || dest.collapse_t < 1.0F) {
            return 115;
        }

        // 115e. 2D screen speedlines & danger vignette headless smoke, viewport-rect overloads & NaN resilience.
        wope::Renderer dummy_renderer{};
        wope::fx::draw_screen_speedlines(dummy_renderer, 480, 360, 0.85F, 1.25F);
        wope::fx::draw_screen_speedlines(dummy_renderer, 0, 360, 1.0F, 0.0F);
        wope::fx::draw_screen_speedlines(dummy_renderer, 480, 360, kNaN, 0.5F);
        wope::fx::draw_screen_speedlines(dummy_renderer, wope::RectF{0.0F, 24.0F, 480.0F, 336.0F},
                                         0.85F, 1.25F);
        wope::fx::draw_screen_speedlines(dummy_renderer, wope::RectF{0.0F, 0.0F, 0.0F, 336.0F},
                                         0.85F, 1.25F);
        wope::fx::draw_screen_speedlines(dummy_renderer, wope::RectF{0.0F, 24.0F, -10.0F, 100.0F},
                                         0.85F, 1.25F);
        wope::fx::draw_screen_speedlines(dummy_renderer, wope::RectF{10.0F, 10.0F, 1.0F, 1.0F},
                                         0.85F, 1.25F);
        wope::fx::draw_screen_speedlines(dummy_renderer, wope::RectF{kNaN, 24.0F, 480.0F, 336.0F},
                                         0.85F, 1.25F);

        wope::fx::draw_screen_danger_vignette(dummy_renderer, 480, 360, 0.9F, 2.0F);
        wope::fx::draw_screen_danger_vignette(dummy_renderer, 160, 144, 0.5F, 0.3F);
        wope::fx::draw_screen_danger_vignette(dummy_renderer, 480, 360, kNaN, 0.3F);
        wope::fx::draw_screen_danger_vignette(
            dummy_renderer, wope::RectF{0.0F, 24.0F, 480.0F, 336.0F}, 0.9F, 2.0F);
        wope::fx::draw_screen_danger_vignette(
            dummy_renderer, wope::RectF{12.0F, 16.0F, 161.0F, 145.0F}, 0.7F, 0.4F);
        wope::fx::draw_screen_danger_vignette(
            dummy_renderer, wope::RectF{0.0F, 0.0F, 0.0F, 0.0F}, 0.9F, 2.0F);
        wope::fx::draw_screen_danger_vignette(
            dummy_renderer, wope::RectF{0.0F, 24.0F, -32.0F, 100.0F}, 0.9F, 2.0F);
        wope::fx::draw_screen_danger_vignette(
            dummy_renderer, wope::RectF{0.0F, 24.0F, 480.0F, kNaN}, 0.9F, 2.0F);
    }

    // 116. Shared kBayer4x4, bayer4x4_pass, and cutout-safe RGB color math.
    {
        static_assert(wope::kBayer4x4.size() == 16U);
        static_assert(!wope::bayer4x4_pass(0U, 0U, 0U));
        static_assert(wope::bayer4x4_pass(0U, 0U, 1U));
        static_assert(wope::bayer4x4_pass(3U, 3U, 16U));
        static_assert(wope::bayer4x4_pass(3U, 3U, 25U));
        static_assert(wope::scale_color_rgb(wope::Color{100U, 150U, 200U, 255U}, 0.5F, 2.0F, 0.25F) ==
                      wope::Color{50U, 255U, 50U, 255U});
        static_assert(wope::shade_color(wope::Color{200U, 100U, 50U, 0U}, 0.5F) ==
                      wope::Color{100U, 50U, 25U, 0U});
        static_assert(wope::lerp_color_rgb(wope::Color{0U, 100U, 200U, 0U},
                                           wope::Color{100U, 200U, 0U, 0U}, 0.5F) ==
                      wope::Color{50U, 150U, 100U, 255U});

        // Verify exact ordered coverage count == level for every level in 0..16 across a 4x4 tile.
        for (wope::u8 lvl = 0U; lvl <= 16U; ++lvl) {
            wope::u32 passed = 0U;
            for (wope::u32 y = 0U; y < 4U; ++y) {
                for (wope::u32 x = 0U; x < 4U; ++x) {
                    if (wope::bayer4x4_pass(x, y, lvl)) {
                        ++passed;
                    }
                }
            }
            if (passed != static_cast<wope::u32>(lvl)) {
                return 116;
            }
        }

        // Runtime edge/NaN checks for color math.
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        const wope::f32 kInf = std::numeric_limits<wope::f32>::infinity();
        const wope::Color nan_scaled =
            wope::scale_color_rgb(wope::Color{120U, 120U, 120U, 255U}, kNaN, -2.0F, kInf);
        if (nan_scaled != wope::Color{0U, 0U, 255U, 255U}) {
            return 116;
        }
        const wope::Color lerp_lo = wope::lerp_color_rgb(
            wope::Color{10U, 20U, 30U, 0U}, wope::Color{210U, 220U, 230U, 0U}, kNaN);
        const wope::Color lerp_hi = wope::lerp_color_rgb(
            wope::Color{10U, 20U, 30U, 0U}, wope::Color{210U, 220U, 230U, 0U}, 5.0F, 0U);
        if (lerp_lo != wope::Color{10U, 20U, 30U, 255U} ||
            lerp_hi != wope::Color{210U, 220U, 230U, 0U}) {
            return 116;
        }
    }

    // 117. PixelBuffer::fill_rect_bayer, fill_circle_bayer, and bake_smoke_puff_strip.
    {
        const wope::Color solid{240U, 180U, 90U, 255U};
        wope::PixelBuffer rect_buf(16U, 16U, wope::Color{0U, 0U, 0U, 0U});
        rect_buf.fill_rect_bayer(0, 0, 16, 16, solid, 0U);
        auto count_opaque = [](const wope::PixelBuffer& b, wope::u32 x0, wope::u32 y0, wope::u32 w,
                               wope::u32 h) -> wope::u32 {
            wope::u32 n = 0U;
            for (wope::u32 y = y0; y < y0 + h; ++y) {
                for (wope::u32 x = x0; x < x0 + w; ++x) {
                    if (b.get_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y)).a == 255U) {
                        ++n;
                    }
                }
            }
            return n;
        };
        if (count_opaque(rect_buf, 0U, 0U, 16U, 16U) != 0U) {
            return 117;
        }
        rect_buf.fill_rect_bayer(0, 0, 16, 16, solid, 8U);
        if (count_opaque(rect_buf, 0U, 0U, 16U, 16U) != 128U) {
            return 117;
        }
        rect_buf.fill_rect_bayer(-4, -4, 32, 32, solid, 16U);
        if (count_opaque(rect_buf, 0U, 0U, 16U, 16U) != 256U) {
            return 117;
        }

        wope::PixelBuffer circ_buf(32U, 32U, wope::Color{0U, 0U, 0U, 0U});
        circ_buf.fill_circle_bayer(16, 16, 10, solid, 0U);
        if (count_opaque(circ_buf, 0U, 0U, 32U, 32U) != 0U) {
            return 117;
        }
        circ_buf.fill_circle_bayer(16, 16, 10, solid, 8U);
        const wope::u32 half_circle_px = count_opaque(circ_buf, 0U, 0U, 32U, 32U);
        wope::PixelBuffer circ_full(32U, 32U, wope::Color{0U, 0U, 0U, 0U});
        circ_full.fill_circle_bayer(16, 16, 10, solid, 16U);
        const wope::u32 full_circle_px = count_opaque(circ_full, 0U, 0U, 32U, 32U);
        if (half_circle_px == 0U || half_circle_px >= full_circle_px) {
            return 117;
        }
        // Verify every written circle pixel obeys circle equation and Bayer mask.
        for (wope::i32 y = 0; y < 32; ++y) {
            for (wope::i32 x = 0; x < 32; ++x) {
                if (circ_buf.get_pixel(x, y).a == 255U) {
                    const wope::i32 dx = x - 16;
                    const wope::i32 dy = y - 16;
                    if (dx * dx + dy * dy > 100 ||
                        !wope::bayer4x4_pass(static_cast<wope::u32>(x), static_cast<wope::u32>(y),
                                             8U)) {
                        return 117;
                    }
                }
            }
        }

        // Smoke puff strip: strict cutout alpha (0 or 255 only), even when inputs/buffer had semi-alpha.
        wope::PixelBuffer smoke_buf(64U, 16U, wope::Color{50U, 50U, 50U, 99U});
        const wope::Color dark_c{48U, 44U, 46U, 42U};
        const wope::Color mid_c{124U, 122U, 128U, 120U};
        const wope::Color light_c{216U, 218U, 224U, 200U};
        smoke_buf.bake_smoke_puff_strip(0, 0, 16, dark_c, mid_c, light_c);

        std::array<wope::u32, 4> stage_counts{};
        bool saw_dark_in_stage0 = false;
        bool saw_light_in_stage3 = false;
        for (wope::u32 s = 0U; s < 4U; ++s) {
            for (wope::u32 y = 0U; y < 16U; ++y) {
                for (wope::u32 x = s * 16U; x < (s + 1U) * 16U; ++x) {
                    const wope::Color px =
                        smoke_buf.get_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y));
                    if (px.a != 0U && px.a != 255U) {
                        return 117;
                    }
                    if (px.a == 255U) {
                        ++stage_counts[s];
                        if (s == 0U && px.r == dark_c.r && px.g == dark_c.g && px.b == dark_c.b) {
                            saw_dark_in_stage0 = true;
                        }
                        if (s == 3U && px.r == light_c.r && px.g == light_c.g &&
                            px.b == light_c.b) {
                            saw_light_in_stage3 = true;
                        }
                    }
                }
            }
        }
        if (!(stage_counts[0] > stage_counts[1] && stage_counts[1] > stage_counts[2] &&
              stage_counts[2] > stage_counts[3] && stage_counts[3] > 0U) ||
            !saw_dark_in_stage0 || !saw_light_in_stage3) {
            return 117;
        }
    }

    // 118. compute_bayer_fade_level, apply_bayer_fade, and Atmosphere3D + apply_atmosphere.
    {
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        if (wope::compute_bayer_fade_level(0.50F, 0.65F, 16U, 0U) != 16U ||
            wope::compute_bayer_fade_level(1.00F, 0.65F, 16U, 0U) != 0U ||
            wope::compute_bayer_fade_level(0.50F, 0.00F, 16U, 0U) != 8U ||
            wope::compute_bayer_fade_level(1.00F, 0.68F, 14U, 2U) != 2U ||
            wope::compute_bayer_fade_level(0.84F, 0.68F, 14U, 2U) != 8U ||
            wope::compute_bayer_fade_level(kNaN, 0.65F, 12U, 0U) != 12U ||
            wope::compute_bayer_fade_level(0.95F, 0.50F, 10U, 14U) != 10U) {
            return 118;
        }

        wope::DrawParams3D dp{};
        if (!wope::apply_bayer_fade(dp, 0.20F, 0.65F, 16U, 0U) || dp.dither_stipple ||
            dp.dither_level != 16U) {
            return 118;
        }
        if (!wope::apply_bayer_fade(dp, 0.825F, 0.65F, 16U, 0U) || !dp.dither_stipple ||
            dp.dither_level != 8U) {
            return 118;
        }
        if (wope::apply_bayer_fade(dp, 1.0F, 0.65F, 16U, 0U) || dp.dither_level != 0U) {
            return 118;
        }

        wope::Rasterizer3D rast(32U, 32U);
        wope::Atmosphere3D atm{};
        atm.sky_top = wope::Color{12U, 24U, 64U, 255U};
        atm.sky_bottom = wope::Color{120U, 160U, 210U, 255U};
        atm.light.direction = {0.0F, 1.0F, 0.0F};
        atm.light.sun_color = wope::Color{255U, 40U, 40U, 255U};
        atm.light.ambient_strength = 0.0F;
        atm.light.diffuse_strength = 1.0F;
        rast.apply_atmosphere(atm);
        const wope::Color top_px = rast.color_buffer().get_pixel(16, 0);
        const wope::Color bot_px = rast.color_buffer().get_pixel(16, 31);
        if (top_px != atm.sky_top || bot_px != atm.sky_bottom) {
            return 118;
        }
        // Confirm atmosphere.light took effect by drawing a white lit plane.
        wope::Camera3D cam{};
        cam.eye = {0.0F, 4.0F, 4.0F};
        cam.target = {0.0F, 0.0F, 0.0F};
        rast.set_camera(cam);
        wope::Mesh3D plane{};
        plane.append_plane_xz({0.0F, 0.0F, 0.0F}, {3.0F, 3.0F}, wope::Color{255U, 255U, 255U, 255U});
        rast.draw_mesh(plane);
        const wope::Color lit_px = rast.color_buffer().get_pixel(16, 16);
        if (lit_px.r < 200U || lit_px.g > 80U || lit_px.a != 255U) {
            return 118;
        }
    }

    // 119. Structural procedural Mesh3D builders (CCW outward winding, unit normals, guards).
    {
        auto verify_ccw_and_normals = [](const wope::Mesh3D& m) -> bool {
            if (m.vertices.empty() || m.indices.empty() || (m.indices.size() % 3U) != 0U) {
                return false;
            }
            for (const auto& v : m.vertices) {
                const wope::f32 nlen = wope::length(v.normal);
                if (!std::isfinite(nlen) || std::abs(nlen - 1.0F) > 1.0e-3F) {
                    return false;
                }
            }
            for (wope::usize i = 0U; i < m.indices.size(); i += 3U) {
                const wope::u32 i0 = m.indices[i + 0U];
                const wope::u32 i1 = m.indices[i + 1U];
                const wope::u32 i2 = m.indices[i + 2U];
                if (i0 >= m.vertices.size() || i1 >= m.vertices.size() || i2 >= m.vertices.size()) {
                    return false;
                }
                const auto& v0 = m.vertices[i0];
                const auto& v1 = m.vertices[i1];
                const auto& v2 = m.vertices[i2];
                const wope::Vec3 face_cross =
                    wope::cross(v1.position - v0.position, v2.position - v0.position);
                const wope::Vec3 avg_n = v0.normal + v1.normal + v2.normal;
                if (wope::dot(face_cross, avg_n) <= 0.0F) {
                    return false;
                }
            }
            return true;
        };

        // 119a. append_cylinder_axis for X, Y, Z axes.
        const wope::Color cyl_col{200U, 210U, 220U, 255U};
        for (wope::Axis3D ax : {wope::Axis3D::X, wope::Axis3D::Y, wope::Axis3D::Z}) {
            wope::Mesh3D cyl{};
            cyl.append_cylinder_axis({1.0F, 2.0F, 3.0F}, 0.5F, 4.0F, 10U, ax, cyl_col, true, true);
            if (!verify_ccw_and_normals(cyl)) {
                return 119;
            }
            wope::f32 min_x = 1e9F, max_x = -1e9F, min_y = 1e9F, max_y = -1e9F, min_z = 1e9F,
                      max_z = -1e9F;
            for (const auto& v : cyl.vertices) {
                min_x = std::min(min_x, v.position.x);
                max_x = std::max(max_x, v.position.x);
                min_y = std::min(min_y, v.position.y);
                max_y = std::max(max_y, v.position.y);
                min_z = std::min(min_z, v.position.z);
                max_z = std::max(max_z, v.position.z);
            }
            const wope::f32 span_x = max_x - min_x;
            const wope::f32 span_y = max_y - min_y;
            const wope::f32 span_z = max_z - min_z;
            if (ax == wope::Axis3D::X && (std::abs(span_x - 4.0F) > 0.01F || span_y > 1.05F)) {
                return 119;
            }
            if (ax == wope::Axis3D::Y && (std::abs(span_y - 4.0F) > 0.01F || span_x > 1.05F)) {
                return 119;
            }
            if (ax == wope::Axis3D::Z && (std::abs(span_z - 4.0F) > 0.01F || span_x > 1.05F)) {
                return 119;
            }
        }
        wope::Mesh3D bad_cyl{};
        bad_cyl.append_cylinder_axis({0.0F, 0.0F, 0.0F}, -1.0F, 2.0F, 8U, wope::Axis3D::Z, cyl_col);
        if (!bad_cyl.empty()) {
            return 119;
        }

        // 119b. append_subdivided_plane_xz.
        wope::Mesh3D sub_plane{};
        sub_plane.append_subdivided_plane_xz({-2.0F, 0.5F, -3.0F}, {8.0F, 6.0F}, 4U, 3U, cyl_col,
                                             {2.0F, 3.0F});
        if (sub_plane.vertices.size() != 48U || sub_plane.indices.size() != 72U ||
            !verify_ccw_and_normals(sub_plane)) {
            return 119;
        }

        // 119c. append_oriented_wall_xz (with and without caps).
        wope::Mesh3D wall_nocaps{};
        wall_nocaps.append_oriented_wall_xz({0.0F, 0.0F}, {6.0F, 4.0F}, 0.4F, 0.0F, 2.0F,
                                            wope::Color{120U, 120U, 120U, 255U},
                                            wope::Color{200U, 200U, 200U, 255U}, false);
        wope::Mesh3D wall_caps{};
        wall_caps.append_oriented_wall_xz({0.0F, 0.0F}, {6.0F, 4.0F}, 0.4F, 0.0F, 2.0F,
                                          wope::Color{120U, 120U, 120U, 255U},
                                          wope::Color{200U, 200U, 200U, 255U}, true);
        if (wall_nocaps.vertices.size() != 12U || wall_caps.vertices.size() != 20U ||
            !verify_ccw_and_normals(wall_nocaps) || !verify_ccw_and_normals(wall_caps)) {
            return 119;
        }
        wope::Mesh3D bad_wall{};
        bad_wall.append_oriented_wall_xz({1.0F, 1.0F}, {1.0F, 1.0F}, 0.4F, 0.0F, 2.0F, cyl_col,
                                         cyl_col);
        if (!bad_wall.empty()) {
            return 119;
        }

        // 119d. append_sloped_ribbon_quad (deck up vs soffit down).
        wope::Mesh3D rib_up{};
        rib_up.append_sloped_ribbon_quad({0.0F, -1.0F}, {0.0F, 1.0F}, {8.0F, -1.0F}, {8.0F, 1.0F},
                                         0.0F, 2.0F, cyl_col, false);
        wope::Mesh3D rib_down{};
        rib_down.append_sloped_ribbon_quad({0.0F, -1.0F}, {0.0F, 1.0F}, {8.0F, -1.0F},
                                           {8.0F, 1.0F}, 0.0F, 2.0F, cyl_col, true);
        if (!verify_ccw_and_normals(rib_up) || !verify_ccw_and_normals(rib_down) ||
            rib_up.vertices[0].normal.y <= 0.0F || rib_down.vertices[0].normal.y >= 0.0F ||
            wope::dot(rib_up.vertices[0].normal, rib_down.vertices[0].normal) > -0.99F) {
            return 119;
        }
    }

    // 120. TransientLightBuffer3D (O(1) ring eviction, swap-pop expiry, focus prioritization, XZ cull).
    {
        wope::fx::TransientLightBuffer3D lights(4U);
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        lights.emit(wope::fx::TransientLight3D{.position = {kNaN, 1.0F, 0.0F}});
        if (!lights.empty()) {
            return 120;
        }
        for (int i = 0; i < 6; ++i) {
            lights.emit(wope::fx::TransientLight3D{
                .position = {static_cast<wope::f32>(i), 1.0F, 0.0F},
                .color = wope::Color{255U, 180U, 90U, 33U},
                .radius = 6.0F,
                .intensity = 1.5F,
                .life = 0.0F,
                .max_life = (i == 5) ? 0.05F : 0.40F,
            });
        }
        if (lights.size() != 4U) {
            return 120;
        }
        for (const auto& tl : lights.items()) {
            if (tl.color.a != 255U) {
                return 120;
            }
        }
        // Pause-safe update must not advance or expire.
        lights.update(0.0F);
        lights.update(-0.5F);
        lights.update(kNaN);
        if (lights.size() != 4U) {
            return 120;
        }
        // Real update expires the 0.05s light via swap-pop.
        lights.update(0.08F);
        if (lights.size() != 3U) {
            return 120;
        }

        // Prioritization & max_dist_xz cull when more lights exist than remaining point-light slots.
        wope::fx::TransientLightBuffer3D many(16U);
        // Far lights that should be culled at max_dist_xz = 20.
        many.emit(wope::fx::TransientLight3D{
            .position = {100.0F, 1.0F, 0.0F},
            .color = wope::Color{255U, 0U, 0U, 255U},
            .radius = 12.0F,
            .intensity = 10.0F,
            .max_life = 1.0F,
        });
        // Medium distance dim blue light.
        many.emit(wope::fx::TransientLight3D{
            .position = {6.0F, 1.0F, 0.0F},
            .color = wope::Color{0U, 0U, 255U, 255U},
            .radius = 12.0F,
            .intensity = 1.0F,
            .max_life = 1.0F,
        });
        // Closest bright green light right over the plane at origin.
        many.emit(wope::fx::TransientLight3D{
            .position = {0.0F, 1.2F, 0.0F},
            .color = wope::Color{0U, 255U, 0U, 255U},
            .radius = 8.0F,
            .intensity = 3.0F,
            .max_life = 1.0F,
        });

        wope::Rasterizer3D rast(32U, 32U);
        const wope::Vec3 focus{0.0F, 0.0F, 0.0F};
        rast.clear_point_lights();
        many.submit(rast, &focus, 20.0F);
        // Far light at x=100 must be culled -> only 2 submitted.
        if (rast.point_light_count() != 2U) {
            return 120;
        }

        // Fill 7 of 8 slots with distant dummy lights so only 1 slot remains; verify closest green wins!
        rast.clear_point_lights();
        for (wope::usize i = 0U; i < wope::Rasterizer3D::kMaxPointLights - 1U; ++i) {
            (void)rast.add_point_light(wope::PointLight3D{
                .position = {500.0F, 500.0F, 500.0F},
                .color = wope::Color{255U, 255U, 255U, 255U},
                .radius = 1.0F,
                .intensity = 0.1F,
            });
        }
        many.submit(rast, &focus, 20.0F);
        if (rast.point_light_count() != wope::Rasterizer3D::kMaxPointLights) {
            return 120;
        }
        wope::DirectionalLight3D dark_dir{};
        dark_dir.ambient_strength = 0.0F;
        dark_dir.diffuse_strength = 0.0F;
        rast.set_light(dark_dir);
        wope::Camera3D cam{};
        cam.eye = {0.0F, 4.0F, 4.0F};
        cam.target = {0.0F, 0.0F, 0.0F};
        rast.set_camera(cam);
        rast.clear(wope::Color{0U, 0U, 0U, 255U});
        wope::Mesh3D floor{};
        floor.append_subdivided_plane_xz({-3.0F, 0.0F, -3.0F}, {6.0F, 6.0F}, 4U, 4U,
                                         wope::Color{255U, 255U, 255U, 255U});
        rast.draw_mesh(floor);
        const wope::Color center_px = rast.color_buffer().get_pixel(16, 16);
        if (center_px.g < 100U || center_px.r > 20U || center_px.b > 20U) {
            return 120;
        }
    }

    // 121. FireballRenderer3D (lazy mesh cache, pixel output, Bayer fade, guards).
    {
        wope::Rasterizer3D rast(64U, 64U);
        wope::Camera3D cam{};
        cam.eye = {0.0F, 3.5F, 5.5F};
        cam.target = {0.0F, 0.3F, 0.0F};
        rast.set_camera(cam);

        wope::fx::FireballRenderer3D fb{};
        auto count_non_bg = [&](wope::Color bg) -> wope::u32 {
            wope::u32 n = 0U;
            for (wope::u32 y = 0U; y < 64U; ++y) {
                for (wope::u32 x = 0U; x < 64U; ++x) {
                    const wope::Color p = rast.color_buffer().get_pixel(
                        static_cast<wope::i32>(x), static_cast<wope::i32>(y));
                    if (p.a != 255U) {
                        return 0U;
                    }
                    if (p != bg) {
                        ++n;
                    }
                }
            }
            return n;
        };

        const wope::Color bg{8U, 10U, 16U, 255U};
        rast.clear(bg);
        fb.draw(rast, wope::fx::Fireball3DParams{
                          .position = {0.0F, 0.2F, 0.0F},
                          .radius = 1.4F,
                          .progress_01 = 0.45F,
                          .spin_rad = 0.5F,
                      });
        const wope::u32 peak_px = count_non_bg(bg);

        rast.clear(bg);
        fb.draw(rast, wope::fx::Fireball3DParams{
                          .position = {0.0F, 0.2F, 0.0F},
                          .radius = 1.4F,
                          .progress_01 = 0.88F,
                          .spin_rad = 0.5F,
                      });
        const wope::u32 fade_px = count_non_bg(bg);
        if (peak_px < 100U || fade_px == 0U || fade_px >= peak_px) {
            return 121;
        }

        // Completed / degenerate / NaN params must safely no-op.
        rast.clear(bg);
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        fb.draw(rast, wope::fx::Fireball3DParams{.progress_01 = 1.0F});
        fb.draw(rast, wope::fx::Fireball3DParams{.radius = 0.0F, .progress_01 = 0.5F});
        fb.draw(rast, wope::fx::Fireball3DParams{.position = {kNaN, 0.0F, 0.0F}, .progress_01 = 0.5F});
        if (count_non_bg(bg) != 0U) {
            return 121;
        }
    }

    // 122. Sloped Decal3D (pitch_x_rad, roll_z_rad) & DecalBuffer3D::render max_dist_xz cull.
    {
        wope::Rasterizer3D rast(64U, 64U);
        wope::Camera3D cam{};
        cam.eye = {0.0F, 2.0F, 6.0F};
        cam.target = {0.0F, 0.0F, 0.0F};
        rast.set_camera(cam);

        const wope::Color bg{10U, 10U, 14U, 255U};
        const wope::Color mark{240U, 60U, 60U, 255U};

        wope::fx::DecalBuffer3D decals(16U);
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        decals.emit(wope::fx::Decal3D{.pitch_x_rad = kNaN});
        decals.emit(wope::fx::Decal3D{.roll_z_rad = kNaN});
        if (!decals.empty()) {
            return 122;
        }

        // Flat vs pitched-up decal (45 deg pitch tilts the quad vertically so it occupies more screen rows).
        decals.emit(wope::fx::Decal3D{
            .center = {0.0F, 0.0F, 0.0F},
            .half_extents = {1.2F, 1.2F},
            .color = mark,
            .max_life = 0.0F,
            .base_dither_level = 16U,
            .shape = wope::fx::DecalShape3D::Quad,
            .pitch_x_rad = 0.0F,
            .roll_z_rad = 0.0F,
        });
        rast.clear(bg);
        decals.render(rast);
        wope::u32 flat_px = 0U;
        for (wope::u32 y = 0U; y < 64U; ++y) {
            for (wope::u32 x = 0U; x < 64U; ++x) {
                if (rast.color_buffer().get_pixel(static_cast<wope::i32>(x),
                                                  static_cast<wope::i32>(y)) == mark) {
                    ++flat_px;
                }
            }
        }

        decals.clear();
        decals.emit(wope::fx::Decal3D{
            .center = {0.0F, 0.0F, 0.0F},
            .half_extents = {1.2F, 1.2F},
            .color = mark,
            .max_life = 0.0F,
            .base_dither_level = 16U,
            .shape = wope::fx::DecalShape3D::Quad,
            .pitch_x_rad = 0.85F,
            .roll_z_rad = 0.25F,
        });
        rast.clear(bg);
        decals.render(rast);
        wope::u32 sloped_px = 0U;
        for (wope::u32 y = 0U; y < 64U; ++y) {
            for (wope::u32 x = 0U; x < 64U; ++x) {
                if (rast.color_buffer().get_pixel(static_cast<wope::i32>(x),
                                                  static_cast<wope::i32>(y)) == mark) {
                    ++sloped_px;
                }
            }
        }
        if (flat_px == 0U || sloped_px == 0U || sloped_px <= flat_px) {
            return 122;
        }

        // max_dist_xz culling relative to camera.target ({0,0,0}).
        decals.clear();
        decals.emit(wope::fx::Decal3D{
            .center = {0.0F, 0.0F, -12.0F},
            .half_extents = {2.0F, 2.0F},
            .color = mark,
            .max_life = 0.0F,
            .base_dither_level = 16U,
            .shape = wope::fx::DecalShape3D::Quad,
        });
        rast.clear(bg);
        decals.render(rast, -0.0004F, 5.0F);  // 12 > 5 -> culled
        if (rast.stats().triangles_submitted != 0U) {
            return 122;
        }
        rast.clear(bg);
        decals.render(rast, -0.0004F, 20.0F);  // 12 <= 20 -> rendered
        if (rast.stats().triangles_submitted == 0U) {
            return 122;
        }
    }

    // 123. ColorFlashState (stronger-only tint preservation, clamping, pause-safe update, apply).
    {
        wope::fx::ColorFlashState flash{};
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        const wope::Color red{255U, 30U, 20U, 255U};
        const wope::Color blue{20U, 80U, 255U, 255U};
        const wope::Color green{40U, 250U, 60U, 12U};

        flash.trigger(kNaN, red);
        flash.trigger(-0.5F, red);
        if (flash.strength != 0.0F) {
            return 123;
        }
        flash.trigger(0.70F, red);
        flash.trigger(0.30F, blue);  // Weaker must NOT clobber red tint or strength!
        if (std::abs(flash.strength - 0.70F) > 1.0e-5F || flash.color != red) {
            return 123;
        }
        flash.trigger(2.0F, green);  // Stronger clamps to max_strength (0.85) and forces a = 255.
        if (std::abs(flash.strength - 0.85F) > 1.0e-5F ||
            flash.color != wope::Color{40U, 250U, 60U, 255U}) {
            return 123;
        }
        // Pause-safe update.
        flash.update(0.0F);
        flash.update(-1.0F);
        flash.update(kNaN);
        if (std::abs(flash.strength - 0.85F) > 1.0e-5F) {
            return 123;
        }

        wope::Rasterizer3D rast(16U, 16U);
        const wope::Color bg{5U, 5U, 5U, 255U};
        rast.clear(bg);
        // Below threshold -> must not draw.
        flash.apply(rast, 0.01F, 0.02F);
        if (rast.color_buffer().get_pixel(0, 0) != bg) {
            return 123;
        }
        // Above threshold -> must draw Bayer-dithered green pixels with a == 255.
        flash.apply(rast, 1.0F, 0.01F);
        wope::u32 flashed = 0U;
        for (wope::i32 y = 0; y < 16; ++y) {
            for (wope::i32 x = 0; x < 16; ++x) {
                const wope::Color px = rast.color_buffer().get_pixel(x, y);
                if (px.a != 255U) {
                    return 123;
                }
                if (px == wope::Color{40U, 250U, 60U, 255U}) {
                    ++flashed;
                }
            }
        }
        if (flashed == 0U) {
            return 123;
        }
        // Decay to zero.
        for (int i = 0; i < 20; ++i) {
            flash.update(0.05F);
        }
        if (flash.strength != 0.0F) {
            return 123;
        }
    }

    // 124. VfxScene3D unified lifecycle (emit, update, submit_lights, render_ground, render_airborne, clear).
    {
        wope::fx::VfxScene3D vfx(wope::fx::VfxScene3DConfig{
            .max_particles = 64U,
            .max_shockwaves = 8U,
            .max_decals = 16U,
            .max_spark_streaks = 24U,
            .max_lights = 8U,
            .rng_seed = 0x123456789ABCDEF0ULL,
        });
        vfx.particles.emit_burst(wope::fx::ParticleBurstParams3D{
            .origin = {0.0F, 0.5F, 0.0F},
            .count = 8U,
        });
        vfx.shockwaves.emit(wope::fx::Shockwave3D{
            .center = {0.0F, 0.05F, 0.0F},
            .start_radius = 0.5F,
            .end_radius = 3.0F,
            .max_life = 0.5F,
        });
        vfx.decals.emit(wope::fx::Decal3D{
            .center = {0.0F, 0.02F, 0.0F},
            .half_extents = {1.0F, 1.0F},
            .color = wope::Color{30U, 25U, 25U, 255U},
            .max_life = 4.0F,
        });
        vfx.spark_streaks.emit_burst({0.0F, 0.6F, 0.0F}, {0.0F, 1.0F, 0.0F}, 6U);
        vfx.lights.emit(wope::fx::TransientLight3D{
            .position = {0.0F, 1.0F, 0.0F},
            .radius = 6.0F,
            .intensity = 1.5F,
            .max_life = 0.5F,
        });

        vfx.update(0.05F, 0.0F);

        wope::Rasterizer3D rast(64U, 64U);
        wope::Camera3D cam{};
        cam.eye = {0.0F, 5.0F, 6.0F};
        cam.target = {0.0F, 0.0F, 0.0F};
        rast.set_camera(cam);
        rast.clear(wope::Color{12U, 14U, 20U, 255U});
        rast.clear_point_lights();
        const wope::Vec3 focus{0.0F, 0.0F, 0.0F};
        vfx.submit_lights(rast, &focus, 20.0F);
        if (rast.point_light_count() != 1U) {
            return 124;
        }
        vfx.render_ground(rast);
        const wope::u32 ground_px = rast.stats().pixels_shaded;
        vfx.render_airborne(rast);
        const wope::u32 total_px = rast.stats().pixels_shaded;
        if (ground_px == 0U || total_px <= ground_px) {
            return 124;
        }
        for (wope::i32 y = 0; y < 64; ++y) {
            for (wope::i32 x = 0; x < 64; ++x) {
                if (rast.color_buffer().get_pixel(x, y).a != 255U) {
                    return 124;
                }
            }
        }
        vfx.clear();
        if (!vfx.particles.empty() || !vfx.shockwaves.empty() || !vfx.decals.empty() ||
            !vfx.spark_streaks.empty() || !vfx.lights.empty()) {
            return 124;
        }
    }

    // 125. DestructionAnimState::compose_collapse_matrix, BallisticBody3D, and ChassisSpringRig3D.
    {
        // 125a. compose_collapse_matrix
        wope::DestructionAnimState d{};
        d.trigger(0.0F, 1.0F, 1.0F);  // fall_yaw == 0
        d.collapse_t = 0.5F;
        const wope::Mat4 m_mid = d.compose_collapse_matrix({2.0F, 1.0F, 3.0F}, 0.20F, 0.18F);
        const wope::Vec3 origin_mid = wope::transform_point(m_mid, {0.0F, 0.0F, 0.0F});
        if (std::abs(origin_mid.x - 2.0F) > 1.0e-4F || origin_mid.y <= 1.0F ||
            std::abs(origin_mid.z - 3.0F) > 1.0e-4F) {
            return 125;
        }
        // Lateral expansion at t = 0.5 with expand = 0.20 -> X axis scale = 1.10.
        const wope::Vec3 x_axis = wope::transform_point(m_mid, {1.0F, 0.0F, 0.0F}) - origin_mid;
        if (std::abs(wope::length(x_axis) - 1.10F) > 1.0e-3F) {
            return 125;
        }
        // min_squash_y clamp at t = 1.0.
        d.collapse_t = 1.0F;
        const wope::Mat4 m_end = d.compose_collapse_matrix({0.0F, 0.0F, 0.0F}, 0.0F, 0.35F);
        const wope::Vec3 y_axis = wope::transform_point(m_end, {0.0F, 1.0F, 0.0F}) -
                                  wope::transform_point(m_end, {0.0F, 0.0F, 0.0F});
        if (std::abs(wope::length(y_axis) - 0.35F) > 1.0e-3F) {
            return 125;
        }
        // Identity rotation at collapse_t == 0 regardless of non-zero fall_yaw (no frame-0 yaw snap).
        wope::DestructionAnimState d_yaw{};
        d_yaw.trigger(1.0F, 0.0F, 1.0F);  // fall_yaw == +pi/2
        d_yaw.collapse_t = 0.0F;
        const wope::Mat4 m_t0 = d_yaw.compose_collapse_matrix({5.0F, 2.0F, -3.0F}, 0.25F, 0.18F);
        const wope::Vec3 o_t0 = wope::transform_point(m_t0, {0.0F, 0.0F, 0.0F});
        const wope::Vec3 ex_t0 = wope::transform_point(m_t0, {1.0F, 0.0F, 0.0F}) - o_t0;
        const wope::Vec3 ez_t0 = wope::transform_point(m_t0, {0.0F, 0.0F, 1.0F}) - o_t0;
        if (std::abs(ex_t0.x - 1.0F) > 1.0e-4F || std::abs(ex_t0.y) > 1.0e-4F ||
            std::abs(ex_t0.z) > 1.0e-4F || std::abs(ez_t0.x) > 1.0e-4F ||
            std::abs(ez_t0.y) > 1.0e-4F || std::abs(ez_t0.z - 1.0F) > 1.0e-4F) {
            return 125;
        }

        // 125b. BallisticBody3D launch, bounce, and clean settle to rest (at 60Hz, 20Hz, and 10Hz).
        wope::BallisticBody3D body{};
        body.launch({4.0F, 4.5F, -2.0F}, {5.0F, 2.0F, -3.0F});
        wope::f32 max_y = 0.0F;
        bool saw_bounce = false;
        wope::f32 prev_vy = body.velocity.y;
        for (int i = 0; i < 180; ++i) {
            body.step(1.0F / 60.0F, 0.0F);
            max_y = std::max(max_y, body.offset.y);
            if (prev_vy < -0.5F && body.velocity.y > 0.1F) {
                saw_bounce = true;
            }
            prev_vy = body.velocity.y;
        }
        if (max_y < 0.4F || !saw_bounce || std::abs(body.offset.y) > 1.0e-4F ||
            std::abs(body.velocity.y) > 1.0e-4F || std::abs(body.velocity.x) > 0.05F ||
            wope::length_sq(body.rot) < 0.1F) {
            return 125;
        }
        // Low-FPS 20Hz & 10Hz stability checks (including vy=1.5F limit-cycle case from #94).
        for (const wope::f32 low_dt : {0.05F, 0.10F}) {
            body.launch({0.0F, 1.5F, 0.0F}, {2.0F, 0.0F, 0.0F});
            for (int i = 0; i < 80; ++i) {
                body.step(low_dt, 0.0F);
            }
            if (std::abs(body.offset.y) > 1.0e-4F || std::abs(body.velocity.y) > 1.0e-4F) {
                return 125;
            }
            body.launch({3.0F, 3.0F, 0.0F}, {4.0F, 0.0F, 0.0F});
            for (int i = 0; i < 80; ++i) {
                body.step(low_dt, 0.0F);
            }
            if (std::abs(body.offset.y) > 1.0e-4F || std::abs(body.velocity.y) > 1.0e-4F ||
                std::abs(body.velocity.x) > 1.0e-3F) {
                return 125;
            }
        }
        body.reset();
        if (wope::length_sq(body.offset) != 0.0F || wope::length_sq(body.velocity) != 0.0F) {
            return 125;
        }

        // 125c. ChassisSpringRig3D impulse, step, clamping, and +X vs -Z forward conventions.
        wope::ChassisSpringParams3D sp{};
        sp.max_pitch_rad = 0.20F;
        sp.max_roll_rad = 0.15F;
        sp.max_heave = 0.10F;
        sp.max_yaw_rad = 0.12F;

        wope::ChassisSpringRig3D rig{};
        rig.impulse(50.0F, -40.0F, 20.0F, 30.0F);
        rig.step(0.0F, 0.0F, 0.0F, sp, 0.05F);
        // Verify clamping on both conventions.
        const wope::Mat4 m_neg_z = rig.local_matrix(sp, false);
        const wope::Mat4 m_pos_x = rig.local_matrix(sp, true);
        const wope::Vec3 t_neg_z = wope::transform_point(m_neg_z, {0.0F, 0.0F, 0.0F});
        const wope::Vec3 t_pos_x = wope::transform_point(m_pos_x, {0.0F, 0.0F, 0.0F});
        if (std::abs(t_neg_z.y) > sp.max_heave + 1.0e-4F ||
            std::abs(t_pos_x.y) > sp.max_heave + 1.0e-4F) {
            return 125;
        }
        // Isolate pure pitch to verify -Z vs +X axis convention and strict max_pitch_rad clamp.
        rig.reset();
        rig.pitch.value = 1.5F;  // Well beyond max_pitch_rad (0.20).
        const wope::Mat4 p_neg_z = rig.local_matrix(sp, false);
        const wope::Mat4 p_pos_x = rig.local_matrix(sp, true);
        // For -Z forward (rot_x(0.20)), point (0, 0, -1) pitches up to y = +sin(0.20) while (1,0,0) stays y=0.
        const wope::Vec3 fwd_neg_z = wope::transform_point(p_neg_z, {0.0F, 0.0F, -1.0F});
        const wope::Vec3 right_neg_z = wope::transform_point(p_neg_z, {1.0F, 0.0F, 0.0F});
        // For +X forward (rot_z(0.20)), point (1, 0, 0) pitches up to y = +sin(0.20) while (0,0,-1) stays y=0.
        const wope::Vec3 fwd_pos_x = wope::transform_point(p_pos_x, {1.0F, 0.0F, 0.0F});
        const wope::Vec3 side_pos_x = wope::transform_point(p_pos_x, {0.0F, 0.0F, -1.0F});
        const wope::f32 sin_max = std::sin(sp.max_pitch_rad);
        if (std::abs(fwd_neg_z.y - sin_max) > 1.0e-4F || std::abs(right_neg_z.y) > 1.0e-4F ||
            std::abs(fwd_pos_x.y - sin_max) > 1.0e-4F || std::abs(side_pos_x.y) > 1.0e-4F) {
            return 125;
        }
        // Isolate pure roll to verify consistent right-hand bank around +Forward (right side drops -Y)
        // and strict max_roll_rad clamp in BOTH conventions.
        rig.reset();
        rig.roll.value = 1.5F;  // Well beyond max_roll_rad (0.15).
        const wope::Mat4 r_neg_z = rig.local_matrix(sp, false);
        const wope::Mat4 r_pos_x = rig.local_matrix(sp, true);
        // For -Z forward (+X right): right (1,0,0) drops to -sin(0.15), forward (0,0,-1) stays y=0.
        const wope::Vec3 r_right_neg_z = wope::transform_point(r_neg_z, {1.0F, 0.0F, 0.0F});
        const wope::Vec3 r_fwd_neg_z = wope::transform_point(r_neg_z, {0.0F, 0.0F, -1.0F});
        // For +X forward (+Z right): right (0,0,1) drops to -sin(0.15), forward (1,0,0) stays y=0.
        const wope::Vec3 r_right_pos_x = wope::transform_point(r_pos_x, {0.0F, 0.0F, 1.0F});
        const wope::Vec3 r_fwd_pos_x = wope::transform_point(r_pos_x, {1.0F, 0.0F, 0.0F});
        const wope::f32 sin_roll = std::sin(sp.max_roll_rad);
        if (std::abs(r_right_neg_z.y + sin_roll) > 1.0e-4F || std::abs(r_fwd_neg_z.y) > 1.0e-4F ||
            std::abs(r_right_pos_x.y + sin_roll) > 1.0e-4F || std::abs(r_fwd_pos_x.y) > 1.0e-4F) {
            return 125;
        }
    }

    // 126. Engine review regressions: Bayer fade (1,1), mesh seam/wedge, decal bound_r cull,
    //      FireballRenderer3D overflow/core cull, PixelBuffer large circle i64 safety.
    {
        // 126a. compute_bayer_fade_level(1.0F, 1.0F) must return min_level (0).
        if (wope::compute_bayer_fade_level(1.0F, 1.0F, 16U, 0U) != 0U ||
            wope::compute_bayer_fade_level(1.0F, 1.0F, 12U, 3U) != 3U ||
            wope::compute_bayer_fade_level(0.5F, 1.0F, 16U, 0U) != 16U) {
            return 126;
        }

        // 126b. Mesh3D::append_subdivided_plane_xz exact shared edge coordinates & wedge ribbon normal.
        wope::Mesh3D grid{};
        grid.append_subdivided_plane_xz({-7.3F, 0.0F, -3.7F}, {19.1F, 13.3F}, 7U, 5U,
                                        wope::Color{200U, 200U, 200U, 255U});
        // Tile (0,0) right edge v2.x == tile (1,0) left edge v0.x (bit-identical, no 1-ULP crack).
        if (grid.vertices.size() != 7U * 5U * 4U ||
            grid.vertices[2].position.x != grid.vertices[4].position.x ||
            grid.vertices[1].position.z != grid.vertices[7U * 4U].position.z) {
            return 126;
        }
        // Wedge sloped ribbon where aR == bR must still compute a tilted normal (not fallback (0,1,0)).
        wope::Mesh3D wedge{};
        wedge.append_sloped_ribbon_quad({0.0F, 0.0F}, {2.0F, 0.0F}, {0.0F, 2.0F}, {2.0F, 0.0F},
                                        0.0F, 2.0F, wope::Color{180U, 180U, 180U, 255U});
        if (wedge.vertices.size() != 4U || std::abs(wedge.vertices[0].normal.y) >= 0.99F ||
            std::abs(wope::length(wedge.vertices[0].normal) - 1.0F) > 1.0e-3F) {
            return 126;
        }

        // 126c. DecalBuffer3D::render includes bound_r in max_dist_xz distance cull.
        wope::Rasterizer3D rast(64U, 64U);
        wope::Camera3D cam{};
        cam.eye = {0.0F, 3.0F, 6.0F};
        cam.target = {0.0F, 0.0F, 0.0F};
        rast.set_camera(cam);
        wope::fx::DecalBuffer3D decals(4U);
        decals.emit(wope::fx::Decal3D{
            .center = {0.0F, 0.0F, -12.0F},
            .half_extents = {2.0F, 2.0F},  // bound_r = 4.25 -> effective_dist at max=10 is 14.25 > 12
            .color = wope::Color{240U, 80U, 40U, 255U},
            .max_life = 0.0F,
            .base_dither_level = 16U,
            .shape = wope::fx::DecalShape3D::Quad,
        });
        rast.clear(wope::Color{8U, 10U, 12U, 255U});
        decals.render(rast, -0.0004F, 10.0F);
        if (rast.stats().triangles_submitted == 0U) {
            return 126;
        }

        // 126d. FireballRenderer3D::draw guards scale overflow without drawing garbage.
        wope::fx::FireballRenderer3D fb{};
        rast.clear(wope::Color{8U, 10U, 12U, 255U});
        fb.draw(rast, wope::fx::Fireball3DParams{
                          .position = {0.0F, 0.0F, 0.0F},
                          .radius = 3.4e38F,
                          .progress_01 = 0.5F,
                      });
        if (rast.stats().triangles_submitted != 0U) {
            return 126;
        }

        // 126e. PixelBuffer::fill_circle_bayer handles large radius (>= 46341) with bayer_level=16 safely.
        wope::PixelBuffer pb(8U, 8U);
        pb.clear(wope::Color{0U, 0U, 0U, 0U});
        const wope::Color solid_c{12U, 34U, 56U, 255U};
        pb.fill_circle_bayer(4, 4, 50000, solid_c, 16U);
        if (pb.get_pixel(0, 0) != solid_c || pb.get_pixel(7, 7) != solid_c) {
            return 126;
        }
    }

    // 127. Mouse input state, KeyCode::G, Input::clear(), and letterbox coordinate mapping.
    {
        wope::Input in{};

        // 127a. Initial mouse state has no position and no buttons down.
        if (in.has_mouse_position() || in.mouse_x() != 0.0F || in.mouse_y() != 0.0F ||
            in.is_mouse_down(wope::MouseButton::Left) ||
            in.is_mouse_pressed(wope::MouseButton::Left) ||
            in.is_mouse_released(wope::MouseButton::Left) ||
            in.is_mouse_down(wope::MouseButton::Count)) {
            return 127;
        }

        // Non-finite mouse coordinates are ignored before first valid sample.
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        const wope::f32 kInf = std::numeric_limits<wope::f32>::infinity();
        in.set_mouse_position({kNaN, 10.0F});
        in.set_mouse_position({10.0F, kInf});
        if (in.has_mouse_position()) {
            return 127;
        }

        // 127b. KeyCode::G + MouseButton Left/Middle/Right + mouse position tracking.
        in.begin_frame();
        in.set_key_state(wope::KeyCode::G, true);
        in.set_mouse_position({320.5F, 180.25F});
        in.set_mouse_button(wope::MouseButton::Left, true);
        in.set_mouse_button(wope::MouseButton::Middle, true);
        in.set_mouse_button(wope::MouseButton::Right, true);
        in.set_mouse_button(wope::MouseButton::Count, true);  // out-of-range safely ignored

        if (!in.is_key_down(wope::KeyCode::G) || !in.is_key_pressed(wope::KeyCode::G) ||
            !in.is_key_pressed_fixed(wope::KeyCode::G) || !in.has_mouse_position() ||
            std::abs(in.mouse_x() - 320.5F) > 1e-5F ||
            std::abs(in.mouse_y() - 180.25F) > 1e-5F ||
            std::abs(in.mouse_position().x - 320.5F) > 1e-5F ||
            std::abs(in.mouse_position().y - 180.25F) > 1e-5F) {
            return 127;
        }
        for (const auto btn :
             {wope::MouseButton::Left, wope::MouseButton::Middle, wope::MouseButton::Right}) {
            if (!in.is_mouse_down(btn) || !in.is_mouse_pressed(btn) || in.is_mouse_released(btn) ||
                !in.is_mouse_pressed_fixed(btn) || in.is_mouse_released_fixed(btn)) {
                return 127;
            }
        }
        if (in.is_mouse_down(wope::MouseButton::Count) ||
            in.is_mouse_pressed_fixed(wope::MouseButton::Count)) {
            return 127;
        }

        // Non-finite position after valid sample must not overwrite valid position.
        in.set_mouse_position({kNaN, kInf});
        if (!in.has_mouse_position() || std::abs(in.mouse_x() - 320.5F) > 1e-5F) {
            return 127;
        }

        // 127c. 0-tick render frame preserves fixed latches while clearing render-rate edges.
        in.begin_frame();
        in.set_mouse_button(wope::MouseButton::Left, false);
        in.set_key_state(wope::KeyCode::G, false);
        if (in.is_mouse_down(wope::MouseButton::Left) ||
            in.is_mouse_pressed(wope::MouseButton::Left) ||
            !in.is_mouse_released(wope::MouseButton::Left) ||
            !in.is_mouse_pressed_fixed(wope::MouseButton::Left) ||
            !in.is_mouse_released_fixed(wope::MouseButton::Left) ||
            !in.is_mouse_down(wope::MouseButton::Right) ||
            in.is_mouse_pressed(wope::MouseButton::Right) ||
            !in.is_mouse_pressed_fixed(wope::MouseButton::Right) ||
            !in.is_key_released(wope::KeyCode::G) ||
            !in.is_key_pressed_fixed(wope::KeyCode::G) ||
            !in.is_key_released_fixed(wope::KeyCode::G) ||
            !in.has_mouse_position()) {
            return 127;
        }

        // Fixed tick consumption clears fixed latches while keeping held buttons & mouse position.
        in.consume_fixed_tick();
        if (in.is_mouse_pressed_fixed(wope::MouseButton::Left) ||
            in.is_mouse_released_fixed(wope::MouseButton::Left) ||
            in.is_mouse_pressed_fixed(wope::MouseButton::Right) ||
            !in.is_mouse_down(wope::MouseButton::Right) ||
            in.is_key_pressed_fixed(wope::KeyCode::G) ||
            in.is_key_released_fixed(wope::KeyCode::G) ||
            !in.has_mouse_position()) {
            return 127;
        }

        // 127d. Input::clear() resets buttons/keys/mouse/scroll while preserving gamepad connection.
        in.set_gamepad_connected(0U, true);
        in.set_gamepad_button(0U, wope::GamepadButton::South, true);
        in.add_scroll_delta(2.0F);
        in.clear();
        if (in.has_mouse_position() || in.mouse_x() != 0.0F || in.mouse_y() != 0.0F ||
            in.is_mouse_down(wope::MouseButton::Right) ||
            in.is_mouse_down(wope::MouseButton::Middle) ||
            in.is_gamepad_down(0U, wope::GamepadButton::South) ||
            !in.is_gamepad_connected(0U) ||
            in.scroll_delta() != 0.0F || in.scroll_delta_fixed() != 0.0F) {
            return 127;
        }

        // 127e. map_output_to_letterboxed_canvas maps window pixels -> letterboxed canvas space.
        // 1280x720 output with 160x144 ref => dst rect {240, 0, 800, 720} (scale = 5x).
        const wope::Vec2 center_px = wope::map_output_to_letterboxed_canvas(
            {640.0F, 360.0F}, {1280.0F, 720.0F}, {160.0F, 144.0F}, false, true);
        const wope::Vec2 top_left_px = wope::map_output_to_letterboxed_canvas(
            {240.0F, 0.0F}, {1280.0F, 720.0F}, {160.0F, 144.0F}, false, true);
        const wope::Vec2 clamped_bar = wope::map_output_to_letterboxed_canvas(
            {100.0F, 360.0F}, {1280.0F, 720.0F}, {160.0F, 144.0F}, false, true);
        const wope::Vec2 unclamped_bar = wope::map_output_to_letterboxed_canvas(
            {100.0F, 360.0F}, {1280.0F, 720.0F}, {160.0F, 144.0F}, false, false);
        const wope::Vec2 nan_mapped = wope::map_output_to_letterboxed_canvas(
            {kNaN, 360.0F}, {1280.0F, 720.0F}, {160.0F, 144.0F}, false, true);
        if (std::abs(center_px.x - 80.0F) > 1e-4F || std::abs(center_px.y - 72.0F) > 1e-4F ||
            std::abs(top_left_px.x - 0.0F) > 1e-4F || std::abs(top_left_px.y - 0.0F) > 1e-4F ||
            std::abs(clamped_bar.x - 0.0F) > 1e-4F || std::abs(clamped_bar.y - 72.0F) > 1e-4F ||
            std::abs(unclamped_bar.x - (-28.0F)) > 1e-4F ||
            std::abs(unclamped_bar.y - 72.0F) > 1e-4F ||
            nan_mapped.x != 0.0F || nan_mapped.y != 0.0F) {
            return 127;
        }
    }

    // 128. Virtual left stick (relative web touch analog stick) fallback & precedence.
    {
        wope::Input in{};
        in.set_virtual_left_stick(wope::Vec2{0.6F, -0.4F});
        const wope::Vec2 v0 = in.gamepad_left_stick(0U, 0.20F);
        const wope::Vec2 v1 = in.gamepad_left_stick(1U, 0.20F);
        if (std::abs(v0.x - 0.6F) > 1e-4F || std::abs(v0.y - (-0.4F)) > 1e-4F ||
            v1.x != 0.0F || v1.y != 0.0F) {
            return 128;
        }

        // Clamps vectors outside the unit circle to unit length.
        in.set_virtual_left_stick(wope::Vec2{3.0F, 4.0F});
        const wope::Vec2 clamped = in.virtual_left_stick();
        if (std::abs(clamped.x - 0.6F) > 1e-4F || std::abs(clamped.y - 0.8F) > 1e-4F) {
            return 128;
        }

        // Physical gamepad on slot 0 takes precedence when deflected past deadzone.
        in.set_gamepad_connected(0U, true);
        in.set_gamepad_axis(0U, wope::GamepadAxis::LeftX, -1.0F);
        in.set_gamepad_axis(0U, wope::GamepadAxis::LeftY, 0.0F);
        const wope::Vec2 phys = in.gamepad_left_stick(0U, 0.20F);
        if (std::abs(phys.x - (-1.0F)) > 1e-4F || std::abs(phys.y) > 1e-4F) {
            return 128;
        }

        // Non-finite input resets virtual stick cleanly, and clear() zeroes it.
        const wope::f32 kNaN = std::numeric_limits<wope::f32>::quiet_NaN();
        in.set_virtual_left_stick(wope::Vec2{kNaN, 0.5F});
        if (in.virtual_left_stick().x != 0.0F || in.virtual_left_stick().y != 0.0F) {
            return 128;
        }
        in.set_virtual_left_stick(wope::Vec2{0.5F, 0.5F});
        in.clear();
        if (in.virtual_left_stick().x != 0.0F || in.virtual_left_stick().y != 0.0F) {
            return 128;
        }
    }

    run_promo_2d_ecs_tests();

    return 0;
}
