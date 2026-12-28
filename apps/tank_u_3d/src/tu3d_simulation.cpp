#include "tu3d_simulation.hpp"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>
#include <entt/entity/registry.hpp>

#include "tu3d_stages.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/tag.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"

namespace tank_u_3d {

namespace {

[[nodiscard]] wope::u32 derive_match_rng(wope::u64 match_seed) noexcept {
    const wope::u32 mixed = static_cast<wope::u32>(
        (match_seed ^ (match_seed >> 32U) ^ 0x7A198509ULL) & 0xFFFFFFFFULL);
    return mixed != 0U ? mixed : 0x19850909U;
}

template <typename T>
void collect_sorted_by_sim_id(const entt::registry& registry,
                              std::vector<wope::ecs::SortedEntity<wope::u32>>& scratch) {
    wope::ecs::collect_sorted_entities<T, wope::components::TransformComponent>(
        registry, scratch,
        [](entt::entity, const T& comp, const wope::components::TransformComponent&) noexcept {
            return comp.sim_id;
        });
}

}  // namespace

TankU3DSimulation::TankU3DSimulation(entt::registry& registry)
    : registry_(registry),
      spawn_sys_(wave_queue_, presentation_events_),
      player_sys_(presentation_events_),
      enemy_ai_sys_(registry_, sim_events_bus_, presentation_events_),
      collision_sys_(sim_events_bus_),
      giant_sys_(presentation_events_),
      bullet_sys_(presentation_events_),
      powerup_sys_(presentation_events_) {}

std::vector<SimEvent> TankU3DSimulation::drain_sim_events() {
    std::vector<SimEvent> out{};
    out.swap(presentation_events_);
    return out;
}

void TankU3DSimulation::destroy_stage_and_dynamic_entities() {
    destroy_scratch_.clear();
    for (auto entity : registry_.view<entt::entity>()) {
        if (entity == state_entity_) {
            continue;
        }
        if (registry_.all_of<wope::components::CameraComponent>(entity)) {
            continue;
        }
        destroy_scratch_.push_back(entity);
    }
    for (auto entity : destroy_scratch_) {
        if (registry_.valid(entity)) {
            registry_.destroy(entity);
        }
    }
}

void TankU3DSimulation::destroy_dynamic_entities() {
    wope::ecs::destroy_all_with<TankComponent>(registry_, &destroy_scratch_);
    wope::ecs::destroy_all_with<BulletComponent>(registry_, &destroy_scratch_);
    wope::ecs::destroy_all_with<SpawnEffectComponent>(registry_, &destroy_scratch_);
    wope::ecs::destroy_all_with<PowerUpComponent>(registry_, &destroy_scratch_);
    wope::ecs::destroy_all_with<ExplosionComponent>(registry_, &destroy_scratch_);
    wope::ecs::destroy_all_with<ShieldRingComponent>(registry_, &destroy_scratch_);
}

void TankU3DSimulation::destroy_forest_entities() {
    wope::ecs::destroy_all_with<ForestTileComponent>(registry_, &destroy_scratch_);
}

void TankU3DSimulation::spawn_forest_entities(const std::vector<wope::Vec2>& positions) {
    for (const auto& fp : positions) {
        const auto fe = registry_.create();
        registry_.emplace<ForestTileComponent>(
            fe, ForestTileComponent{
                    .grid_x = static_cast<wope::u32>(fp.x / static_cast<wope::f32>(kSubTileSize)),
                    .grid_y = static_cast<wope::u32>(fp.y / static_cast<wope::f32>(kSubTileSize)),
                });
        registry_.emplace<wope::components::TransformComponent>(
            fe, wope::components::TransformComponent{.position = {fp.x, fp.y, 0.0F}});
    }
}

void TankU3DSimulation::build_stage_entities(TankU3DStateComponent& state, wope::u32 stage_index) {
    const wope::u32 clamped_stage = stage_index % kStageCount;
    auto stage = load_stage(clamped_stage);
    stage_name_ = stage.name;
    wave_queue_ = std::move(stage.enemy_wave);

    state.stage_index = clamped_stage;
    state.enemies_remaining_to_spawn = static_cast<wope::u32>(wave_queue_.size());
    ++state.map_revision;

    // 26x26 sub-tile playfield tilemap (8x8 simulation units per tile = 208x208).
    state.tilemap_entity = registry_.create();
    registry_.emplace<wope::components::TagComponent>(state.tilemap_entity, "TankU3DMap");
    registry_.emplace<wope::components::TransformComponent>(state.tilemap_entity);
    registry_.emplace<wope::components::TilemapComponent>(
        state.tilemap_entity,
        wope::components::TilemapComponent{
            .width = kGridSize,
            .height = kGridSize,
            .tile_size = kSubTileSize,
            .tileset = {},
            .tileset_columns = 6U,
            .sort_layer = -100,
            .tiles = std::move(stage.tiles),
            .solid_tiles = build_tank_u_solid_flags(),
        });

    // Eagle HQ at (96, 192).
    state.eagle_entity = registry_.create();
    registry_.emplace<wope::components::TagComponent>(state.eagle_entity, "EagleHQ");
    registry_.emplace<wope::components::TransformComponent>(
        state.eagle_entity, wope::components::TransformComponent{.position = {96.0F, 192.0F, 0.0F}});
    registry_.emplace<EagleComponent>(state.eagle_entity);

    // 3D Forest tree tiles.
    spawn_forest_entities(stage.forest_positions);

    // Destructible environment props for this stage.
    state.props.clear();
    state.props.reserve(stage.props.size());
    for (const auto& pp : stage.props) {
        state.props.push_back(make_destructible_prop(state, pp.kind, pp.sim_pos));
    }

    // Giant Enemy Colossus for Stage 4 pursuit.
    state.giant = stage.has_giant_enemy ? make_giant_enemy(state) : GiantEnemyState{};
}

void TankU3DSimulation::spawn_initial_player_spawns(TankU3DStateComponent& state) {
    for (wope::u32 p = 0U; p < kMaxPlayers; ++p) {
        if (!state.player_joined[p]) {
            continue;
        }
        const wope::Vec2 pad = player_spawn_pos(p);
        const SpawnEffectComponent sp{
            .sim_id = alloc_sim_id(state),
            .kind = TankKind::Player,
            .player_index = p,
            .is_player = true,
            .is_bonus = false,
            .timer = 0.0F,
            .duration = 0.65F,
            .frame = 0U,
        };
        (void)create_spawn_effect_entity(registry_, sp, {pad.x, pad.y, 0.0F});
    }
}

void TankU3DSimulation::reset_match(const TankU3DSimConfig& cfg, entt::entity state_entity) {
    state_entity_ = state_entity;
    resim_tracker_.reset();
    presentation_events_.clear();
    destroy_stage_and_dynamic_entities();

    auto& state = registry_.get<TankU3DStateComponent>(state_entity_);
    const auto kept_banner = state.banner;
    const wope::u32 prev_rev = state.map_revision;

    state = TankU3DStateComponent{};
    state.phase = cfg.start_phase;
    state.stage_index = cfg.stage_index % kStageCount;
    state.is_multiplayer = cfg.is_multiplayer;
    state.next_sim_id = 1U;
    state.phase_timer = 1.4F;
    state.spawn_timer = 0.2F;
    state.map_revision = prev_rev + 1U;
    state.banner = kept_banner;

    if (cfg.is_multiplayer) {
        const wope::u32 clamped_humans = std::clamp(cfg.human_count, 1U, kMaxPlayers);
        state.human_count = clamped_humans;
        state.local_player_index = std::min(cfg.local_player_slot, kMaxPlayers - 1U);
        state.rng_state = derive_match_rng(cfg.match_seed);
        state.active_player_count = clamped_humans;
        state.lives = static_cast<wope::i32>(clamped_humans * 3U);
        for (wope::u32 p = 0U; p < kMaxPlayers; ++p) {
            state.player_joined[p] = (p < clamped_humans);
            state.player_lives[p] = (p < clamped_humans) ? 3 : 0;
        }
    } else {
        state.human_count = 1U;
        state.local_player_index = 0U;
        state.rng_state = 0x19850909U;
        state.active_player_count = 1U;
        state.lives = 3;
        state.player_joined = {true, false, false, false};
        state.player_lives = {3, 0, 0, 0};
    }

    build_stage_entities(state, state.stage_index);
    if (cfg.start_phase != GamePhase::MultiplayerLobby) {
        spawn_initial_player_spawns(state);
        presentation_events_.push_back(
            SimEvent{.kind = SimEventKind::StageStart, .value = state.stage_index});
    }
}

void TankU3DSimulation::advance_to_stage(wope::u32 next_stage_index, bool reset_score_and_lives) {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return;
    }

    destroy_stage_and_dynamic_entities();

    auto& state = registry_.get<TankU3DStateComponent>(state_entity_);
    const bool kept_mp = state.is_multiplayer;
    const wope::u32 kept_humans = state.human_count;
    const wope::u32 kept_local = state.local_player_index;
    const auto kept_autopilot = state.player_autopilot;
    const wope::u32 kept_rng = reset_score_and_lives && !kept_mp ? 0x19850909U : state.rng_state;
    const wope::u32 kept_next_id = reset_score_and_lives && !kept_mp ? 1U : state.next_sim_id;
    const auto kept_joined =
        (reset_score_and_lives && !kept_mp)
            ? std::array<bool, kMaxPlayers>{true, false, false, false}
            : state.player_joined;
    auto kept_player_lives = state.player_lives;
    const wope::u32 kept_score = reset_score_and_lives ? 0U : state.score;
    const auto kept_player_scores =
        reset_score_and_lives ? std::array<wope::u32, kMaxPlayers>{} : state.player_scores;
    const auto kept_player_kills =
        reset_score_and_lives ? std::array<wope::u32, kMaxPlayers>{} : state.player_kills;
    const auto kept_banner = state.banner;
    const bool kept_suppress = state.suppress_side_effects;
    const wope::u32 prev_rev = state.map_revision;

    wope::u32 kept_players = 0U;
    wope::i32 total_lives = 0;
    for (wope::u32 i = 0U; i < kMaxPlayers; ++i) {
        if (kept_joined[i]) {
            kept_player_lives[i] = reset_score_and_lives ? 3 : std::max(1, kept_player_lives[i]);
            ++kept_players;
            total_lives += kept_player_lives[i];
        } else {
            kept_player_lives[i] = 0;
        }
    }

    state = TankU3DStateComponent{};
    state.phase = GamePhase::StageIntro;
    state.stage_index = next_stage_index % kStageCount;
    state.active_player_count = kept_players;
    state.player_joined = kept_joined;
    state.player_lives = kept_player_lives;
    state.lives = total_lives;
    state.score = kept_score;
    state.player_scores = kept_player_scores;
    state.player_kills = kept_player_kills;
    state.is_multiplayer = kept_mp;
    state.human_count = kept_humans;
    state.local_player_index = kept_local;
    state.player_autopilot = kept_autopilot;
    state.rng_state = kept_rng;
    state.next_sim_id = kept_next_id != 0U ? kept_next_id : 1U;
    state.phase_timer = 1.4F;
    state.spawn_timer = 0.2F;
    state.map_revision = prev_rev + 1U;
    state.banner = kept_banner;
    state.suppress_side_effects = kept_suppress;

    build_stage_entities(state, state.stage_index);
    spawn_initial_player_spawns(state);
    if (!kept_suppress) {
        presentation_events_.push_back(
            SimEvent{.kind = SimEventKind::StageStart, .value = state.stage_index});
    }
}

void TankU3DSimulation::drop_in_local_player(wope::u32 player_index) {
    if (player_index >= kMaxPlayers || state_entity_ == entt::null ||
        !registry_.valid(state_entity_)) {
        return;
    }
    auto& state = registry_.get<TankU3DStateComponent>(state_entity_);
    if (state.is_multiplayer || state.player_joined[player_index]) {
        return;
    }
    state.player_joined[player_index] = true;
    state.player_lives[player_index] = 3;

    wope::u32 joined_count = 0U;
    wope::i32 total_lives = 0;
    for (wope::u32 i = 0U; i < kMaxPlayers; ++i) {
        if (state.player_joined[i]) {
            ++joined_count;
            total_lives += std::max(0, state.player_lives[i]);
        }
    }
    state.active_player_count = joined_count;
    state.lives = total_lives;

    const wope::Vec2 pad = player_spawn_pos(player_index);
    const SpawnEffectComponent sp{
        .sim_id = alloc_sim_id(state),
        .kind = TankKind::Player,
        .player_index = player_index,
        .is_player = true,
        .is_bonus = false,
        .timer = 0.0F,
        .duration = 0.65F,
        .frame = 0U,
    };
    (void)create_spawn_effect_entity(registry_, sp, {pad.x, pad.y, 0.0F});
}

void TankU3DSimulation::advance_tick(wope::u32 tick,
                                     std::span<const wope::PlayerInputFrame> inputs) {
    advance_tick_with_context(wope::net::TickContext{.tick = tick}, inputs);
}

void TankU3DSimulation::advance_tick_with_context(
    const wope::net::TickContext& ctx, std::span<const wope::PlayerInputFrame> inputs) {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return;
    }

    auto& state = registry_.get<TankU3DStateComponent>(state_entity_);
    state.suppress_side_effects = resim_tracker_.begin_tick(ctx);

    if (state.phase == GamePhase::Paused || state.phase == GamePhase::MultiplayerLobby) {
        state.suppress_side_effects = false;
        return;
    }

    if (state.is_multiplayer) {
        const wope::u32 human_limit = std::min(state.human_count, kMaxPlayers);
        for (wope::u32 p = 0U; p < human_limit; ++p) {
            if ((ctx.disconnected_mask & static_cast<wope::u8>(1U << p)) != 0U) {
                state.player_autopilot[p] = true;
            }
        }
    }

    player_sys_.set_inputs(inputs);
    spawn_sys_.update(registry_, kFixedDt);
    player_sys_.update(registry_, kFixedDt);
    enemy_ai_sys_.update(registry_, kFixedDt);
    blocking_sys_.update(registry_, kFixedDt);
    collision_sys_.update(registry_, kFixedDt);
    giant_sys_.update(registry_, kFixedDt);
    bullet_sys_.update(registry_, kFixedDt);
    powerup_sys_.update(registry_, kFixedDt);

    auto& post_state = registry_.get<TankU3DStateComponent>(state_entity_);
    if (post_state.request_next_stage) {
        post_state.request_next_stage = false;
        advance_to_stage(post_state.stage_index + 1U, false);
    }

    registry_.get<TankU3DStateComponent>(state_entity_).suppress_side_effects = false;
}

void TankU3DSimulation::save_state(wope::net::ByteWriter& writer) const {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return;
    }
    const auto& state = registry_.get<TankU3DStateComponent>(state_entity_);

    writer.write_u8(kSnapshotVersion);
    writer.write_u8(static_cast<wope::u8>(state.phase));
    writer.write_u32(state.stage_index);
    writer.write_i32(state.lives);
    writer.write_u32(state.active_player_count);
    for (wope::u32 i = 0U; i < kMaxPlayers; ++i) {
        writer.write_bool(state.player_joined[i]);
        writer.write_i32(state.player_lives[i]);
        writer.write_u32(state.player_scores[i]);
        writer.write_u32(state.player_kills[i]);
        writer.write_bool(state.player_autopilot[i]);
    }
    writer.write_u32(state.score);
    writer.write_u32(state.enemies_remaining_to_spawn);
    writer.write_u32(state.enemies_alive);
    writer.write_u32(state.enemies_spawned_count);
    writer.write_u32(state.stage_kills);
    writer.write_f32(state.spawn_timer);
    writer.write_u32(state.next_spawn_slot);
    writer.write_f32(state.freeze_timer);
    writer.write_f32(state.shovel_timer);
    writer.write_f32(state.phase_timer);
    writer.write_f32(state.game_over_y);
    writer.write_u32(state.rng_state);
    writer.write_u32(state.next_sim_id);
    writer.write_bool(state.is_multiplayer);
    writer.write_u32(state.human_count);
    writer.write_bool(state.request_next_stage);
    writer.write_bool(state.request_restart_stage);
    writer.write_bool(state.request_restart_game);

    const bool eagle_destroyed =
        registry_.valid(state.eagle_entity) && registry_.all_of<EagleComponent>(state.eagle_entity)
            ? registry_.get<EagleComponent>(state.eagle_entity).destroyed
            : false;
    writer.write_bool(eagle_destroyed);

    constexpr wope::u32 kExpectedTiles = kGridSize * kGridSize;
    if (registry_.valid(state.tilemap_entity) &&
        registry_.all_of<wope::components::TilemapComponent>(state.tilemap_entity)) {
        const auto& map = registry_.get<wope::components::TilemapComponent>(state.tilemap_entity);
        writer.write_u32(kExpectedTiles);
        for (wope::u32 i = 0U; i < kExpectedTiles; ++i) {
            const wope::u16 tile = i < map.tiles.size() ? map.tiles[i] : 0U;
            writer.write_u8(static_cast<wope::u8>(tile & 0xFFU));
        }
    } else {
        writer.write_u32(0U);
    }

    collect_sorted_by_sim_id<TankComponent>(registry_, snap_scratch_);
    writer.write_u32(static_cast<wope::u32>(snap_scratch_.size()));
    for (const auto& item : snap_scratch_) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& tc = registry_.get<TankComponent>(item.entity);
        writer.write_vec3(tf.position);
        writer.write_u32(tc.sim_id);
        writer.write_u8(static_cast<wope::u8>(tc.kind));
        writer.write_u32(tc.player_index);
        writer.write_u8(static_cast<wope::u8>(tc.facing));
        writer.write_f32(tc.move_speed);
        writer.write_f32(tc.fire_cooldown);
        writer.write_f32(tc.fire_timer);
        writer.write_f32(tc.recoil_timer);
        writer.write_f32(tc.anim_timer);
        writer.write_u32(tc.anim_frame);
        writer.write_i32(tc.hp);
        writer.write_i32(tc.max_hp);
        writer.write_u32(tc.power_tier);
        writer.write_f32(tc.shield_timer);
        writer.write_f32(tc.ice_slide_timer);
        writer.write_u8(static_cast<wope::u8>(tc.ice_dir));
        writer.write_bool(tc.is_player);
        writer.write_bool(tc.is_bonus);
        writer.write_f32(tc.bonus_blink_timer);
        writer.write_bool(tc.alive);

        if (tc.is_player) {
            const auto pt = registry_.all_of<PlayerTankComponent>(item.entity)
                                ? registry_.get<PlayerTankComponent>(item.entity)
                                : PlayerTankComponent{.player_index = tc.player_index};
            writer.write_u32(pt.player_index);
            writer.write_u32(pt.active_bullets);
            writer.write_u32(pt.max_bullets);
            writer.write_f32(pt.ai_turn_timer);
            writer.write_f32(pt.ai_fire_timer);
        } else {
            const auto ai = registry_.all_of<EnemyTankComponent>(item.entity)
                                ? registry_.get<EnemyTankComponent>(item.entity)
                                : EnemyTankComponent{};
            writer.write_f32(ai.ai_turn_timer);
            writer.write_f32(ai.ai_fire_timer);
            writer.write_u32(ai.points);
        }
    }

    collect_sorted_by_sim_id<BulletComponent>(registry_, snap_scratch_);
    writer.write_u32(static_cast<wope::u32>(snap_scratch_.size()));
    for (const auto& item : snap_scratch_) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& b = registry_.get<BulletComponent>(item.entity);
        writer.write_vec3(tf.position);
        writer.write_u32(b.sim_id);
        writer.write_u8(static_cast<wope::u8>(b.dir));
        writer.write_f32(b.speed);
        writer.write_bool(b.from_player);
        writer.write_bool(b.steel_piercing);
        writer.write_u32(b.owner_sim_id);
        writer.write_u32(b.owner_player_index);
        writer.write_bool(b.alive);
    }

    collect_sorted_by_sim_id<SpawnEffectComponent>(registry_, snap_scratch_);
    writer.write_u32(static_cast<wope::u32>(snap_scratch_.size()));
    for (const auto& item : snap_scratch_) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& sp = registry_.get<SpawnEffectComponent>(item.entity);
        writer.write_vec3(tf.position);
        writer.write_u32(sp.sim_id);
        writer.write_u8(static_cast<wope::u8>(sp.kind));
        writer.write_u32(sp.player_index);
        writer.write_bool(sp.is_player);
        writer.write_bool(sp.is_bonus);
        writer.write_f32(sp.timer);
        writer.write_f32(sp.duration);
        writer.write_u32(sp.frame);
    }

    collect_sorted_by_sim_id<PowerUpComponent>(registry_, snap_scratch_);
    writer.write_u32(static_cast<wope::u32>(snap_scratch_.size()));
    for (const auto& item : snap_scratch_) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& pu = registry_.get<PowerUpComponent>(item.entity);
        writer.write_vec3(tf.position);
        writer.write_u32(pu.sim_id);
        writer.write_u8(static_cast<wope::u8>(pu.kind));
        writer.write_f32(pu.lifetime);
        writer.write_f32(pu.blink_timer);
    }

    collect_sorted_by_sim_id<ExplosionComponent>(registry_, snap_scratch_);
    writer.write_u32(static_cast<wope::u32>(snap_scratch_.size()));
    for (const auto& item : snap_scratch_) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& ex = registry_.get<ExplosionComponent>(item.entity);
        writer.write_vec3(tf.position);
        writer.write_u32(ex.sim_id);
        writer.write_bool(ex.large);
        writer.write_f32(ex.timer);
        writer.write_f32(ex.duration);
        writer.write_u32(ex.frame);
    }

    collect_sorted_by_sim_id<ShieldRingComponent>(registry_, snap_scratch_);
    writer.write_u32(static_cast<wope::u32>(snap_scratch_.size()));
    for (const auto& item : snap_scratch_) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& sr = registry_.get<ShieldRingComponent>(item.entity);
        writer.write_vec3(tf.position);
        writer.write_u32(sr.sim_id);
        writer.write_u32(sr.owner_sim_id);
        writer.write_u32(sr.owner_player_index);
        writer.write_f32(sr.anim_timer);
        writer.write_u32(sr.frame);
    }

    // Destructible environment props (deterministic vector order).
    writer.write_u32(static_cast<wope::u32>(state.props.size()));
    for (const auto& prop : state.props) {
        writer.write_u32(prop.sim_id);
        writer.write_u8(static_cast<wope::u8>(prop.kind));
        writer.write_f32(prop.sim_pos.x);
        writer.write_f32(prop.sim_pos.y);
        writer.write_f32(prop.half_size);
        writer.write_i32(prop.hp);
        writer.write_i32(prop.max_hp);
        writer.write_f32(prop.hit_flash_timer);
        writer.write_bool(prop.alive);
    }

    // Giant Enemy Colossus state.
    const auto& g = state.giant;
    writer.write_bool(g.active);
    writer.write_bool(g.alive);
    writer.write_bool(g.dying);
    writer.write_u32(g.sim_id);
    writer.write_f32(g.sim_pos.x);
    writer.write_f32(g.sim_pos.y);
    writer.write_f32(g.sim_vel.x);
    writer.write_f32(g.sim_vel.y);
    writer.write_f32(g.yaw_rad);
    writer.write_f32(g.radius);
    writer.write_f32(g.move_speed);
    writer.write_i32(g.hp);
    writer.write_i32(g.max_hp);
    writer.write_f32(g.gait_phase);
    writer.write_f32(g.gait_speed);
    writer.write_i32(g.last_foot_side);
    writer.write_f32(g.hit_flash_timer);
    writer.write_f32(g.stagger_timer);
    writer.write_f32(g.stomp_anim_timer);
    writer.write_f32(g.stomp_cooldown);
    writer.write_f32(g.steer.stuck_timer);
    writer.write_i32(static_cast<wope::i32>(g.steer.bias));
    writer.write_f32(g.steer.commit_timer);
    writer.write_f32(g.steer.last_progress_pos.x);
    writer.write_f32(g.steer.last_progress_pos.y);
    writer.write_f32(g.death_timer);
}

bool TankU3DSimulation::load_state(wope::net::ByteReader& reader) {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return false;
    }

    const wope::u8 version = reader.read_u8();
    if (!reader.ok() || version != kSnapshotVersion) {
        return false;
    }

    auto& state = registry_.get<TankU3DStateComponent>(state_entity_);
    const wope::u32 prev_stage_index = state.stage_index;
    const wope::u32 prev_rev = state.map_revision;
    TankU3DStateComponent loaded_state = state;

    loaded_state.phase = static_cast<GamePhase>(reader.read_u8());
    const wope::u32 loaded_stage_index = reader.read_u32();
    if (!reader.ok() || loaded_stage_index >= kStageCount) {
        return false;
    }
    loaded_state.stage_index = loaded_stage_index;
    loaded_state.lives = reader.read_i32();
    loaded_state.active_player_count = reader.read_u32();
    for (wope::u32 i = 0U; i < kMaxPlayers; ++i) {
        loaded_state.player_joined[i] = reader.read_bool();
        loaded_state.player_lives[i] = reader.read_i32();
        loaded_state.player_scores[i] = reader.read_u32();
        loaded_state.player_kills[i] = reader.read_u32();
        loaded_state.player_autopilot[i] = reader.read_bool();
    }
    loaded_state.score = reader.read_u32();
    loaded_state.enemies_remaining_to_spawn = reader.read_u32();
    loaded_state.enemies_alive = reader.read_u32();
    loaded_state.enemies_spawned_count = reader.read_u32();
    loaded_state.stage_kills = reader.read_u32();
    loaded_state.spawn_timer = reader.read_f32();
    loaded_state.next_spawn_slot = reader.read_u32();
    loaded_state.freeze_timer = reader.read_f32();
    loaded_state.shovel_timer = reader.read_f32();
    loaded_state.phase_timer = reader.read_f32();
    loaded_state.game_over_y = reader.read_f32();
    loaded_state.rng_state = reader.read_u32();
    loaded_state.next_sim_id = reader.read_u32();
    loaded_state.is_multiplayer = reader.read_bool();
    loaded_state.human_count = reader.read_u32();
    loaded_state.request_next_stage = reader.read_bool();
    loaded_state.request_restart_stage = reader.read_bool();
    loaded_state.request_restart_game = reader.read_bool();

    const bool eagle_destroyed = reader.read_bool();
    const wope::u32 tile_count = reader.read_u32();
    constexpr wope::u32 kExpectedTiles = kGridSize * kGridSize;
    if (!reader.ok() || tile_count != kExpectedTiles) {
        return false;
    }
    std::vector<wope::u16> loaded_tiles(kExpectedTiles, 0U);
    for (wope::u32 i = 0U; i < kExpectedTiles; ++i) {
        loaded_tiles[i] = static_cast<wope::u16>(reader.read_u8());
    }
    if (!reader.ok()) {
        return false;
    }

    struct LoadedTank {
        wope::Vec3 pos{};
        TankComponent tank{};
        PlayerTankComponent player{};
        EnemyTankComponent enemy{};
    };
    const wope::u32 tank_count = reader.read_u32();
    if (!reader.ok() || tank_count > 64U) {
        return false;
    }
    std::vector<LoadedTank> loaded_tanks(tank_count);
    for (wope::u32 i = 0U; i < tank_count; ++i) {
        auto& item = loaded_tanks[i];
        item.pos = reader.read_vec3();
        item.tank.sim_id = reader.read_u32();
        item.tank.kind = static_cast<TankKind>(reader.read_u8());
        item.tank.player_index = reader.read_u32();
        item.tank.facing = static_cast<Direction>(reader.read_u8());
        item.tank.move_speed = reader.read_f32();
        item.tank.fire_cooldown = reader.read_f32();
        item.tank.fire_timer = reader.read_f32();
        item.tank.recoil_timer = reader.read_f32();
        item.tank.anim_timer = reader.read_f32();
        item.tank.anim_frame = reader.read_u32();
        item.tank.hp = reader.read_i32();
        item.tank.max_hp = reader.read_i32();
        item.tank.power_tier = reader.read_u32();
        item.tank.shield_timer = reader.read_f32();
        item.tank.ice_slide_timer = reader.read_f32();
        item.tank.ice_dir = static_cast<Direction>(reader.read_u8());
        item.tank.is_player = reader.read_bool();
        item.tank.is_bonus = reader.read_bool();
        item.tank.bonus_blink_timer = reader.read_f32();
        item.tank.alive = reader.read_bool();
        if (item.tank.is_player) {
            item.player.player_index = reader.read_u32();
            item.player.active_bullets = reader.read_u32();
            item.player.max_bullets = reader.read_u32();
            item.player.ai_turn_timer = reader.read_f32();
            item.player.ai_fire_timer = reader.read_f32();
        } else {
            item.enemy.ai_turn_timer = reader.read_f32();
            item.enemy.ai_fire_timer = reader.read_f32();
            item.enemy.points = reader.read_u32();
        }
    }

    struct LoadedBullet {
        wope::Vec3 pos{};
        BulletComponent bullet{};
    };
    const wope::u32 bullet_count = reader.read_u32();
    if (!reader.ok() || bullet_count > 128U) {
        return false;
    }
    std::vector<LoadedBullet> loaded_bullets(bullet_count);
    for (wope::u32 i = 0U; i < bullet_count; ++i) {
        auto& item = loaded_bullets[i];
        item.pos = reader.read_vec3();
        item.bullet.sim_id = reader.read_u32();
        item.bullet.dir = static_cast<Direction>(reader.read_u8());
        item.bullet.speed = reader.read_f32();
        item.bullet.from_player = reader.read_bool();
        item.bullet.steel_piercing = reader.read_bool();
        item.bullet.owner_sim_id = reader.read_u32();
        item.bullet.owner_player_index = reader.read_u32();
        item.bullet.alive = reader.read_bool();
    }

    struct LoadedSpawn {
        wope::Vec3 pos{};
        SpawnEffectComponent sp{};
    };
    const wope::u32 spawn_count = reader.read_u32();
    if (!reader.ok() || spawn_count > 32U) {
        return false;
    }
    std::vector<LoadedSpawn> loaded_spawns(spawn_count);
    for (wope::u32 i = 0U; i < spawn_count; ++i) {
        auto& item = loaded_spawns[i];
        item.pos = reader.read_vec3();
        item.sp.sim_id = reader.read_u32();
        item.sp.kind = static_cast<TankKind>(reader.read_u8());
        item.sp.player_index = reader.read_u32();
        item.sp.is_player = reader.read_bool();
        item.sp.is_bonus = reader.read_bool();
        item.sp.timer = reader.read_f32();
        item.sp.duration = reader.read_f32();
        item.sp.frame = reader.read_u32();
    }

    struct LoadedPowerUp {
        wope::Vec3 pos{};
        PowerUpComponent pu{};
    };
    const wope::u32 powerup_count = reader.read_u32();
    if (!reader.ok() || powerup_count > 32U) {
        return false;
    }
    std::vector<LoadedPowerUp> loaded_powerups(powerup_count);
    for (wope::u32 i = 0U; i < powerup_count; ++i) {
        auto& item = loaded_powerups[i];
        item.pos = reader.read_vec3();
        item.pu.sim_id = reader.read_u32();
        item.pu.kind = static_cast<PowerUpKind>(reader.read_u8());
        item.pu.lifetime = reader.read_f32();
        item.pu.blink_timer = reader.read_f32();
    }

    struct LoadedExplosion {
        wope::Vec3 pos{};
        ExplosionComponent ex{};
    };
    const wope::u32 explosion_count = reader.read_u32();
    if (!reader.ok() || explosion_count > 128U) {
        return false;
    }
    std::vector<LoadedExplosion> loaded_explosions(explosion_count);
    for (wope::u32 i = 0U; i < explosion_count; ++i) {
        auto& item = loaded_explosions[i];
        item.pos = reader.read_vec3();
        item.ex.sim_id = reader.read_u32();
        item.ex.large = reader.read_bool();
        item.ex.timer = reader.read_f32();
        item.ex.duration = reader.read_f32();
        item.ex.frame = reader.read_u32();
    }

    struct LoadedShield {
        wope::Vec3 pos{};
        ShieldRingComponent sr{};
    };
    const wope::u32 ring_count = reader.read_u32();
    if (!reader.ok() || ring_count > 16U) {
        return false;
    }
    std::vector<LoadedShield> loaded_rings(ring_count);
    for (wope::u32 i = 0U; i < ring_count; ++i) {
        auto& item = loaded_rings[i];
        item.pos = reader.read_vec3();
        item.sr.sim_id = reader.read_u32();
        item.sr.owner_sim_id = reader.read_u32();
        item.sr.owner_player_index = reader.read_u32();
        item.sr.anim_timer = reader.read_f32();
        item.sr.frame = reader.read_u32();
    }

    const wope::u32 prop_count = reader.read_u32();
    if (!reader.ok() || prop_count > 128U) {
        return false;
    }
    loaded_state.props.clear();
    loaded_state.props.resize(prop_count);
    for (wope::u32 i = 0U; i < prop_count; ++i) {
        auto& prop = loaded_state.props[i];
        prop.sim_id = reader.read_u32();
        const wope::u8 raw_kind = reader.read_u8();
        if (raw_kind >= static_cast<wope::u8>(PropKind::Count)) {
            return false;
        }
        prop.kind = static_cast<PropKind>(raw_kind);
        prop.sim_pos.x = reader.read_f32();
        prop.sim_pos.y = reader.read_f32();
        prop.half_size = reader.read_f32();
        prop.hp = reader.read_i32();
        prop.max_hp = reader.read_i32();
        prop.hit_flash_timer = reader.read_f32();
        prop.alive = reader.read_bool();
    }

    auto& lg = loaded_state.giant;
    lg.active = reader.read_bool();
    lg.alive = reader.read_bool();
    lg.dying = reader.read_bool();
    lg.sim_id = reader.read_u32();
    lg.sim_pos.x = reader.read_f32();
    lg.sim_pos.y = reader.read_f32();
    lg.sim_vel.x = reader.read_f32();
    lg.sim_vel.y = reader.read_f32();
    lg.yaw_rad = reader.read_f32();
    lg.radius = reader.read_f32();
    lg.move_speed = reader.read_f32();
    lg.hp = reader.read_i32();
    lg.max_hp = reader.read_i32();
    lg.gait_phase = reader.read_f32();
    lg.gait_speed = reader.read_f32();
    lg.last_foot_side = reader.read_i32();
    lg.hit_flash_timer = reader.read_f32();
    lg.stagger_timer = reader.read_f32();
    lg.stomp_anim_timer = reader.read_f32();
    lg.stomp_cooldown = reader.read_f32();
    lg.steer.stuck_timer = reader.read_f32();
    const wope::i32 loaded_steer_bias = reader.read_i32();
    lg.steer.bias = (loaded_steer_bias < 0) ? wope::i8{-1} : wope::i8{1};
    lg.steer.commit_timer = reader.read_f32();
    lg.steer.last_progress_pos.x = reader.read_f32();
    lg.steer.last_progress_pos.y = reader.read_f32();
    lg.death_timer = reader.read_f32();

    if (!reader.ok()) {
        return false;
    }

    state = std::move(loaded_state);
    state.map_revision = prev_rev + 1U;

    if (loaded_stage_index != prev_stage_index) {
        destroy_forest_entities();
        auto stage = load_stage(loaded_stage_index);
        stage_name_ = stage.name;
        wave_queue_ = std::move(stage.enemy_wave);
        spawn_forest_entities(stage.forest_positions);
    }

    if (registry_.valid(state.tilemap_entity) &&
        registry_.all_of<wope::components::TilemapComponent>(state.tilemap_entity)) {
        auto& map = registry_.get<wope::components::TilemapComponent>(state.tilemap_entity);
        map.tiles = std::move(loaded_tiles);
    }

    if (registry_.valid(state.eagle_entity) &&
        registry_.all_of<EagleComponent>(state.eagle_entity)) {
        registry_.get<EagleComponent>(state.eagle_entity).destroyed = eagle_destroyed;
    }

    destroy_dynamic_entities();
    state.player_entity = entt::null;
    state.player_entities.fill(entt::null);

    for (const auto& item : loaded_tanks) {
        (void)create_tank_entity(registry_, state, item.tank, item.pos,
                                 item.tank.is_player ? &item.player : nullptr,
                                 item.tank.is_player ? nullptr : &item.enemy);
    }
    for (const auto& item : loaded_bullets) {
        (void)create_bullet_entity(registry_, item.bullet, item.pos);
    }
    for (const auto& item : loaded_spawns) {
        (void)create_spawn_effect_entity(registry_, item.sp, item.pos);
    }
    for (const auto& item : loaded_powerups) {
        (void)create_powerup_entity(registry_, item.pu, item.pos);
    }
    for (const auto& item : loaded_explosions) {
        (void)create_explosion_entity(registry_, item.ex, item.pos);
    }
    for (const auto& item : loaded_rings) {
        (void)create_shield_ring_entity(registry_, item.sr, item.pos);
    }

    return true;
}

}  // namespace tank_u_3d
