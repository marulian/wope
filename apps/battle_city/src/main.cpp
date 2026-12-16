#include <algorithm>
#include <cstdio>
#include <vector>

#include "bc_art.hpp"
#include "bc_components.hpp"
#include "bc_stages.hpp"
#include "bc_systems.hpp"
#include "bc_types.hpp"
#include "wope/wope.hpp"

class BattleCityApp final : public wope::Application {
public:
    BattleCityApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - Battle City (WASD/Arrows Drive, Space/Z Fire, P Pause, R Restart)",
              .width = battle_city::kScreenWidth * battle_city::kWindowScale,
              .height = battle_city::kScreenHeight * battle_city::kWindowScale,
              .logical_width = 0U,
              .logical_height = 0U,
              .integer_scale = false,
              .vsync = true,
              .resizable = true,
              .fixed_timestep = 1.0F / 60.0F,
          }) {}

protected:
    void on_init() override {
        playfield_canvas_ = renderer().create_render_target(
            battle_city::kPlayfieldSize, battle_city::kPlayfieldSize, wope::ScaleMode::PixelArt);
        screen_canvas_ = renderer().create_render_target(
            battle_city::kScreenWidth, battle_city::kScreenHeight, wope::ScaleMode::PixelArt);

        load_textures();

        auto& world = scene_.world();
        auto& reg = world.registry();

        state_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(state_entity_, "BattleState");
        reg.emplace<battle_city::BattleStateComponent>(state_entity_);

        world.add_system<battle_city::SpawnAndEffectsSystem>(wope::ecs::SystemPhase::Update,
                                                             textures_, wave_queue_);
        world.add_system<battle_city::PlayerTankSystem>(wope::ecs::SystemPhase::Update, input(),
                                                        textures_);
        world.add_system<battle_city::EnemyTankAISystem>(wope::ecs::SystemPhase::Update, reg,
                                                         events(), textures_);
        world.add_system<battle_city::TankBlockingSystem>(wope::ecs::SystemPhase::Update);
        world.add_system<wope::systems::CollisionSystem>(wope::ecs::SystemPhase::Update, events());
        world.add_system<battle_city::BulletSystem>(wope::ecs::SystemPhase::Update, textures_);
        world.add_system<battle_city::PowerUpSystem>(wope::ecs::SystemPhase::Update, textures_);

        const wope::Vec2 playfield_vp{static_cast<wope::f32>(battle_city::kPlayfieldSize),
                                      static_cast<wope::f32>(battle_city::kPlayfieldSize)};
        world.add_system<wope::systems::RenderSystem>(wope::ecs::SystemPhase::Render, renderer(),
                                                      playfield_vp);
        debug_render_system_ = &world.add_system<wope::systems::ColliderDebugRenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(), playfield_vp);

        start_stage(0U, true);
        scene_.on_load();
    }

    void on_update(wope::f32 dt) override {
        if (input().is_key_pressed(wope::KeyCode::Escape)) {
            quit();
            return;
        }

        if ((input().is_key_pressed(wope::KeyCode::B) ||
             input().is_key_pressed(wope::KeyCode::F1)) &&
            debug_render_system_ != nullptr) {
            debug_render_system_->toggle();
        }

        auto& reg = scene_.world().registry();
        auto& state = reg.get<battle_city::BattleStateComponent>(state_entity_);

        // Drop-in local co-op: Gamepad 1..3 Start/South or 'X' key adds a player (up to 4P).
        if (state.phase == battle_city::GamePhase::Playing) {
            for (wope::u32 p = 1U; p < 4U; ++p) {
                if (!state.player_joined[p] &&
                    (input().is_gamepad_pressed(p, wope::GamepadButton::Start) ||
                     input().is_gamepad_pressed(p, wope::GamepadButton::South))) {
                    drop_in_player(p);
                }
            }
            if (input().is_key_pressed(wope::KeyCode::X)) {
                for (wope::u32 p = 1U; p < 4U; ++p) {
                    if (!state.player_joined[p]) {
                        drop_in_player(p);
                        break;
                    }
                }
            }
        }

        if (input().is_key_pressed(wope::KeyCode::R) ||
            input().is_gamepad_pressed(0U, wope::GamepadButton::Back)) {
            start_stage(state.stage_index, state.phase == battle_city::GamePhase::GameOver ||
                                               state.phase == battle_city::GamePhase::Victory);
            return;
        }

        if (input().is_key_pressed(wope::KeyCode::P) ||
            input().is_key_pressed(wope::KeyCode::Enter) ||
            input().is_gamepad_pressed(0U, wope::GamepadButton::Start)) {
            if (state.phase == battle_city::GamePhase::Playing) {
                state.phase = battle_city::GamePhase::Paused;
            } else if (state.phase == battle_city::GamePhase::Paused) {
                state.phase = battle_city::GamePhase::Playing;
            } else if (state.phase == battle_city::GamePhase::StageClear) {
                start_stage(state.stage_index + 1U, false);
                return;
            } else if (state.phase == battle_city::GamePhase::GameOver ||
                       state.phase == battle_city::GamePhase::Victory) {
                start_stage(0U, true);
                return;
            }
        }

        scene_.world().run_phase(wope::ecs::SystemPhase::Update, dt);

        auto& post_state = reg.get<battle_city::BattleStateComponent>(state_entity_);
        if (post_state.request_next_stage) {
            post_state.request_next_stage = false;
            start_stage(post_state.stage_index + 1U, false);
        } else if (post_state.request_restart_stage) {
            post_state.request_restart_stage = false;
            start_stage(post_state.stage_index, false);
        } else if (post_state.request_restart_game) {
            post_state.request_restart_game = false;
            start_stage(0U, true);
        }
    }

    void on_render() override {
        auto& reg = scene_.world().registry();
        const auto& state = reg.get<battle_city::BattleStateComponent>(state_entity_);

        // Pass 1: Render 208x208 playfield at 1:1 native NES pixels.
        renderer().set_render_target(playfield_canvas_);
        renderer().clear(battle_city::kNesBlack);
        scene_.world().run_phase(wope::ecs::SystemPhase::Render, 0.0F);

        // Pass 2: Composite 256x240 NES frame (gray border + playfield + right HUD + overlays).
        renderer().set_render_target(screen_canvas_);
        renderer().clear(battle_city::kNesBorderGray);
        renderer().draw_texture(
            playfield_canvas_,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(battle_city::kPlayfieldSize),
                        static_cast<wope::f32>(battle_city::kPlayfieldSize)},
            wope::RectF{static_cast<wope::f32>(battle_city::kPlayfieldOffsetX),
                        static_cast<wope::f32>(battle_city::kPlayfieldOffsetY),
                        static_cast<wope::f32>(battle_city::kPlayfieldSize),
                        static_cast<wope::f32>(battle_city::kPlayfieldSize)});

        render_hud(state);
        render_phase_overlay(state);

        // Pass 3: Letterbox the 256x240 NES screen onto the output window.
        renderer().set_render_target({});
        renderer().clear(battle_city::kNesBlack);
        const wope::RectF frame = wope::compute_letterboxed_frame(
            renderer().output_size(),
            wope::Vec2{static_cast<wope::f32>(battle_city::kScreenWidth),
                       static_cast<wope::f32>(battle_city::kScreenHeight)},
            false);
        renderer().draw_texture(
            screen_canvas_,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(battle_city::kScreenWidth),
                        static_cast<wope::f32>(battle_city::kScreenHeight)},
            frame);
    }

    void on_shutdown() override {
        scene_.on_unload();
        destroy_textures();
        renderer().destroy_texture(playfield_canvas_);
        renderer().destroy_texture(screen_canvas_);
        playfield_canvas_ = {};
        screen_canvas_ = {};
    }

private:
    void load_textures() {
        const auto tileset_px = battle_city::build_tileset_rgba();
        tileset_tex_ = renderer().create_texture_rgba(
            battle_city::kTilesetWidth, battle_city::kTilesetHeight, tileset_px.data(),
            wope::TextureAlphaMode::Opaque);

        const auto forest_px = battle_city::build_forest_tile_rgba();
        forest_tex_ = renderer().create_texture_rgba(
            battle_city::kSubTileSize, battle_city::kSubTileSize, forest_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto tanks_px = battle_city::build_tank_sheet_rgba();
        textures_.tanks = renderer().create_texture_rgba(
            battle_city::kTankSheetWidth, battle_city::kTankSheetHeight, tanks_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto eagle_px = battle_city::build_eagle_sheet_rgba();
        eagle_tex_ = renderer().create_texture_rgba(
            battle_city::kEagleSheetWidth, battle_city::kEagleSheetHeight, eagle_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto bullets_px = battle_city::build_bullet_sheet_rgba();
        textures_.bullets = renderer().create_texture_rgba(
            battle_city::kBulletSheetWidth, battle_city::kBulletSheetHeight, bullets_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto exp_px = battle_city::build_explosion_sheet_rgba();
        textures_.explosions = renderer().create_texture_rgba(
            battle_city::kExplosionSheetWidth, battle_city::kExplosionSheetHeight, exp_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto sp_px = battle_city::build_spawn_star_sheet_rgba();
        textures_.spawn_stars = renderer().create_texture_rgba(
            battle_city::kSpawnStarSheetWidth, battle_city::kSpawnStarSheetHeight, sp_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto shield_px = battle_city::build_shield_sheet_rgba();
        textures_.shields = renderer().create_texture_rgba(
            battle_city::kShieldSheetWidth, battle_city::kShieldSheetHeight, shield_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto pu_px = battle_city::build_powerup_sheet_rgba();
        textures_.powerups = renderer().create_texture_rgba(
            battle_city::kPowerUpSheetWidth, battle_city::kPowerUpSheetHeight, pu_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto hud_px = battle_city::build_hud_icons_rgba();
        hud_icons_tex_ = renderer().create_texture_rgba(
            battle_city::kHudIconWidth, battle_city::kHudIconHeight, hud_px.data(),
            wope::TextureAlphaMode::Cutout);
    }

    void destroy_textures() {
        renderer().destroy_texture(tileset_tex_);
        renderer().destroy_texture(forest_tex_);
        renderer().destroy_texture(eagle_tex_);
        renderer().destroy_texture(hud_icons_tex_);
        renderer().destroy_texture(textures_.tanks);
        renderer().destroy_texture(textures_.bullets);
        renderer().destroy_texture(textures_.explosions);
        renderer().destroy_texture(textures_.spawn_stars);
        renderer().destroy_texture(textures_.shields);
        renderer().destroy_texture(textures_.powerups);
        tileset_tex_ = {};
        forest_tex_ = {};
        eagle_tex_ = {};
        hud_icons_tex_ = {};
        textures_ = {};
    }

    void start_stage(wope::u32 stage_index, bool reset_score_and_lives) {
        auto& world = scene_.world();
        auto& reg = world.registry();

        std::vector<wope::ecs::Entity> old_entities{};
        for (const auto entity : reg.view<entt::entity>()) {
            if (entity != state_entity_) {
                old_entities.push_back(entity);
            }
        }
        for (const auto entity : old_entities) {
            if (reg.valid(entity)) {
                reg.destroy(entity);
            }
        }

        const wope::u32 clamped_stage = stage_index % battle_city::kStageCount;
        auto stage = battle_city::load_stage(clamped_stage);
        stage_name_ = stage.name;
        wave_queue_ = std::move(stage.enemy_wave);

        auto& state = reg.get<battle_city::BattleStateComponent>(state_entity_);
        const auto kept_joined = reset_score_and_lives
                                     ? std::array<bool, 4>{true, false, false, false}
                                     : state.player_joined;
        auto kept_player_lives = state.player_lives;
        wope::u32 kept_players = 0U;
        wope::i32 total_lives = 0;
        for (wope::u32 i = 0U; i < 4U; ++i) {
            if (kept_joined[i]) {
                kept_player_lives[i] =
                    reset_score_and_lives ? 3 : std::max(1, kept_player_lives[i]);
                ++kept_players;
                total_lives += kept_player_lives[i];
            } else {
                kept_player_lives[i] = 0;
            }
        }
        const wope::u32 kept_score = reset_score_and_lives ? 0U : state.score;
        state = battle_city::BattleStateComponent{};
        state.phase = battle_city::GamePhase::StageIntro;
        state.stage_index = clamped_stage;
        state.active_player_count = kept_players;
        state.player_joined = kept_joined;
        state.player_lives = kept_player_lives;
        state.lives = total_lives;
        state.score = kept_score;
        state.enemies_remaining_to_spawn = static_cast<wope::u32>(wave_queue_.size());
        state.phase_timer = 1.4F;
        state.spawn_timer = 0.2F;

        // Primary camera centered on the 208x208 playfield at 1:1 zoom.
        const auto cam_entity = world.create_entity();
        reg.emplace<wope::components::TagComponent>(cam_entity, "MainCamera");
        reg.emplace<wope::components::TransformComponent>(cam_entity);
        reg.emplace<wope::components::CameraComponent>(
            cam_entity, wope::components::CameraComponent{
                            .projection = wope::components::ProjectionType::Orthographic,
                            .zoom = 1.0F,
                            .min_zoom = 1.0F,
                            .max_zoom = 1.0F,
                            .is_primary = true,
                        });

        // 26x26 sub-tile playfield tilemap (8x8 px tiles = 208x208).
        state.tilemap_entity = world.create_entity();
        reg.emplace<wope::components::TagComponent>(state.tilemap_entity, "BattleCityMap");
        reg.emplace<wope::components::TransformComponent>(state.tilemap_entity);
        reg.emplace<wope::components::TilemapComponent>(
            state.tilemap_entity,
            wope::components::TilemapComponent{
                .width = battle_city::kGridSize,
                .height = battle_city::kGridSize,
                .tile_size = battle_city::kSubTileSize,
                .tileset = tileset_tex_,
                .tileset_columns = battle_city::kTilesetCols,
                .sort_layer = -100,
                .tiles = std::move(stage.tiles),
                .solid_tiles = battle_city::build_battle_city_solid_flags(),
            });

        // Eagle HQ sprite at (96, 192).
        state.eagle_entity = world.create_entity();
        reg.emplace<wope::components::TagComponent>(state.eagle_entity, "EagleHQ");
        reg.emplace<wope::components::TransformComponent>(
            state.eagle_entity, wope::components::TransformComponent{.position = {96.0F, 192.0F, 0.0F}});
        reg.emplace<wope::components::SpriteComponent>(
            state.eagle_entity, wope::components::SpriteComponent{
                                    .texture = eagle_tex_,
                                    .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                                    .size = {16.0F, 16.0F},
                                    .sort_layer = 5,
                                });
        reg.emplace<battle_city::EagleComponent>(state.eagle_entity);

        // Forest canopy tiles rendered above tanks at sort_layer = 50.
        for (const auto& fp : stage.forest_positions) {
            const auto fe = world.create_entity();
            reg.emplace<wope::components::TransformComponent>(
                fe, wope::components::TransformComponent{.position = {fp.x, fp.y, 0.0F}});
            reg.emplace<wope::components::SpriteComponent>(
                fe, wope::components::SpriteComponent{
                        .texture = forest_tex_,
                        .source_rect = {0.0F, 0.0F, 8.0F, 8.0F},
                        .size = {8.0F, 8.0F},
                        .sort_layer = 50,
                    });
        }

        // Initial player spawn sparkles for active players (P1..P4).
        static constexpr std::array<wope::Vec2, 4> kPlayerPads = {{
            {64.0F, 192.0F},
            {128.0F, 192.0F},
            {32.0F, 192.0F},
            {160.0F, 192.0F},
        }};
        for (wope::u32 p = 0U; p < 4U; ++p) {
            if (!state.player_joined[p]) {
                continue;
            }
            const auto player_spawn = world.create_entity();
            reg.emplace<wope::components::TransformComponent>(
                player_spawn, wope::components::TransformComponent{
                                  .position = {kPlayerPads[p].x, kPlayerPads[p].y, 0.0F}});
            reg.emplace<wope::components::SpriteComponent>(
                player_spawn, wope::components::SpriteComponent{
                                  .texture = textures_.spawn_stars,
                                  .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                                  .size = {16.0F, 16.0F},
                                  .sort_layer = 20,
                              });
            reg.emplace<battle_city::SpawnEffectComponent>(
                player_spawn, battle_city::SpawnEffectComponent{
                                  .kind = battle_city::TankKind::Player,
                                  .player_index = p,
                                  .is_player = true,
                                  .is_bonus = false,
                                  .timer = 0.0F,
                                  .duration = 0.65F,
                              });
        }
    }

    void drop_in_player(wope::u32 player_index) {
        if (player_index >= 4U) {
            return;
        }
        static constexpr std::array<wope::Vec2, 4> kPlayerPads = {{
            {64.0F, 192.0F},
            {128.0F, 192.0F},
            {32.0F, 192.0F},
            {160.0F, 192.0F},
        }};
        auto& world = scene_.world();
        auto& reg = world.registry();
        auto& state = reg.get<battle_city::BattleStateComponent>(state_entity_);
        if (state.player_joined[player_index]) {
            return;
        }
        state.player_joined[player_index] = true;
        state.player_lives[player_index] = 3;

        wope::u32 joined_count = 0U;
        wope::i32 total_lives = 0;
        for (wope::u32 i = 0U; i < 4U; ++i) {
            if (state.player_joined[i]) {
                ++joined_count;
                total_lives += std::max(0, state.player_lives[i]);
            }
        }
        state.active_player_count = joined_count;
        state.lives = total_lives;

        const auto sp = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            sp, wope::components::TransformComponent{
                    .position = {kPlayerPads[player_index].x, kPlayerPads[player_index].y, 0.0F}});
        reg.emplace<wope::components::SpriteComponent>(
            sp, wope::components::SpriteComponent{
                    .texture = textures_.spawn_stars,
                    .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                    .size = {16.0F, 16.0F},
                    .sort_layer = 20,
                });
        reg.emplace<battle_city::SpawnEffectComponent>(
            sp, battle_city::SpawnEffectComponent{
                    .kind = battle_city::TankKind::Player,
                    .player_index = player_index,
                    .is_player = true,
                    .is_bonus = false,
                    .timer = 0.0F,
                    .duration = 0.65F,
                });
    }

    void render_hud(const battle_city::BattleStateComponent& state) {
        // Top header strip: Score.
        char score_buf[32]{};
        std::snprintf(score_buf, sizeof(score_buf), "%uP %06u", state.active_player_count,
                      state.score);
        battle_city::draw_pixel_text(renderer(), {16.0F, 5.0F}, score_buf, battle_city::kNesWhite,
                                     1.0F);

        if (state.freeze_timer > 0.0F) {
            battle_city::draw_pixel_text(renderer(), {154.0F, 5.0F}, "FREEZE",
                                         battle_city::kNesCyan, 1.0F);
        } else if (state.shovel_timer > 0.0F) {
            battle_city::draw_pixel_text(renderer(), {154.0F, 5.0F}, "STEEL",
                                         battle_city::kNesGold, 1.0F);
        }

        // Right sidebar (x = 230..254): Remaining enemy tank icons (2 cols x 10 rows).
        const wope::u32 remaining = state.enemies_remaining_to_spawn;
        for (wope::u32 i = 0U; i < remaining && i < 20U; ++i) {
            const wope::u32 col = i % 2U;
            const wope::u32 row = i / 2U;
            renderer().draw_texture(
                hud_icons_tex_, wope::RectF{0.0F, 0.0F, 8.0F, 8.0F},
                wope::RectF{232.0F + static_cast<wope::f32>(col * 9U),
                            20.0F + static_cast<wope::f32>(row * 9U), 8.0F, 8.0F});
        }

        // Active player count & total lives indicator.
        char p_label[8]{};
        std::snprintf(p_label, sizeof(p_label), "%uP", state.active_player_count);
        battle_city::draw_pixel_text(renderer(), {232.0F, 136.0F}, p_label, battle_city::kNesBlack,
                                     1.0F);
        renderer().draw_texture(hud_icons_tex_, wope::RectF{8.0F, 0.0F, 8.0F, 8.0F},
                                wope::RectF{231.0F, 147.0F, 8.0F, 8.0F});
        char lives_buf[16]{};
        std::snprintf(lives_buf, sizeof(lives_buf), "%d", std::max(0, state.lives));
        battle_city::draw_pixel_text(renderer(), {241.0F, 148.0F}, lives_buf, battle_city::kNesBlack,
                                     1.0F);

        // Stage flag + number.
        renderer().draw_texture(hud_icons_tex_, wope::RectF{16.0F, 0.0F, 8.0F, 8.0F},
                                wope::RectF{232.0F, 178.0F, 8.0F, 8.0F});
        char stage_buf[16]{};
        std::snprintf(stage_buf, sizeof(stage_buf), "%u", state.stage_index + 1U);
        battle_city::draw_pixel_text(renderer(), {241.0F, 188.0F}, stage_buf, battle_city::kNesBlack,
                                     1.0F);
    }

    void render_phase_overlay(const battle_city::BattleStateComponent& state) {
        if (state.phase == battle_city::GamePhase::StageIntro) {
            renderer().draw_rect_filled({48.0F, 92.0F, 144.0F, 48.0F}, battle_city::kNesBorderGray);
            renderer().draw_rect_outline({48.0F, 92.0F, 144.0F, 48.0F}, battle_city::kNesWhite);
            char buf[24]{};
            std::snprintf(buf, sizeof(buf), "STAGE %u", state.stage_index + 1U);
            battle_city::draw_pixel_text(renderer(), {84.0F, 102.0F}, buf, battle_city::kNesBlack,
                                         1.0F);
            battle_city::draw_pixel_text(renderer(), {64.0F, 120.0F}, stage_name_,
                                         battle_city::kNesGoldLight, 1.0F);
        } else if (state.phase == battle_city::GamePhase::Paused) {
            renderer().draw_rect_filled({74.0F, 106.0F, 92.0F, 26.0F}, battle_city::kNesBlack);
            renderer().draw_rect_outline({74.0F, 106.0F, 92.0F, 26.0F}, battle_city::kNesWhite);
            battle_city::draw_pixel_text(renderer(), {92.0F, 115.0F}, "PAUSED",
                                         battle_city::kNesRed, 1.0F);
        } else if (state.phase == battle_city::GamePhase::StageClear) {
            renderer().draw_rect_filled({56.0F, 98.0F, 128.0F, 36.0F}, battle_city::kNesBlack);
            renderer().draw_rect_outline({56.0F, 98.0F, 128.0F, 36.0F}, battle_city::kNesGold);
            battle_city::draw_pixel_text(renderer(), {72.0F, 108.0F}, "STAGE CLEAR!",
                                         battle_city::kNesGoldLight, 1.0F);
            char kills_buf[24]{};
            std::snprintf(kills_buf, sizeof(kills_buf), "KILLS: %u", state.stage_kills);
            battle_city::draw_pixel_text(renderer(), {82.0F, 120.0F}, kills_buf,
                                         battle_city::kNesWhite, 1.0F);
        } else if (state.phase == battle_city::GamePhase::GameOver) {
            const wope::f32 y = state.game_over_y;
            renderer().draw_rect_filled({64.0F, y - 6.0F, 112.0F, 36.0F}, battle_city::kNesBlack);
            renderer().draw_rect_outline({64.0F, y - 6.0F, 112.0F, 36.0F}, battle_city::kNesRed);
            battle_city::draw_pixel_text(renderer(), {80.0F, y}, "GAME OVER", battle_city::kNesRed,
                                         1.0F);
            battle_city::draw_pixel_text(renderer(), {72.0F, y + 14.0F}, "ENTER: RETRY",
                                         battle_city::kNesWhite, 1.0F);
        } else if (state.phase == battle_city::GamePhase::Victory) {
            renderer().draw_rect_filled({48.0F, 92.0F, 144.0F, 48.0F}, battle_city::kNesBlack);
            renderer().draw_rect_outline({48.0F, 92.0F, 144.0F, 48.0F}, battle_city::kNesGold);
            battle_city::draw_pixel_text(renderer(), {82.0F, 102.0F}, "VICTORY!",
                                         battle_city::kNesGoldLight, 1.0F);
            char score_buf[24]{};
            std::snprintf(score_buf, sizeof(score_buf), "SCORE %u", state.score);
            battle_city::draw_pixel_text(renderer(), {72.0F, 116.0F}, score_buf,
                                         battle_city::kNesWhite, 1.0F);
            battle_city::draw_pixel_text(renderer(), {64.0F, 128.0F}, "ENTER: PLAY AGAIN",
                                         battle_city::kNesCyan, 1.0F);
        }
    }

    wope::Scene scene_{"Battle City"};
    wope::ecs::Entity state_entity_{entt::null};
    wope::systems::ColliderDebugRenderSystem* debug_render_system_{nullptr};

    wope::TextureHandle playfield_canvas_{};
    wope::TextureHandle screen_canvas_{};
    wope::TextureHandle tileset_tex_{};
    wope::TextureHandle forest_tex_{};
    wope::TextureHandle eagle_tex_{};
    wope::TextureHandle hud_icons_tex_{};
    battle_city::BattleTextures textures_{};

    std::vector<battle_city::TankKind> wave_queue_{};
    const char* stage_name_{"CLASSIC ARENA"};
};

int main() {
    BattleCityApp app{};
    return app.run();
}
