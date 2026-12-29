#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "tu3d_assets.hpp"
#include "tu3d_components.hpp"
#include "tu3d_renderer.hpp"
#include "tu3d_simulation.hpp"
#include "tu3d_stages.hpp"
#include "tu3d_systems.hpp"
#include "tu3d_types.hpp"
#include "wope/wope.hpp"

class TankU3DApp final : public wope::Application {
public:
    TankU3DApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - Tank U 3D (WASD Drive, Space Fire, C Camera, 1-4 Stages, M Mute)",
              .width = tank_u_3d::kScreenWidth * tank_u_3d::kWindowScale,
              .height = tank_u_3d::kScreenHeight * tank_u_3d::kWindowScale,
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
                      .max_players = tank_u_3d::kMaxPlayers,
                      .input_delay = 2U,
                      .max_rollback_frames = 12U,
                      .checksum_interval = 30U,
                      .heartbeat_interval_s = 0.5F,
                      .disconnect_timeout_s = 8.0F,
                  }) {}

protected:
    void on_init() override {
        renderer3d_.initialize(tank_u_3d::kViewportWidth, tank_u_3d::kViewportHeight);

        (void)viewport3d_.initialize(renderer(), tank_u_3d::kViewportWidth,
                                     tank_u_3d::kViewportHeight, wope::ScaleMode::PixelArt);
        screen_canvas_ = renderer().create_render_target(
            tank_u_3d::kScreenWidth, tank_u_3d::kScreenHeight, wope::ScaleMode::PixelArt);

        const auto hud_px = tank_u_3d::build_hud_icons_rgba();
        hud_icons_tex_ = renderer().create_texture_rgba(
            tank_u_3d::kHudIconWidth, tank_u_3d::kHudIconHeight, hud_px.data(),
            wope::TextureAlphaMode::Cutout);

        (void)audio_.initialize();

        auto& world = scene_.world();
        auto& reg = world.registry();

        state_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(state_entity_, "TankU3DState");
        reg.emplace<tank_u_3d::TankU3DStateComponent>(state_entity_);

        online_.set_callbacks(wope::net::OnlineCallbacks{
            .on_enter_lobby = [this](wope::u32 stage_id, wope::u32, bool is_rematch) {
                enter_lobby(stage_id % tank_u_3d::kStageCount);
                if (is_rematch) {
                    set_banner("RETURNED TO LOBBY", 2.0F, tank_u_3d::kColCyan);
                }
            },
            .on_stage_changed = [this](wope::u32 stage_id, wope::u32) {
                const wope::u32 clamped = stage_id % tank_u_3d::kStageCount;
                auto& reg_ref = scene_.world().registry();
                const auto& st = reg_ref.get<tank_u_3d::TankU3DStateComponent>(state_entity_);
                if (st.phase == tank_u_3d::GamePhase::MultiplayerLobby &&
                    st.stage_index != clamped) {
                    enter_lobby(clamped);
                }
            },
            .on_start_match = [this](const wope::net::OnlineMatchInfo& match) {
                const wope::u32 sid = match.stage_id < tank_u_3d::kStageCount
                                          ? match.stage_id
                                          : tank_u_3d::decode_match_stage(match.match_seed);
                sp_tick_ = 0U;
                renderer3d_.clear_fx();
                tu_sim_.reset_match(
                    tank_u_3d::TankU3DSimConfig{
                        .stage_index = sid,
                        .match_seed = match.match_seed,
                        .is_multiplayer = true,
                        .human_count = match.rollback_config.player_count,
                        .local_player_slot = match.rollback_config.local_player_index,
                        .start_phase = tank_u_3d::GamePhase::StageIntro,
                    },
                    state_entity_);
                process_sim_events();
            },
            .on_leave_room = [this](bool disconnected, wope::net::JoinRejectReason) {
                auto& reg_ref = scene_.world().registry();
                const wope::u32 stage_idx =
                    reg_ref.get<tank_u_3d::TankU3DStateComponent>(state_entity_).stage_index;
                load_single_player_stage(stage_idx, true);
                if (disconnected) {
                    set_banner("DISCONNECTED FROM ROOM", 3.0F, tank_u_3d::kColRed);
                }
            },
            .on_peer_disconnected = [this](wope::u32 slot) {
                set_banner("P" + std::to_string(slot + 1U) + " DROPPED - AI ACTIVE", 3.0F,
                           tank_u_3d::kColGold);
            },
        });

        load_single_player_stage(0U, true);
        scene_.on_load();
    }

    void on_fixed_update(wope::f32 fixed_dt) override {
        auto& reg = scene_.world().registry();
        auto& state = reg.get<tank_u_3d::TankU3DStateComponent>(state_entity_);
        state.banner.update(fixed_dt);

        if (online_.is_in_game() && state.is_multiplayer) {
            const wope::PlayerInputFrame local_frame =
                tank_u_3d::sample_local_tu3d_input(input(), 0U, true);
            (void)online_.fixed_step(local_frame, fixed_dt);
            process_sim_events();
            return;
        }

        if (state.phase != tank_u_3d::GamePhase::Paused &&
            state.phase != tank_u_3d::GamePhase::MultiplayerLobby) {
            std::array<wope::PlayerInputFrame, tank_u_3d::kMaxPlayers> frames{};
            frames[0] = tank_u_3d::sample_local_tu3d_input(input(), 0U, true);
            for (wope::u32 p = 1U; p < tank_u_3d::kMaxPlayers; ++p) {
                frames[p] = tank_u_3d::sample_local_tu3d_input(input(), p, false);
            }
            tu_sim_.advance_tick(sp_tick_++, frames);
            process_sim_events();
        }
    }

    void on_update(wope::f32 dt) override {
        auto& reg = scene_.world().registry();
        {
            const auto& pre_state = reg.get<tank_u_3d::TankU3DStateComponent>(state_entity_);
            online_.update(dt, static_cast<wope::u32>(pre_state.phase), sp_tick_);
            if (pre_state.phase != tank_u_3d::GamePhase::Paused) {
                renderer3d_.update(dt, reg, pre_state);
            }
        }

        if (input().is_key_pressed(wope::KeyCode::Escape)) {
            if (online_.is_active()) {
                online_.leave_room();
                return;
            }
            quit();
            return;
        }

        if (input().is_key_pressed(wope::KeyCode::C) ||
            input().is_gamepad_pressed(0U, wope::GamepadButton::RightShoulder)) {
            renderer3d_.cycle_camera_preset();
            set_banner(std::string("CAM: ") +
                           tank_u_3d::camera_preset_name(renderer3d_.camera_preset()),
                       1.4F, tank_u_3d::kColCyan);
        }

        if (input().is_key_pressed(wope::KeyCode::M)) {
            audio_.set_muted(!audio_.is_muted());
            set_banner(audio_.is_muted() ? "AUDIO MUTED" : "AUDIO ON", 1.2F,
                       tank_u_3d::kColGoldLight);
        }

        if (input().is_key_pressed(wope::KeyCode::B) ||
            input().is_key_pressed(wope::KeyCode::F1)) {
            renderer3d_.toggle_debug_wireframes();
        }

        auto& state = reg.get<tank_u_3d::TankU3DStateComponent>(state_entity_);
        const bool confirm_pressed = input().is_key_pressed(wope::KeyCode::Enter) ||
                                     input().is_gamepad_pressed(0U, wope::GamepadButton::Start);

        if (state.phase == tank_u_3d::GamePhase::MultiplayerLobby) {
            if (online_.is_in_lobby()) {
                if (online_.is_host()) {
                    if (input().is_key_pressed(wope::KeyCode::Num1)) {
                        online_.select_stage(0U);
                    } else if (input().is_key_pressed(wope::KeyCode::Num2)) {
                        online_.select_stage(1U);
                    } else if (input().is_key_pressed(wope::KeyCode::Num3)) {
                        online_.select_stage(2U);
                    } else if (input().is_key_pressed(wope::KeyCode::Num4)) {
                        online_.select_stage(3U);
                    } else if (input().is_key_pressed(wope::KeyCode::Left) ||
                               input().is_key_pressed(wope::KeyCode::A)) {
                        const wope::u32 prev_id =
                            (state.stage_index + tank_u_3d::kStageCount - 1U) %
                            tank_u_3d::kStageCount;
                        online_.select_stage(prev_id);
                    } else if (input().is_key_pressed(wope::KeyCode::Right) ||
                               input().is_key_pressed(wope::KeyCode::D)) {
                        const wope::u32 next_id =
                            (state.stage_index + 1U) % tank_u_3d::kStageCount;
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
                            tank_u_3d::encode_match_seed(state.stage_index, mixed);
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

        if (state.is_multiplayer &&
            (state.phase == tank_u_3d::GamePhase::GameOver ||
             state.phase == tank_u_3d::GamePhase::Victory)) {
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

        // Single-player stage quick-select (1-4) for jumping between all four 3D arenas.
        if (state.phase != tank_u_3d::GamePhase::Paused) {
            const bool reset_run = (state.phase == tank_u_3d::GamePhase::GameOver ||
                                    state.phase == tank_u_3d::GamePhase::Victory);
            if (input().is_key_pressed(wope::KeyCode::Num1)) {
                load_single_player_stage(0U, reset_run);
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::Num2)) {
                load_single_player_stage(1U, reset_run);
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::Num3)) {
                load_single_player_stage(2U, reset_run);
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::Num4)) {
                load_single_player_stage(3U, reset_run);
                return;
            }
        }

        // Drop-in local co-op: Gamepad 1..3 Start/South or 'X' key adds a player (up to 4P).
        if (state.phase == tank_u_3d::GamePhase::Playing) {
            for (wope::u32 p = 1U; p < tank_u_3d::kMaxPlayers; ++p) {
                if (!state.player_joined[p] &&
                    (input().is_gamepad_pressed(p, wope::GamepadButton::Start) ||
                     input().is_gamepad_pressed(p, wope::GamepadButton::South))) {
                    tu_sim_.drop_in_local_player(p);
                }
            }
            if (input().is_key_pressed(wope::KeyCode::X)) {
                for (wope::u32 p = 1U; p < tank_u_3d::kMaxPlayers; ++p) {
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
                                     state.phase == tank_u_3d::GamePhase::GameOver ||
                                         state.phase == tank_u_3d::GamePhase::Victory);
            return;
        }

        if (input().is_key_pressed(wope::KeyCode::P) || confirm_pressed) {
            if (state.phase == tank_u_3d::GamePhase::Playing) {
                state.phase = tank_u_3d::GamePhase::Paused;
            } else if (state.phase == tank_u_3d::GamePhase::Paused) {
                state.phase = tank_u_3d::GamePhase::Playing;
            } else if (state.phase == tank_u_3d::GamePhase::StageClear) {
                load_single_player_stage(state.stage_index + 1U, false);
                return;
            } else if (state.phase == tank_u_3d::GamePhase::GameOver ||
                       state.phase == tank_u_3d::GamePhase::Victory) {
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
        const auto& state = reg.get<tank_u_3d::TankU3DStateComponent>(state_entity_);

        // Pass 1: Software-rasterize the 3D perspective battlefield into color_buffer.
        renderer3d_.render(reg, state);

        // Pass 2: Composite 640x480 crisp pixel-art frame (3D viewport + armored HUD + overlays).
        renderer().set_render_target(screen_canvas_);
        renderer().clear(tank_u_3d::kColFrameBg);

        // Recessed viewport bezel.
        renderer().draw_rect_outline(
            {static_cast<wope::f32>(tank_u_3d::kViewportX) - 1.0F,
             static_cast<wope::f32>(tank_u_3d::kViewportY) - 1.0F,
             static_cast<wope::f32>(tank_u_3d::kViewportWidth) + 2.0F,
             static_cast<wope::f32>(tank_u_3d::kViewportHeight) + 2.0F},
            tank_u_3d::kColFrameBorder);

        const wope::RectF viewport_rect{
            static_cast<wope::f32>(tank_u_3d::kViewportX),
            static_cast<wope::f32>(tank_u_3d::kViewportY),
            static_cast<wope::f32>(tank_u_3d::kViewportWidth),
            static_cast<wope::f32>(tank_u_3d::kViewportHeight),
        };
        (void)viewport3d_.present(renderer(), renderer3d_.rasterizer(), viewport_rect);

        // Pursuit speedlines clipped strictly to the 3D viewport (the crimson Bayer danger
        // vignette is already rendered inside the 3D viewport post-FX pass).
        if (state.giant.active && state.giant.alive &&
            state.phase == tank_u_3d::GamePhase::Playing) {
            const wope::f32 danger = renderer3d_.pursuit_danger_01();
            if (danger > 0.35F) {
                const wope::f32 speed_i = std::clamp((danger - 0.35F) / 0.65F, 0.0F, 1.0F);
                wope::fx::draw_screen_speedlines(renderer(), viewport_rect, speed_i,
                                                 renderer3d_.anim_time(),
                                                 wope::Color{255U, 198U, 174U, 255U});
            }
        }

        render_hud(reg, state);
        render_phase_overlay(state);

        // Pass 3: Letterbox the 640x480 pixel-art frame onto the output window.
        renderer().set_render_target({});
        renderer().clear(tank_u_3d::kColBlack);
        const wope::RectF frame = wope::compute_letterboxed_frame(
            renderer().output_size(),
            wope::Vec2{static_cast<wope::f32>(tank_u_3d::kScreenWidth),
                       static_cast<wope::f32>(tank_u_3d::kScreenHeight)},
            false);
        renderer().draw_texture(
            screen_canvas_,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(tank_u_3d::kScreenWidth),
                        static_cast<wope::f32>(tank_u_3d::kScreenHeight)},
            frame);
    }

    void on_shutdown() override {
        online_.shutdown();
        audio_.shutdown();
        scene_.on_unload();
        viewport3d_.shutdown(renderer());
        renderer().destroy_texture(hud_icons_tex_);
        renderer().destroy_texture(screen_canvas_);
        hud_icons_tex_ = {};
        screen_canvas_ = {};
    }

private:
    void process_sim_events() {
        const auto events = tu_sim_.drain_sim_events();
        if (events.empty()) {
            return;
        }
        renderer3d_.consume_sim_events(events);
        play_audio_for_events(events);
    }

    void play_audio_for_events(const std::vector<tank_u_3d::SimEvent>& events) {
        if (!audio_.is_ready() || audio_.is_muted()) {
            return;
        }
        for (const auto& ev : events) {
            switch (ev.kind) {
                case tank_u_3d::SimEventKind::TankFired:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = ev.is_player ? (520.0F + static_cast<wope::f32>(ev.value) * 60.0F)
                                                      : 320.0F,
                        .freq_end_hz = 130.0F,
                        .duration_sec = 0.075F,
                        .volume = ev.is_player ? 0.18F : 0.10F,
                        .waveform = wope::SynthWaveform::Square,
                    });
                    break;
                case tank_u_3d::SimEventKind::BrickDestroyed:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 220.0F,
                        .freq_end_hz = 85.0F,
                        .duration_sec = 0.09F,
                        .volume = 0.16F,
                        .waveform = wope::SynthWaveform::Noise,
                    });
                    break;
                case tank_u_3d::SimEventKind::SteelHit:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 980.0F,
                        .freq_end_hz = 720.0F,
                        .duration_sec = 0.055F,
                        .volume = 0.12F,
                        .waveform = wope::SynthWaveform::Triangle,
                    });
                    break;
                case tank_u_3d::SimEventKind::SteelDestroyed:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 440.0F,
                        .freq_end_hz = 110.0F,
                        .duration_sec = 0.14F,
                        .volume = 0.22F,
                        .waveform = wope::SynthWaveform::Noise,
                    });
                    break;
                case tank_u_3d::SimEventKind::TankHit:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 620.0F,
                        .freq_end_hz = 260.0F,
                        .duration_sec = 0.07F,
                        .volume = 0.16F,
                        .waveform = wope::SynthWaveform::Square,
                    });
                    break;
                case tank_u_3d::SimEventKind::TankDestroyed:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 180.0F,
                        .freq_end_hz = 48.0F,
                        .duration_sec = 0.24F,
                        .volume = 0.24F,
                        .waveform = wope::SynthWaveform::Noise,
                    });
                    break;
                case tank_u_3d::SimEventKind::EagleDestroyed: {
                    static constexpr std::array<wope::ToneParams, 3> kBoom = {{
                        {220.0F, 52.0F, 0.26F, 0.28F, wope::SynthWaveform::Noise, 0.0F},
                        {310.0F, 90.0F, 0.18F, 0.22F, wope::SynthWaveform::Square, 0.08F},
                        {160.0F, 42.0F, 0.30F, 0.26F, wope::SynthWaveform::Noise, 0.20F},
                    }};
                    audio_.play_sequence(kBoom);
                    break;
                }
                case tank_u_3d::SimEventKind::PowerUpSpawned: {
                    static constexpr std::array<wope::ToneParams, 2> kSpawn = {{
                        {523.25F, 523.25F, 0.06F, 0.15F, wope::SynthWaveform::Triangle, 0.0F},
                        {783.99F, 783.99F, 0.09F, 0.15F, wope::SynthWaveform::Triangle, 0.07F},
                    }};
                    audio_.play_sequence(kSpawn);
                    break;
                }
                case tank_u_3d::SimEventKind::PowerUpCollected: {
                    static constexpr std::array<wope::ToneParams, 3> kPickup = {{
                        {523.25F, 523.25F, 0.06F, 0.18F, wope::SynthWaveform::Square, 0.0F},
                        {659.25F, 659.25F, 0.06F, 0.18F, wope::SynthWaveform::Square, 0.06F},
                        {1046.5F, 1046.5F, 0.12F, 0.20F, wope::SynthWaveform::Square, 0.12F},
                    }};
                    audio_.play_sequence(kPickup);
                    break;
                }
                case tank_u_3d::SimEventKind::StageStart: {
                    static constexpr std::array<wope::ToneParams, 4> kStart = {{
                        {392.0F, 392.0F, 0.08F, 0.16F, wope::SynthWaveform::Square, 0.0F},
                        {523.25F, 523.25F, 0.08F, 0.16F, wope::SynthWaveform::Square, 0.09F},
                        {659.25F, 659.25F, 0.08F, 0.16F, wope::SynthWaveform::Square, 0.18F},
                        {783.99F, 783.99F, 0.16F, 0.18F, wope::SynthWaveform::Square, 0.27F},
                    }};
                    audio_.play_sequence(kStart);
                    break;
                }
                case tank_u_3d::SimEventKind::StageClear:
                case tank_u_3d::SimEventKind::Victory: {
                    static constexpr std::array<wope::ToneParams, 4> kWin = {{
                        {523.25F, 523.25F, 0.09F, 0.18F, wope::SynthWaveform::Square, 0.0F},
                        {659.25F, 659.25F, 0.09F, 0.18F, wope::SynthWaveform::Square, 0.10F},
                        {783.99F, 783.99F, 0.09F, 0.18F, wope::SynthWaveform::Square, 0.20F},
                        {1046.5F, 1046.5F, 0.24F, 0.20F, wope::SynthWaveform::Square, 0.30F},
                    }};
                    audio_.play_sequence(kWin);
                    break;
                }
                case tank_u_3d::SimEventKind::GameOver: {
                    static constexpr std::array<wope::ToneParams, 3> kOver = {{
                        {392.0F, 392.0F, 0.14F, 0.18F, wope::SynthWaveform::Square, 0.0F},
                        {329.63F, 329.63F, 0.14F, 0.18F, wope::SynthWaveform::Square, 0.16F},
                        {261.63F, 196.0F, 0.32F, 0.20F, wope::SynthWaveform::Square, 0.32F},
                    }};
                    audio_.play_sequence(kOver);
                    break;
                }
                case tank_u_3d::SimEventKind::PropHit:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 280.0F,
                        .freq_end_hz = 130.0F,
                        .duration_sec = 0.06F,
                        .volume = 0.14F,
                        .waveform = wope::SynthWaveform::Noise,
                    });
                    break;
                case tank_u_3d::SimEventKind::PropDestroyed:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 210.0F,
                        .freq_end_hz = 62.0F,
                        .duration_sec = 0.15F,
                        .volume = 0.20F,
                        .waveform = wope::SynthWaveform::Noise,
                    });
                    break;
                case tank_u_3d::SimEventKind::BarrelExplosion: {
                    static constexpr std::array<wope::ToneParams, 2> kBarrel = {{
                        {190.0F, 44.0F, 0.24F, 0.26F, wope::SynthWaveform::Noise, 0.0F},
                        {130.0F, 38.0F, 0.22F, 0.22F, wope::SynthWaveform::Triangle, 0.05F},
                    }};
                    audio_.play_sequence(kBarrel);
                    break;
                }
                case tank_u_3d::SimEventKind::GiantFootstep:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 96.0F,
                        .freq_end_hz = 38.0F,
                        .duration_sec = 0.11F,
                        .volume = 0.18F,
                        .waveform = wope::SynthWaveform::Triangle,
                    });
                    break;
                case tank_u_3d::SimEventKind::GiantHit:
                    audio_.play_tone(wope::ToneParams{
                        .freq_start_hz = 520.0F,
                        .freq_end_hz = 180.0F,
                        .duration_sec = 0.09F,
                        .volume = 0.19F,
                        .waveform = wope::SynthWaveform::Square,
                    });
                    break;
                case tank_u_3d::SimEventKind::GiantStomp: {
                    static constexpr std::array<wope::ToneParams, 2> kStomp = {{
                        {140.0F, 34.0F, 0.26F, 0.28F, wope::SynthWaveform::Noise, 0.0F},
                        {92.0F, 28.0F, 0.22F, 0.26F, wope::SynthWaveform::Triangle, 0.04F},
                    }};
                    audio_.play_sequence(kStomp);
                    break;
                }
                case tank_u_3d::SimEventKind::GiantDestroyed: {
                    static constexpr std::array<wope::ToneParams, 4> kTitanFall = {{
                        {220.0F, 48.0F, 0.28F, 0.28F, wope::SynthWaveform::Noise, 0.0F},
                        {160.0F, 40.0F, 0.28F, 0.26F, wope::SynthWaveform::Noise, 0.18F},
                        {130.0F, 32.0F, 0.34F, 0.28F, wope::SynthWaveform::Noise, 0.36F},
                        {98.0F, 28.0F, 0.40F, 0.26F, wope::SynthWaveform::Triangle, 0.50F},
                    }};
                    audio_.play_sequence(kTitanFall);
                    break;
                }
            }
        }
    }

    void load_single_player_stage(wope::u32 stage_index, bool reset_score_and_lives) {
        renderer3d_.clear_fx();
        if (reset_score_and_lives) {
            sp_tick_ = 0U;
            tu_sim_.reset_match(
                tank_u_3d::TankU3DSimConfig{
                    .stage_index = stage_index % tank_u_3d::kStageCount,
                    .match_seed = 0ULL,
                    .is_multiplayer = false,
                    .human_count = 1U,
                    .local_player_slot = 0U,
                    .start_phase = tank_u_3d::GamePhase::StageIntro,
                },
                state_entity_);
        } else {
            tu_sim_.advance_to_stage(stage_index, false);
        }
        process_sim_events();
    }

    void enter_lobby(wope::u32 stage_index) {
        sp_tick_ = 0U;
        renderer3d_.clear_fx();
        tu_sim_.reset_match(
            tank_u_3d::TankU3DSimConfig{
                .stage_index = stage_index % tank_u_3d::kStageCount,
                .match_seed = 0ULL,
                .is_multiplayer = true,
                .human_count = 1U,
                .local_player_slot = online_.local_slot(),
                .start_phase = tank_u_3d::GamePhase::MultiplayerLobby,
            },
            state_entity_);
    }

    void set_banner(std::string_view text, wope::f32 duration, wope::Color color) {
        auto& reg = scene_.world().registry();
        auto& state = reg.get<tank_u_3d::TankU3DStateComponent>(state_entity_);
        state.banner.show(text, duration, color);
    }

    void render_hud(const entt::registry& reg, const tank_u_3d::TankU3DStateComponent& state) {
        constexpr wope::f32 kVpX = static_cast<wope::f32>(tank_u_3d::kViewportX);
        constexpr wope::f32 kVpY = static_cast<wope::f32>(tank_u_3d::kViewportY);
        constexpr wope::f32 kVpW = static_cast<wope::f32>(tank_u_3d::kViewportWidth);
        constexpr wope::f32 kVpH = static_cast<wope::f32>(tank_u_3d::kViewportHeight);
        constexpr wope::f32 kVpCx = kVpX + kVpW * 0.5F;
        constexpr wope::f32 kSbX = kVpX + kVpW + 8.0F;
        constexpr wope::f32 kSbW =
            static_cast<wope::f32>(tank_u_3d::kScreenWidth) - kSbX - kVpX;
        constexpr wope::f32 kSbCx = kSbX + kSbW * 0.5F;
        constexpr wope::f32 kHeaderY = 6.0F;
        constexpr wope::f32 kBottomY = kVpY + kVpH + 10.0F;

        // --- Top header bar (y = 0..19) ---
        const wope::u32 hud_player_count =
            (state.phase == tank_u_3d::GamePhase::MultiplayerLobby && online_.session() != nullptr)
                ? std::max(1U, online_.session()->occupied_count())
                : state.active_player_count;
        char score_buf[32]{};
        std::snprintf(score_buf, sizeof(score_buf), "%uP %06u", hud_player_count, state.score);
        wope::draw_pixel_text(renderer(), {kVpX, kHeaderY}, score_buf, tank_u_3d::kColWhite, 1);

        char title_buf[48]{};
        std::snprintf(title_buf, sizeof(title_buf), "STAGE %u: %s", state.stage_index + 1U,
                      tu_sim_.stage_name());
        wope::ui::draw_centered_text(renderer(), kVpCx, kHeaderY, title_buf,
                                     tank_u_3d::kColGoldLight, 1);

        if (state.is_multiplayer) {
            const bool in_lobby_phase = (state.phase == tank_u_3d::GamePhase::MultiplayerLobby);
            const bool lobby_ready =
                online_.session() != nullptr &&
                online_.session()->state() == wope::net::SessionState::Lobby;
            if (!in_lobby_phase || lobby_ready) {
                const wope::u32 shown_slot =
                    in_lobby_phase ? online_.local_slot() : state.local_player_index;
                char you_buf[16]{};
                std::snprintf(you_buf, sizeof(you_buf), "YOU:P%u", shown_slot + 1U);
                wope::draw_pixel_text(renderer(), {kVpX + kVpW - 50.0F, kHeaderY}, you_buf,
                                      tank_u_3d::player_accent_color(shown_slot), 1);
            }
        }
        if (state.freeze_timer > 0.0F) {
            wope::ui::draw_centered_text(renderer(), kSbCx, kHeaderY, "FREEZE!",
                                         tank_u_3d::kColCyan, 1);
        } else if (state.shovel_timer > 0.0F) {
            wope::ui::draw_centered_text(renderer(), kSbCx, kHeaderY, "STEEL HQ",
                                         tank_u_3d::kColGold, 1);
        } else {
            wope::ui::draw_centered_text(renderer(), kSbCx, kHeaderY, "TANK U 3D",
                                         tank_u_3d::kColOrange, 1);
        }

        // --- Right sidebar (x = 530..630, y = 20..452) ---
        wope::ui::draw_panel(renderer(), {kSbX, kVpY, kSbW, kVpH},
                             wope::Color{20U, 24U, 32U, 255U}, tank_u_3d::kColFrameBorder);

        // Enemy queue panel.
        wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 10.0F, "ENEMIES",
                                     tank_u_3d::kColOrange, 1);
        const wope::u32 remaining = state.enemies_remaining_to_spawn;
        for (wope::u32 i = 0U; i < remaining && i < 20U; ++i) {
            const wope::u32 col = i % 4U;
            const wope::u32 row = i / 4U;
            renderer().draw_texture(
                hud_icons_tex_, wope::RectF{0.0F, 0.0F, 8.0F, 8.0F},
                wope::RectF{kSbCx - 28.0F + static_cast<wope::f32>(col * 16U),
                            kVpY + 26.0F + static_cast<wope::f32>(row * 14U), 8.0F, 8.0F});
        }
        char alive_buf[20]{};
        std::snprintf(alive_buf, sizeof(alive_buf), "ACTIVE:%u", state.enemies_alive);
        wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 102.0F, alive_buf,
                                     tank_u_3d::kColSilver, 1);

        // Divider line.
        renderer().draw_rect_filled({kSbX + 8.0F, kVpY + 118.0F, kSbW - 16.0F, 1.0F},
                                    tank_u_3d::kColFrameBorder);

        // Player lives & tier status.
        if (state.phase != tank_u_3d::GamePhase::MultiplayerLobby) {
            if (state.active_player_count <= 1U) {
                wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 130.0F, "PLAYER 1",
                                             tank_u_3d::kColGold, 1);
                renderer().draw_texture(hud_icons_tex_, wope::RectF{8.0F, 0.0F, 8.0F, 8.0F},
                                        wope::RectF{kSbCx - 18.0F, kVpY + 148.0F, 8.0F, 8.0F});
                char lives_buf[16]{};
                std::snprintf(lives_buf, sizeof(lives_buf), "x%d", std::max(0, state.lives));
                wope::draw_pixel_text(renderer(), {kSbCx - 2.0F, kVpY + 149.0F}, lives_buf,
                                      tank_u_3d::kColWhite, 1);

                // Show local player's cannon upgrade tier.
                wope::u32 p_tier = 0U;
                const entt::entity pe = state.player_entities[0];
                if (pe != entt::null && reg.valid(pe) &&
                    reg.all_of<tank_u_3d::TankComponent>(pe)) {
                    p_tier = reg.get<tank_u_3d::TankComponent>(pe).power_tier;
                }
                char tier_buf[16]{};
                std::snprintf(tier_buf, sizeof(tier_buf), "TIER %u/3", p_tier);
                wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 170.0F, tier_buf,
                                             p_tier >= 3U ? tank_u_3d::kColCyan
                                                          : tank_u_3d::kColGoldLight,
                                             1);
            } else {
                wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 128.0F, "SQUAD",
                                             tank_u_3d::kColGold, 1);
                wope::u32 row = 0U;
                for (wope::u32 p = 0U; p < tank_u_3d::kMaxPlayers; ++p) {
                    if (!state.player_joined[p]) {
                        continue;
                    }
                    const wope::f32 ry = kVpY + 146.0F + static_cast<wope::f32>(row) * 17.0F;
                    const bool is_you = state.is_multiplayer && (p == state.local_player_index);
                    const wope::Color accent = tank_u_3d::player_accent_color(p);
                    if (is_you) {
                        renderer().draw_rect_filled({kSbX + 6.0F, ry - 2.0F, kSbW - 12.0F, 12.0F},
                                                    wope::Color{24U, 42U, 58U, 255U});
                    }
                    renderer().draw_rect_filled({kSbX + 10.0F, ry, 3.0F, 7.0F}, accent);
                    char p_buf[8]{};
                    std::snprintf(p_buf, sizeof(p_buf), "P%u", p + 1U);
                    wope::draw_pixel_text(renderer(), {kSbX + 18.0F, ry}, p_buf, accent, 1);
                    if (state.player_autopilot[p]) {
                        wope::draw_pixel_text(renderer(), {kSbX + 62.0F, ry}, "AI",
                                              tank_u_3d::kColRed, 1);
                    } else {
                        char lv_buf[8]{};
                        std::snprintf(lv_buf, sizeof(lv_buf), "x%d",
                                      std::max(0, state.player_lives[p]));
                        wope::draw_pixel_text(
                            renderer(), {kSbX + 62.0F, ry}, lv_buf,
                            state.player_lives[p] > 0 ? tank_u_3d::kColWhite : tank_u_3d::kColRed,
                            1);
                    }
                    ++row;
                }
            }
        }

        // Divider line.
        renderer().draw_rect_filled({kSbX + 8.0F, kVpY + 220.0F, kSbW - 16.0F, 1.0F},
                                    tank_u_3d::kColFrameBorder);

        // Stage flag + number.
        wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 232.0F, "STAGE",
                                     tank_u_3d::kColSilver, 1);
        renderer().draw_texture(hud_icons_tex_, wope::RectF{16.0F, 0.0F, 8.0F, 8.0F},
                                wope::RectF{kSbCx - 18.0F, kVpY + 248.0F, 8.0F, 8.0F});
        char stage_buf[16]{};
        std::snprintf(stage_buf, sizeof(stage_buf), "%u/%u", state.stage_index + 1U,
                      tank_u_3d::kStageCount);
        wope::draw_pixel_text(renderer(), {kSbCx - 4.0F, kVpY + 249.0F}, stage_buf,
                              tank_u_3d::kColWhite, 1);

        // 3D Camera preset indicator.
        renderer().draw_rect_filled({kSbX + 8.0F, kVpY + 270.0F, kSbW - 16.0F, 1.0F},
                                    tank_u_3d::kColFrameBorder);
        wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 282.0F, "CAM [C]",
                                     tank_u_3d::kColCyan, 1);
        wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 298.0F,
                                     tank_u_3d::camera_preset_name(renderer3d_.camera_preset()),
                                     tank_u_3d::kColWhite, 1);

        // Audio status.
        wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 324.0F, "SFX [M]",
                                     tank_u_3d::kColSilver, 1);
        wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 340.0F,
                                     audio_.is_muted() ? "MUTED" : "ON",
                                     audio_.is_muted() ? tank_u_3d::kColRed : tank_u_3d::kColGreen,
                                     1);

        // Co-op drop-in / stage hint.
        if (!state.is_multiplayer) {
            wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 392.0F, "1-4:MAP",
                                         tank_u_3d::kColSilverDark, 1);
            wope::ui::draw_centered_text(renderer(), kSbCx, kVpY + 408.0F, "X:+COOP",
                                         tank_u_3d::kColSilverDark, 1);
        }

        // --- Bottom strip (y = 453..479) ---
        if (state.is_multiplayer && online_.is_in_game()) {
            const auto* rb = online_.rollback();
            if (rb != nullptr) {
                const auto& stats = rb->stats();
                wope::ui::draw_net_telemetry_badge(
                    renderer(), {kVpX, kBottomY - 2.0F}, online_.max_peer_rtt_ms(),
                    stats.rollback_count, stats.desync_count, tank_u_3d::kColCyan,
                    tank_u_3d::kColRed, tank_u_3d::kColBlack);
            }
        } else {
            wope::draw_pixel_text(
                renderer(), {kVpX, kBottomY},
                "WASD/ARROWS:DRIVE  SPACE/Z:FIRE  C:CAMERA  1-4:STAGE  P:PAUSE  R:RESET  B:DBG",
                tank_u_3d::kColSilverDark, 1);
        }

        // Giant Enemy Boss HP bar & proximity "COLOSSUS NEAR!" pulse over top of 3D viewport.
        if (state.giant.active && (state.giant.alive || state.giant.dying) &&
            state.phase == tank_u_3d::GamePhase::Playing) {
            constexpr wope::f32 kBarW = 248.0F;
            constexpr wope::f32 kBarH = 16.0F;
            constexpr wope::f32 kBarX = kVpCx - kBarW * 0.5F;
            constexpr wope::f32 kBarY = kVpY + 8.0F;
            wope::ui::draw_panel(renderer(), {kBarX, kBarY, kBarW, kBarH},
                                 wope::Color{18U, 12U, 16U, 255U}, tank_u_3d::kColRed);
            wope::draw_pixel_text(renderer(), {kBarX + 6.0F, kBarY + 5.0F}, "COLOSSUS",
                                  tank_u_3d::kColGoldLight, 1);

            const wope::f32 fill_x = kBarX + 62.0F;
            const wope::f32 fill_y = kBarY + 4.0F;
            const wope::f32 fill_max_w = 140.0F;
            const wope::f32 fill_h = 8.0F;
            renderer().draw_rect_filled({fill_x, fill_y, fill_max_w, fill_h},
                                        wope::Color{44U, 18U, 22U, 255U});
            const wope::f32 ratio =
                state.giant.max_hp > 0
                    ? std::clamp(static_cast<wope::f32>(state.giant.hp) /
                                     static_cast<wope::f32>(state.giant.max_hp),
                                 0.0F, 1.0F)
                    : 0.0F;
            const wope::Color hp_col =
                (ratio <= 0.5F) ? tank_u_3d::kColOrange : tank_u_3d::kColRed;
            if (ratio > 0.0F) {
                renderer().draw_rect_filled({fill_x, fill_y, std::round(fill_max_w * ratio), fill_h},
                                            hp_col);
            }
            renderer().draw_rect_outline({fill_x, fill_y, fill_max_w, fill_h},
                                         tank_u_3d::kColSilverDark);
            char hp_buf[16]{};
            std::snprintf(hp_buf, sizeof(hp_buf), "%2d/%2d", std::max(0, state.giant.hp),
                          state.giant.max_hp);
            wope::draw_pixel_text(renderer(), {fill_x + fill_max_w + 6.0F, kBarY + 5.0F}, hp_buf,
                                  tank_u_3d::kColWhite, 1);

            if (state.giant.alive && renderer3d_.pursuit_danger_01() > 0.35F) {
                const bool flash_on =
                    static_cast<int>(renderer3d_.anim_time() * 8.0F) % 2 == 0;
                const wope::Color warn_border =
                    flash_on ? tank_u_3d::kColRed : tank_u_3d::kColGold;
                const wope::Color warn_text =
                    flash_on ? tank_u_3d::kColWhite : tank_u_3d::kColGoldLight;
                wope::ui::draw_panel(renderer(), {kVpCx - 62.0F, kBarY + 20.0F, 124.0F, 14.0F},
                                     tank_u_3d::kColRedDark, warn_border);
                wope::ui::draw_centered_text(renderer(), kVpCx, kBarY + 24.0F,
                                             "COLOSSUS NEAR!", warn_text, 1);
            }
        }

        // Transient status banner at top of 3D viewport.
        wope::ui::draw_banner(renderer(), state.banner, kVpCx, kVpY + 8.0F, kVpW - 24.0F,
                              tank_u_3d::kColBlack);
    }

    void render_multiplayer_lobby(const tank_u_3d::TankU3DStateComponent& state) {
        constexpr wope::f32 kVpCx = static_cast<wope::f32>(tank_u_3d::kViewportX) +
                                    static_cast<wope::f32>(tank_u_3d::kViewportWidth) * 0.5F;
        constexpr wope::f32 kVpCy = static_cast<wope::f32>(tank_u_3d::kViewportY) +
                                    static_cast<wope::f32>(tank_u_3d::kViewportHeight) * 0.5F;
        char stage_buf[64]{};
        std::snprintf(stage_buf, sizeof(stage_buf), "STAGE %u: %s", state.stage_index + 1U,
                      tu_sim_.stage_name());
        const std::array<wope::Color, tank_u_3d::kMaxPlayers> accents = {{
            tank_u_3d::player_accent_color(0U),
            tank_u_3d::player_accent_color(1U),
            tank_u_3d::player_accent_color(2U),
            tank_u_3d::player_accent_color(3U),
        }};
        wope::ui::draw_multiplayer_lobby(
            renderer(), online_,
            wope::ui::LobbyOverlayConfig{
                .panel_rect = {kVpCx - 150.0F, kVpCy - 116.0F, 300.0F, 232.0F},
                .title = "TANK U 3D - ONLINE CO-OP LOBBY",
                .subtitle = stage_buf,
                .slot_count = tank_u_3d::kMaxPlayers,
                .slot_accent_colors = accents,
                .occupied_label = "PLAYER",
                .empty_label = "OPEN SLOT",
                .host_hint_line1 = "1-4: STAGE   SPACE: READY",
                .host_hint_line2 = "ENTER: START   ESC: LEAVE",
                .guest_hint_line1 = "SPACE: TOGGLE READY",
                .guest_hint_line2 = "ESC: LEAVE ROOM",
                .panel_bg = tank_u_3d::kColBlack,
                .panel_border = tank_u_3d::kColCyan,
                .header_bg = tank_u_3d::kColRedDark,
                .title_color = tank_u_3d::kColWhite,
                .room_color = tank_u_3d::kColGold,
                .subtitle_color = tank_u_3d::kColCyan,
                .row_bg = {18U, 20U, 26U, 255U},
                .row_alt_bg = {18U, 20U, 26U, 255U},
                .row_self_bg = {18U, 38U, 54U, 255U},
                .row_border = tank_u_3d::kColSilverDark,
                .text_color = tank_u_3d::kColWhite,
                .self_text_color = tank_u_3d::kColCyan,
                .muted_text_color = tank_u_3d::kColSilverDark,
                .host_badge_color = tank_u_3d::kColGold,
                .ready_color = tank_u_3d::kColGreen,
                .wait_color = tank_u_3d::kColGold,
                .hint_primary_color = tank_u_3d::kColGoldLight,
                .hint_secondary_color = tank_u_3d::kColGold,
            });
    }

    void render_mp_summary_rows(const tank_u_3d::TankU3DStateComponent& state, wope::f32 cx,
                                wope::f32 start_y) {
        wope::u32 row = 0U;
        for (wope::u32 p = 0U; p < tank_u_3d::kMaxPlayers; ++p) {
            if (!state.player_joined[p]) {
                continue;
            }
            const wope::f32 ry = start_y + static_cast<wope::f32>(row) * 13.0F;
            renderer().draw_rect_filled({cx - 76.0F, ry + 1.0F, 3.0F, 6.0F},
                                        tank_u_3d::player_accent_color(p));
            char buf[40]{};
            std::snprintf(buf, sizeof(buf), "P%u  %2uK  %06u%s", p + 1U, state.player_kills[p],
                          state.player_scores[p], state.player_autopilot[p] ? " AI" : "");
            wope::draw_pixel_text(renderer(), {cx - 68.0F, ry + 1.0F}, buf,
                                  p == state.local_player_index ? tank_u_3d::kColCyan
                                                                : tank_u_3d::kColWhite,
                                  1);
            ++row;
        }
    }

    void render_phase_overlay(const tank_u_3d::TankU3DStateComponent& state) {
        constexpr wope::f32 cx = static_cast<wope::f32>(tank_u_3d::kViewportX) +
                                 static_cast<wope::f32>(tank_u_3d::kViewportWidth) * 0.5F;
        constexpr wope::f32 cy = static_cast<wope::f32>(tank_u_3d::kViewportY) +
                                 static_cast<wope::f32>(tank_u_3d::kViewportHeight) * 0.5F;
        if (state.phase == tank_u_3d::GamePhase::MultiplayerLobby) {
            render_multiplayer_lobby(state);
        } else if (state.phase == tank_u_3d::GamePhase::StageIntro) {
            wope::ui::draw_panel(renderer(), {cx - 104.0F, cy - 32.0F, 208.0F, 64.0F},
                                 tank_u_3d::kColBlack, tank_u_3d::kColGold);
            char buf[24]{};
            std::snprintf(buf, sizeof(buf), "STAGE %u", state.stage_index + 1U);
            wope::ui::draw_centered_text(renderer(), cx, cy - 20.0F, buf, tank_u_3d::kColWhite, 2);
            wope::ui::draw_centered_text(renderer(), cx, cy + 6.0F, tu_sim_.stage_name(),
                                         tank_u_3d::kColGoldLight, 1);
        } else if (state.phase == tank_u_3d::GamePhase::Paused) {
            wope::ui::draw_panel(renderer(), {cx - 76.0F, cy - 24.0F, 152.0F, 48.0F},
                                 tank_u_3d::kColBlack, tank_u_3d::kColWhite);
            wope::ui::draw_centered_text(renderer(), cx, cy - 14.0F, "PAUSED", tank_u_3d::kColRed,
                                         2);
            wope::ui::draw_centered_text(renderer(), cx, cy + 8.0F, "P/ENTER: RESUME",
                                         tank_u_3d::kColSilver, 1);
        } else if (state.phase == tank_u_3d::GamePhase::StageClear) {
            wope::ui::draw_panel(renderer(), {cx - 100.0F, cy - 30.0F, 200.0F, 60.0F},
                                 tank_u_3d::kColBlack, tank_u_3d::kColGold);
            wope::ui::draw_centered_text(renderer(), cx, cy - 20.0F, "STAGE CLEAR!",
                                         tank_u_3d::kColGoldLight, 2);
            char kills_buf[24]{};
            std::snprintf(kills_buf, sizeof(kills_buf), "KILLS: %u", state.stage_kills);
            wope::ui::draw_centered_text(renderer(), cx, cy + 6.0F, kills_buf, tank_u_3d::kColWhite,
                                         1);
        } else if (state.phase == tank_u_3d::GamePhase::GameOver) {
            if (state.is_multiplayer) {
                const wope::f32 y = std::max(cy - 76.0F, state.game_over_y - 44.0F);
                const wope::f32 rows_h = static_cast<wope::f32>(state.active_player_count) * 13.0F;
                const wope::f32 panel_h = 68.0F + rows_h;
                wope::ui::draw_panel(renderer(), {cx - 104.0F, y, 208.0F, panel_h},
                                     tank_u_3d::kColBlack, tank_u_3d::kColRed);
                wope::ui::draw_centered_text(renderer(), cx, y + 10.0F, "GAME OVER",
                                             tank_u_3d::kColRed, 2);
                char score_buf[32]{};
                std::snprintf(score_buf, sizeof(score_buf), "TEAM %06u", state.score);
                wope::ui::draw_centered_text(renderer(), cx, y + 32.0F, score_buf,
                                             tank_u_3d::kColGoldLight, 1);
                render_mp_summary_rows(state, cx, y + 46.0F);
                const char* prompt =
                    online_.is_host() ? "ENTER:LOBBY  R:LEAVE" : "R/ESC: LEAVE ROOM";
                wope::ui::draw_centered_text(renderer(), cx, y + panel_h - 14.0F, prompt,
                                             tank_u_3d::kColGold, 1);
            } else {
                const wope::f32 y = state.game_over_y;
                wope::ui::draw_panel(renderer(), {cx - 94.0F, y - 8.0F, 188.0F, 54.0F},
                                     tank_u_3d::kColBlack, tank_u_3d::kColRed);
                wope::ui::draw_centered_text(renderer(), cx, y, "GAME OVER", tank_u_3d::kColRed, 2);
                wope::ui::draw_centered_text(renderer(), cx, y + 24.0F, "ENTER: RETRY",
                                             tank_u_3d::kColWhite, 1);
            }
        } else if (state.phase == tank_u_3d::GamePhase::Victory) {
            if (state.is_multiplayer) {
                const wope::f32 rows_h = static_cast<wope::f32>(state.active_player_count) * 13.0F;
                const wope::f32 panel_h = 70.0F + rows_h;
                const wope::f32 y = std::round(cy - panel_h * 0.5F);
                wope::ui::draw_panel(renderer(), {cx - 104.0F, y, 208.0F, panel_h},
                                     tank_u_3d::kColBlack, tank_u_3d::kColGold);
                wope::ui::draw_centered_text(renderer(), cx, y + 10.0F, "VICTORY!",
                                             tank_u_3d::kColGoldLight, 2);
                char score_buf[32]{};
                std::snprintf(score_buf, sizeof(score_buf), "TEAM %06u", state.score);
                wope::ui::draw_centered_text(renderer(), cx, y + 32.0F, score_buf,
                                             tank_u_3d::kColWhite, 1);
                render_mp_summary_rows(state, cx, y + 46.0F);
                const char* prompt =
                    online_.is_host() ? "ENTER:LOBBY  R:LEAVE" : "R/ESC: LEAVE ROOM";
                wope::ui::draw_centered_text(renderer(), cx, y + panel_h - 14.0F, prompt,
                                             tank_u_3d::kColCyan, 1);
            } else {
                wope::ui::draw_panel(renderer(), {cx - 104.0F, cy - 36.0F, 208.0F, 72.0F},
                                     tank_u_3d::kColBlack, tank_u_3d::kColGold);
                wope::ui::draw_centered_text(renderer(), cx, cy - 26.0F, "VICTORY!",
                                             tank_u_3d::kColGoldLight, 2);
                char score_buf[24]{};
                std::snprintf(score_buf, sizeof(score_buf), "SCORE %06u", state.score);
                wope::ui::draw_centered_text(renderer(), cx, cy, score_buf, tank_u_3d::kColWhite,
                                             1);
                wope::ui::draw_centered_text(renderer(), cx, cy + 14.0F, "ENTER: PLAY AGAIN",
                                             tank_u_3d::kColCyan, 1);
            }
        }
    }

    wope::Scene scene_{"Tank U 3D"};
    wope::ecs::Entity state_entity_{entt::null};

    tank_u_3d::TankU3DRenderer renderer3d_{};
    wope::AudioDevice audio_{};

    wope::Viewport3D viewport3d_{};
    wope::TextureHandle screen_canvas_{};
    wope::TextureHandle hud_icons_tex_{};

    wope::net::WebTransport web_transport_{1U};
    tank_u_3d::TankU3DSimulation tu_sim_;
    wope::net::OnlineController online_;
    wope::u32 sp_tick_{0U};
    wope::u32 match_nonce_{0U};
    wope::f32 mp_end_input_delay_{0.6F};
};

int main() {
    TankU3DApp app{};
    return app.run();
}
