#include "wope/wope.hpp"

#include <cmath>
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

    // 6. Camera zoom projection (1x, 2x, 0.5x, and gap-free adjacent tiles at fractional zoom)
    const wope::Vec2 cam_pos{0.0F, 0.0F};
    const wope::Vec2 viewport{160.0F, 128.0F};
    const wope::RectF center_tile{72.0F, 56.0F, 16.0F, 16.0F};  // centered at (80, 64)

    const wope::RectF p1 =
        wope::components::project_world_to_screen(center_tile, cam_pos, viewport, 1.0F);
    if (p1.x != 72.0F || p1.y != 56.0F || p1.w != 16.0F || p1.h != 16.0F) {
        return 14;
    }

    const wope::RectF p2 =
        wope::components::project_world_to_screen(center_tile, cam_pos, viewport, 2.0F);
    if (p2.x != 64.0F || p2.y != 48.0F || p2.w != 32.0F || p2.h != 32.0F) {
        return 15;
    }

    const wope::RectF p_half =
        wope::components::project_world_to_screen(center_tile, cam_pos, viewport, 0.5F);
    if (p_half.x != 76.0F || p_half.y != 60.0F || p_half.w != 8.0F || p_half.h != 8.0F) {
        return 16;
    }

    const wope::RectF adj_a = wope::components::project_world_to_screen(
        {16.0F, 16.0F, 16.0F, 16.0F}, cam_pos, viewport, 1.25F);
    const wope::RectF adj_b = wope::components::project_world_to_screen(
        {32.0F, 16.0F, 16.0F, 16.0F}, cam_pos, viewport, 1.25F);
    if ((adj_a.x + adj_a.w) != adj_b.x) {
        return 17;
    }

    return 0;
}
