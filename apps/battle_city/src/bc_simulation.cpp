#include "bc_simulation.hpp"

#include <algorithm>
#include <entt/entity/registry.hpp>

#include "bc_art.hpp"
#include "bc_stages.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/tag.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"

namespace battle_city {

namespace {

template <typename T>
struct SnapItem {
    wope::u32 sim_id{0U};
    entt::entity entity{entt::null};
    T comp{};
};

template <typename T>
[[nodiscard]] std::vector<SnapItem<T>> collect_sorted(const entt::registry& registry) {
    std::vector<SnapItem<T>> out{};
    auto view = registry.view<const T, const wope::components::TransformComponent>();
    for (auto e : view) {
        const auto& c = view.template get<const T>(e);
        out.push_back(SnapItem<T>{.sim_id = c.sim_id, .entity = e, .comp = c});
    }
    std::sort(out.begin(), out.end(), [](const SnapItem<T>& a, const SnapItem<T>& b) {
        return a.sim_id < b.sim_id;
    });
    return out;
}

template <typename Component>
void destroy_all_with(entt::registry& registry) {
    std::vector<entt::entity> list{};
    for (auto e : registry.view<Component>()) {
        list.push_back(e);
    }
    for (auto e : list) {
        if (registry.valid(e)) {
            registry.destroy(e);
        }
    }
}

[[nodiscard]] wope::u32 derive_match_rng(wope::u64 match_seed) noexcept {
    const wope::u32 mixed = static_cast<wope::u32>(
        (match_seed ^ (match_seed >> 32U) ^ 0xBC198509ULL) & 0xFFFFFFFFULL);
    return mixed != 0U ? mixed : 0x19850909U;
}

}  // namespace

BattleCitySimulation::BattleCitySimulation(entt::registry& registry)
    : registry_(registry),
      spawn_sys_(textures_, wave_queue_),
      player_sys_(textures_),
      enemy_ai_sys_(registry_, sim_events_, textures_),
      collision_sys_(sim_events_),
      bullet_sys_(textures_),
      powerup_sys_(textures_) {}

void BattleCitySimulation::set_render_assets(const BattleTextures& textures,
                                             wope::TextureHandle tileset_tex,
                                             wope::TextureHandle forest_tex,
                                             wope::TextureHandle eagle_tex) noexcept {
    textures_ = textures;
    tileset_tex_ = tileset_tex;
    forest_tex_ = forest_tex;
    eagle_tex_ = eagle_tex;
}

void BattleCitySimulation::destroy_stage_and_dynamic_entities() {
    std::vector<entt::entity> to_destroy{};
    for (auto entity : registry_.view<entt::entity>()) {
        if (entity == state_entity_) {
            continue;
        }
        if (registry_.all_of<wope::components::CameraComponent>(entity)) {
            continue;
        }
        to_destroy.push_back(entity);
    }
    for (auto entity : to_destroy) {
        if (registry_.valid(entity)) {
            registry_.destroy(entity);
        }
    }
}

void BattleCitySimulation::destroy_dynamic_entities() {
    destroy_all_with<TankComponent>(registry_);
    destroy_all_with<BulletComponent>(registry_);
    destroy_all_with<SpawnEffectComponent>(registry_);
    destroy_all_with<PowerUpComponent>(registry_);
    destroy_all_with<ExplosionComponent>(registry_);
    destroy_all_with<ShieldRingComponent>(registry_);
}

void BattleCitySimulation::destroy_forest_entities() {
    destroy_all_with<ForestTileComponent>(registry_);
}

void BattleCitySimulation::spawn_forest_entities(const std::vector<wope::Vec2>& positions) {
    for (const auto& fp : positions) {
        const auto fe = registry_.create();
        registry_.emplace<ForestTileComponent>(fe);
        registry_.emplace<wope::components::TransformComponent>(
            fe, wope::components::TransformComponent{.position = {fp.x, fp.y, 0.0F}});
        registry_.emplace<wope::components::SpriteComponent>(
            fe, wope::components::SpriteComponent{
                    .texture = forest_tex_,
                    .source_rect = {0.0F, 0.0F, 8.0F, 8.0F},
                    .size = {8.0F, 8.0F},
                    .sort_layer = 50,
                });
    }
}

void BattleCitySimulation::build_stage_entities(BattleStateComponent& state,
                                                wope::u32 stage_index) {
    const wope::u32 clamped_stage = stage_index % kStageCount;
    auto stage = load_stage(clamped_stage);
    stage_name_ = stage.name;
    wave_queue_ = std::move(stage.enemy_wave);

    state.stage_index = clamped_stage;
    state.enemies_remaining_to_spawn = static_cast<wope::u32>(wave_queue_.size());

    // 26x26 sub-tile playfield tilemap (8x8 px tiles = 208x208).
    state.tilemap_entity = registry_.create();
    registry_.emplace<wope::components::TagComponent>(state.tilemap_entity, "BattleCityMap");
    registry_.emplace<wope::components::TransformComponent>(state.tilemap_entity);
    registry_.emplace<wope::components::TilemapComponent>(
        state.tilemap_entity,
        wope::components::TilemapComponent{
            .width = kGridSize,
            .height = kGridSize,
            .tile_size = kSubTileSize,
            .tileset = tileset_tex_,
            .tileset_columns = kTilesetCols,
            .sort_layer = -100,
            .tiles = std::move(stage.tiles),
            .solid_tiles = build_battle_city_solid_flags(),
        });

    // Eagle HQ sprite at (96, 192).
    state.eagle_entity = registry_.create();
    registry_.emplace<wope::components::TagComponent>(state.eagle_entity, "EagleHQ");
    registry_.emplace<wope::components::TransformComponent>(
        state.eagle_entity, wope::components::TransformComponent{.position = {96.0F, 192.0F, 0.0F}});
    registry_.emplace<wope::components::SpriteComponent>(
        state.eagle_entity, wope::components::SpriteComponent{
                                .texture = eagle_tex_,
                                .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                                .size = {16.0F, 16.0F},
                                .sort_layer = 5,
                            });
    registry_.emplace<EagleComponent>(state.eagle_entity);

    // Forest canopy tiles rendered above tanks at sort_layer = 50.
    spawn_forest_entities(stage.forest_positions);
}

void BattleCitySimulation::spawn_initial_player_spawns(BattleStateComponent& state) {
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
        (void)create_spawn_effect_entity(registry_, textures_, sp, {pad.x, pad.y, 0.0F});
    }
}

void BattleCitySimulation::reset_match(const BattleCitySimConfig& cfg, entt::entity state_entity) {
    state_entity_ = state_entity;
    highest_tick_ = 0U;
    destroy_stage_and_dynamic_entities();

    auto& state = registry_.get<BattleStateComponent>(state_entity_);
    const std::string kept_banner_text = state.banner_text;
    const wope::f32 kept_banner_timer = state.banner_timer;
    const wope::Color kept_banner_color = state.banner_color;

    state = BattleStateComponent{};
    state.phase = cfg.start_phase;
    state.stage_index = cfg.stage_index % kStageCount;
    state.is_multiplayer = cfg.is_multiplayer;
    state.next_sim_id = 1U;
    state.phase_timer = 1.4F;
    state.spawn_timer = 0.2F;
    state.banner_text = kept_banner_text;
    state.banner_timer = kept_banner_timer;
    state.banner_color = kept_banner_color;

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
    }
}

void BattleCitySimulation::advance_to_stage(wope::u32 next_stage_index,
                                            bool reset_score_and_lives) {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return;
    }

    destroy_stage_and_dynamic_entities();

    auto& state = registry_.get<BattleStateComponent>(state_entity_);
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
    const std::string kept_banner_text = state.banner_text;
    const wope::f32 kept_banner_timer = state.banner_timer;
    const wope::Color kept_banner_color = state.banner_color;
    const bool kept_suppress = state.suppress_side_effects;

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

    state = BattleStateComponent{};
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
    state.banner_text = kept_banner_text;
    state.banner_timer = kept_banner_timer;
    state.banner_color = kept_banner_color;
    state.suppress_side_effects = kept_suppress;

    build_stage_entities(state, state.stage_index);
    spawn_initial_player_spawns(state);
}

void BattleCitySimulation::drop_in_local_player(wope::u32 player_index) {
    if (player_index >= kMaxPlayers || state_entity_ == entt::null ||
        !registry_.valid(state_entity_)) {
        return;
    }
    auto& state = registry_.get<BattleStateComponent>(state_entity_);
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
    (void)create_spawn_effect_entity(registry_, textures_, sp, {pad.x, pad.y, 0.0F});
}

void BattleCitySimulation::advance_tick(wope::u32 tick,
                                        std::span<const wope::PlayerInputFrame> inputs) {
    advance_tick_with_context(wope::net::TickContext{.tick = tick}, inputs);
}

void BattleCitySimulation::advance_tick_with_context(
    const wope::net::TickContext& ctx, std::span<const wope::PlayerInputFrame> inputs) {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return;
    }

    auto& state = registry_.get<BattleStateComponent>(state_entity_);
    const bool is_resim = ctx.is_resimulating || (ctx.tick < highest_tick_);
    state.suppress_side_effects = is_resim;
    if (!is_resim) {
        highest_tick_ = ctx.tick + 1U;
    }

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
    bullet_sys_.update(registry_, kFixedDt);
    powerup_sys_.update(registry_, kFixedDt);

    auto& post_state = registry_.get<BattleStateComponent>(state_entity_);
    if (post_state.request_next_stage) {
        post_state.request_next_stage = false;
        advance_to_stage(post_state.stage_index + 1U, false);
    }

    registry_.get<BattleStateComponent>(state_entity_).suppress_side_effects = false;
}

void BattleCitySimulation::save_state(wope::net::ByteWriter& writer) const {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return;
    }
    const auto& state = registry_.get<BattleStateComponent>(state_entity_);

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

    // 1. Tanks sorted by sim_id.
    const auto tanks = collect_sorted<TankComponent>(registry_);
    writer.write_u32(static_cast<wope::u32>(tanks.size()));
    for (const auto& item : tanks) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& tc = item.comp;
        writer.write_vec3(tf.position);
        writer.write_u32(tc.sim_id);
        writer.write_u8(static_cast<wope::u8>(tc.kind));
        writer.write_u32(tc.player_index);
        writer.write_u8(static_cast<wope::u8>(tc.facing));
        writer.write_f32(tc.move_speed);
        writer.write_f32(tc.fire_cooldown);
        writer.write_f32(tc.fire_timer);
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

    // 2. Bullets sorted by sim_id.
    const auto bullets = collect_sorted<BulletComponent>(registry_);
    writer.write_u32(static_cast<wope::u32>(bullets.size()));
    for (const auto& item : bullets) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& b = item.comp;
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

    // 3. SpawnEffects sorted by sim_id.
    const auto spawns = collect_sorted<SpawnEffectComponent>(registry_);
    writer.write_u32(static_cast<wope::u32>(spawns.size()));
    for (const auto& item : spawns) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& sp = item.comp;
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

    // 4. PowerUps sorted by sim_id.
    const auto powerups = collect_sorted<PowerUpComponent>(registry_);
    writer.write_u32(static_cast<wope::u32>(powerups.size()));
    for (const auto& item : powerups) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& pu = item.comp;
        writer.write_vec3(tf.position);
        writer.write_u32(pu.sim_id);
        writer.write_u8(static_cast<wope::u8>(pu.kind));
        writer.write_f32(pu.lifetime);
        writer.write_f32(pu.blink_timer);
    }

    // 5. Explosions sorted by sim_id.
    const auto explosions = collect_sorted<ExplosionComponent>(registry_);
    writer.write_u32(static_cast<wope::u32>(explosions.size()));
    for (const auto& item : explosions) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& ex = item.comp;
        writer.write_vec3(tf.position);
        writer.write_u32(ex.sim_id);
        writer.write_bool(ex.large);
        writer.write_f32(ex.timer);
        writer.write_f32(ex.duration);
        writer.write_u32(ex.frame);
    }

    // 6. ShieldRings sorted by sim_id.
    const auto rings = collect_sorted<ShieldRingComponent>(registry_);
    writer.write_u32(static_cast<wope::u32>(rings.size()));
    for (const auto& item : rings) {
        const auto& tf = registry_.get<wope::components::TransformComponent>(item.entity);
        const auto& sr = item.comp;
        writer.write_vec3(tf.position);
        writer.write_u32(sr.sim_id);
        writer.write_u32(sr.owner_sim_id);
        writer.write_u32(sr.owner_player_index);
        writer.write_f32(sr.anim_timer);
        writer.write_u32(sr.frame);
    }
}

bool BattleCitySimulation::load_state(wope::net::ByteReader& reader) {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return false;
    }

    const wope::u8 version = reader.read_u8();
    if (!reader.ok() || version != kSnapshotVersion) {
        return false;
    }

    auto& state = registry_.get<BattleStateComponent>(state_entity_);
    const wope::u32 prev_stage_index = state.stage_index;
    const wope::u32 kept_local = state.local_player_index;
    const bool kept_suppress = state.suppress_side_effects;
    const std::string kept_banner_text = state.banner_text;
    const wope::f32 kept_banner_timer = state.banner_timer;
    const wope::Color kept_banner_color = state.banner_color;
    const entt::entity kept_tilemap = state.tilemap_entity;
    const entt::entity kept_eagle = state.eagle_entity;

    state.phase = static_cast<GamePhase>(reader.read_u8());
    const wope::u32 loaded_stage_index = reader.read_u32();
    if (!reader.ok() || loaded_stage_index >= kStageCount) {
        return false;
    }
    state.stage_index = loaded_stage_index;
    state.lives = reader.read_i32();
    state.active_player_count = reader.read_u32();
    for (wope::u32 i = 0U; i < kMaxPlayers; ++i) {
        state.player_joined[i] = reader.read_bool();
        state.player_lives[i] = reader.read_i32();
        state.player_scores[i] = reader.read_u32();
        state.player_kills[i] = reader.read_u32();
        state.player_autopilot[i] = reader.read_bool();
    }
    state.score = reader.read_u32();
    state.enemies_remaining_to_spawn = reader.read_u32();
    state.enemies_alive = reader.read_u32();
    state.enemies_spawned_count = reader.read_u32();
    state.stage_kills = reader.read_u32();
    state.spawn_timer = reader.read_f32();
    state.next_spawn_slot = reader.read_u32();
    state.freeze_timer = reader.read_f32();
    state.shovel_timer = reader.read_f32();
    state.phase_timer = reader.read_f32();
    state.game_over_y = reader.read_f32();
    state.rng_state = reader.read_u32();
    state.next_sim_id = reader.read_u32();
    state.is_multiplayer = reader.read_bool();
    state.human_count = reader.read_u32();
    state.request_next_stage = reader.read_bool();
    state.request_restart_stage = reader.read_bool();
    state.request_restart_game = reader.read_bool();

    // Restore local non-serialized fields.
    state.local_player_index = kept_local;
    state.suppress_side_effects = kept_suppress;
    state.banner_text = kept_banner_text;
    state.banner_timer = kept_banner_timer;
    state.banner_color = kept_banner_color;
    state.tilemap_entity = kept_tilemap;
    state.eagle_entity = kept_eagle;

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

    // Read all dynamic entity payloads before mutating the registry.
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

    if (!reader.ok()) {
        return false;
    }

    // Handle rollback across stage boundaries by reloading stage wave queue & forests.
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

    if (registry_.valid(state.eagle_entity)) {
        if (auto* eagle = registry_.try_get<EagleComponent>(state.eagle_entity)) {
            eagle->destroyed = eagle_destroyed;
        }
        if (auto* esprite =
                registry_.try_get<wope::components::SpriteComponent>(state.eagle_entity)) {
            esprite->source_rect.x = eagle_destroyed ? static_cast<wope::f32>(kTankSize) : 0.0F;
        }
    }

    destroy_dynamic_entities();
    state.player_entity = entt::null;
    state.player_entities.fill(entt::null);

    for (const auto& item : loaded_tanks) {
        (void)create_tank_entity(registry_, textures_, state, item.tank, item.pos,
                                 item.tank.is_player ? &item.player : nullptr,
                                 item.tank.is_player ? nullptr : &item.enemy);
    }
    for (const auto& item : loaded_bullets) {
        (void)create_bullet_entity(registry_, textures_, item.bullet, item.pos);
    }
    for (const auto& item : loaded_spawns) {
        (void)create_spawn_effect_entity(registry_, textures_, item.sp, item.pos);
    }
    for (const auto& item : loaded_powerups) {
        (void)create_powerup_entity(registry_, textures_, item.pu, item.pos);
    }
    for (const auto& item : loaded_explosions) {
        (void)create_explosion_entity(registry_, textures_, item.ex, item.pos);
    }
    for (const auto& item : loaded_rings) {
        (void)create_shield_ring_entity(registry_, textures_, item.sr, item.pos);
    }

    return true;
}

}  // namespace battle_city
