#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include "f1_3d_renderer.hpp"
#include "f1_3d_types.hpp"
#include "f1_components.hpp"
#include "f1_simulation.hpp"
#include "f1_systems.hpp"
#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/wope.hpp"

namespace {

using f1_racer_3d::kBgDark;
using f1_racer_3d::kBronze;
using f1_racer_3d::kCyan;
using f1_racer_3d::kF1Red;
using f1_racer_3d::kGold;
using f1_racer_3d::kGreen;
using f1_racer_3d::kHudHeight;
using f1_racer_3d::kPanelAlt;
using f1_racer_3d::kPanelBg;
using f1_racer_3d::kPanelBorder;
using f1_racer_3d::kPurple;
using f1_racer_3d::kScreenHeight;
using f1_racer_3d::kScreenWidth;
using f1_racer_3d::kSilver;
using f1_racer_3d::kTextMuted;
using f1_racer_3d::kTextWhite;
using f1_racer_3d::kViewportHeight;
using f1_racer_3d::kViewportWidth;
using f1_racer_3d::kWindowScale;
using wope::ui::draw_centered_shadowed_text;
using wope::ui::draw_centered_text;
using wope::ui::draw_panel;

}  // namespace

class F1Racer3DApp final : public wope::Application {
public:
    enum class FramePacingMode : wope::u8 {
        VSync = 0,
        Adaptive = 1,
        Fps120 = 2,
        Fps240 = 3,
        Uncapped = 4,
        Count = 5
    };

    F1Racer3DApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - F1 Racer 3D (WASD Drive, Shift ERS, F Camera, M Map, K Mute, R Retry)",
              .width = kScreenWidth * kWindowScale,
              .height = kScreenHeight * kWindowScale,
              .logical_width = 0U,
              .logical_height = 0U,
              .integer_scale = false,
              .vsync = true,
              .resizable = true,
              .fixed_timestep = 1.0F / 60.0F,
              .target_fps = 0U,
              .adaptive_vsync = false,
              .max_frame_delta = 0.1F,
              .max_fixed_steps_per_frame = 6U,
          }),
          f1_sim_(scene_.world().registry(), events()),
          online_(web_transport_, f1_sim_,
                  wope::net::SessionConfig{
                      .max_players = f1_racer::kCarCount,
                      .input_delay = 2U,
                      .max_rollback_frames = 12U,
                      .checksum_interval = 30U,
                      .heartbeat_interval_s = 0.5F,
                      .disconnect_timeout_s = 8.0F,
                  }) {}

    void cycle_frame_pacing_mode() {
        const auto next = static_cast<FramePacingMode>(
            (static_cast<wope::u32>(frame_pacing_mode_) + 1U) %
            static_cast<wope::u32>(FramePacingMode::Count));
        apply_frame_pacing_mode(next);
        set_banner(std::string("PACING: ") + frame_pacing_label(next), 1.6F, kCyan);
        events().enqueue<f1_racer::SfxEvent>(
            f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
    }

protected:
    void on_init() override {
        renderer3d_.initialize(kViewportWidth, kViewportHeight);
        (void)viewport3d_.initialize(renderer(), kViewportWidth, kViewportHeight,
                                     wope::ScaleMode::PixelArt);
        screen_canvas_ = renderer().create_render_target(kScreenWidth, kScreenHeight,
                                                         wope::ScaleMode::PixelArt);

        weather_rng_ = wope::DeterministicRng{wope::make_runtime_seed(0xF13DAE74ULL)};
        online_.seed_match_rng((static_cast<wope::u64>(weather_rng_.next_u32()) << 32U) |
                               static_cast<wope::u64>(weather_rng_.next_u32()));

        (void)audio_.initialize();
        events().dispatcher().sink<f1_racer::SfxEvent>().connect<&F1Racer3DApp::on_sfx>(this);

        auto& world = scene_.world();
        auto& reg = world.registry();
        state_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(state_entity_, "RaceState3D");
        reg.emplace<f1_racer::RaceStateComponent>(state_entity_);

        online_.set_callbacks(wope::net::OnlineCallbacks{
            .on_enter_lobby = [this](wope::u32 stage_id, wope::u32, bool is_rematch) {
                cup_state_.reset();
                const auto cid = stage_id < static_cast<wope::u32>(f1_racer::CircuitId::Count)
                                     ? static_cast<f1_racer::CircuitId>(stage_id)
                                     : track_.id;
                load_circuit(cid, f1_racer::RacePhase::MultiplayerLobby);
                if (is_rematch) {
                    set_banner("RETURNED TO LOBBY", 2.0F, kCyan);
                }
            },
            .on_stage_changed = [this](wope::u32 stage_id, wope::u32) {
                if (stage_id < static_cast<wope::u32>(f1_racer::CircuitId::Count)) {
                    const auto cid = static_cast<f1_racer::CircuitId>(stage_id);
                    if (cid != track_.id) {
                        load_circuit(cid, f1_racer::RacePhase::MultiplayerLobby);
                    }
                }
            },
            .on_start_match = [this](const wope::net::OnlineMatchInfo& match) {
                const auto cid = match.stage_id < static_cast<wope::u32>(f1_racer::CircuitId::Count)
                                     ? static_cast<f1_racer::CircuitId>(match.stage_id)
                                     : f1_racer::decode_match_circuit(match.match_seed);
                const auto weather = f1_racer::decode_match_weather(match.match_seed);
                sp_tick_ = 0U;
                spawn_track_and_cars(cid, weather, f1_racer::RacePhase::GridCountdown, true,
                                     match.rollback_config.player_count,
                                     match.rollback_config.local_player_index, match.match_seed);
                wope::Log::write(wope::LogLevel::Info, "F1Racer3DNet",
                                 "STARTED MP ROLLBACK RACE P" +
                                     std::to_string(match.rollback_config.local_player_index + 1U) +
                                     "/" + std::to_string(match.rollback_config.player_count));
            },
            .on_leave_room = [this](bool disconnected, wope::net::JoinRejectReason) {
                load_circuit(track_.id, f1_racer::RacePhase::CircuitSelect);
                if (disconnected) {
                    set_banner("DISCONNECTED FROM ROOM", 3.0F, kF1Red);
                }
            },
            .on_peer_disconnected = [this](wope::u32 slot) {
                set_banner("P" + std::to_string(slot + 1U) + " DROPPED - AI ACTIVE", 3.0F, kGold);
            },
        });

        load_circuit(f1_racer::CircuitId::Monza, f1_racer::RacePhase::CircuitSelect);
        scene_.on_load();
    }

    void on_pre_fixed_update() override {
        auto& reg = scene_.world().registry();
        const auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
        if (is_sim_stepping_phase(state)) {
            renderer3d_.capture_previous_state(reg);
        }
    }

    void on_fixed_update(wope::f32 fixed_dt) override {
        auto& reg = scene_.world().registry();
        auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);

        if (online_.is_in_game() && state.is_multiplayer) {
            if (state.phase == f1_racer::RacePhase::GridCountdown ||
                state.phase == f1_racer::RacePhase::Racing ||
                state.phase == f1_racer::RacePhase::CheckeredFlag ||
                state.phase == f1_racer::RacePhase::Results) {
                const wope::u64 rb_before =
                    (online_.rollback() != nullptr) ? online_.rollback()->stats().rollback_count
                                                    : 0ULL;
                const wope::PlayerInputFrame local_frame =
                    f1_racer::sample_local_f1_input(input());
                const bool stepped = online_.fixed_step(local_frame, fixed_dt);
                const wope::u64 rb_after =
                    (online_.rollback() != nullptr) ? online_.rollback()->stats().rollback_count
                                                    : 0ULL;
                if (rb_after > rb_before) {
                    renderer3d_.capture_previous_state(reg);
                }
                if (stepped) {
                    if (state.phase != f1_racer::RacePhase::Results) {
                        f1_sim_.decay_visual_timers(fixed_dt);
                    }
                    renderer3d_.fixed_update(fixed_dt, reg, track_, state, player_entity_);
                }
            }
            return;
        }

        if (state.phase == f1_racer::RacePhase::GridCountdown ||
            state.phase == f1_racer::RacePhase::Racing ||
            state.phase == f1_racer::RacePhase::CheckeredFlag) {
            const wope::PlayerInputFrame local_frame = f1_racer::sample_local_f1_input(input());
            f1_sim_.advance_tick(sp_tick_++,
                                 std::span<const wope::PlayerInputFrame>(&local_frame, 1U));
            f1_sim_.decay_visual_timers(fixed_dt);
            renderer3d_.fixed_update(fixed_dt, reg, track_, state, player_entity_);
        }
    }

    void on_update(wope::f32 dt) override {
        update_fps_counter();

        if (flash_timer_ > 0.0F) {
            flash_timer_ = std::max(0.0F, flash_timer_ - dt);
        }
        if (lightning_flash_timer_ > 0.0F) {
            lightning_flash_timer_ = std::max(0.0F, lightning_flash_timer_ - dt);
        }
        renderer3d_.set_lightning_flash(lightning_flash_timer_ / 0.14F);

        auto& reg = scene_.world().registry();
        {
            const auto& pre_state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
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

        auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
        sync_weather_ambience(state);

        // Global controls: minimap (M), mute (K), debug wireframes (B/F1), framepacing (F7), 3D camera preset (F) & zoom.
        if (input().is_key_pressed(wope::KeyCode::F7)) {
            cycle_frame_pacing_mode();
        }
        if (input().is_key_pressed(wope::KeyCode::M)) {
            state.show_minimap = !state.show_minimap;
        }
        if (input().is_key_pressed(wope::KeyCode::K)) {
            state.muted = !state.muted;
            audio_.set_muted(state.muted);
            set_banner(state.muted ? "AUDIO MUTED" : "AUDIO ON", 1.2F, kGold);
        }
        if (input().is_key_pressed(wope::KeyCode::B) ||
            input().is_key_pressed(wope::KeyCode::F1)) {
            state.show_debug = !state.show_debug;
            set_banner(state.show_debug ? "3D COLLIDERS ON" : "3D COLLIDERS OFF", 1.2F, kCyan);
        }
        if (input().is_key_pressed(wope::KeyCode::F) ||
            input().is_gamepad_pressed(0U, wope::GamepadButton::RightShoulder)) {
            renderer3d_.cycle_camera_preset();
            set_banner(std::string("CAM: ") +
                           f1_racer_3d::camera_preset_name(renderer3d_.camera_preset()),
                       1.4F, kCyan);
            events().enqueue<f1_racer::SfxEvent>(
                f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
        }
        handle_zoom_input();

        const bool confirm_pressed = input().is_key_pressed(wope::KeyCode::Enter) ||
                                     input().is_gamepad_pressed(0U, wope::GamepadButton::Start);
        const bool action_pressed = confirm_pressed ||
                                    input().is_key_pressed(wope::KeyCode::Space) ||
                                    input().is_key_pressed(wope::KeyCode::Z) ||
                                    input().is_gamepad_pressed(0U, wope::GamepadButton::South);

        // Multiplayer lobby input handling.
        if (state.phase == f1_racer::RacePhase::MultiplayerLobby) {
            if (online_.is_in_lobby()) {
                if (online_.is_host()) {
                    const f1_racer::CupId cur_cup = f1_racer::cup_of_circuit(state.circuit_id);
                    const wope::u32 cur_slot = f1_racer::circuit_slot_in_cup(state.circuit_id);
                    if (input().is_key_pressed(wope::KeyCode::Num1)) {
                        online_.select_stage(
                            static_cast<wope::u32>(f1_racer::circuit_for_cup_slot(cur_cup, 0U)));
                    } else if (input().is_key_pressed(wope::KeyCode::Num2)) {
                        online_.select_stage(
                            static_cast<wope::u32>(f1_racer::circuit_for_cup_slot(cur_cup, 1U)));
                    } else if (input().is_key_pressed(wope::KeyCode::Num3)) {
                        online_.select_stage(
                            static_cast<wope::u32>(f1_racer::circuit_for_cup_slot(cur_cup, 2U)));
                    } else if (input().is_key_pressed(wope::KeyCode::Num4)) {
                        online_.select_stage(
                            static_cast<wope::u32>(f1_racer::circuit_for_cup_slot(cur_cup, 3U)));
                    } else if (input().is_key_pressed(wope::KeyCode::Up) ||
                               input().is_key_pressed(wope::KeyCode::W) ||
                               input().is_key_pressed(wope::KeyCode::Q)) {
                        const auto prev_cup = static_cast<f1_racer::CupId>(
                            (static_cast<wope::u32>(cur_cup) + f1_racer::kCupCount - 1U) %
                            f1_racer::kCupCount);
                        online_.select_stage(static_cast<wope::u32>(
                            f1_racer::circuit_for_cup_slot(prev_cup, cur_slot)));
                    } else if (input().is_key_pressed(wope::KeyCode::Down) ||
                               input().is_key_pressed(wope::KeyCode::S) ||
                               input().is_key_pressed(wope::KeyCode::E) ||
                               input().is_key_pressed(wope::KeyCode::Tab)) {
                        const auto next_cup = static_cast<f1_racer::CupId>(
                            (static_cast<wope::u32>(cur_cup) + 1U) % f1_racer::kCupCount);
                        online_.select_stage(static_cast<wope::u32>(
                            f1_racer::circuit_for_cup_slot(next_cup, cur_slot)));
                    } else if (input().is_key_pressed(wope::KeyCode::Left) ||
                               input().is_key_pressed(wope::KeyCode::A)) {
                        const wope::u32 next_id =
                            (static_cast<wope::u32>(state.circuit_id) +
                             static_cast<wope::u32>(f1_racer::CircuitId::Count) - 1U) %
                            static_cast<wope::u32>(f1_racer::CircuitId::Count);
                        online_.select_stage(next_id);
                    } else if (input().is_key_pressed(wope::KeyCode::Right) ||
                               input().is_key_pressed(wope::KeyCode::D)) {
                        const wope::u32 next_id =
                            (static_cast<wope::u32>(state.circuit_id) + 1U) %
                            static_cast<wope::u32>(f1_racer::CircuitId::Count);
                        online_.select_stage(next_id);
                    }
                    if (confirm_pressed) {
                        const wope::u64 rng_bits =
                            (static_cast<wope::u64>(weather_rng_.next_u32()) << 8U) ^
                            0xF13D0000ULL;
                        const wope::u64 seed =
                            f1_racer::encode_match_seed(state.circuit_id, rng_bits);
                        (void)online_.start_match(seed);
                    }
                }
                if (input().is_key_pressed(wope::KeyCode::Space) ||
                    input().is_key_pressed(wope::KeyCode::Z)) {
                    online_.toggle_local_ready();
                    events().enqueue<f1_racer::SfxEvent>(
                        f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                }
            }
            renderer3d_.update_visuals(dt, reg, track_, state, player_entity_);
            return;
        }

        // Auto-record Cup Championship points upon entering Results.
        if (!state.is_multiplayer && state.phase == f1_racer::RacePhase::Results &&
            cup_state_.active && !cup_state_.race_recorded) {
            record_current_cup_race(reg, state);
        }

        // Quick 1-4 circuit keys within active cup.
        if (!state.is_multiplayer &&
            (state.phase == f1_racer::RacePhase::CircuitSelect || !cup_state_.active)) {
            const f1_racer::CupId active_cup = f1_racer::cup_of_circuit(state.circuit_id);
            const std::array<wope::KeyCode, 4> num_keys = {
                wope::KeyCode::Num1, wope::KeyCode::Num2, wope::KeyCode::Num3, wope::KeyCode::Num4};
            for (wope::u32 slot = 0U; slot < f1_racer::kTracksPerCup; ++slot) {
                if (input().is_key_pressed(num_keys[slot])) {
                    const f1_racer::CircuitId target =
                        f1_racer::circuit_for_cup_slot(active_cup, slot);
                    load_circuit(target, state.phase == f1_racer::RacePhase::CircuitSelect
                                             ? f1_racer::RacePhase::CircuitSelect
                                             : f1_racer::RacePhase::GridCountdown);
                    events().enqueue<f1_racer::SfxEvent>(
                        f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                    renderer3d_.update_visuals(dt, reg, track_,
                                       reg.get<f1_racer::RaceStateComponent>(state_entity_),
                                       player_entity_);
                    return;
                }
            }
        }

        if (state.phase == f1_racer::RacePhase::CircuitSelect) {
            const f1_racer::CupId cur_cup = f1_racer::cup_of_circuit(state.circuit_id);
            const wope::u32 cur_slot = f1_racer::circuit_slot_in_cup(state.circuit_id);
            if (input().is_key_pressed(wope::KeyCode::Up) ||
                input().is_key_pressed(wope::KeyCode::W) ||
                input().is_key_pressed(wope::KeyCode::Q)) {
                const auto prev_cup = static_cast<f1_racer::CupId>(
                    (static_cast<wope::u32>(cur_cup) + f1_racer::kCupCount - 1U) %
                    f1_racer::kCupCount);
                load_circuit(
                    f1_racer::circuit_for_cup_slot(prev_cup, cup_mode_selected_ ? 0U : cur_slot),
                    f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (input().is_key_pressed(wope::KeyCode::Down) ||
                       input().is_key_pressed(wope::KeyCode::S) ||
                       input().is_key_pressed(wope::KeyCode::E) ||
                       input().is_key_pressed(wope::KeyCode::Tab)) {
                const auto next_cup = static_cast<f1_racer::CupId>(
                    (static_cast<wope::u32>(cur_cup) + 1U) % f1_racer::kCupCount);
                load_circuit(
                    f1_racer::circuit_for_cup_slot(next_cup, cup_mode_selected_ ? 0U : cur_slot),
                    f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (input().is_key_pressed(wope::KeyCode::Left) ||
                       input().is_key_pressed(wope::KeyCode::A)) {
                const wope::u32 next_id =
                    (static_cast<wope::u32>(state.circuit_id) +
                     static_cast<wope::u32>(f1_racer::CircuitId::Count) - 1U) %
                    static_cast<wope::u32>(f1_racer::CircuitId::Count);
                load_circuit(static_cast<f1_racer::CircuitId>(next_id),
                             f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (input().is_key_pressed(wope::KeyCode::Right) ||
                       input().is_key_pressed(wope::KeyCode::D)) {
                const wope::u32 next_id =
                    (static_cast<wope::u32>(state.circuit_id) + 1U) %
                    static_cast<wope::u32>(f1_racer::CircuitId::Count);
                load_circuit(static_cast<f1_racer::CircuitId>(next_id),
                             f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (input().is_key_pressed(wope::KeyCode::C)) {
                cup_mode_selected_ = !cup_mode_selected_;
                if (cup_mode_selected_ && cur_slot != 0U) {
                    load_circuit(f1_racer::circuit_for_cup_slot(cur_cup, 0U),
                                 f1_racer::RacePhase::CircuitSelect);
                }
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (action_pressed) {
                if (cup_mode_selected_) {
                    start_cup_championship(cur_cup);
                } else {
                    cup_state_.reset();
                    load_circuit(state.circuit_id, f1_racer::RacePhase::GridCountdown);
                }
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            }
            renderer3d_.update_visuals(dt, reg, track_,
                               reg.get<f1_racer::RaceStateComponent>(state_entity_),
                               player_entity_);
            return;
        }

        if (state.phase == f1_racer::RacePhase::Results) {
            const bool tab_next = input().is_key_pressed(wope::KeyCode::Tab) ||
                                  input().is_key_pressed(wope::KeyCode::Right) ||
                                  input().is_key_pressed(wope::KeyCode::D);
            const bool tab_prev = input().is_key_pressed(wope::KeyCode::Left) ||
                                  input().is_key_pressed(wope::KeyCode::A);
            if (tab_next || tab_prev) {
                const wope::u32 tab_count = (!state.is_multiplayer && cup_state_.active) ? 3U : 2U;
                const wope::u32 cur_tab = static_cast<wope::u32>(state.results_tab) % tab_count;
                const wope::u32 next_tab = tab_next ? ((cur_tab + 1U) % tab_count)
                                                    : ((cur_tab + tab_count - 1U) % tab_count);
                state.results_tab = static_cast<f1_racer::ResultsTab>(next_tab);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (state.is_multiplayer) {
                if (input().is_key_pressed(wope::KeyCode::R)) {
                    online_.leave_room();
                } else if (online_.is_host() && action_pressed) {
                    (void)online_.return_to_lobby();
                } else if (!online_.is_host() && action_pressed) {
                    online_.leave_room();
                }
            } else if (input().is_key_pressed(wope::KeyCode::C)) {
                cup_state_.reset();
                load_circuit(state.circuit_id, f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (input().is_key_pressed(wope::KeyCode::R) ||
                       input().is_gamepad_pressed(0U, wope::GamepadButton::Back)) {
                if (cup_state_.active) {
                    if (cup_state_.completed) {
                        start_cup_championship(cup_state_.cup_id);
                    }
                } else {
                    load_circuit(state.circuit_id, f1_racer::RacePhase::GridCountdown);
                }
            } else if (action_pressed) {
                if (cup_state_.active) {
                    if (!cup_state_.completed &&
                        cup_state_.race_index + 1U < f1_racer::kTracksPerCup) {
                        ++cup_state_.race_index;
                        cup_state_.race_recorded = false;
                        load_cup_race();
                    } else {
                        const auto next_cup = static_cast<f1_racer::CupId>(
                            (static_cast<wope::u32>(cup_state_.cup_id) + 1U) %
                            f1_racer::kCupCount);
                        cup_state_.reset();
                        load_circuit(f1_racer::circuit_for_cup_slot(next_cup, 0U),
                                     f1_racer::RacePhase::CircuitSelect);
                    }
                } else {
                    const wope::u32 next_id =
                        (static_cast<wope::u32>(state.circuit_id) + 1U) %
                        static_cast<wope::u32>(f1_racer::CircuitId::Count);
                    load_circuit(static_cast<f1_racer::CircuitId>(next_id),
                                 f1_racer::RacePhase::GridCountdown);
                }
            }
            renderer3d_.update_visuals(dt, reg, track_,
                                       reg.get<f1_racer::RaceStateComponent>(state_entity_),
                                       player_entity_);
            return;
        }

        if (!state.is_multiplayer &&
            (input().is_key_pressed(wope::KeyCode::R) ||
             input().is_gamepad_pressed(0U, wope::GamepadButton::Back))) {
            load_circuit(state.circuit_id, f1_racer::RacePhase::GridCountdown);
            renderer3d_.update_visuals(dt, reg, track_,
                                       reg.get<f1_racer::RaceStateComponent>(state_entity_),
                                       player_entity_);
            return;
        }

        if (!state.is_multiplayer && state.phase == f1_racer::RacePhase::CheckeredFlag) {
            if (action_pressed) {
                f1_racer::finish_remaining_ai_racers(reg, track_, events());
                state.phase = f1_racer::RacePhase::Results;
                state.results_tab = f1_racer::ResultsTab::Leaderboard;
                if (cup_state_.active && !cup_state_.race_recorded) {
                    record_current_cup_race(reg, state);
                }
                sync_weather_ambience(state);
            }
            renderer3d_.update_visuals(dt, reg, track_, state, player_entity_);
            return;
        }

        if (!state.is_multiplayer && state.phase == f1_racer::RacePhase::Paused &&
            input().is_key_pressed(wope::KeyCode::C)) {
            cup_state_.reset();
            load_circuit(state.circuit_id, f1_racer::RacePhase::CircuitSelect);
            events().enqueue<f1_racer::SfxEvent>(
                f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            renderer3d_.update_visuals(dt, reg, track_,
                                       reg.get<f1_racer::RaceStateComponent>(state_entity_),
                                       player_entity_);
            return;
        }

        if (!state.is_multiplayer &&
            (state.phase == f1_racer::RacePhase::Racing ||
             state.phase == f1_racer::RacePhase::Paused) &&
            (input().is_key_pressed(wope::KeyCode::P) || confirm_pressed)) {
            const bool resuming = (state.phase == f1_racer::RacePhase::Paused);
            state.phase =
                resuming ? f1_racer::RacePhase::Racing : f1_racer::RacePhase::Paused;
            if (resuming) {
                renderer3d_.capture_previous_state(reg);
            } else {
                paused_render_alpha_ = time().interpolation_alpha;
            }
            sync_weather_ambience(state);
            events().enqueue<f1_racer::SfxEvent>(
                f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            renderer3d_.update_visuals(dt, reg, track_, state, player_entity_);
            return;
        }

        // Distant rain thunder + lightning flash.
        if ((state.phase == f1_racer::RacePhase::GridCountdown ||
             state.phase == f1_racer::RacePhase::Racing) &&
            state.weather == f1_racer::WeatherType::Rain) {
            thunder_timer_ -= dt;
            if (thunder_timer_ <= 0.0F) {
                lightning_flash_timer_ = 0.14F;
                events().enqueue<f1_racer::SfxEvent>(f1_racer::SfxEvent{
                    .id = f1_racer::SfxId::Thunder,
                    .pitch_hint = 0.85F + weather_rng_.next_unit_f32() * 0.30F});
                thunder_timer_ = 11.0F + weather_rng_.next_unit_f32() * 8.0F;
            }
        }

        if (state.phase == f1_racer::RacePhase::Racing) {
            if (input().is_key_pressed(wope::KeyCode::Tab)) {
                state.show_lap_feed = !state.show_lap_feed;
            }
            engine_sfx_timer_ -= dt;
            if (engine_sfx_timer_ <= 0.0F && player_entity_ != entt::null &&
                reg.valid(player_entity_)) {
                const auto& p_in = reg.get<f1_racer::CarInputComponent>(player_entity_);
                const auto& p_ph = reg.get<f1_racer::CarPhysicsComponent>(player_entity_);
                if (p_in.throttle > 0.15F || p_in.ers || std::abs(p_ph.forward_speed) > 20.0F) {
                    const wope::f32 ratio =
                        std::clamp(std::abs(p_ph.forward_speed) / 185.0F, 0.0F, 1.15F);
                    events().enqueue<f1_racer::SfxEvent>(f1_racer::SfxEvent{
                        .id = f1_racer::SfxId::EnginePulse,
                        .pitch_hint =
                            0.70F + ratio * 1.15F + (p_ph.ers_active ? 0.20F : 0.0F)});
                    engine_sfx_timer_ = 0.085F;
                } else {
                    engine_sfx_timer_ = 0.12F;
                }
            }
        }

        renderer3d_.update_visuals(dt, reg, track_, state, player_entity_);
    }

    void on_render() override {
        auto& reg = scene_.world().registry();
        const auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
        const wope::f32 render_alpha =
            is_sim_stepping_phase(state)
                ? time().interpolation_alpha
                : (state.phase == f1_racer::RacePhase::Paused ? paused_render_alpha_ : 1.0F);

        // Pass 1: CPU 3D software rasterization into 480x336 viewport buffer.
        renderer3d_.render(reg, track_, state, player_entity_, render_alpha);

        // Pass 2: Composite onto 480x360 pixel-art canvas (HUD + 3D viewport + overlays).
        renderer().set_render_target(screen_canvas_);
        renderer().clear(kBgDark);

        (void)viewport3d_.present(
            renderer(), renderer3d_.rasterizer(),
            wope::RectF{0.0F, static_cast<wope::f32>(kHudHeight),
                        static_cast<wope::f32>(kViewportWidth),
                        static_cast<wope::f32>(kViewportHeight)});

        // Screen-space weather overlay (rain streaks & lightning border) over 3D viewport.
        render_weather_overlay(state);

        // Top 480x24 broadcast F1 telemetry HUD bar.
        render_hud(reg, state);

        // In-race HUD widgets (weather badge, FPS/pacing badge, minimap, lap feed, countdown/GO lights, warnings, banners).
        if (state.phase == f1_racer::RacePhase::Racing ||
            state.phase == f1_racer::RacePhase::GridCountdown ||
            state.phase == f1_racer::RacePhase::CheckeredFlag) {
            render_weather_badge(state);
            render_fps_badge();
            if (state.show_minimap) {
                render_minimap(reg, render_alpha);
            }
            if (state.show_lap_feed && !state.lap_log.empty()) {
                render_lap_feed(state);
            }
            if (state.phase == f1_racer::RacePhase::GridCountdown) {
                render_countdown_bar(state, false);
            } else if (state.phase == f1_racer::RacePhase::Racing &&
                       f1_sim_.go_flash_remaining() > 0.0F) {
                render_countdown_bar(state, true);
            }
            if (state.player_banner_timer > 0.0F && !state.player_banner_text.empty()) {
                render_player_banner(state);
            }
            if (state.phase == f1_racer::RacePhase::Racing && player_entity_ != entt::null &&
                reg.valid(player_entity_) &&
                reg.get<f1_racer::CarPhysicsComponent>(player_entity_).wrong_way) {
                const wope::f32 cx = static_cast<wope::f32>(kScreenWidth) * 0.5F;
                draw_panel(renderer(), {cx - 64.0F, static_cast<wope::f32>(kHudHeight) + 66.0F,
                                        128.0F, 22.0F},
                           {44U, 10U, 12U, 255U}, kF1Red);
                draw_centered_text(renderer(), cx, static_cast<wope::f32>(kHudHeight) + 71.0F,
                                   "WRONG WAY!", kGold, 2);
            }
            if (state.is_multiplayer && online_.is_in_game()) {
                if (const auto* rb = online_.rollback(); rb != nullptr) {
                    const auto& stats = rb->stats();
                    wope::ui::draw_net_telemetry_badge(
                        renderer(), {6.0F, static_cast<wope::f32>(kScreenHeight) - 16.0F},
                        online_.max_peer_rtt_ms(), stats.rollback_count, stats.desync_count, kGreen,
                        kGold, kBgDark);
                }
                if (state.mp_finish_active) {
                    const wope::u32 secs_left = static_cast<wope::u32>(
                        std::ceil(std::max(0.0F, state.mp_finish_timer)));
                    char fbuf[32]{};
                    std::snprintf(fbuf, sizeof(fbuf), "RACE ENDS IN %uS", secs_left);
                    const wope::f32 cx = static_cast<wope::f32>(kScreenWidth) * 0.5F;
                    draw_panel(renderer(),
                               {cx - 68.0F, static_cast<wope::f32>(kScreenHeight) - 24.0F, 136.0F,
                                16.0F},
                               kBgDark, kGold);
                    draw_centered_text(renderer(), cx, static_cast<wope::f32>(kScreenHeight) - 20.0F,
                                       fbuf, kGold, 1);
                }
            }
        }

        if (state.phase == f1_racer::RacePhase::CircuitSelect) {
            render_circuit_select(state);
        } else if (state.phase == f1_racer::RacePhase::MultiplayerLobby) {
            render_multiplayer_lobby();
        } else if (state.phase == f1_racer::RacePhase::Paused) {
            render_pause_overlay(state);
        } else if (state.phase == f1_racer::RacePhase::CheckeredFlag) {
            render_checkered_banner(reg, state);
        } else if (state.phase == f1_racer::RacePhase::Results) {
            render_results_screen(reg, state);
        }

        if (flash_timer_ > 0.0F) {
            const wope::Color fcol = (flash_timer_ > 0.095F)
                                         ? wope::Color{255U, 244U, 196U, 255U}
                                         : wope::Color{255U, 134U, 36U, 255U};
            wope::ui::draw_border_flash(
                renderer(),
                {0.0F, static_cast<wope::f32>(kHudHeight),
                 static_cast<wope::f32>(kViewportWidth),
                 static_cast<wope::f32>(kViewportHeight)},
                4.0F, fcol);
        }

        // Present 480x360 pixel-art canvas aspect-fit to the window.
        renderer().set_render_target({});
        renderer().clear({6U, 8U, 12U, 255U});
        const wope::RectF dst = wope::compute_letterboxed_frame(
            renderer().output_size(),
            wope::Vec2{static_cast<wope::f32>(kScreenWidth),
                       static_cast<wope::f32>(kScreenHeight)},
            false);
        renderer().draw_texture(
            screen_canvas_,
            {0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth),
             static_cast<wope::f32>(kScreenHeight)},
            dst);
    }

    void on_shutdown() override {
        online_.shutdown();
        scene_.on_unload();
        audio_.shutdown();
        viewport3d_.shutdown(renderer());
        renderer().destroy_texture(screen_canvas_);
    }

private:
    enum class AmbientWeatherMode : wope::u8 { Silent = 0, Rain = 1, CloudyWind = 2 };

    void sync_weather_ambience(const f1_racer::RaceStateComponent& state) {
        const bool in_active_race = (state.phase == f1_racer::RacePhase::GridCountdown ||
                                     state.phase == f1_racer::RacePhase::Racing ||
                                     state.phase == f1_racer::RacePhase::CheckeredFlag);
        AmbientWeatherMode desired = AmbientWeatherMode::Silent;
        if (in_active_race) {
            if (state.weather == f1_racer::WeatherType::Rain) {
                desired = AmbientWeatherMode::Rain;
            } else if (state.weather == f1_racer::WeatherType::Cloudy) {
                desired = AmbientWeatherMode::CloudyWind;
            }
        }
        if (desired == active_ambient_mode_) {
            return;
        }
        active_ambient_mode_ = desired;
        switch (desired) {
            case AmbientWeatherMode::Rain:
                audio_.set_ambient_noise(wope::AmbientNoiseParams::rain());
                break;
            case AmbientWeatherMode::CloudyWind:
                audio_.set_ambient_noise(wope::AmbientNoiseParams::overcast_wind());
                break;
            case AmbientWeatherMode::Silent:
                audio_.set_ambient_noise(wope::AmbientNoiseParams::silent());
                break;
        }
    }

    void handle_zoom_input() {
        wope::f32 z = renderer3d_.zoom();
        bool changed = false;
        const wope::f32 wheel = input().scroll_delta();
        if (std::abs(wheel) > 0.01F) {
            z += wheel * 0.10F;
            changed = true;
        }
        if (input().is_key_pressed(wope::KeyCode::Equals) ||
            input().is_key_pressed(wope::KeyCode::KpPlus)) {
            z += 0.12F;
            changed = true;
        }
        if (input().is_key_pressed(wope::KeyCode::Minus) ||
            input().is_key_pressed(wope::KeyCode::KpMinus)) {
            z -= 0.12F;
            changed = true;
        }
        if (input().is_key_pressed(wope::KeyCode::Num0)) {
            z = f1_racer::kDefaultCameraZoom;
            changed = true;
        }
        if (changed) {
            renderer3d_.set_zoom(z);
        }
    }

    void on_sfx(const f1_racer::SfxEvent& event) {
        using wope::SynthWaveform;
        switch (event.id) {
            case f1_racer::SfxId::CountdownBeep:
                audio_.play_tone({.freq_start_hz = 440.0F,
                                  .freq_end_hz = 440.0F,
                                  .duration_sec = 0.12F,
                                  .volume = 0.24F,
                                  .waveform = SynthWaveform::Square});
                break;
            case f1_racer::SfxId::LightsOut:
                audio_.play_tone({.freq_start_hz = 880.0F,
                                  .freq_end_hz = 1046.0F,
                                  .duration_sec = 0.28F,
                                  .volume = 0.28F,
                                  .waveform = SynthWaveform::Square});
                break;
            case f1_racer::SfxId::LapComplete:
                audio_.play_tone({.freq_start_hz = 660.0F,
                                  .freq_end_hz = 660.0F,
                                  .duration_sec = 0.08F,
                                  .volume = 0.20F,
                                  .waveform = SynthWaveform::Triangle});
                audio_.play_tone({.freq_start_hz = 990.0F,
                                  .freq_end_hz = 990.0F,
                                  .duration_sec = 0.14F,
                                  .volume = 0.22F,
                                  .waveform = SynthWaveform::Triangle,
                                  .delay_sec = 0.08F});
                break;
            case f1_racer::SfxId::FastestLap:
                audio_.play_tone({.freq_start_hz = 587.0F,
                                  .freq_end_hz = 587.0F,
                                  .duration_sec = 0.07F,
                                  .volume = 0.22F,
                                  .waveform = SynthWaveform::Square});
                audio_.play_tone({.freq_start_hz = 880.0F,
                                  .freq_end_hz = 880.0F,
                                  .duration_sec = 0.07F,
                                  .volume = 0.22F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.07F});
                audio_.play_tone({.freq_start_hz = 1175.0F,
                                  .freq_end_hz = 1175.0F,
                                  .duration_sec = 0.16F,
                                  .volume = 0.24F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.14F});
                break;
            case f1_racer::SfxId::CheckeredFlag:
                audio_.play_tone({.freq_start_hz = 523.0F,
                                  .freq_end_hz = 523.0F,
                                  .duration_sec = 0.10F,
                                  .volume = 0.24F,
                                  .waveform = SynthWaveform::Square});
                audio_.play_tone({.freq_start_hz = 659.0F,
                                  .freq_end_hz = 659.0F,
                                  .duration_sec = 0.10F,
                                  .volume = 0.24F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.10F});
                audio_.play_tone({.freq_start_hz = 784.0F,
                                  .freq_end_hz = 784.0F,
                                  .duration_sec = 0.10F,
                                  .volume = 0.24F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.20F});
                audio_.play_tone({.freq_start_hz = 1046.0F,
                                  .freq_end_hz = 1046.0F,
                                  .duration_sec = 0.28F,
                                  .volume = 0.26F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.30F});
                break;
            case f1_racer::SfxId::Collision:
                renderer3d_.add_camera_trauma(0.28F);
                audio_.play_tone({.freq_start_hz = 140.0F * event.pitch_hint,
                                  .freq_end_hz = 52.0F,
                                  .duration_sec = 0.10F,
                                  .volume = 0.26F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case f1_racer::SfxId::KerbRumble:
                audio_.play_tone({.freq_start_hz = 110.0F,
                                  .freq_end_hz = 85.0F,
                                  .duration_sec = 0.045F,
                                  .volume = 0.14F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case f1_racer::SfxId::ErsBoost:
                audio_.play_tone({.freq_start_hz = 420.0F,
                                  .freq_end_hz = 960.0F,
                                  .duration_sec = 0.18F,
                                  .volume = 0.18F,
                                  .waveform = SynthWaveform::Triangle});
                break;
            case f1_racer::SfxId::MenuTick:
                audio_.play_tone({.freq_start_hz = 920.0F,
                                  .freq_end_hz = 1080.0F,
                                  .duration_sec = 0.035F,
                                  .volume = 0.14F,
                                  .waveform = SynthWaveform::Square});
                break;
            case f1_racer::SfxId::EnginePulse:
                audio_.play_tone({.freq_start_hz = 82.0F * event.pitch_hint,
                                  .freq_end_hz = 88.0F * event.pitch_hint,
                                  .duration_sec = 0.095F,
                                  .volume = 0.05F,
                                  .waveform = SynthWaveform::Triangle});
                break;
            case f1_racer::SfxId::Explosion: {
                wope::f32 atten = 1.0F;
                if (event.has_pos) {
                    const wope::Vec3 focus = renderer3d_.camera_rig().current_focus();
                    const wope::Vec2 focus_sim{focus.x / f1_racer_3d::kWorldScale,
                                               focus.z / f1_racer_3d::kWorldScale};
                    atten = wope::compute_distance_attenuation(event.world_pos, focus_sim, 56.0F,
                                                               320.0F, 0.15F);
                }
                if (atten > 0.15F) {
                    renderer3d_.add_camera_trauma(0.75F * atten);
                    flash_timer_ = std::max(flash_timer_, atten > 0.65F ? 0.135F : 0.085F);
                }
                audio_.play_tone({.freq_start_hz = 240.0F,
                                  .freq_end_hz = 26.0F,
                                  .duration_sec = 0.58F,
                                  .volume = 0.28F * atten,
                                  .waveform = SynthWaveform::Noise});
                audio_.play_tone({.freq_start_hz = 108.0F,
                                  .freq_end_hz = 22.0F,
                                  .duration_sec = 0.54F,
                                  .volume = 0.26F * atten,
                                  .waveform = SynthWaveform::Triangle});
                break;
            }
            case f1_racer::SfxId::PropBreak:
                audio_.play_tone({.freq_start_hz = 320.0F * event.pitch_hint,
                                  .freq_end_hz = 120.0F,
                                  .duration_sec = 0.075F,
                                  .volume = 0.18F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case f1_racer::SfxId::Thunder:
                audio_.play_tone({.freq_start_hz = 86.0F * event.pitch_hint,
                                  .freq_end_hz = 28.0F,
                                  .duration_sec = 0.85F,
                                  .volume = 0.20F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case f1_racer::SfxId::RainAmbience:
            case f1_racer::SfxId::WindGust:
                break;
            case f1_racer::SfxId::WaterSpray:
                audio_.play_tone({.freq_start_hz = 620.0F * event.pitch_hint,
                                  .freq_end_hz = 240.0F,
                                  .duration_sec = 0.07F,
                                  .volume = 0.08F,
                                  .waveform = SynthWaveform::Noise});
                break;
        }
    }

    void spawn_track_and_cars(f1_racer::CircuitId circuit_id, f1_racer::WeatherType weather,
                              f1_racer::RacePhase start_phase, bool is_multiplayer,
                              wope::u32 human_count, wope::u32 local_car_index,
                              wope::u64 match_seed) {
        auto& world = scene_.world();
        auto& reg = world.registry();

        for (auto& e : car_entities_) {
            if (e != entt::null && reg.valid(e)) {
                world.destroy_entity(e);
            }
            e = entt::null;
        }
        player_entity_ = entt::null;

        track_ = f1_racer::build_track(circuit_id);
        renderer3d_.load_circuit(track_, weather, false);

        const wope::u32 clamped_humans =
            std::max<wope::u32>(1U, std::min<wope::u32>(human_count, f1_racer::kCarCount));
        const wope::u32 clamped_local =
            std::min<wope::u32>(local_car_index, f1_racer::kCarCount - 1U);

        const auto prev_state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
        auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
        state = f1_racer::RaceStateComponent{};
        state.circuit_id = circuit_id;
        state.weather = weather;
        state.phase = start_phase;
        state.is_multiplayer = is_multiplayer;
        state.human_count = clamped_humans;
        state.local_car_index = clamped_local;
        if (is_multiplayer) {
            state.rng = wope::DeterministicRng{match_seed ^ 0xA5A55A5AF1C4ULL};
        }
        state.show_minimap = prev_state.show_minimap;
        state.show_lap_feed = prev_state.show_lap_feed;
        state.show_debug = prev_state.show_debug;
        state.muted = prev_state.muted;
        engine_sfx_timer_ = 0.0F;
        flash_timer_ = 0.0F;
        thunder_timer_ = 6.5F + weather_rng_.next_unit_f32() * 7.0F;
        lightning_flash_timer_ = 0.0F;
        sync_weather_ambience(state);
        state.destructibles_broken.assign(track_.destructibles.size(), 0U);

        const auto& roster = f1_racer::get_driver_roster();
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            const auto& slot = track_.grid_slots[i];
            const auto& profile = roster[i];
            const auto car = world.create_entity();
            car_entities_[i] = car;

            const bool is_human = is_multiplayer ? (i < clamped_humans) : profile.is_player;
            const bool is_local = (i == clamped_local);
            if (is_local) {
                player_entity_ = car;
            }

            reg.emplace<wope::components::TagComponent>(car, profile.code);
            reg.emplace<wope::components::TransformComponent>(
                car,
                wope::components::TransformComponent{.position = {slot.pos.x, slot.pos.y, 0.0F}});
            reg.emplace<f1_racer::CarIdentityComponent>(
                car, f1_racer::CarIdentityComponent{
                         .car_index = i,
                         .livery_index = profile.livery_index,
                         .is_player = is_local,
                         .is_human = is_human,
                     });
            reg.emplace<f1_racer::CarInputComponent>(car);
            reg.emplace<f1_racer::CarPhysicsComponent>(
                car, f1_racer::CarPhysicsComponent{.heading = slot.heading});
            reg.emplace<f1_racer::AIControllerComponent>(
                car, f1_racer::AIControllerComponent{
                         .pace = profile.ai_pace,
                         .aggression = profile.ai_aggression,
                         .preferred_lane = profile.preferred_lane,
                         .lap_pace_variance = 0.985F + state.rng.next_unit_f32() * 0.03F,
                         .autopilot_enabled = false,
                     });
            reg.emplace<f1_racer::RacerTimingComponent>(
                car, f1_racer::RacerTimingComponent{
                         .prev_spline_s = slot.spline_s,
                         .curr_spline_s = slot.spline_s,
                         .position = i + 1U,
                     });
            state.standings[i] = i;
        }

        f1_sim_.reset(
            f1_racer::F1SimConfig{
                .circuit_id = circuit_id,
                .match_seed = match_seed,
                .is_multiplayer = is_multiplayer,
                .human_count = clamped_humans,
                .local_player_slot = clamped_local,
                .total_laps = f1_racer::kTotalLaps,
            },
            &track_, state_entity_, car_entities_);
        f1_racer::sort_race_standings(reg, state);
        renderer3d_.snap_all();
        renderer3d_.update_visuals(0.0F, reg, track_, state, player_entity_);

        const auto wp = f1_racer::get_weather_params(weather);
        wope::Log::write(wope::LogLevel::Info, "F1Racer3D",
                         std::string("LOADED 3D CIRCUIT: ") + track_.name + " [" + wp.name + "]");
    }

    void set_banner(std::string text, wope::f32 duration, wope::Color color) {
        auto& reg = scene_.world().registry();
        auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
        state.player_banner_text = std::move(text);
        state.player_banner_timer = duration;
        state.player_banner_color = color;
    }

    void load_circuit(f1_racer::CircuitId circuit_id, f1_racer::RacePhase start_phase) {
        sp_tick_ = 0U;
        f1_racer::WeatherType weather = f1_racer::WeatherType::Sunshine;
        if (start_phase == f1_racer::RacePhase::GridCountdown) {
            weather = f1_racer::pick_random_weather(weather_rng_.next_u32(), has_last_weather_,
                                                    last_weather_);
            last_weather_ = weather;
            has_last_weather_ = true;
        }
        spawn_track_and_cars(circuit_id, weather, start_phase, false, 1U,
                             f1_racer::kPlayerStartSlot, 0ULL);
    }

    void load_cup_race() {
        const auto cup_info = f1_racer::get_cup_info(cup_state_.cup_id);
        load_circuit(cup_state_.current_circuit(), f1_racer::RacePhase::GridCountdown);
        char banner[64]{};
        std::snprintf(banner, sizeof(banner), "%s - RACE %u/%u", cup_info.name,
                      cup_state_.race_index + 1U, f1_racer::kTracksPerCup);
        set_banner(banner, 3.0F, cup_info.accent_color);
    }

    void start_cup_championship(f1_racer::CupId cup) {
        cup_state_.start(cup);
        load_cup_race();
    }

    void record_current_cup_race(const entt::registry& reg,
                                 const f1_racer::RaceStateComponent& state) {
        std::array<bool, f1_racer::kCarCount> finished_flags{};
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            const entt::entity ce = car_entities_[i];
            if (ce != entt::null && reg.valid(ce)) {
                finished_flags[i] = reg.get<f1_racer::RacerTimingComponent>(ce).finished;
            }
        }
        cup_state_.record_race(state.standings, finished_flags, state.overall_best_car);
    }

    // --- UI Rendering (480x360 Broadcast Pixel Layout) ---

    void render_weather_overlay(const f1_racer::RaceStateComponent& state) {
        if (state.weather == f1_racer::WeatherType::Rain) {
            const wope::f32 t = state.visual_clock;
            const wope::Color drop_a{176U, 214U, 246U, 255U};
            const wope::Color drop_b{124U, 168U, 214U, 255U};
            for (wope::u32 i = 0U; i < 64U; ++i) {
                const wope::u32 h = wope::hash_2d(i + 17U, 89U);
                const wope::f32 speed = 260.0F + static_cast<wope::f32>(h % 140U);
                const wope::f32 sx =
                    std::fmod(static_cast<wope::f32>((h >> 4U) % kViewportWidth) +
                                  static_cast<wope::f32>(kViewportWidth) -
                                  std::fmod(t * speed * 0.26F,
                                            static_cast<wope::f32>(kViewportWidth)),
                              static_cast<wope::f32>(kViewportWidth));
                const wope::f32 sy =
                    static_cast<wope::f32>(kHudHeight) +
                    std::fmod(static_cast<wope::f32>((h >> 12U) % kViewportHeight) + t * speed,
                              static_cast<wope::f32>(kViewportHeight));
                renderer().draw_line({sx, sy}, {sx - 4.0F, sy + 12.0F},
                                     (i & 1U) == 0U ? drop_a : drop_b);
            }
        }
    }

    void draw_weather_icon(wope::f32 x, wope::f32 y, f1_racer::WeatherType weather,
                           wope::f32 clock) {
        if (weather == f1_racer::WeatherType::Sunshine) {
            renderer().draw_rect_filled({x + 2.0F, y + 2.0F, 5.0F, 5.0F}, kGold);
            renderer().draw_rect_filled({x + 4.0F, y, 1.0F, 2.0F}, kGold);
            renderer().draw_rect_filled({x + 4.0F, y + 7.0F, 1.0F, 2.0F}, kGold);
            renderer().draw_rect_filled({x, y + 4.0F, 2.0F, 1.0F}, kGold);
            renderer().draw_rect_filled({x + 7.0F, y + 4.0F, 2.0F, 1.0F}, kGold);
        } else if (weather == f1_racer::WeatherType::Cloudy) {
            renderer().draw_rect_filled({x + 2.0F, y + 2.0F, 5.0F, 3.0F}, kSilver);
            renderer().draw_rect_filled({x + 1.0F, y + 4.0F, 7.0F, 3.0F}, kTextMuted);
        } else {
            renderer().draw_rect_filled({x + 1.0F, y + 1.0F, 7.0F, 3.0F}, {132U, 152U, 176U, 255U});
            const wope::f32 drop_off = std::fmod(clock * 12.0F, 3.0F);
            renderer().draw_rect_filled({x + 2.0F, y + 5.0F + drop_off * 0.5F, 1.0F, 2.0F}, kCyan);
            renderer().draw_rect_filled({x + 5.0F, y + 6.0F - drop_off * 0.5F, 1.0F, 2.0F}, kCyan);
            renderer().draw_rect_filled({x + 7.0F, y + 5.0F + drop_off * 0.5F, 1.0F, 2.0F}, kCyan);
        }
    }

    void render_hud(const entt::registry& reg, const f1_racer::RaceStateComponent& state) {
        renderer().draw_rect_filled(
            {0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth), static_cast<wope::f32>(kHudHeight)},
            kBgDark);
        renderer().draw_rect_filled(
            {0.0F, static_cast<wope::f32>(kHudHeight) - 1.0F,
             static_cast<wope::f32>(kScreenWidth), 1.0F},
            kF1Red);

        // Red F1 3D badge.
        renderer().draw_rect_filled({4.0F, 3.0F, 36.0F, 16.0F}, kF1Red);
        wope::draw_pixel_text(renderer(), {8.0F, 8.0F}, "F1 3D", kTextWhite, 1);

        if (player_entity_ == entt::null || !reg.valid(player_entity_)) {
            return;
        }
        const auto& timing = reg.get<f1_racer::RacerTimingComponent>(player_entity_);
        const auto& phys = reg.get<f1_racer::CarPhysicsComponent>(player_entity_);

        // Position & Lap.
        char pos_buf[24]{};
        std::snprintf(pos_buf, sizeof(pos_buf), "P%u/%u", timing.position, f1_racer::kCarCount);
        wope::draw_pixel_text(renderer(), {46.0F, 8.0F}, pos_buf,
                              timing.position == 1U ? kGold : kTextWhite, 1);

        const wope::u32 lap_disp =
            std::min<wope::u32>(timing.laps_completed + 1U, f1_racer::kTotalLaps);
        char lap_buf[24]{};
        std::snprintf(lap_buf, sizeof(lap_buf), "L%u/%u", lap_disp, f1_racer::kTotalLaps);
        wope::draw_pixel_text(renderer(), {80.0F, 8.0F}, lap_buf, kCyan, 1);

        // Live lap timer, PB, FL.
        wope::draw_pixel_text(renderer(), {114.0F, 8.0F},
                              f1_racer::format_lap_time(timing.current_lap_time), kTextWhite, 1);
        wope::draw_pixel_text(renderer(), {164.0F, 8.0F}, "PB", kGreen, 1);
        wope::draw_pixel_text(renderer(), {178.0F, 8.0F},
                              f1_racer::format_lap_time(timing.best_lap_time), kGreen, 1);
        wope::draw_pixel_text(renderer(), {228.0F, 8.0F}, "FL", kPurple, 1);
        wope::draw_pixel_text(renderer(), {242.0F, 8.0F},
                              f1_racer::format_lap_time(state.overall_best_lap), kPurple, 1);

        // Speed km/h.
        const int kmh =
            std::max(0, static_cast<int>(std::lround(std::abs(phys.forward_speed) * 1.72F)));
        char spd_buf[20]{};
        std::snprintf(spd_buf, sizeof(spd_buf), "%3dKMH", kmh);
        wope::draw_pixel_text(renderer(), {294.0F, 8.0F}, spd_buf,
                              phys.ers_active ? kCyan : kGold, 1);

        // Health bar.
        const wope::f32 hp_ratio =
            phys.max_health > 0.0F ? std::clamp(phys.health / phys.max_health, 0.0F, 1.0F) : 0.0F;
        const wope::Color hp_col =
            hp_ratio > 0.5F ? kGreen : (hp_ratio > 0.25F ? kGold : kF1Red);
        wope::draw_pixel_text(renderer(), {340.0F, 4.0F}, "HP", kTextMuted, 1);
        wope::ui::draw_progress_bar(renderer(), {355.0F, 4.0F, 48.0F, 6.0F}, hp_ratio, hp_col,
                                    kPanelAlt, kPanelBorder);

        // ERS bar.
        const wope::f32 ers_ratio = std::clamp(phys.ers_energy, 0.0F, 1.0F);
        wope::draw_pixel_text(renderer(), {340.0F, 13.0F}, "ERS", kTextMuted, 1);
        wope::ui::draw_progress_bar(renderer(), {360.0F, 13.0F, 43.0F, 6.0F}, ers_ratio,
                                    phys.ers_active ? kGold : kCyan, kPanelAlt, kPanelBorder);

        // Circuit + 3D Camera indicator.
        wope::draw_pixel_text(renderer(), {410.0F, 4.0F}, track_.short_name, kGold, 1);
        const char* cam_short =
            renderer3d_.camera_preset() == f1_racer_3d::CameraViewPreset3D::BroadcastTilt
                ? "F:TILT"
                : (renderer3d_.camera_preset() == f1_racer_3d::CameraViewPreset3D::TacticalHigh
                       ? "F:HIGH"
                       : "F:LOW");
        wope::draw_pixel_text(renderer(), {410.0F, 13.0F}, cam_short, kCyan, 1);
    }

    void render_weather_badge(const f1_racer::RaceStateComponent& state) {
        const auto wp = f1_racer::get_weather_params(state.weather);
        draw_panel(renderer(), {6.0F, static_cast<wope::f32>(kHudHeight) + 6.0F, 76.0F, 15.0F},
                   kPanelBg, wp.badge_color);
        draw_weather_icon(10.0F, static_cast<wope::f32>(kHudHeight) + 9.0F, state.weather,
                          state.visual_clock);
        wope::draw_pixel_text(renderer(), {23.0F, static_cast<wope::f32>(kHudHeight) + 10.0F},
                              wp.short_name, wp.badge_color, 1);
    }

    void render_fps_badge() {
        char buf[32]{};
        if (displayed_fps_ > 0U) {
            std::snprintf(buf, sizeof(buf), "%3uFPS %s", displayed_fps_,
                          frame_pacing_short_label(frame_pacing_mode_));
        } else {
            std::snprintf(buf, sizeof(buf), "---FPS %s",
                          frame_pacing_short_label(frame_pacing_mode_));
        }
        draw_panel(renderer(), {6.0F, static_cast<wope::f32>(kHudHeight) + 23.0F, 90.0F, 13.0F},
                   kPanelBg, kPanelBorder);
        wope::draw_pixel_text(renderer(), {10.0F, static_cast<wope::f32>(kHudHeight) + 26.0F}, buf,
                              kTextMuted, 1);
    }

    void render_countdown_bar(const f1_racer::RaceStateComponent& state, bool go_flash) {
        const wope::f32 w = 136.0F;
        const wope::f32 x = (static_cast<wope::f32>(kScreenWidth) - w) * 0.5F;
        const wope::f32 y = static_cast<wope::f32>(kHudHeight) + 10.0F;
        draw_panel(renderer(), {x, y, w, 26.0F}, kBgDark, go_flash ? kGreen : kPanelBorder);
        for (wope::u32 i = 0U; i < 5U; ++i) {
            const wope::f32 lx = x + 12.0F + static_cast<wope::f32>(i) * 24.0F;
            const bool lit = go_flash || (i < state.lights_lit);
            const wope::Color fill =
                go_flash ? kGreen : (lit ? kF1Red : wope::Color{44U, 28U, 30U, 255U});
            renderer().draw_rect_filled({lx, y + 5.0F, 16.0F, 16.0F}, fill);
            renderer().draw_rect_outline({lx, y + 5.0F, 16.0F, 16.0F},
                                         go_flash ? kTextWhite : (lit ? kGold : kPanelBorder));
        }
        if (go_flash) {
            draw_centered_shadowed_text(renderer(), static_cast<wope::f32>(kScreenWidth) * 0.5F,
                                        y + 30.0F, "LIGHTS OUT - GO!", kGreen, kBgDark, 1);
        }
    }

    void render_minimap(const entt::registry& reg, wope::f32 alpha) {
        if (track_.samples.empty()) {
            return;
        }
        const wope::f32 mw = 88.0F;
        const wope::f32 mh = 66.0F;
        const wope::f32 mx = static_cast<wope::f32>(kScreenWidth) - mw - 6.0F;
        const wope::f32 my = static_cast<wope::f32>(kScreenHeight) - mh - 6.0F;
        draw_panel(renderer(), {mx, my, mw, mh}, kPanelBg, kPanelBorder);

        const wope::f32 sx = (mw - 10.0F) / static_cast<wope::f32>(f1_racer::kTrackWidth);
        const wope::f32 sy = (mh - 10.0F) / static_cast<wope::f32>(f1_racer::kTrackHeight);
        const wope::usize n = track_.samples.size();
        // Ground-layer track outline first (exact complementary predicate to overpass loop -> zero gaps).
        for (wope::usize i = 0U; i < n; i += 2U) {
            const auto& sa = track_.samples[i];
            const auto& sb = track_.samples[(i + 2U) % n];
            if (track_.has_overpass && (sa.elevation > 0.001F || sb.elevation > 0.001F)) {
                continue;
            }
            renderer().draw_line({mx + 5.0F + sa.pos.x * sx, my + 5.0F + sa.pos.y * sy},
                                 {mx + 5.0F + sb.pos.x * sx, my + 5.0F + sb.pos.y * sy}, kSilver);
        }
        // Overpass track span rendered on top with dark casing & bright gold highlight.
        if (track_.has_overpass) {
            for (wope::usize i = 0U; i < n; i += 2U) {
                const auto& sa = track_.samples[i];
                const auto& sb = track_.samples[(i + 2U) % n];
                if (sa.elevation <= 0.001F && sb.elevation <= 0.001F) {
                    continue;
                }
                const wope::Vec2 pa{mx + 5.0F + sa.pos.x * sx, my + 5.0F + sa.pos.y * sy};
                const wope::Vec2 pb{mx + 5.0F + sb.pos.x * sx, my + 5.0F + sb.pos.y * sy};
                renderer().draw_line({pa.x, pa.y + 1.0F}, {pb.x, pb.y + 1.0F}, kBgDark);
                renderer().draw_line(pa, pb, kGold);
            }
        }

        const auto& roster = f1_racer::get_driver_roster();
        auto view = reg.view<const wope::components::TransformComponent,
                             const f1_racer::CarIdentityComponent,
                             const f1_racer::CarPhysicsComponent>();
        for (wope::u8 draw_layer = 0U; draw_layer <= 1U; ++draw_layer) {
            for (auto e : view) {
                const auto& id = view.get<const f1_racer::CarIdentityComponent>(e);
                const auto& ph = view.get<const f1_racer::CarPhysicsComponent>(e);
                const auto pose = renderer3d_.interpolated_car_pose(e, reg, track_, alpha);
                if (pose.layer != draw_layer) {
                    continue;
                }
                const wope::f32 px = mx + 5.0F + pose.pos.x * sx;
                const wope::f32 py = my + 5.0F + pose.pos.y * sy;
                const wope::f32 sz = id.is_player ? 4.0F : 3.0F;
                const wope::Color dot =
                    ph.destroyed ? kTextMuted : roster[id.car_index].primary_color;
                renderer().draw_rect_filled({px - sz * 0.5F, py - sz * 0.5F, sz, sz}, dot);
                if (id.is_player) {
                    renderer().draw_rect_outline({px - 3.0F, py - 3.0F, 6.0F, 6.0F}, kCyan);
                }
            }
        }
    }

    void render_lap_feed(const f1_racer::RaceStateComponent& state) {
        const wope::usize count = std::min<wope::usize>(4U, state.lap_log.size());
        if (count == 0U) {
            return;
        }
        const wope::f32 fw = 128.0F;
        const wope::f32 fh = 14.0F + static_cast<wope::f32>(count) * 10.0F;
        const wope::f32 fx = static_cast<wope::f32>(kScreenWidth) - fw - 6.0F;
        const wope::f32 fy = static_cast<wope::f32>(kHudHeight) + 6.0F;
        draw_panel(renderer(), {fx, fy, fw, fh}, kPanelBg, kPanelBorder);
        wope::draw_pixel_text(renderer(), {fx + 5.0F, fy + 3.0F}, "LAP FEED (TAB)", kTextMuted, 1);
        const auto& roster = f1_racer::get_driver_roster();
        const wope::usize start = state.lap_log.size() - count;
        for (wope::usize i = 0U; i < count; ++i) {
            const auto& entry = state.lap_log[start + i];
            const wope::f32 ry = fy + 13.0F + static_cast<wope::f32>(i) * 10.0F;
            char buf[36]{};
            std::snprintf(buf, sizeof(buf), "L%u %s %s", entry.lap_number,
                          roster[entry.car_index].code,
                          f1_racer::format_lap_time(entry.lap_time_sec).c_str());
            const wope::Color col =
                entry.is_overall_best ? kPurple
                                      : (entry.is_personal_best ? kGreen
                                                                : (entry.is_player ? kCyan
                                                                                   : kTextWhite));
            wope::draw_pixel_text(renderer(), {fx + 5.0F, ry}, buf, col, 1);
        }
    }

    void render_player_banner(const f1_racer::RaceStateComponent& state) {
        const wope::f32 bw = 248.0F;
        const wope::f32 bx = (static_cast<wope::f32>(kScreenWidth) - bw) * 0.5F;
        const wope::f32 by = static_cast<wope::f32>(kHudHeight) + 42.0F;
        draw_panel(renderer(), {bx, by, bw, 18.0F}, kBgDark, state.player_banner_color);
        draw_centered_text(renderer(), static_cast<wope::f32>(kScreenWidth) * 0.5F, by + 6.0F,
                           state.player_banner_text, state.player_banner_color, 1);
    }

    void render_circuit_select(const f1_racer::RaceStateComponent& state) {
        const auto cur_cup = f1_racer::cup_of_circuit(state.circuit_id);
        const auto cup_info = f1_racer::get_cup_info(cur_cup);
        const wope::f32 cx = static_cast<wope::f32>(kScreenWidth) * 0.5F;

        // Top compact banner leaving the live rotating 3D circuit clearly visible behind!
        draw_panel(renderer(), {28.0F, 34.0F, 424.0F, 44.0F}, kPanelBg, cup_info.accent_color);
        renderer().draw_rect_filled({29.0F, 35.0F, 422.0F, 18.0F}, kF1Red);
        draw_centered_shadowed_text(renderer(), cx, 40.0F, "WOPE F1 RACER 3D - GRAND PRIX SELECT",
                                    kTextWhite, kBgDark, 1);

        // 3 Cup selector tabs.
        for (wope::u32 c = 0U; c < f1_racer::kCupCount; ++c) {
            const auto ci = f1_racer::get_cup_info(static_cast<f1_racer::CupId>(c));
            const bool active = (static_cast<f1_racer::CupId>(c) == cur_cup);
            const wope::f32 tx = 36.0F + static_cast<wope::f32>(c) * 138.0F;
            draw_panel(renderer(), {tx, 57.0F, 132.0F, 16.0F}, active ? kPanelAlt : kBgDark,
                       active ? ci.accent_color : kPanelBorder);
            draw_centered_text(renderer(), tx + 66.0F, 62.0F, ci.name,
                               active ? ci.accent_color : kTextMuted, 1);
        }

        // Bottom dock panel for 4 circuits in active cup + mode toggle.
        draw_panel(renderer(), {28.0F, 240.0F, 424.0F, 108.0F}, kPanelBg, cup_info.accent_color);

        // Mode pill (Single Race vs 4-Race Cup Championship).
        const char* mode_label = cup_mode_selected_
                                     ? "MODE: 4-RACE CUP CHAMPIONSHIP (C TO SWITCH)"
                                     : "MODE: SINGLE GRAND PRIX (C FOR CUP MODE)";
        draw_centered_text(renderer(), cx, 248.0F, mode_label,
                           cup_mode_selected_ ? cup_info.accent_color : kCyan, 1);

        // 4 circuit cards in the active cup.
        for (wope::u32 slot = 0U; slot < f1_racer::kTracksPerCup; ++slot) {
            const auto cid = cup_info.circuits[slot];
            const auto sum = f1_racer::get_circuit_summary(cid);
            const bool selected = (cid == state.circuit_id);
            const wope::f32 card_x = 36.0F + static_cast<wope::f32>(slot) * 103.0F;
            draw_panel(renderer(), {card_x, 262.0F, 97.0F, 40.0F},
                       selected ? kPanelAlt : kBgDark, selected ? kGold : kPanelBorder);
            char num[8]{};
            std::snprintf(num, sizeof(num), "[%u]", slot + 1U);
            wope::draw_pixel_text(renderer(), {card_x + 5.0F, 267.0F}, num,
                                  selected ? kGold : kTextMuted, 1);
            draw_centered_text(renderer(), card_x + 48.0F, 276.0F, sum.short_name,
                               selected ? kTextWhite : kSilver, 1);
            draw_centered_text(renderer(), card_x + 48.0F, 289.0F, sum.tag, sum.tag_color, 1);
        }

        // Selected circuit full title + controls footer.
        draw_centered_text(renderer(), cx, 310.0F, track_.name, kGold, 1);
        draw_centered_text(renderer(), cx, 323.0F,
                           "ARROWS/WASD: SELECT   C: CUP MODE   F: 3D CAM   ENTER/SPACE: RACE",
                           kTextWhite, 1);
        draw_centered_text(renderer(), cx, 334.0F,
                           "DRIVE: WASD/ARROWS   ERS: SHIFT/SPACE   ZOOM: WHEEL/+/-", kTextMuted, 1);
    }

    void render_multiplayer_lobby() {
        const auto& roster = f1_racer::get_driver_roster();
        std::array<wope::Color, f1_racer::kCarCount> accents{};
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            accents[i] = roster[i].primary_color;
        }
        char subtitle[64]{};
        std::snprintf(subtitle, sizeof(subtitle), "CIRCUIT: %s (%s)", track_.short_name,
                      f1_racer::get_cup_info(track_.cup).short_name);

        wope::ui::draw_multiplayer_lobby(
            renderer(), online_,
            wope::ui::LobbyOverlayConfig{
                .panel_rect = {74.0F, 52.0F, 332.0F, 246.0F},
                .title = "F1 RACER 3D - MULTIPLAYER LOBBY",
                .subtitle = subtitle,
                .slot_count = f1_racer::kCarCount,
                .slot_accent_colors = accents,
                .occupied_label = "DRIVER",
                .empty_label = "AI FILL SLOT",
                .host_hint_line1 = "LEFT/RIGHT: CIRCUIT   SPACE: READY",
                .host_hint_line2 = "ENTER: START RACE   ESC: LEAVE",
                .guest_hint_line1 = "SPACE: TOGGLE READY",
                .guest_hint_line2 = "ESC: LEAVE ROOM",
                .panel_bg = kPanelBg,
                .panel_border = kCyan,
                .header_bg = kF1Red,
                .title_color = kTextWhite,
                .room_color = kGold,
                .subtitle_color = kCyan,
                .row_bg = kPanelAlt,
                .row_alt_bg = kBgDark,
                .row_self_bg = {24U, 44U, 62U, 255U},
                .row_border = kPanelBorder,
                .text_color = kTextWhite,
                .self_text_color = kCyan,
                .muted_text_color = kTextMuted,
                .host_badge_color = kGold,
                .ready_color = kGreen,
                .wait_color = kGold,
                .hint_primary_color = kGold,
                .hint_secondary_color = kGold,
            });
    }

    void render_pause_overlay(const f1_racer::RaceStateComponent& state) {
        (void)state;
        const wope::f32 cx = static_cast<wope::f32>(kScreenWidth) * 0.5F;
        draw_panel(renderer(), {104.0F, 112.0F, 272.0F, 126.0F}, kPanelBg, kGold);
        renderer().draw_rect_filled({105.0F, 113.0F, 270.0F, 18.0F}, kF1Red);
        draw_centered_text(renderer(), cx, 119.0F, "RACE PAUSED", kTextWhite, 1);
        draw_centered_text(renderer(), cx, 142.0F, track_.name, kGold, 1);
        draw_centered_text(renderer(), cx, 160.0F, "P / ENTER: RESUME RACE", kGreen, 1);
        draw_centered_text(renderer(), cx, 174.0F, "F: SWITCH 3D CAMERA   R: RESTART", kCyan, 1);
        draw_centered_text(renderer(), cx, 188.0F, "C: CIRCUIT SELECT   K: MUTE", kTextWhite, 1);
        char pace_buf[48]{};
        if (displayed_fps_ > 0U) {
            std::snprintf(pace_buf, sizeof(pace_buf), "F7: PACING [%s] (%u FPS)",
                          frame_pacing_label(frame_pacing_mode_), displayed_fps_);
        } else {
            std::snprintf(pace_buf, sizeof(pace_buf), "F7: PACING [%s]",
                          frame_pacing_label(frame_pacing_mode_));
        }
        draw_centered_text(renderer(), cx, 202.0F, pace_buf, kCyan, 1);
        draw_centered_text(renderer(), cx, 218.0F, "ESC: QUIT", kTextMuted, 1);
    }

    void render_checkered_banner(const entt::registry& reg,
                                 const f1_racer::RaceStateComponent& state) {
        const wope::f32 cx = static_cast<wope::f32>(kScreenWidth) * 0.5F;
        draw_panel(renderer(), {96.0F, 134.0F, 288.0F, 68.0F}, kPanelBg, kGold);
        renderer().draw_rect_filled({97.0F, 135.0F, 286.0F, 18.0F}, kF1Red);
        draw_centered_text(renderer(), cx, 141.0F, "CHECKERED FLAG!", kTextWhite, 1);
        if (player_entity_ != entt::null && reg.valid(player_entity_)) {
            const auto& timing = reg.get<f1_racer::RacerTimingComponent>(player_entity_);
            char buf[64]{};
            if (timing.dnf) {
                std::snprintf(buf, sizeof(buf), "CAR DESTROYED - DNF");
            } else {
                std::snprintf(buf, sizeof(buf), "FINISHED P%u  TIME: %s", timing.position,
                              f1_racer::format_lap_time(timing.finish_time).c_str());
            }
            draw_centered_text(renderer(), cx, 162.0F, buf, timing.dnf ? kF1Red : kGold, 1);
        }
        draw_centered_text(renderer(), cx, 182.0F,
                           state.is_multiplayer ? "FINALIZING STANDINGS..."
                                                : "PRESS ENTER OR SPACE FOR RESULTS",
                           kCyan, 1);
    }

    void render_results_screen(const entt::registry& reg,
                               const f1_racer::RaceStateComponent& state) {
        const bool show_cup = (!state.is_multiplayer && cup_state_.active);
        const auto cup_info = f1_racer::get_cup_info(
            show_cup ? cup_state_.cup_id : f1_racer::cup_of_circuit(state.circuit_id));
        const wope::f32 cx = static_cast<wope::f32>(kScreenWidth) * 0.5F;

        draw_panel(renderer(), {24.0F, 38.0F, 432.0F, 304.0F}, kPanelBg,
                   show_cup ? cup_info.accent_color : kPanelBorder);
        renderer().draw_rect_filled({25.0F, 39.0F, 430.0F, 22.0F}, kF1Red);

        const char* title = "RACE CLASSIFICATION";
        if (state.results_tab == f1_racer::ResultsTab::LapLog) {
            title = "COMPLETE LAP LOG";
        } else if (state.results_tab == f1_racer::ResultsTab::CupStandings && show_cup) {
            title = cup_state_.completed ? "CUP FINAL PODIUM" : "CUP STANDINGS";
        }
        const auto wp = f1_racer::get_weather_params(state.weather);
        wope::draw_pixel_text(renderer(), {34.0F, 47.0F}, title, kTextWhite, 1);

        char header_track[40]{};
        if (show_cup) {
            std::snprintf(header_track, sizeof(header_track), "%s R%u/%u", track_.short_name,
                          cup_state_.race_index + 1U, f1_racer::kTracksPerCup);
        } else {
            std::snprintf(header_track, sizeof(header_track), "%s", track_.short_name);
        }
        wope::draw_pixel_text(renderer(), {240.0F, 47.0F}, header_track, kGold, 1);
        draw_panel(renderer(), {374.0F, 43.0F, 72.0F, 14.0F}, kPanelBg, wp.badge_color);
        draw_weather_icon(379.0F, 45.0F, state.weather, state.visual_clock);
        wope::draw_pixel_text(renderer(), {392.0F, 47.0F}, wp.short_name, wp.badge_color, 1);

        // Tabs.
        const bool lb_active = (state.results_tab == f1_racer::ResultsTab::Leaderboard);
        const bool log_active = (state.results_tab == f1_racer::ResultsTab::LapLog);
        const bool cup_active =
            (state.results_tab == f1_racer::ResultsTab::CupStandings && show_cup);

        draw_panel(renderer(), {34.0F, 68.0F, 92.0F, 16.0F}, lb_active ? kPanelAlt : kBgDark,
                   lb_active ? kGold : kPanelBorder);
        draw_centered_text(renderer(), 80.0F, 73.0F, "RACE", lb_active ? kGold : kTextMuted, 1);

        draw_panel(renderer(), {132.0F, 68.0F, 92.0F, 16.0F}, log_active ? kPanelAlt : kBgDark,
                   log_active ? kGold : kPanelBorder);
        draw_centered_text(renderer(), 178.0F, 73.0F, "LAP LOG", log_active ? kGold : kTextMuted,
                           1);

        if (show_cup) {
            draw_panel(renderer(), {230.0F, 68.0F, 92.0F, 16.0F},
                       cup_active ? kPanelAlt : kBgDark,
                       cup_active ? cup_info.accent_color : kPanelBorder);
            draw_centered_text(renderer(), 276.0F, 73.0F, "CUP PTS",
                               cup_active ? cup_info.accent_color : kTextMuted, 1);
        }

        char laps_tag[32]{};
        std::snprintf(laps_tag, sizeof(laps_tag), "%u LAPS LOGGED",
                      static_cast<wope::u32>(state.lap_log.size()));
        wope::draw_pixel_text(renderer(), {352.0F, 73.0F}, laps_tag, kTextMuted, 1);

        const auto& roster = f1_racer::get_driver_roster();

        if (cup_active) {
            renderer().draw_rect_filled({34.0F, 92.0F, 412.0F, 14.0F}, kBgDark);
            wope::draw_pixel_text(renderer(), {40.0F, 96.0F}, "POS", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {76.0F, 96.0F}, "DRIVER", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {224.0F, 96.0F}, "WINS", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {272.0F, 96.0F}, "FL", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {312.0F, 96.0F}, "RACE", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {380.0F, 96.0F}, "TOTAL", kTextMuted, 1);

            for (wope::u32 slot = 0U; slot < f1_racer::kCarCount; ++slot) {
                const wope::u32 ci = cup_state_.standings[slot];
                const auto& prof = roster[ci];
                const bool is_local = prof.is_player;
                const wope::f32 ry = 112.0F + static_cast<wope::f32>(slot) * 24.0F;
                renderer().draw_rect_filled({34.0F, ry, 412.0F, 20.0F},
                                            is_local ? wope::Color{24U, 44U, 62U, 255U}
                                                     : ((slot & 1U) == 0U ? kPanelAlt : kPanelBg));
                if (is_local) {
                    renderer().draw_rect_outline({34.0F, ry, 412.0F, 20.0F}, kCyan);
                }
                const wope::Color pcol =
                    slot == 0U ? kGold : (slot == 1U ? kSilver : (slot == 2U ? kBronze : kTextWhite));
                char pbuf[8]{};
                std::snprintf(pbuf, sizeof(pbuf), "P%u", slot + 1U);
                wope::draw_pixel_text(renderer(), {40.0F, ry + 6.0F}, pbuf, pcol, 1);
                renderer().draw_rect_filled({64.0F, ry + 5.0F, 5.0F, 10.0F}, prof.primary_color);
                wope::draw_pixel_text(renderer(), {76.0F, ry + 6.0F}, prof.name,
                                      is_local ? kCyan : kTextWhite, 1);

                char wbuf[12]{};
                std::snprintf(wbuf, sizeof(wbuf), "%u", cup_state_.wins[ci]);
                wope::draw_pixel_text(renderer(), {232.0F, ry + 6.0F}, wbuf, kGold, 1);
                char fbuf[12]{};
                std::snprintf(fbuf, sizeof(fbuf), "%u", cup_state_.fastest_laps[ci]);
                wope::draw_pixel_text(renderer(), {276.0F, ry + 6.0F}, fbuf, kPurple, 1);
                char rbuf[16]{};
                std::snprintf(rbuf, sizeof(rbuf), "+%u PTS", cup_state_.last_race_points[ci]);
                wope::draw_pixel_text(renderer(), {312.0F, ry + 6.0F}, rbuf, kGreen, 1);
                char tbuf[16]{};
                std::snprintf(tbuf, sizeof(tbuf), "%u PTS", cup_state_.total_points[ci]);
                wope::draw_pixel_text(renderer(), {380.0F, ry + 6.0F}, tbuf,
                                      slot == 0U ? kGold : kTextWhite, 1);
            }
        } else if (lb_active) {
            renderer().draw_rect_filled({34.0F, 92.0F, 412.0F, 14.0F}, kBgDark);
            wope::draw_pixel_text(renderer(), {40.0F, 96.0F}, "POS", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {70.0F, 96.0F}, "DRV", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {106.0F, 96.0F}, "L1", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {158.0F, 96.0F}, "L2", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {210.0F, 96.0F}, "L3", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {264.0F, 96.0F}, "BEST", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {320.0F, 96.0F}, "TOTAL", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {378.0F, 96.0F}, "GAP", kTextMuted, 1);

            wope::f32 leader_time = 0.0F;
            for (wope::u32 slot = 0U; slot < f1_racer::kCarCount; ++slot) {
                const wope::u32 ci = state.standings[slot];
                const entt::entity ce = car_entities_[ci];
                if (!reg.valid(ce)) {
                    continue;
                }
                const auto& timing = reg.get<f1_racer::RacerTimingComponent>(ce);
                const auto& id = reg.get<f1_racer::CarIdentityComponent>(ce);
                const auto& prof = roster[ci];
                const bool is_local =
                    state.is_multiplayer ? (ci == state.local_car_index) : prof.is_player;
                if (slot == 0U && timing.finished) {
                    leader_time = timing.finish_time;
                }
                const wope::f32 ry = 112.0F + static_cast<wope::f32>(slot) * 24.0F;
                renderer().draw_rect_filled({34.0F, ry, 412.0F, 20.0F},
                                            is_local ? wope::Color{24U, 44U, 62U, 255U}
                                                     : ((slot & 1U) == 0U ? kPanelAlt : kPanelBg));
                if (is_local) {
                    renderer().draw_rect_outline({34.0F, ry, 412.0F, 20.0F}, kCyan);
                }
                const wope::Color pcol =
                    slot == 0U ? kGold : (slot == 1U ? kSilver : (slot == 2U ? kBronze : kTextWhite));
                char pbuf[8]{};
                std::snprintf(pbuf, sizeof(pbuf), "P%u", slot + 1U);
                wope::draw_pixel_text(renderer(), {40.0F, ry + 6.0F}, pbuf, pcol, 1);
                renderer().draw_rect_filled({60.0F, ry + 5.0F, 5.0F, 10.0F}, prof.primary_color);

                char dbuf[8]{};
                if (state.is_multiplayer && id.is_human) {
                    std::snprintf(dbuf, sizeof(dbuf), "P%u", ci + 1U);
                } else {
                    std::snprintf(dbuf, sizeof(dbuf), "%s", prof.code);
                }
                wope::draw_pixel_text(renderer(), {70.0F, ry + 6.0F}, dbuf,
                                      is_local ? kCyan : kTextWhite, 1);

                for (wope::usize li = 0U; li < 3U; ++li) {
                    const wope::f32 lx = 106.0F + static_cast<wope::f32>(li) * 52.0F;
                    const wope::f32 lt = li < timing.lap_times.size() ? timing.lap_times[li] : 0.0F;
                    const bool is_pb =
                        (lt > 0.0F && std::abs(lt - timing.best_lap_time) < 0.001F);
                    const bool is_fl = (lt > 0.0F && ci == state.overall_best_car &&
                                        (li + 1U) == state.overall_best_lap_num);
                    wope::draw_pixel_text(renderer(), {lx, ry + 6.0F},
                                          f1_racer::format_lap_time(lt),
                                          is_fl ? kPurple : (is_pb ? kGreen : kTextWhite), 1);
                }

                const bool has_fl =
                    (ci == state.overall_best_car && state.overall_best_lap > 0.0F);
                wope::draw_pixel_text(renderer(), {264.0F, ry + 6.0F},
                                      f1_racer::format_lap_time(timing.best_lap_time),
                                      has_fl ? kPurple : kGreen, 1);
                wope::draw_pixel_text(
                    renderer(), {320.0F, ry + 6.0F},
                    timing.finished ? f1_racer::format_lap_time(timing.finish_time) : "DNF",
                    kTextWhite, 1);
                const std::string gap =
                    slot == 0U
                        ? std::string("LEADER")
                        : (timing.finished
                               ? f1_racer::format_gap_time(
                                     std::max(0.0F, timing.finish_time - leader_time))
                               : std::string("DNF"));
                wope::draw_pixel_text(renderer(), {378.0F, ry + 6.0F}, gap,
                                      slot == 0U ? kGold : kTextMuted, 1);
                if (has_fl) {
                    wope::draw_pixel_text(renderer(), {428.0F, ry + 6.0F}, "FL", kPurple, 1);
                }
            }
        } else {
            const wope::usize total = state.lap_log.size();
            const wope::usize max_show = std::min<wope::usize>(18U, total);
            const wope::usize start_idx = total > max_show ? (total - max_show) : 0U;
            for (wope::usize i = 0U; i < max_show; ++i) {
                const auto& entry = state.lap_log[start_idx + i];
                const wope::usize col = i / 9U;
                const wope::usize row = i % 9U;
                const wope::f32 lx = 36.0F + static_cast<wope::f32>(col) * 206.0F;
                const wope::f32 ry = 96.0F + static_cast<wope::f32>(row) * 18.0F;
                renderer().draw_rect_filled(
                    {lx, ry, 198.0F, 15.0F},
                    entry.is_player ? wope::Color{24U, 44U, 62U, 255U}
                                    : ((row & 1U) == 0U ? kPanelAlt : kBgDark));
                renderer().draw_rect_filled({lx + 3.0F, ry + 3.0F, 4.0F, 9.0F},
                                            roster[entry.car_index].primary_color);
                char buf[48]{};
                std::snprintf(buf, sizeof(buf), "%02u L%u %s %s",
                              static_cast<wope::u32>(start_idx + i + 1U), entry.lap_number,
                              roster[entry.car_index].code,
                              f1_racer::format_lap_time(entry.lap_time_sec).c_str());
                wope::draw_pixel_text(renderer(), {lx + 11.0F, ry + 4.0F}, buf,
                                      entry.is_player ? kCyan : kTextWhite, 1);
                if (entry.is_overall_best) {
                    wope::draw_pixel_text(renderer(), {lx + 174.0F, ry + 4.0F}, "FL", kPurple, 1);
                } else if (entry.is_personal_best) {
                    wope::draw_pixel_text(renderer(), {lx + 174.0F, ry + 4.0F}, "PB", kGreen, 1);
                }
            }
        }

        // Bottom highlight banner.
        if (cup_active && cup_state_.completed) {
            const wope::u32 champ = cup_state_.standings[0];
            draw_panel(renderer(), {34.0F, 268.0F, 412.0F, 24.0F}, kBgDark, kGold);
            char cbuf[96]{};
            std::snprintf(cbuf, sizeof(cbuf), "%s CHAMPION: %s (%u PTS)", cup_info.name,
                          roster[champ].name, cup_state_.total_points[champ]);
            draw_centered_text(renderer(), cx, 277.0F, cbuf, kGold, 1);
        } else {
            draw_panel(renderer(), {34.0F, 268.0F, 412.0F, 24.0F}, kBgDark, kPurple);
            if (state.overall_best_lap > 0.0F && state.overall_best_car < f1_racer::kCarCount) {
                char fl_buf[96]{};
                std::snprintf(fl_buf, sizeof(fl_buf), "FASTEST LAP: %s L%u %s",
                              roster[state.overall_best_car].code, state.overall_best_lap_num,
                              f1_racer::format_lap_time(state.overall_best_lap).c_str());
                draw_centered_text(renderer(), cx, 277.0F, fl_buf, kPurple, 1);
            }
        }

        const char* footer = "TAB: VIEWS   ENTER: NEXT GP   R: RETRY   C: MENU";
        if (state.is_multiplayer) {
            footer = online_.is_host() ? "TAB: LAP LOG   ENTER: REMATCH   R: LEAVE"
                                       : "TAB: LAP LOG   ENTER/R: LEAVE ROOM";
        } else if (show_cup) {
            footer = cup_state_.completed
                         ? "TAB: VIEWS   ENTER: NEXT CUP   R: REPLAY CUP"
                         : "TAB: VIEWS   ENTER: NEXT CUP RACE   C: MENU";
        }
        draw_centered_text(renderer(), cx, 312.0F, footer, kGold, 1);
    }

    [[nodiscard]] bool is_sim_stepping_phase(
        const f1_racer::RaceStateComponent& state) const noexcept {
        if (online_.is_in_game() && state.is_multiplayer) {
            return state.phase == f1_racer::RacePhase::GridCountdown ||
                   state.phase == f1_racer::RacePhase::Racing ||
                   state.phase == f1_racer::RacePhase::CheckeredFlag ||
                   state.phase == f1_racer::RacePhase::Results;
        }
        return state.phase == f1_racer::RacePhase::GridCountdown ||
               state.phase == f1_racer::RacePhase::Racing ||
               state.phase == f1_racer::RacePhase::CheckeredFlag;
    }

    [[nodiscard]] static constexpr const char* frame_pacing_label(
        FramePacingMode mode) noexcept {
        switch (mode) {
            case FramePacingMode::VSync:
                return "VSYNC";
            case FramePacingMode::Adaptive:
                return "ADAPTIVE";
            case FramePacingMode::Fps120:
                return "120 FPS";
            case FramePacingMode::Fps240:
                return "240 FPS";
            case FramePacingMode::Uncapped:
                return "UNCAPPED";
            case FramePacingMode::Count:
            default:
                return "VSYNC";
        }
    }

    [[nodiscard]] static constexpr const char* frame_pacing_short_label(
        FramePacingMode mode) noexcept {
        switch (mode) {
            case FramePacingMode::VSync:
                return "VSYNC";
            case FramePacingMode::Adaptive:
                return "ADAPT";
            case FramePacingMode::Fps120:
                return "120";
            case FramePacingMode::Fps240:
                return "240";
            case FramePacingMode::Uncapped:
                return "UNCAP";
            case FramePacingMode::Count:
            default:
                return "VSYNC";
        }
    }

    void apply_frame_pacing_mode(FramePacingMode mode) noexcept {
        frame_pacing_mode_ = mode;
        switch (mode) {
            case FramePacingMode::VSync:
                (void)set_vsync(wope::VSyncMode::Enabled);
                set_target_fps(0U);
                break;
            case FramePacingMode::Adaptive:
                (void)set_vsync(wope::VSyncMode::Adaptive);
                set_target_fps(0U);
                break;
            case FramePacingMode::Fps120:
                (void)set_vsync(wope::VSyncMode::Disabled);
                set_target_fps(120U);
                break;
            case FramePacingMode::Fps240:
                (void)set_vsync(wope::VSyncMode::Disabled);
                set_target_fps(240U);
                break;
            case FramePacingMode::Uncapped:
                (void)set_vsync(wope::VSyncMode::Disabled);
                set_target_fps(0U);
                break;
            case FramePacingMode::Count:
            default:
                break;
        }
    }

    void update_fps_counter() noexcept {
        const wope::f32 raw_dt = time().raw_delta_seconds;
        if (!std::isfinite(raw_dt) || raw_dt <= 0.0F || raw_dt >= 1.0F) {
            return;
        }
        fps_accum_sec_ += raw_dt;
        ++fps_accum_frames_;
        if (fps_accum_sec_ >= 0.25F) {
            displayed_fps_ = static_cast<wope::u32>(
                std::lround(static_cast<wope::f32>(fps_accum_frames_) / fps_accum_sec_));
            fps_accum_sec_ = 0.0F;
            fps_accum_frames_ = 0U;
        } else if (displayed_fps_ == 0U) {
            displayed_fps_ = static_cast<wope::u32>(std::lround(1.0F / raw_dt));
        }
    }

    wope::Scene scene_{"F1Racer3D"};
    wope::AudioDevice audio_{};
    f1_racer::TrackData track_{};
    f1_racer_3d::F1Racer3DRenderer renderer3d_{};
    wope::Viewport3D viewport3d_{};
    wope::TextureHandle screen_canvas_{};

    bool cup_mode_selected_{false};
    f1_racer::CupChampionshipState cup_state_{};

    entt::entity state_entity_{entt::null};
    entt::entity player_entity_{entt::null};
    std::array<entt::entity, f1_racer::kCarCount> car_entities_{
        entt::null, entt::null, entt::null, entt::null, entt::null, entt::null};

    wope::net::WebTransport web_transport_{1U};
    f1_racer::F1Simulation f1_sim_;
    wope::net::OnlineController online_;
    wope::u32 sp_tick_{0U};
    wope::f32 engine_sfx_timer_{0.0F};
    wope::f32 flash_timer_{0.0F};
    wope::DeterministicRng weather_rng_{0xF13DAE74ULL};
    bool has_last_weather_{false};
    f1_racer::WeatherType last_weather_{f1_racer::WeatherType::Sunshine};
    AmbientWeatherMode active_ambient_mode_{AmbientWeatherMode::Silent};
    wope::f32 thunder_timer_{0.0F};
    wope::f32 lightning_flash_timer_{0.0F};
    FramePacingMode frame_pacing_mode_{FramePacingMode::VSync};
    wope::f32 paused_render_alpha_{1.0F};
    wope::f32 fps_accum_sec_{0.0F};
    wope::u32 fps_accum_frames_{0U};
    wope::u32 displayed_fps_{0U};
};

int main() {
    F1Racer3DApp app{};
    return app.run();
}
