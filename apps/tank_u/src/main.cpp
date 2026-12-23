#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

#include "tu_art.hpp"
#include "tu_components.hpp"
#include "tu_simulation.hpp"
#include "tu_stages.hpp"
#include "tu_systems.hpp"
#include "tu_types.hpp"
#include "wope/wope.hpp"

class TankUApp final : public wope::Application {
public:
    TankUApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - Tank U (WASD/Arrows Drive, Space/Z Fire, P Pause, R Restart)",
              .width = tank_u::kScreenWidth * tank_u::kWindowScale,
              .height = tank_u::kScreenHeight * tank_u::kWindowScale,
              .logical_width = 0U,
              .logical_height = 0U,
              .integer_scale = false,
              .vsync = true,
              .resizable = true,
              .fixed_timestep = 1.0F / 60.0F,
          }),
          tu_sim_(scene_.world().registry()),
          online_(web_transport_, tu_sim_,
                  wope::net::SessionConfig{
                      .max_players = tank_u::kMaxPlayers,
                      .input_delay = 2U,
                      .max_rollback_frames = 12U,
                      .checksum_interval = 30U,
                      .heartbeat_interval_s = 0.5F,
                      .disconnect_timeout_s = 8.0F,
                  }) {}

protected:
    void on_init() override {
        playfield_canvas_ = renderer().create_render_target(
            tank_u::kPlayfieldSize, tank_u::kPlayfieldSize, wope::ScaleMode::PixelArt);
        screen_canvas_ = renderer().create_render_target(
            tank_u::kScreenWidth, tank_u::kScreenHeight, wope::ScaleMode::PixelArt);

        load_textures();
        tu_sim_.set_render_assets(textures_, tileset_tex_, forest_tex_, eagle_tex_);

        auto& world = scene_.world();
        auto& reg = world.registry();

        state_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(state_entity_, "TankUState");
        reg.emplace<tank_u::TankUStateComponent>(state_entity_);

        // Persistent primary camera centered on the 208x208 playfield at 1:1 zoom.
        camera_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(camera_entity_, "MainCamera");
        reg.emplace<wope::components::TransformComponent>(camera_entity_);
        reg.emplace<wope::components::CameraComponent>(
            camera_entity_, wope::components::CameraComponent{
                                .projection = wope::components::ProjectionType::Orthographic,
                                .zoom = 1.0F,
                                .min_zoom = 1.0F,
                                .max_zoom = 1.0F,
                                .is_primary = true,
                            });

        const wope::Vec2 playfield_vp{static_cast<wope::f32>(tank_u::kPlayfieldSize),
                                      static_cast<wope::f32>(tank_u::kPlayfieldSize)};
        // Gameplay runs deterministically via TankUSimulation in on_fixed_update().
        world.add_system<wope::systems::RenderSystem>(wope::ecs::SystemPhase::Render, renderer(),
                                                      playfield_vp);
        debug_render_system_ = &world.add_system<wope::systems::ColliderDebugRenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(), playfield_vp);

        online_.set_callbacks(wope::net::OnlineCallbacks{
            .on_enter_lobby = [this](wope::u32 stage_id, wope::u32, bool is_rematch) {
                enter_lobby(stage_id % tank_u::kStageCount);
                if (is_rematch) {
                    set_banner("RETURNED TO LOBBY", 2.0F, tank_u::kNesCyan);
                }
            },
            .on_stage_changed = [this](wope::u32 stage_id, wope::u32) {
                const wope::u32 clamped = stage_id % tank_u::kStageCount;
                auto& reg_ref = scene_.world().registry();
                const auto& st = reg_ref.get<tank_u::TankUStateComponent>(state_entity_);
                if (st.phase == tank_u::GamePhase::MultiplayerLobby &&
                    st.stage_index != clamped) {
                    enter_lobby(clamped);
                }
            },
            .on_start_match = [this](const wope::net::OnlineMatchInfo& match) {
                const wope::u32 sid = match.stage_id < tank_u::kStageCount
                                          ? match.stage_id
                                          : tank_u::decode_match_stage(match.match_seed);
                sp_tick_ = 0U;
                tu_sim_.reset_match(
                    tank_u::TankUSimConfig{
                        .stage_index = sid,
                        .match_seed = match.match_seed,
                        .is_multiplayer = true,
                        .human_count = match.rollback_config.player_count,
                        .local_player_slot = match.rollback_config.local_player_index,
                        .start_phase = tank_u::GamePhase::StageIntro,
                    },
                    state_entity_);
                wope::Log::write(
                    wope::LogLevel::Info, "TankUNet",
                    "STARTED MP CO-OP P" +
                        std::to_string(match.rollback_config.local_player_index + 1U) + "/" +
                        std::to_string(match.rollback_config.player_count) + " STAGE " +
                        std::to_string(sid + 1U));
            },
            .on_leave_room = [this](bool disconnected, wope::net::JoinRejectReason) {
                auto& reg_ref = scene_.world().registry();
                const wope::u32 stage_idx =
                    reg_ref.get<tank_u::TankUStateComponent>(state_entity_).stage_index;
                load_single_player_stage(stage_idx, true);
                if (disconnected) {
                    set_banner("DISCONNECTED FROM ROOM", 3.0F, tank_u::kNesRed);
                }
            },
            .on_peer_disconnected = [this](wope::u32 slot) {
                set_banner("P" + std::to_string(slot + 1U) + " DROPPED - AI ACTIVE", 3.0F,
                           tank_u::kNesGold);
            },
        });

        load_single_player_stage(0U, true);
        scene_.on_load();
    }

    void on_fixed_update(wope::f32 fixed_dt) override {
        auto& reg = scene_.world().registry();
        auto& state = reg.get<tank_u::TankUStateComponent>(state_entity_);
        if (state.banner_timer > 0.0F) {
            state.banner_timer = std::max(0.0F, state.banner_timer - fixed_dt);
        }

        if (online_.is_in_game() && state.is_multiplayer) {
            const wope::PlayerInputFrame local_frame =
                tank_u::sample_local_tu_input(input(), 0U, true);
            (void)online_.fixed_step(local_frame, fixed_dt);
            return;
        }

        if (state.phase != tank_u::GamePhase::Paused &&
            state.phase != tank_u::GamePhase::MultiplayerLobby) {
            std::array<wope::PlayerInputFrame, tank_u::kMaxPlayers> frames{};
            frames[0] = tank_u::sample_local_tu_input(input(), 0U, true);
            for (wope::u32 p = 1U; p < tank_u::kMaxPlayers; ++p) {
                frames[p] = tank_u::sample_local_tu_input(input(), p, false);
            }
            tu_sim_.advance_tick(sp_tick_++, frames);
        }
    }

    void on_update(wope::f32 dt) override {
        auto& reg = scene_.world().registry();
        {
            const auto& pre_state = reg.get<tank_u::TankUStateComponent>(state_entity_);
            online_.update(dt, static_cast<wope::u32>(pre_state.phase), sp_tick_);
        }

        if (input().is_key_pressed(wope::KeyCode::Escape)) {
            if (online_.is_active()) {
                online_.leave_room();
                return;
            }
            quit();
            return;
        }

        if ((input().is_key_pressed(wope::KeyCode::B) ||
             input().is_key_pressed(wope::KeyCode::F1)) &&
            debug_render_system_ != nullptr) {
            debug_render_system_->toggle();
        }

        auto& state = reg.get<tank_u::TankUStateComponent>(state_entity_);
        const bool confirm_pressed = input().is_key_pressed(wope::KeyCode::Enter) ||
                                     input().is_gamepad_pressed(0U, wope::GamepadButton::Start);

        // Online multiplayer lobby input handling.
        if (state.phase == tank_u::GamePhase::MultiplayerLobby) {
            if (online_.is_in_lobby()) {
                if (online_.is_host()) {
                    if (input().is_key_pressed(wope::KeyCode::Num1)) {
                        online_.select_stage(0U);
                    } else if (input().is_key_pressed(wope::KeyCode::Num2)) {
                        online_.select_stage(1U);
                    } else if (input().is_key_pressed(wope::KeyCode::Num3)) {
                        online_.select_stage(2U);
                    } else if (input().is_key_pressed(wope::KeyCode::Left) ||
                               input().is_key_pressed(wope::KeyCode::A)) {
                        const wope::u32 prev_id =
                            (state.stage_index + tank_u::kStageCount - 1U) %
                            tank_u::kStageCount;
                        online_.select_stage(prev_id);
                    } else if (input().is_key_pressed(wope::KeyCode::Right) ||
                               input().is_key_pressed(wope::KeyCode::D)) {
                        const wope::u32 next_id =
                            (state.stage_index + 1U) % tank_u::kStageCount;
                        online_.select_stage(next_id);
                    }
                    if (confirm_pressed) {
                        ++match_nonce_;
                        const wope::u64 mixed =
                            (static_cast<wope::u64>(state.rng_state ^
                                                    (match_nonce_ * 0x9E3779B9U))
                             << 32U) |
                            0x7A202600ULL;
                        const wope::u64 seed =
                            tank_u::encode_match_seed(state.stage_index, mixed);
                        (void)online_.start_match(seed);
                    }
                }
                if (input().is_key_pressed(wope::KeyCode::Space) ||
                    input().is_key_pressed(wope::KeyCode::Z) ||
                    input().is_gamepad_pressed(0U, wope::GamepadButton::South)) {
                    online_.toggle_local_ready();
                }
            }
            return;
        }

        // Online multiplayer end-of-match controls.
        if (state.is_multiplayer &&
            (state.phase == tank_u::GamePhase::GameOver ||
             state.phase == tank_u::GamePhase::Victory)) {
            mp_end_input_delay_ = std::max(0.0F, mp_end_input_delay_ - dt);
            if (input().is_key_pressed(wope::KeyCode::R)) {
                online_.leave_room();
                return;
            }
            if (online_.is_host() && confirm_pressed && mp_end_input_delay_ <= 0.0F) {
                (void)online_.return_to_lobby();
                return;
            }
            return;
        }
        mp_end_input_delay_ = 0.6F;

        if (state.is_multiplayer) {
            return;
        }

        // Drop-in local co-op: Gamepad 1..3 Start/South or 'X' key adds a player (up to 4P).
        if (state.phase == tank_u::GamePhase::Playing) {
            for (wope::u32 p = 1U; p < tank_u::kMaxPlayers; ++p) {
                if (!state.player_joined[p] &&
                    (input().is_gamepad_pressed(p, wope::GamepadButton::Start) ||
                     input().is_gamepad_pressed(p, wope::GamepadButton::South))) {
                    tu_sim_.drop_in_local_player(p);
                }
            }
            if (input().is_key_pressed(wope::KeyCode::X)) {
                for (wope::u32 p = 1U; p < tank_u::kMaxPlayers; ++p) {
                    if (!state.player_joined[p]) {
                        tu_sim_.drop_in_local_player(p);
                        break;
                    }
                }
            }
        }

        if (input().is_key_pressed(wope::KeyCode::R) ||
            input().is_gamepad_pressed(0U, wope::GamepadButton::Back)) {
            load_single_player_stage(state.stage_index,
                                     state.phase == tank_u::GamePhase::GameOver ||
                                         state.phase == tank_u::GamePhase::Victory);
            return;
        }

        if (input().is_key_pressed(wope::KeyCode::P) || confirm_pressed) {
            if (state.phase == tank_u::GamePhase::Playing) {
                state.phase = tank_u::GamePhase::Paused;
            } else if (state.phase == tank_u::GamePhase::Paused) {
                state.phase = tank_u::GamePhase::Playing;
            } else if (state.phase == tank_u::GamePhase::StageClear) {
                load_single_player_stage(state.stage_index + 1U, false);
                return;
            } else if (state.phase == tank_u::GamePhase::GameOver ||
                       state.phase == tank_u::GamePhase::Victory) {
                load_single_player_stage(0U, true);
                return;
            }
        }

        if (state.request_restart_stage) {
            state.request_restart_stage = false;
            load_single_player_stage(state.stage_index, false);
        } else if (state.request_restart_game) {
            state.request_restart_game = false;
            load_single_player_stage(0U, true);
        }
    }

    void on_render() override {
        auto& reg = scene_.world().registry();
        const auto& state = reg.get<tank_u::TankUStateComponent>(state_entity_);

        // Pass 1: Render 208x208 playfield at 1:1 native NES pixels.
        renderer().set_render_target(playfield_canvas_);
        renderer().clear(tank_u::kNesBlack);
        scene_.world().run_phase(wope::ecs::SystemPhase::Render, 0.0F);

        // Pass 2: Composite 256x240 NES frame (gray border + playfield + right HUD + overlays).
        renderer().set_render_target(screen_canvas_);
        renderer().clear(tank_u::kNesBorderGray);
        renderer().draw_texture(
            playfield_canvas_,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(tank_u::kPlayfieldSize),
                        static_cast<wope::f32>(tank_u::kPlayfieldSize)},
            wope::RectF{static_cast<wope::f32>(tank_u::kPlayfieldOffsetX),
                        static_cast<wope::f32>(tank_u::kPlayfieldOffsetY),
                        static_cast<wope::f32>(tank_u::kPlayfieldSize),
                        static_cast<wope::f32>(tank_u::kPlayfieldSize)});

        render_hud(state);
        render_phase_overlay(state);

        // Pass 3: Letterbox the 256x240 NES screen onto the output window.
        renderer().set_render_target({});
        renderer().clear(tank_u::kNesBlack);
        const wope::RectF frame = wope::compute_letterboxed_frame(
            renderer().output_size(),
            wope::Vec2{static_cast<wope::f32>(tank_u::kScreenWidth),
                       static_cast<wope::f32>(tank_u::kScreenHeight)},
            false);
        renderer().draw_texture(
            screen_canvas_,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(tank_u::kScreenWidth),
                        static_cast<wope::f32>(tank_u::kScreenHeight)},
            frame);
    }

    void on_shutdown() override {
        online_.shutdown();
        scene_.on_unload();
        destroy_textures();
        renderer().destroy_texture(playfield_canvas_);
        renderer().destroy_texture(screen_canvas_);
        playfield_canvas_ = {};
        screen_canvas_ = {};
    }

private:
    void load_textures() {
        const auto tileset_px = tank_u::build_tileset_rgba();
        tileset_tex_ = renderer().create_texture_rgba(
            tank_u::kTilesetWidth, tank_u::kTilesetHeight, tileset_px.data(),
            wope::TextureAlphaMode::Opaque);

        const auto forest_px = tank_u::build_forest_tile_rgba();
        forest_tex_ = renderer().create_texture_rgba(
            tank_u::kSubTileSize, tank_u::kSubTileSize, forest_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto tanks_px = tank_u::build_tank_sheet_rgba();
        textures_.tanks = renderer().create_texture_rgba(
            tank_u::kTankSheetWidth, tank_u::kTankSheetHeight, tanks_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto eagle_px = tank_u::build_eagle_sheet_rgba();
        eagle_tex_ = renderer().create_texture_rgba(
            tank_u::kEagleSheetWidth, tank_u::kEagleSheetHeight, eagle_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto bullets_px = tank_u::build_bullet_sheet_rgba();
        textures_.bullets = renderer().create_texture_rgba(
            tank_u::kBulletSheetWidth, tank_u::kBulletSheetHeight, bullets_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto exp_px = tank_u::build_explosion_sheet_rgba();
        textures_.explosions = renderer().create_texture_rgba(
            tank_u::kExplosionSheetWidth, tank_u::kExplosionSheetHeight, exp_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto sp_px = tank_u::build_spawn_star_sheet_rgba();
        textures_.spawn_stars = renderer().create_texture_rgba(
            tank_u::kSpawnStarSheetWidth, tank_u::kSpawnStarSheetHeight, sp_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto shield_px = tank_u::build_shield_sheet_rgba();
        textures_.shields = renderer().create_texture_rgba(
            tank_u::kShieldSheetWidth, tank_u::kShieldSheetHeight, shield_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto pu_px = tank_u::build_powerup_sheet_rgba();
        textures_.powerups = renderer().create_texture_rgba(
            tank_u::kPowerUpSheetWidth, tank_u::kPowerUpSheetHeight, pu_px.data(),
            wope::TextureAlphaMode::Cutout);

        const auto hud_px = tank_u::build_hud_icons_rgba();
        hud_icons_tex_ = renderer().create_texture_rgba(
            tank_u::kHudIconWidth, tank_u::kHudIconHeight, hud_px.data(),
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

    void load_single_player_stage(wope::u32 stage_index, bool reset_score_and_lives) {
        if (reset_score_and_lives) {
            sp_tick_ = 0U;
            tu_sim_.reset_match(
                tank_u::TankUSimConfig{
                    .stage_index = stage_index % tank_u::kStageCount,
                    .match_seed = 0ULL,
                    .is_multiplayer = false,
                    .human_count = 1U,
                    .local_player_slot = 0U,
                    .start_phase = tank_u::GamePhase::StageIntro,
                },
                state_entity_);
        } else {
            tu_sim_.advance_to_stage(stage_index, false);
        }
    }

    void enter_lobby(wope::u32 stage_index) {
        sp_tick_ = 0U;
        tu_sim_.reset_match(
            tank_u::TankUSimConfig{
                .stage_index = stage_index % tank_u::kStageCount,
                .match_seed = 0ULL,
                .is_multiplayer = true,
                .human_count = 1U,
                .local_player_slot = online_.local_slot(),
                .start_phase = tank_u::GamePhase::MultiplayerLobby,
            },
            state_entity_);
    }

    void set_banner(std::string text, wope::f32 duration, wope::Color color) {
        auto& reg = scene_.world().registry();
        auto& state = reg.get<tank_u::TankUStateComponent>(state_entity_);
        state.banner_text = std::move(text);
        state.banner_timer = duration;
        state.banner_color = color;
    }

    void render_hud(const tank_u::TankUStateComponent& state) {
        // Top header strip: Score.
        const wope::u32 hud_player_count =
            (state.phase == tank_u::GamePhase::MultiplayerLobby && online_.session() != nullptr)
                ? std::max(1U, online_.session()->occupied_count())
                : state.active_player_count;
        char score_buf[32]{};
        std::snprintf(score_buf, sizeof(score_buf), "%uP %06u", hud_player_count, state.score);
        wope::draw_pixel_text(renderer(), {16.0F, 5.0F}, score_buf, tank_u::kNesWhite, 1);

        if (state.is_multiplayer) {
            const bool in_lobby_phase =
                (state.phase == tank_u::GamePhase::MultiplayerLobby);
            const bool lobby_ready =
                online_.session() != nullptr &&
                online_.session()->state() == wope::net::SessionState::Lobby;
            if (!in_lobby_phase || lobby_ready) {
                const wope::u32 shown_slot =
                    in_lobby_phase ? online_.local_slot() : state.local_player_index;
                char you_buf[16]{};
                std::snprintf(you_buf, sizeof(you_buf), "YOU:P%u", shown_slot + 1U);
                wope::draw_pixel_text(renderer(), {92.0F, 5.0F}, you_buf,
                                      tank_u::player_accent_color(shown_slot), 1);
            }
        }

        if (state.freeze_timer > 0.0F) {
            wope::draw_pixel_text(renderer(), {154.0F, 5.0F}, "FREEZE", tank_u::kNesCyan, 1);
        } else if (state.shovel_timer > 0.0F) {
            wope::draw_pixel_text(renderer(), {154.0F, 5.0F}, "STEEL", tank_u::kNesGold, 1);
        }

        // Right sidebar (x = 226..254): Remaining enemy tank icons (2 cols x 10 rows).
        const wope::u32 remaining = state.enemies_remaining_to_spawn;
        for (wope::u32 i = 0U; i < remaining && i < 20U; ++i) {
            const wope::u32 col = i % 2U;
            const wope::u32 row = i / 2U;
            renderer().draw_texture(
                hud_icons_tex_, wope::RectF{0.0F, 0.0F, 8.0F, 8.0F},
                wope::RectF{232.0F + static_cast<wope::f32>(col * 9U),
                            20.0F + static_cast<wope::f32>(row * 9U), 8.0F, 8.0F});
        }

        // Active player count & lives indicator (hidden in MP lobby where lobby panel lists slots).
        if (state.phase != tank_u::GamePhase::MultiplayerLobby) {
            if (state.active_player_count <= 1U) {
                char p_label[8]{};
                std::snprintf(p_label, sizeof(p_label), "%uP", state.active_player_count);
                wope::draw_pixel_text(renderer(), {232.0F, 136.0F}, p_label, tank_u::kNesBlack, 1);
                renderer().draw_texture(hud_icons_tex_, wope::RectF{8.0F, 0.0F, 8.0F, 8.0F},
                                        wope::RectF{231.0F, 147.0F, 8.0F, 8.0F});
                char lives_buf[16]{};
                std::snprintf(lives_buf, sizeof(lives_buf), "%d", std::max(0, state.lives));
                wope::draw_pixel_text(renderer(), {241.0F, 148.0F}, lives_buf, tank_u::kNesBlack,
                                      1);
            } else {
                wope::u32 row = 0U;
                for (wope::u32 p = 0U; p < tank_u::kMaxPlayers; ++p) {
                    if (!state.player_joined[p]) {
                        continue;
                    }
                    const wope::f32 ry = 124.0F + static_cast<wope::f32>(row) * 11.0F;
                    const bool is_you = state.is_multiplayer && (p == state.local_player_index);
                    const wope::Color accent = tank_u::player_accent_color(p);
                    if (is_you) {
                        renderer().draw_rect_filled({226.0F, ry - 1.0F, 28.0F, 9.0F},
                                                    tank_u::kNesBlack);
                    }
                    renderer().draw_rect_filled({227.0F, ry + 1.0F, 2.0F, 5.0F}, accent);
                    char p_buf[8]{};
                    std::snprintf(p_buf, sizeof(p_buf), "P%u", p + 1U);
                    wope::draw_pixel_text(renderer(), {231.0F, ry + 1.0F}, p_buf,
                                          is_you ? accent : tank_u::kNesBlack, 1);
                    if (state.player_autopilot[p]) {
                        wope::draw_pixel_text(renderer(), {242.0F, ry + 1.0F}, "AI",
                                              tank_u::kNesRed, 1);
                    } else {
                        char lv_buf[8]{};
                        std::snprintf(lv_buf, sizeof(lv_buf), "%d",
                                      std::max(0, state.player_lives[p]));
                        const wope::Color lv_col =
                            state.player_lives[p] > 0
                                ? (is_you ? tank_u::kNesWhite : tank_u::kNesBlack)
                                : tank_u::kNesRed;
                        wope::draw_pixel_text(renderer(), {244.0F, ry + 1.0F}, lv_buf, lv_col, 1);
                    }
                    ++row;
                }
            }
        }

        // Stage flag + number.
        renderer().draw_texture(hud_icons_tex_, wope::RectF{16.0F, 0.0F, 8.0F, 8.0F},
                                wope::RectF{232.0F, 178.0F, 8.0F, 8.0F});
        char stage_buf[16]{};
        std::snprintf(stage_buf, sizeof(stage_buf), "%u", state.stage_index + 1U);
        wope::draw_pixel_text(renderer(), {241.0F, 188.0F}, stage_buf, tank_u::kNesBlack, 1);

        // Bottom gray border (y = 224..239): rollback telemetry badge without covering playfield.
        if (state.is_multiplayer && online_.is_in_game()) {
            const auto* rb = online_.rollback();
            if (rb != nullptr) {
                const auto& stats = rb->stats();
                wope::ui::draw_net_telemetry_badge(
                    renderer(), {16.0F, 226.0F}, online_.max_peer_rtt_ms(), stats.rollback_count,
                    stats.desync_count, tank_u::kNesCyan, tank_u::kNesRed,
                    tank_u::kNesBlack);
            }
        }

        // Transient status banner at top of playfield.
        if (state.banner_timer > 0.0F && !state.banner_text.empty()) {
            const wope::Vec2 sz = wope::measure_pixel_text(state.banner_text, 1);
            const wope::f32 w = sz.x + 12.0F;
            const wope::f32 x = std::round(120.0F - w * 0.5F);
            wope::ui::draw_panel(renderer(), {x, 20.0F, w, 13.0F}, tank_u::kNesBlack,
                                 state.banner_color);
            wope::ui::draw_centered_text(renderer(), 120.0F, 24.0F, state.banner_text,
                                         state.banner_color, 1);
        }
    }

    void render_multiplayer_lobby(const tank_u::TankUStateComponent& state) {
        wope::ui::draw_panel(renderer(), {24.0F, 32.0F, 208.0F, 174.0F}, tank_u::kNesBlack,
                             tank_u::kNesCyan);
        renderer().draw_rect_filled({25.0F, 33.0F, 206.0F, 16.0F}, tank_u::kNesRedDark);
        wope::ui::draw_centered_text(renderer(), 128.0F, 38.0F, "ONLINE CO-OP LOBBY",
                                     tank_u::kNesWhite, 1);

        const auto* sess = online_.session();
        const bool is_host = online_.is_host();
        const std::string room_str =
            sess != nullptr ? wope::net::OnlineController::sanitize_room_code(sess->room_code())
                            : std::string("----");

        const char* status_lbl = "IDLE";
        if (sess != nullptr) {
            switch (sess->state()) {
                case wope::net::SessionState::Hosting:
                    status_lbl = "HOSTING";
                    break;
                case wope::net::SessionState::Joining:
                    status_lbl = "JOINING...";
                    break;
                case wope::net::SessionState::Lobby:
                    status_lbl = "LOBBY";
                    break;
                case wope::net::SessionState::InGame:
                    status_lbl = "STARTING";
                    break;
                case wope::net::SessionState::Disconnected:
                    status_lbl = "DISCONNECTED";
                    break;
                case wope::net::SessionState::Idle:
                    break;
            }
        }

        char room_buf[64]{};
        std::snprintf(room_buf, sizeof(room_buf), "ROOM: %s  %s", room_str.c_str(), status_lbl);
        wope::ui::draw_centered_text(renderer(), 128.0F, 55.0F, room_buf, tank_u::kNesGold, 1);

        char stage_buf[64]{};
        std::snprintf(stage_buf, sizeof(stage_buf), "STAGE %u: %s", state.stage_index + 1U,
                      tu_sim_.stage_name());
        wope::ui::draw_centered_text(renderer(), 128.0F, 67.0F, stage_buf, tank_u::kNesCyan,
                                     1);

        const wope::u32 local_slot = online_.local_slot();
        for (wope::u32 i = 0U; i < tank_u::kMaxPlayers; ++i) {
            const wope::f32 ry = 80.0F + static_cast<wope::f32>(i) * 20.0F;
            const bool occupied = sess != nullptr && sess->members()[i].occupied;
            const bool ready = occupied && sess->members()[i].ready;
            const bool member_host = occupied && sess->members()[i].is_host;
            const bool is_you = occupied && (i == local_slot);

            const wope::Color row_bg =
                is_you ? wope::Color{18U, 36U, 48U, 255U} : wope::Color{18U, 18U, 18U, 255U};
            wope::ui::draw_panel(renderer(), {34.0F, ry, 188.0F, 16.0F}, row_bg,
                                 is_you ? tank_u::kNesCyan : tank_u::kNesSilverDark);
            renderer().draw_rect_filled({37.0F, ry + 3.0F, 4.0F, 10.0F},
                                        tank_u::player_accent_color(i));

            char slot_buf[40]{};
            std::snprintf(slot_buf, sizeof(slot_buf), "P%u %s", i + 1U,
                          occupied ? (is_you ? "YOU" : "PLAYER") : "OPEN SLOT");
            wope::draw_pixel_text(renderer(), {45.0F, ry + 5.0F}, slot_buf,
                                  occupied ? (is_you ? tank_u::kNesCyan
                                                     : tank_u::kNesWhite)
                                           : tank_u::kNesSilverDark,
                                  1);

            if (member_host) {
                wope::draw_pixel_text(renderer(), {128.0F, ry + 5.0F}, "HOST",
                                      tank_u::kNesGold, 1);
            }

            const char* ready_lbl = occupied ? (ready ? "READY" : "WAIT") : "OPEN";
            const wope::Color ready_col =
                occupied ? (ready ? tank_u::kNesGreen : tank_u::kNesGold)
                         : tank_u::kNesSilverDark;
            wope::draw_pixel_text(renderer(), {190.0F, ry + 5.0F}, ready_lbl, ready_col, 1);
        }

        if (is_host) {
            wope::ui::draw_centered_text(renderer(), 128.0F, 170.0F, "1-3: STAGE  SPACE: READY",
                                         tank_u::kNesGoldLight, 1);
            wope::ui::draw_centered_text(renderer(), 128.0F, 184.0F, "ENTER: START  ESC: LEAVE",
                                         tank_u::kNesGold, 1);
        } else {
            wope::ui::draw_centered_text(renderer(), 128.0F, 170.0F, "SPACE: TOGGLE READY",
                                         tank_u::kNesGoldLight, 1);
            wope::ui::draw_centered_text(renderer(), 128.0F, 184.0F, "ESC: LEAVE ROOM",
                                         tank_u::kNesGold, 1);
        }
    }

    void render_mp_summary_rows(const tank_u::TankUStateComponent& state, wope::f32 start_y) {
        wope::u32 row = 0U;
        for (wope::u32 p = 0U; p < tank_u::kMaxPlayers; ++p) {
            if (!state.player_joined[p]) {
                continue;
            }
            const wope::f32 ry = start_y + static_cast<wope::f32>(row) * 11.0F;
            renderer().draw_rect_filled({58.0F, ry + 1.0F, 3.0F, 5.0F},
                                        tank_u::player_accent_color(p));
            char buf[40]{};
            std::snprintf(buf, sizeof(buf), "P%u %2uK %06u%s", p + 1U, state.player_kills[p],
                          state.player_scores[p], state.player_autopilot[p] ? " AI" : "");
            wope::draw_pixel_text(renderer(), {64.0F, ry + 1.0F}, buf,
                                  p == state.local_player_index ? tank_u::kNesCyan
                                                                : tank_u::kNesWhite,
                                  1);
            ++row;
        }
    }

    void render_phase_overlay(const tank_u::TankUStateComponent& state) {
        if (state.phase == tank_u::GamePhase::MultiplayerLobby) {
            render_multiplayer_lobby(state);
        } else if (state.phase == tank_u::GamePhase::StageIntro) {
            wope::ui::draw_panel(renderer(), {48.0F, 92.0F, 144.0F, 48.0F},
                                 tank_u::kNesBorderGray, tank_u::kNesWhite);
            char buf[24]{};
            std::snprintf(buf, sizeof(buf), "STAGE %u", state.stage_index + 1U);
            wope::ui::draw_centered_text(renderer(), 120.0F, 102.0F, buf, tank_u::kNesBlack,
                                         1);
            wope::ui::draw_centered_text(renderer(), 120.0F, 120.0F, tu_sim_.stage_name(),
                                         tank_u::kNesGoldLight, 1);
        } else if (state.phase == tank_u::GamePhase::Paused) {
            wope::ui::draw_panel(renderer(), {74.0F, 106.0F, 92.0F, 26.0F}, tank_u::kNesBlack,
                                 tank_u::kNesWhite);
            wope::ui::draw_centered_text(renderer(), 120.0F, 116.0F, "PAUSED",
                                         tank_u::kNesRed, 1);
        } else if (state.phase == tank_u::GamePhase::StageClear) {
            wope::ui::draw_panel(renderer(), {56.0F, 98.0F, 128.0F, 36.0F}, tank_u::kNesBlack,
                                 tank_u::kNesGold);
            wope::ui::draw_centered_text(renderer(), 120.0F, 108.0F, "STAGE CLEAR!",
                                         tank_u::kNesGoldLight, 1);
            char kills_buf[24]{};
            std::snprintf(kills_buf, sizeof(kills_buf), "KILLS: %u", state.stage_kills);
            wope::ui::draw_centered_text(renderer(), 120.0F, 120.0F, kills_buf,
                                         tank_u::kNesWhite, 1);
        } else if (state.phase == tank_u::GamePhase::GameOver) {
            if (state.is_multiplayer) {
                const wope::f32 y = std::max(70.0F, state.game_over_y - 38.0F);
                const wope::f32 rows_h = static_cast<wope::f32>(state.active_player_count) * 11.0F;
                const wope::f32 panel_h = 54.0F + rows_h;
                wope::ui::draw_panel(renderer(), {46.0F, y, 148.0F, panel_h},
                                     tank_u::kNesBlack, tank_u::kNesRed);
                wope::ui::draw_centered_text(renderer(), 120.0F, y + 8.0F, "GAME OVER",
                                             tank_u::kNesRed, 1);
                char score_buf[32]{};
                std::snprintf(score_buf, sizeof(score_buf), "TEAM %06u", state.score);
                wope::ui::draw_centered_text(renderer(), 120.0F, y + 20.0F, score_buf,
                                             tank_u::kNesGoldLight, 1);
                render_mp_summary_rows(state, y + 32.0F);
                const char* prompt =
                    online_.is_host() ? "ENTER:LOBBY R:LEAVE" : "R/ESC: LEAVE ROOM";
                wope::ui::draw_centered_text(renderer(), 120.0F, y + panel_h - 12.0F, prompt,
                                             tank_u::kNesGold, 1);
            } else {
                const wope::f32 y = state.game_over_y;
                wope::ui::draw_panel(renderer(), {64.0F, y - 6.0F, 112.0F, 36.0F},
                                     tank_u::kNesBlack, tank_u::kNesRed);
                wope::ui::draw_centered_text(renderer(), 120.0F, y, "GAME OVER",
                                             tank_u::kNesRed, 1);
                wope::ui::draw_centered_text(renderer(), 120.0F, y + 14.0F, "ENTER: RETRY",
                                             tank_u::kNesWhite, 1);
            }
        } else if (state.phase == tank_u::GamePhase::Victory) {
            if (state.is_multiplayer) {
                const wope::f32 rows_h = static_cast<wope::f32>(state.active_player_count) * 11.0F;
                const wope::f32 panel_h = 56.0F + rows_h;
                const wope::f32 y = std::round(120.0F - panel_h * 0.5F);
                wope::ui::draw_panel(renderer(), {46.0F, y, 148.0F, panel_h},
                                     tank_u::kNesBlack, tank_u::kNesGold);
                wope::ui::draw_centered_text(renderer(), 120.0F, y + 8.0F, "VICTORY!",
                                             tank_u::kNesGoldLight, 1);
                char score_buf[32]{};
                std::snprintf(score_buf, sizeof(score_buf), "TEAM %06u", state.score);
                wope::ui::draw_centered_text(renderer(), 120.0F, y + 20.0F, score_buf,
                                             tank_u::kNesWhite, 1);
                render_mp_summary_rows(state, y + 32.0F);
                const char* prompt =
                    online_.is_host() ? "ENTER:LOBBY R:LEAVE" : "R/ESC: LEAVE ROOM";
                wope::ui::draw_centered_text(renderer(), 120.0F, y + panel_h - 12.0F, prompt,
                                             tank_u::kNesCyan, 1);
            } else {
                wope::ui::draw_panel(renderer(), {48.0F, 92.0F, 144.0F, 48.0F},
                                     tank_u::kNesBlack, tank_u::kNesGold);
                wope::ui::draw_centered_text(renderer(), 120.0F, 102.0F, "VICTORY!",
                                             tank_u::kNesGoldLight, 1);
                char score_buf[24]{};
                std::snprintf(score_buf, sizeof(score_buf), "SCORE %u", state.score);
                wope::ui::draw_centered_text(renderer(), 120.0F, 116.0F, score_buf,
                                             tank_u::kNesWhite, 1);
                wope::ui::draw_centered_text(renderer(), 120.0F, 128.0F, "ENTER: PLAY AGAIN",
                                             tank_u::kNesCyan, 1);
            }
        }
    }

    wope::Scene scene_{"Tank U"};
    wope::ecs::Entity state_entity_{entt::null};
    wope::ecs::Entity camera_entity_{entt::null};
    wope::systems::ColliderDebugRenderSystem* debug_render_system_{nullptr};

    wope::TextureHandle playfield_canvas_{};
    wope::TextureHandle screen_canvas_{};
    wope::TextureHandle tileset_tex_{};
    wope::TextureHandle forest_tex_{};
    wope::TextureHandle eagle_tex_{};
    wope::TextureHandle hud_icons_tex_{};
    tank_u::TankUTextures textures_{};

    wope::net::WebTransport web_transport_{1U};
    tank_u::TankUSimulation tu_sim_;
    wope::net::OnlineController online_;
    wope::u32 sp_tick_{0U};
    wope::u32 match_nonce_{0U};
    wope::f32 mp_end_input_delay_{0.6F};
};

int main() {
    TankUApp app{};
    return app.run();
}
